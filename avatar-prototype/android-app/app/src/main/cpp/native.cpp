// JNI face of the shared C++ code for the Android app.
#include <jni.h>

#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "avatar_core.h"
#include "avatar_core_avatar.h"
#include "avatar_core_capture.h"
#include "avatar_core_control.h"
#include "avatar_core_quality.h"
#include "avatar_core_fixture.h"
#include "avatar_core_speech.h"
#include "avatar_renderer.h"
#include "pack.h"

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "AvatarProto", __VA_ARGS__)

namespace {
std::string str(JNIEnv* env, jstring s) {
    const char* chars = env->GetStringUTFChars(s, nullptr);
    std::string out(chars);
    env->ReleaseStringUTFChars(s, chars);
    return out;
}

// A Java array of strings, kept alive for as long as the C strings in `pointers` are used.
struct Names {
    std::vector<std::string> text;
    std::vector<const char*> pointers;
    Names(JNIEnv* env, jobjectArray names, jsize count) {
        for (jsize i = 0; i < count; ++i) {
            auto name = (jstring) env->GetObjectArrayElement(names, i);
            text.push_back(str(env, name));
            env->DeleteLocalRef(name);
        }
        for (const std::string& n : text) pointers.push_back(n.c_str());
    }
};
} // namespace

extern "C" {

// Runs the fitting core on a recorded capture and reports the timings as one line of text.
JNIEXPORT jstring JNICALL
Java_com_emrehan_avatarproto_Native_runFixture(JNIEnv* env, jclass, jstring templatePath, jstring fixturePath, jboolean useDepth, jint repeat) {
    char error[256] = "";
    avc_fixture_timing t = {};
    std::string tpl = str(env, templatePath), fixture = str(env, fixturePath);
    char line[512];
    if (avc_run_fixture(tpl.c_str(), fixture.c_str(), useDepth ? 1 : 0, repeat, nullptr, &t, error, sizeof(error)) != 0) {
        std::snprintf(line, sizeof(line), "error: %s", error);
    } else {
        std::snprintf(line, sizeof(line), "%s: template %.0f ms, fit %.0f ms, free surface %.0f ms, coefficient rms %.3f",
                      useDepth ? "depth" : "photo", t.seconds_load_template * 1000, t.seconds_fit * 1000, t.seconds_refine * 1000, t.coefficient_rms);
    }
    return env->NewStringUTF(line);
}

// Bakes the texture for a texture fixture (tools/export_core.py texture) and writes the drawable
// avatar into outDir, as core/tools/avatar_cli does on the Mac. Also writes texture.rgb there
// (size x size x 3) so the texture can be compared with the Mac's. Returns a one-line report.
JNIEXPORT jstring JNICALL
Java_com_emrehan_avatarproto_Native_avatarFromFixture(JNIEnv* env, jclass, jstring templatePath, jstring fixturePath, jstring staticDir, jstring outDir) {
    char error[256] = "";
    char line[512];
    avc_template* tpl = avc_template_load(str(env, templatePath).c_str(), error, sizeof(error));
    if (!tpl) {
        std::snprintf(line, sizeof(line), "error: %s", error);
        return env->NewStringUTF(line);
    }
    try {
        avc::Pack in = avc::read_pack(str(env, fixturePath));
        int count = in.at("view_count").i32()[0];
        std::vector<avc_texture_view> views(count);
        std::vector<std::vector<double>> R(count), t(count);
        for (int i = 0; i < count; ++i) {
            std::string p = "v" + std::to_string(i) + "_";
            const avc::Array& img = in.at(p + "image");
            const float *K = in.at(p + "K").f32(), *Rf = in.at(p + "R").f32(), *tf = in.at(p + "t").f32();
            R[i].assign(Rf, Rf + 9);
            t[i].assign(tf, tf + 3);
            avc_texture_view v = {};
            v.height = int(img.shape[0]); v.width = int(img.shape[1]); v.channels = int(img.shape[2]);
            v.pixels = img.u8();
            v.fx = K[0]; v.fy = K[1]; v.cx = K[2]; v.cy = K[3];
            v.R = R[i].data(); v.t = t[i].data();
            v.landmarks = in.at(p + "landmarks").f32();
            const avc::Array& m = in.at(p + "skin_mask");
            v.skin_mask = m.f32(); v.mh = int(m.shape[0]); v.mw = int(m.shape[1]);
            if (in.count(p + "hair_mask")) {
                const avc::Array& hair = in.at(p + "hair_mask");
                v.hair_mask = hair.f32(); v.hh = int(hair.shape[0]); v.hw = int(hair.shape[1]);
            }
            views[i] = v;
        }
        const float* points = in.at("points").f32();
        avc_texture tex = {};
        avc_texture_options options = avc_default_texture_options();
        if (in.count("texture_reach")) options.reach = in.at("texture_reach").f32()[0];
        if (in.count("texture_below_chin")) options.below_chin = in.at("texture_below_chin").f32()[0];
        if (in.count("texture_detail_sigma")) options.detail_sigma = in.at("texture_detail_sigma").f32()[0];
        if (in.count("texture_detail_power")) options.detail_power = in.at("texture_detail_power").f32()[0];
        if (avc_bake_texture(tpl, points, views.data(), count, &options, &tex, error, sizeof(error)) != 0) throw std::runtime_error(error);
        float iris[3];
        avc_iris_color(views.data(), count, iris);
        std::string out = str(env, outDir);
        if (avc_write_avatar(tpl, points, tex.rgb, tex.size, tex.skin_tone, iris, str(env, staticDir).c_str(), out.c_str(), error, sizeof(error)) != 0 ||
            avc_add_eyes(tpl, points, views.data(), count, out.c_str(), nullptr, error, sizeof(error)) != 0)
            throw std::runtime_error(error);
        if (FILE* f = std::fopen((out + "/texture.rgb").c_str(), "wb")) {
            std::fwrite(tex.rgb, 1, size_t(tex.size) * tex.size * 3, f);
            std::fclose(f);
        }
        std::snprintf(line, sizeof(line), "texture %d px in %.2f s, coverage %.3f, skin tone %.0f %.0f %.0f, iris %.0f %.0f %.0f", tex.size, tex.seconds,
                      tex.coverage, tex.skin_tone[0], tex.skin_tone[1], tex.skin_tone[2], iris[0], iris[1], iris[2]);
        avc_texture_free(&tex);
    } catch (const std::exception& e) {
        std::snprintf(line, sizeof(line), "error: %s", e.what());
    }
    avc_template_free(tpl);
    return env->NewStringUTF(line);
}

// Draws the three-frame test sheet off screen. Returns RGBA8 (3*side x side, top row first), or
// null with the reason in the log.
JNIEXPORT jbyteArray JNICALL
Java_com_emrehan_avatarproto_Native_renderTestSheet(JNIEnv* env, jclass, jstring avatarDir, jstring resources, jstring scene, jint side) {
    std::vector<uint8_t> rgba;
    std::string error;
    if (!avatar::renderTestSheet(str(env, avatarDir), str(env, resources), str(env, scene), side, rgba, error)) {
        LOG("RENDER error: %s", error.c_str());
        return nullptr;
    }
    jbyteArray out = env->NewByteArray((jsize) rgba.size());
    env->SetByteArrayRegion(out, 0, (jsize) rgba.size(), reinterpret_cast<const jbyte*>(rgba.data()));
    return out;
}

// Times off-screen drawing of the animated avatar; returns a one-line report.
JNIEXPORT jstring JNICALL
Java_com_emrehan_avatarproto_Native_drawingSpeed(JNIEnv* env, jclass, jstring avatarDir, jstring resources, jstring scene, jint width, jint height, jint frames, jstring extra) {
    std::string error;
    double seconds = avatar::drawingSpeed(str(env, avatarDir), str(env, resources), str(env, scene), width, height, frames, error, str(env, extra));
    char line[256];
    if (seconds < 0) std::snprintf(line, sizeof(line), "error: %s", error.c_str());
    else std::snprintf(line, sizeof(line), "%dx%d scene %s: %d frames in %.2f s = %.1f fps (%.1f ms per frame)", width, height, str(env, scene).c_str(), frames, seconds, frames / seconds, 1000 * seconds / frames);
    return env->NewStringUTF(line);
}

// Fit, texture and avatar files from a capture pack written by the app (avatar_core_capture.h).
// Returns a one-line report; it starts with "error:" on failure.
JNIEXPORT jstring JNICALL
Java_com_emrehan_avatarproto_Native_avatarFromCapture(JNIEnv* env, jclass, jstring templatePath, jstring packPath, jstring staticDir, jstring outDir, jstring resultPack) {
    char error[256] = "";
    char line[512];
    avc_capture_report r = {};
    if (avc_avatar_from_capture(str(env, templatePath).c_str(), str(env, packPath).c_str(), str(env, staticDir).c_str(), str(env, outDir).c_str(),
                                str(env, resultPack).c_str(), &r, error, sizeof(error)) != 0) {
        std::snprintf(line, sizeof(line), "error: %s", error);
    } else {
        std::snprintf(line, sizeof(line), "fit %.0f ms, free surface %.0f ms, texture %.0f ms, write %.0f ms, hair %.0f ms (%s, %d vertices); %d photos, depth %s, normals %s, coefficient rms %.3f, coverage %.3f",
                      r.seconds_fit * 1000, r.seconds_refine * 1000, r.seconds_texture * 1000, r.seconds_write * 1000, r.seconds_hair * 1000,
                      r.hair < 0 ? "failed" : !r.hair ? "none" : r.hair_curtain ? "shell and curtain" : "shell", r.hair_vertices, r.view_count,
                      r.with_depth ? "yes" : "no", r.with_normals ? "yes" : "no", r.coefficient_rms, r.texture_coverage);
    }
    return env->NewStringUTF(line);
}

// A speech clip (WAV) to blendshape weights in the avatar's order, one row per video frame at 30 fps
// (avatar_core_speech.h). configPath is the model's config file (speech_model.txt). closuresPath may be empty; dumpPath, when not empty, receives the take as a
// pack for tools/compare_speech.py. info gets: frames, shapes per frame, jaw gain, closures used,
// seconds for the mel spectrogram, seconds for the network, seconds of audio. Null on failure (reason in the log).
JNIEXPORT jfloatArray JNICALL
Java_com_emrehan_avatarproto_Native_speechFromWav(JNIEnv* env, jclass, jstring modelPath, jstring wavPath, jstring closuresPath, jstring namesPath,
                                                   jstring rigPath, jstring configPath, jstring dumpPath, jdoubleArray info) {
    char error[256] = "";
    avc_speech_model* model = avc_speech_model_load(str(env, modelPath).c_str(), error, sizeof(error));
    if (!model) {
        LOG("SPEECH error: %s", error);
        return nullptr;
    }
    avc_speech_options options;
    avc_speech_default_options(&options);
    std::ifstream rig(str(env, rigPath));
    double mm = 0, seal = 0;
    if (rig >> mm >> seal) {
        options.jaw_mm_per_unit = mm;
        options.seal_ratio = seal;
    }
    std::string config = str(env, configPath);
    options.config_path = config.c_str();       // the model's settings and which output drives which shape
    avc_speech_take take = {};
    jfloatArray out = nullptr;
    if (avc_speech_from_wav(model, str(env, wavPath).c_str(), str(env, closuresPath).c_str(), str(env, namesPath).c_str(), &options, &take, error, sizeof(error)) != 0) {
        LOG("SPEECH error: %s", error);
    } else {
        std::string dump = str(env, dumpPath);
        if (!dump.empty()) {
            try {
                avc::Pack pack;
                auto frames = uint32_t(take.frame_count);
                pack["model_scores"] = avc::make_f32({frames, uint32_t(take.model_width)}, take.model_scores);
                pack["avatar_frames"] = avc::make_f32({frames, uint32_t(take.avatar_width)}, take.avatar_frames);
                pack["mel"] = avc::make_f32({80, uint32_t(take.mel_frames)}, take.mel);
                avc::write_pack(dump, pack);
            } catch (const std::exception& e) {
                LOG("SPEECH could not write %s: %s", dump.c_str(), e.what());
            }
        }
        jsize count = jsize(take.frame_count) * jsize(take.avatar_width);
        out = env->NewFloatArray(count);
        env->SetFloatArrayRegion(out, 0, count, take.avatar_frames);
        if (info && env->GetArrayLength(info) >= 7) {
            jdouble values[7] = {double(take.frame_count), double(take.avatar_width), take.jaw_gain, double(take.closure_count),
                                 take.seconds_mel, take.seconds_model, take.sample_count / 16000.0};
            env->SetDoubleArrayRegion(info, 0, 7, values);
        }
        avc_speech_take_free(&take);
    }
    avc_speech_model_free(model);
    return out;
}

// A WAV's samples as one channel of floats at the file's own rate (written to rate[0]), for playing it.
JNIEXPORT jfloatArray JNICALL
Java_com_emrehan_avatarproto_Native_wavSamples(JNIEnv* env, jclass, jstring wavPath, jintArray rate) {
    char error[256] = "";
    float* samples = nullptr;
    size_t count = 0;
    double sampleRate = 0;
    if (avc_wav_read(str(env, wavPath).c_str(), &samples, &count, &sampleRate, error, sizeof(error)) != 0) {
        LOG("SPEECH error: %s", error);
        return nullptr;
    }
    jfloatArray out = env->NewFloatArray(jsize(count));
    env->SetFloatArrayRegion(out, 0, jsize(count), samples);
    avc_wav_free(samples);
    jint r = jint(sampleRate + 0.5);
    env->SetIntArrayRegion(rate, 0, 1, &r);
    return out;
}

// ---- speech that arrives piece by piece (avc_speech_stream_*): pushed whole or in pieces of any
// size, a clip gives the same frames as speechFromWav. Use a stream from one thread at a time.

namespace {
struct Stream {
    avc_speech_model* model = nullptr;
    avc_speech_stream* stream = nullptr;
    int taken = 0;          // frames handed out so far
    int width = 0;          // values per frame
};

// The frames made since the last call, row after row.
jfloatArray freshFrames(JNIEnv* env, Stream* s, int made) {
    int count = std::max(made - s->taken, 0);
    std::vector<float> out(size_t(count) * size_t(s->width));
    int copied = count > 0 ? avc_speech_stream_read(s->stream, s->taken, count, out.data()) : 0;
    s->taken += copied;
    jfloatArray result = env->NewFloatArray(jsize(copied * s->width));
    if (copied > 0) env->SetFloatArrayRegion(result, 0, jsize(copied * s->width), out.data());
    return result;
}
} // namespace

// sampleRate: of the samples that will be pushed (one channel, -1...1). closuresPath may be empty.
// info gets: frames per second, seconds a frame needs beyond its own moment, values per frame. 0 on failure.
JNIEXPORT jlong JNICALL
Java_com_emrehan_avatarproto_Native_createSpeechStream(JNIEnv* env, jclass, jstring modelPath, jstring configPath, jstring rigPath, jstring closuresPath,
                                                        jdouble sampleRate, jobjectArray shapeNames, jdoubleArray info) {
    char error[256] = "";
    avc_speech_model* model = avc_speech_model_load(str(env, modelPath).c_str(), error, sizeof(error));
    if (!model) {
        LOG("STREAM error: %s", error);
        return 0;
    }
    avc_speech_options options;
    avc_speech_default_options(&options);
    std::ifstream rig(str(env, rigPath));
    double mm = 0, seal = 0;
    if (rig >> mm >> seal) {
        options.jaw_mm_per_unit = mm;
        options.seal_ratio = seal;
    }
    std::string config = str(env, configPath);
    options.config_path = config.c_str();
    Names names(env, shapeNames, env->GetArrayLength(shapeNames));
    avc_speech_stream* made = avc_speech_stream_create(model, sampleRate, names.pointers.data(), int(names.pointers.size()), &options, error, sizeof(error));
    if (!made) {
        LOG("STREAM error: %s", error);
        avc_speech_model_free(model);
        return 0;
    }
    std::string closures = str(env, closuresPath);
    if (!closures.empty() && avc_speech_stream_add_closures_json(made, closures.c_str(), error, sizeof(error)) < 0) LOG("STREAM closures: %s", error);
    auto* s = new Stream();
    s->model = model;
    s->stream = made;
    s->width = int(names.pointers.size());
    if (info && env->GetArrayLength(info) >= 3) {
        jdouble values[3] = {avc_speech_stream_fps(made), avc_speech_stream_lookahead(made), double(s->width)};
        env->SetDoubleArrayRegion(info, 0, 3, values);
    }
    return reinterpret_cast<jlong>(s);
}

// More sound. Returns the frames it made possible (often none, for a short piece).
JNIEXPORT jfloatArray JNICALL
Java_com_emrehan_avatarproto_Native_pushSpeechStream(JNIEnv* env, jclass, jlong handle, jfloatArray samples) {
    auto* s = reinterpret_cast<Stream*>(handle);
    jsize count = env->GetArrayLength(samples);
    jfloat* values = env->GetFloatArrayElements(samples, nullptr);
    int made = avc_speech_stream_push(s->stream, values, size_t(count));
    env->ReleaseFloatArrayElements(samples, values, JNI_ABORT);
    return freshFrames(env, s, made);
}

// No more sound will come. Returns the frames the clip's end allows.
JNIEXPORT jfloatArray JNICALL
Java_com_emrehan_avatarproto_Native_finishSpeechStream(JNIEnv* env, jclass, jlong handle) {
    auto* s = reinterpret_cast<Stream*>(handle);
    char error[256] = "";
    return freshFrames(env, s, avc_speech_stream_finish(s->stream, error, sizeof(error)));
}

JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_destroySpeechStream(JNIEnv*, jclass, jlong handle) {
    auto* s = reinterpret_cast<Stream*>(handle);
    if (!s) return;
    avc_speech_stream_free(s->stream);
    avc_speech_model_free(s->model);
    delete s;
}

// ---- the face: the shared layered controller (avatar_core_control.h) as both apps use it, a speech
// clip with blinks on top. Use a face from one thread.

namespace {
struct Face {
    avc_controller* controller = nullptr;
    int speech = 0;
};
} // namespace

JNIEXPORT jlong JNICALL
Java_com_emrehan_avatarproto_Native_createFace(JNIEnv* env, jclass, jobjectArray shapeNames) {
    jsize count = env->GetArrayLength(shapeNames);
    std::vector<std::string> names;
    for (jsize i = 0; i < count; ++i) {
        auto name = (jstring) env->GetObjectArrayElement(shapeNames, i);
        names.push_back(str(env, name));
        env->DeleteLocalRef(name);
    }
    std::vector<const char*> pointers;
    for (const std::string& n : names) pointers.push_back(n.c_str());
    auto* face = new Face();
    face->controller = avc_controller_create_face(pointers.data(), int(pointers.size()), &face->speech);
    return reinterpret_cast<jlong>(face);
}

// The take the speech layer plays: frames x shapes weights in the avatar's order; an empty array silences it.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_setFaceSpeech(JNIEnv* env, jclass, jlong handle, jfloatArray frames, jdouble fps) {
    auto* face = reinterpret_cast<Face*>(handle);
    jsize count = env->GetArrayLength(frames);
    int shapes = avc_controller_shape_count(face->controller);
    jfloat* values = env->GetFloatArrayElements(frames, nullptr);
    avc_controller_set_clip(face->controller, face->speech, values, shapes > 0 ? int(count) / shapes : 0, fps);
    env->ReleaseFloatArrayElements(frames, values, JNI_ABORT);
}

// More frames at the end of the take the speech layer plays (a take that is still being made: streamed speech).
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_appendFaceSpeech(JNIEnv* env, jclass, jlong handle, jfloatArray frames, jdouble fps) {
    auto* face = reinterpret_cast<Face*>(handle);
    jsize count = env->GetArrayLength(frames);
    int shapes = avc_controller_shape_count(face->controller);
    if (count == 0 || shapes == 0) return;
    jfloat* values = env->GetFloatArrayElements(frames, nullptr);
    avc_controller_append_clip(face->controller, face->speech, values, int(count) / shapes, fps);
    env->ReleaseFloatArrayElements(frames, values, JNI_ABORT);
}

// The weights for this moment. now: seconds on the view's own clock (drives the blinks); heard: seconds
// into the speech clip, negative while nothing is playing.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_faceWeights(JNIEnv* env, jclass, jlong handle, jdouble now, jdouble heard, jfloatArray weights) {
    auto* face = reinterpret_cast<Face*>(handle);
    std::vector<float> out(size_t(avc_controller_shape_count(face->controller)));
    avc_controller_set_clip_time(face->controller, face->speech, heard);
    avc_controller_evaluate(face->controller, now, out.data());
    env->SetFloatArrayRegion(weights, 0, std::min(env->GetArrayLength(weights), jsize(out.size())), out.data());
}

// The person's own face as a tracker sees it now: the tracker's names for its values and the values.
// mirror swaps left and right (see avc_controller_set_live).
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_setFaceLive(JNIEnv* env, jclass, jlong handle, jobjectArray names, jfloatArray values, jboolean mirror) {
    auto* face = reinterpret_cast<Face*>(handle);
    jsize count = std::min(env->GetArrayLength(names), env->GetArrayLength(values));
    std::vector<std::string> text;
    for (jsize i = 0; i < count; ++i) {
        auto name = (jstring) env->GetObjectArrayElement(names, i);
        text.push_back(str(env, name));
        env->DeleteLocalRef(name);
    }
    std::vector<const char*> pointers;
    for (const std::string& n : text) pointers.push_back(n.c_str());
    jfloat* v = env->GetFloatArrayElements(values, nullptr);
    avc_controller_set_live(face->controller, AVC_FACE_LIVE, pointers.data(), v, int(count), mirror ? 1 : 0);
    env->ReleaseFloatArrayElements(values, v, JNI_ABORT);
}

// What the live layer makes of the tracker's values (avatar_core_control.h; names and mirror as in setFaceLive).
// which 0: the values of the person's resting face, counted from there on (an empty array forgets them);
// 1: how strongly the avatar answers each value; 2: how much mouthClose to add per unit of a value whose avatar
// shape parts the lips further than the tracker means, `most` being the most of it that may be added.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_setFaceLiveTable(JNIEnv* env, jclass, jlong handle, jint which, jobjectArray names, jfloatArray values, jfloat most, jboolean mirror) {
    auto* face = reinterpret_cast<Face*>(handle);
    jsize count = std::min(env->GetArrayLength(names), env->GetArrayLength(values));
    Names text(env, names, count);
    jfloat* v = env->GetFloatArrayElements(values, nullptr);
    if (which == 0) avc_controller_set_live_rest(face->controller, AVC_FACE_LIVE, text.pointers.data(), v, int(count), mirror ? 1 : 0);
    else if (which == 1) avc_controller_set_live_gains(face->controller, AVC_FACE_LIVE, text.pointers.data(), v, int(count), mirror ? 1 : 0);
    else avc_controller_set_live_seal(face->controller, AVC_FACE_LIVE, text.pointers.data(), v, int(count), most, mirror ? 1 : 0);
    env->ReleaseFloatArrayElements(values, v, JNI_ABORT);
}

// How far each half of each brow is above where it rests, as the camera's picture shows it (four values in the
// order of browHeights); null: the picture has nothing to say and the tracker's own brow values count as they are.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_setFaceLiveBrows(JNIEnv* env, jclass, jlong handle, jfloatArray rise, jboolean mirror) {
    auto* face = reinterpret_cast<Face*>(handle);
    float values[4] = {0, 0, 0, 0};
    bool seen = rise && env->GetArrayLength(rise) == 4;
    if (seen) env->GetFloatArrayRegion(rise, 0, 4, values);
    avc_controller_set_live_brows(face->controller, AVC_FACE_LIVE, values, seen ? 1 : 0, mirror ? 1 : 0);
}

// The brows' heights from MediaPipe's 478 face points (x, y, z in pixels): the left brow's outer half, its inner
// half, the right brow's outer half, its inner half (avc_brow_heights). False when the points cannot be a face.
JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_browHeights(JNIEnv* env, jclass, jfloatArray points, jfloatArray heights) {
    if (env->GetArrayLength(points) < 478 * 3 || env->GetArrayLength(heights) < 4) return JNI_FALSE;
    jfloat* p = env->GetFloatArrayElements(points, nullptr);
    float out[4] = {0, 0, 0, 0};
    int failed = avc_brow_heights(p, out);
    env->ReleaseFloatArrayElements(points, p, JNI_ABORT);
    if (failed) return JNI_FALSE;
    env->SetFloatArrayRegion(heights, 0, 4, out);
    return JNI_TRUE;
}

// Where a value rests, from the first `count` of what it has been lately (avc_resting_value).
JNIEXPORT jfloat JNICALL
Java_com_emrehan_avatarproto_Native_restingValue(JNIEnv* env, jclass, jfloatArray values, jint count) {
    jsize n = std::min(env->GetArrayLength(values), jsize(count));
    jfloat* v = env->GetFloatArrayElements(values, nullptr);
    float rest = avc_resting_value(v, int(n));
    env->ReleaseFloatArrayElements(values, v, JNI_ABORT);
    return rest;
}

// The mouth's width and how far the lips are apart, from MediaPipe's 478 face points (x, y, z in pixels), as
// fractions of the distance between the outer eye corners (avc_mouth_measure). False when the points cannot be a face.
JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_mouthMeasure(JNIEnv* env, jclass, jfloatArray points, jfloatArray measure) {
    if (env->GetArrayLength(points) < 478 * 3 || env->GetArrayLength(measure) < 2) return JNI_FALSE;
    jfloat* p = env->GetFloatArrayElements(points, nullptr);
    float out[2] = {0, 0};
    int failed = avc_mouth_measure(p, out);
    env->ReleaseFloatArrayElements(points, p, JNI_ABORT);
    if (failed) return JNI_FALSE;
    env->SetFloatArrayRegion(measure, 0, 2, out);
    return JNI_TRUE;
}

// What the mouth's width says of mouthPucker and mouthFunnel, into `rounding` (avc_lip_rounding).
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_lipRounding(JNIEnv* env, jclass, jfloat width, jfloat opening, jfloat restWidth, jfloat mouthLeft,
                                               jfloat mouthRight, jfloat trackerPucker, jfloatArray rounding) {
    if (env->GetArrayLength(rounding) < 2) return;
    float out[2] = {0, 0};
    avc_lip_rounding(width, opening, restWidth, mouthLeft, mouthRight, trackerPucker, out);
    env->SetFloatArrayRegion(rounding, 0, 2, out);
}

// How good a photo is for making the avatar from (avc_measure_photo): its sharpness, how open the eyes and the
// mouth are, the score and the face's width in pixels, into `out` (five values). `pixels`: the upright photo,
// row by row, `channels` bytes a pixel; `landmarks`: MediaPipe's 478 face points, x and y in pixels.
// False when the photo cannot be measured.
JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_measurePhoto(JNIEnv* env, jclass, jbyteArray pixels, jint width, jint height, jint channels,
                                                 jfloatArray landmarks, jfloatArray out) {
    if (width < 1 || height < 1 || env->GetArrayLength(pixels) < jsize(width) * height * channels ||
        env->GetArrayLength(landmarks) < 478 * 2 || env->GetArrayLength(out) < 5) return JNI_FALSE;
    jbyte* p = env->GetByteArrayElements(pixels, nullptr);
    jfloat* l = env->GetFloatArrayElements(landmarks, nullptr);
    avc_photo_quality q = {};
    char error[256] = "";
    int failed = avc_measure_photo(reinterpret_cast<const unsigned char*>(p), width, height, channels, l, &q, error, sizeof(error));
    env->ReleaseFloatArrayElements(landmarks, l, JNI_ABORT);
    env->ReleaseByteArrayElements(pixels, p, JNI_ABORT);
    if (failed) return JNI_FALSE;
    const jfloat values[5] = {q.sharpness, q.eyes_open, q.mouth_open, q.score, jfloat(q.face_width)};
    env->SetFloatArrayRegion(out, 0, 5, values);
    return JNI_TRUE;
}

// 0..1: how much the live face counts right now.
JNIEXPORT jfloat JNICALL
Java_com_emrehan_avatarproto_Native_faceLiveActivity(JNIEnv*, jclass, jlong handle) {
    return avc_controller_live_activity(reinterpret_cast<Face*>(handle)->controller, AVC_FACE_LIVE);
}

JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_destroyFace(JNIEnv*, jclass, jlong handle) {
    auto* face = reinterpret_cast<Face*>(handle);
    avc_controller_free(face->controller);
    delete face;
}

// ---- on-screen drawing. Every call below must come from the one thread that created the renderer.

namespace {
struct Screen {
    ANativeWindow* window = nullptr;
    avatar::Renderer* renderer = nullptr;
};
} // namespace

// Starts drawing into an Android Surface. Returns a handle, or 0.
JNIEXPORT jlong JNICALL
Java_com_emrehan_avatarproto_Native_createRenderer(JNIEnv* env, jclass, jobject surface, jint width, jint height) {
    auto* screen = new Screen();
    try {
        screen->window = ANativeWindow_fromSurface(env, surface);
        screen->renderer = new avatar::Renderer(screen->window, width, height);
        return reinterpret_cast<jlong>(screen);
    } catch (const std::exception& e) {
        LOG("RENDER error: %s", e.what());
        if (screen->window) ANativeWindow_release(screen->window);
        delete screen;
        return 0;
    }
}

// Builds the scene for an avatar folder. Returns null on success, otherwise what went wrong.
JNIEXPORT jstring JNICALL
Java_com_emrehan_avatarproto_Native_loadAvatar(JNIEnv* env, jclass, jlong handle, jstring avatarDir, jstring resources, jstring scene, jint width, jint height, jstring extra) {
    auto* screen = reinterpret_cast<Screen*>(handle);
    std::string error;
    avatar::Job job;
    std::string text = avatar::composeJob(str(env, avatarDir), str(env, resources), str(env, scene), width, height, error, str(env, extra));
    if (text.empty() || !job.parse(text, error) || !screen->renderer->load(job, error)) return env->NewStringUTF(error.c_str());
    return nullptr;
}

JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_resizeRenderer(JNIEnv*, jclass, jlong handle, jint width, jint height) {
    reinterpret_cast<Screen*>(handle)->renderer->resize(width, height);
}

// One frame with these blendshape weights and camera angle. False when the frame was skipped.
JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_drawFrame(JNIEnv* env, jclass, jlong handle, jfloatArray weights, jfloat yaw, jboolean force) {
    auto* screen = reinterpret_cast<Screen*>(handle);
    jsize count = env->GetArrayLength(weights);
    jfloat* values = env->GetFloatArrayElements(weights, nullptr);
    screen->renderer->setWeights(values, (size_t) count);
    env->ReleaseFloatArrayElements(weights, values, JNI_ABORT);
    screen->renderer->setYaw(yaw);
    return screen->renderer->draw(force) ? JNI_TRUE : JNI_FALSE;
}

// At most this many frames on their way to the screen at once (avatar::Renderer::setFramesAhead; 0: no limit).
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_setFramesAhead(JNIEnv*, jclass, jlong handle, jint frames) {
    reinterpret_cast<Screen*>(handle)->renderer->setFramesAhead(frames);
}

// How late the picture is (avatar::Renderer::lateness): out receives, in milliseconds from the drawFrame that asked
// for the latest frame known, when the renderer's thread took it up, had sent it, the GPU finished it and the
// display showed it; negative where unknown.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_lateness(JNIEnv* env, jclass, jlong handle, jfloatArray out) {
    double started, sent, finished, shown;
    reinterpret_cast<Screen*>(handle)->renderer->lateness(started, sent, finished, shown);
    auto ms = [](double s) { return s < 0 ? -1.0f : float(s * 1000); };
    jfloat values[4] = {ms(started), ms(sent), ms(finished), ms(shown)};
    if (env->GetArrayLength(out) >= 4) env->SetFloatArrayRegion(out, 0, 4, values);
}

// Where each blendshape acts in the picture as it is drawn now (avatar::Renderer::anchors): x, y as fractions of the
// picture and 1 when the point faces the camera, per shape. Returns the number of shapes written.
JNIEXPORT jint JNICALL
Java_com_emrehan_avatarproto_Native_anchors(JNIEnv* env, jclass, jlong handle, jfloatArray out) {
    auto* screen = reinterpret_cast<Screen*>(handle);
    size_t shapes = size_t(env->GetArrayLength(out)) / 3;
    std::vector<float> values(shapes * 3);
    size_t written = screen->renderer->anchors(values.data(), shapes);
    env->SetFloatArrayRegion(out, 0, jsize(written * 3), values.data());
    return jint(written);
}

// ---- drawing off screen, for a video: the same renderer without a surface.

JNIEXPORT jlong JNICALL
Java_com_emrehan_avatarproto_Native_createOffscreenRenderer(JNIEnv*, jclass, jint width, jint height) {
    auto* screen = new Screen();
    try {
        screen->renderer = new avatar::Renderer(nullptr, width, height);
        return reinterpret_cast<jlong>(screen);
    } catch (const std::exception& e) {
        LOG("RENDER error: %s", e.what());
        delete screen;
        return 0;
    }
}

// One frame with these weights and camera angle, drawn off screen and handed over as a video encoder wants it:
// the three planes of a YUV 4:2:0 picture (BT.709, video range), each a direct buffer with the distance between
// its rows and between its samples (the planes of MediaCodec's input Image). rgba, when not null, also receives
// the picture as it was drawn (width x height x 4, top row first). False when the frame could not be read.
JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_drawFrameYuv(JNIEnv* env, jclass, jlong handle, jfloatArray weights, jfloat yaw, jint width, jint height,
                                                 jobject yPlane, jint yRow, jobject uPlane, jint uRow, jint uStep, jobject vPlane, jint vRow, jint vStep,
                                                 jbyteArray rgba) {
    auto* screen = reinterpret_cast<Screen*>(handle);
    jsize count = env->GetArrayLength(weights);
    jfloat* values = env->GetFloatArrayElements(weights, nullptr);
    screen->renderer->setWeights(values, (size_t) count);
    env->ReleaseFloatArrayElements(weights, values, JNI_ABORT);
    screen->renderer->setYaw(yaw);
    std::vector<uint8_t> picture;
    if (!screen->renderer->drawAndRead(picture) || picture.size() != size_t(width) * size_t(height) * 4) return JNI_FALSE;
    if (rgba && env->GetArrayLength(rgba) >= jsize(picture.size())) {
        env->SetByteArrayRegion(rgba, 0, jsize(picture.size()), reinterpret_cast<const jbyte*>(picture.data()));
    }
    auto* y = static_cast<uint8_t*>(env->GetDirectBufferAddress(yPlane));
    auto* u = static_cast<uint8_t*>(env->GetDirectBufferAddress(uPlane));
    auto* v = static_cast<uint8_t*>(env->GetDirectBufferAddress(vPlane));
    if (!y || !u || !v) return JNI_FALSE;
    // The planes must hold what is written here.
    jlong needY = jlong(yRow) * (height - 1) + width;
    jlong needC = jlong(height / 2 - 1), cols = jlong(width / 2 - 1);
    if (env->GetDirectBufferCapacity(yPlane) < needY || env->GetDirectBufferCapacity(uPlane) < needC * uRow + cols * uStep + 1 ||
        env->GetDirectBufferCapacity(vPlane) < needC * vRow + cols * vStep + 1) return JNI_FALSE;
    const uint8_t* p = picture.data();
    for (int row = 0; row < height; ++row) {
        const uint8_t* in = p + size_t(row) * size_t(width) * 4;
        uint8_t* out = y + size_t(row) * size_t(yRow);
        for (int col = 0; col < width; ++col, in += 4) out[col] = uint8_t(((47 * in[0] + 157 * in[1] + 16 * in[2] + 128) >> 8) + 16);
    }
    for (int row = 0; row < height / 2; ++row) {
        const uint8_t* a = p + size_t(2 * row) * size_t(width) * 4;
        const uint8_t* b = a + size_t(width) * 4;
        uint8_t* outU = u + size_t(row) * size_t(uRow);
        uint8_t* outV = v + size_t(row) * size_t(vRow);
        for (int col = 0; col < width / 2; ++col, a += 8, b += 8) {
            int r = (a[0] + a[4] + b[0] + b[4] + 2) >> 2, g = (a[1] + a[5] + b[1] + b[5] + 2) >> 2, bl = (a[2] + a[6] + b[2] + b[6] + 2) >> 2;
            outU[size_t(col) * size_t(uStep)] = uint8_t(((-26 * r - 87 * g + 112 * bl + 128) >> 8) + 128);
            outV[size_t(col) * size_t(vStep)] = uint8_t(((112 * r - 102 * g - 10 * bl + 128) >> 8) + 128);
        }
    }
    return JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_destroyRenderer(JNIEnv*, jclass, jlong handle) {
    auto* screen = reinterpret_cast<Screen*>(handle);
    delete screen->renderer;
    if (screen->window) ANativeWindow_release(screen->window);
    delete screen;
}

} // extern "C"
