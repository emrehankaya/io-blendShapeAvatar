// JNI face of the shared C++ code for the Android app.
#include <jni.h>

#include <android/bitmap.h>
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
#include "avatar_core_film.h"
#include "avatar_core_quality.h"
#include "avatar_core_scan.h"
#include "avatar_core_make.h"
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

// ---- the video an avatar is made from (avatar_core_film.h)

// A picture of a camera or a video decoder (YUV 4:2:0, three direct buffers) into `bitmap` (ARGB_8888): turned `turn` degrees
// clockwise, brought to the bitmap's size, a mirror of itself when asked. bt709: its colours are Rec. 709's (else 601's);
// full: they use the whole range of values (else a video's 16 to 235).
JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_pictureFromYuv(JNIEnv* env, jclass, jobject yPlane, jint yRow, jobject uPlane, jint uRow, jint uStep, jobject vPlane, jint vRow, jint vStep,
                                                   jint left, jint top, jint width, jint height, jint turn, jboolean mirror, jboolean bt709, jboolean full, jobject bitmap) {
    const auto* luma = static_cast<const uint8_t*>(env->GetDirectBufferAddress(yPlane));
    const auto* blue = static_cast<const uint8_t*>(env->GetDirectBufferAddress(uPlane));
    const auto* red = static_cast<const uint8_t*>(env->GetDirectBufferAddress(vPlane));
    AndroidBitmapInfo info = {};
    if (!luma || !blue || !red || AndroidBitmap_getInfo(env, bitmap, &info) != 0 || info.format != ANDROID_BITMAP_FORMAT_RGBA_8888) return JNI_FALSE;
    void* locked = nullptr;
    if (AndroidBitmap_lockPixels(env, bitmap, &locked) != 0) return JNI_FALSE;
    const int W = int(info.width), H = int(info.height);
    const bool lying = turn == 90 || turn == 270;
    const float sx = float(lying ? height : width) / float(W), sy = float(lying ? width : height) / float(H);      // picture pixels per bitmap pixel
    const int bx = std::max(1, int(sx + 0.5f)), by = std::max(1, int(sy + 0.5f));                                // averaged over so many
    const float scale = full ? 1.0f : 255.0f / 219, chroma = full ? 1.0f : 255.0f / 224, black = full ? 0 : 16;
    const float rv = (bt709 ? 1.5748f : 1.402f) * chroma, gu = (bt709 ? 0.1873f : 0.3441f) * chroma, gv = (bt709 ? 0.4681f : 0.7141f) * chroma, bu = (bt709 ? 1.8556f : 1.772f) * chroma;
    // From the upright picture's pixel to the stored one's.
    auto stored = [&](int x, int y, int& i, int& j) {
        switch (turn) {
        case 90: i = y; j = height - 1 - x; break;
        case 180: i = width - 1 - x; j = height - 1 - y; break;
        case 270: i = width - 1 - y; j = x; break;
        default: i = x; j = y;
        }
        i = std::min(std::max(i, 0), width - 1) + left;
        j = std::min(std::max(j, 0), height - 1) + top;
    };
    auto byte = [](float v) { return uint8_t(std::min(std::max(v + 0.5f, 0.0f), 255.0f)); };
    for (int r = 0; r < H; ++r) {
        auto* out = static_cast<uint8_t*>(locked) + size_t(r) * info.stride;
        const int y0 = int(float(r) * sy);
        for (int c = 0; c < W; ++c, out += 4) {
            const int x0 = int(float(mirror ? W - 1 - c : c) * sx);
            int sum = 0, i = 0, j = 0;
            for (int b = 0; b < by; ++b) for (int a = 0; a < bx; ++a) { stored(x0 + a, y0 + b, i, j); sum += luma[size_t(j) * size_t(yRow) + size_t(i)]; }
            stored(x0 + bx / 2, y0 + by / 2, i, j);
            const float l = (float(sum) / float(bx * by) - black) * scale;
            const float u = float(blue[size_t(j / 2) * size_t(uRow) + size_t(i / 2) * size_t(uStep)]) - 128, v = float(red[size_t(j / 2) * size_t(vRow) + size_t(i / 2) * size_t(vStep)]) - 128;
            out[0] = byte(l + rv * v); out[1] = byte(l - gu * u - gv * v); out[2] = byte(l + bu * u); out[3] = 255;
        }
    }
    AndroidBitmap_unlockPixels(env, bitmap);
    return JNI_TRUE;
}

// avc_read_face: points 478 x 3, pose 16 values or null; out: the reading's seven values.
JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_readFace(JNIEnv* env, jclass, jfloatArray points, jfloatArray pose, jint width, jint height, jfloatArray out) {
    if (env->GetArrayLength(points) < 478 * 3 || env->GetArrayLength(out) < 7) return JNI_FALSE;
    jfloat p[478 * 3], m[16];
    env->GetFloatArrayRegion(points, 0, 478 * 3, p);
    const bool posed = pose && env->GetArrayLength(pose) == 16;
    if (posed) env->GetFloatArrayRegion(pose, 0, 16, m);
    avc_face_reading r;
    if (!avc_read_face(p, posed ? m : nullptr, width, height, &r)) return JNI_FALSE;
    const jfloat values[7] = {r.yaw, r.pitch, r.roll, r.height, r.center_x, r.center_y, r.lips};
    env->SetFloatArrayRegion(out, 0, 7, values);
    return JNI_TRUE;
}

JNIEXPORT jlong JNICALL Java_com_emrehan_avatarproto_Native_filmingCreate(JNIEnv*, jclass) { return reinterpret_cast<jlong>(avc_filming_create()); }
JNIEXPORT void JNICALL Java_com_emrehan_avatarproto_Native_filmingFree(JNIEnv*, jclass, jlong f) { avc_filming_free(reinterpret_cast<avc_filming*>(f)); }
JNIEXPORT void JNICALL Java_com_emrehan_avatarproto_Native_filmingReset(JNIEnv*, jclass, jlong f) { avc_filming_reset(reinterpret_cast<avc_filming*>(f)); }
JNIEXPORT void JNICALL Java_com_emrehan_avatarproto_Native_filmingStart(JNIEnv*, jclass, jlong f, jdouble now) { avc_filming_start(reinterpret_cast<avc_filming*>(f), now); }
JNIEXPORT void JNICALL Java_com_emrehan_avatarproto_Native_filmingSkip(JNIEnv*, jclass, jlong f, jdouble now) { avc_filming_skip(reinterpret_cast<avc_filming*>(f), now); }

// reading: readFace's seven values, or null when the picture showed no face.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_filmingReading(JNIEnv* env, jclass, jlong f, jdouble now, jfloatArray reading) {
    if (!reading) return avc_filming_reading(reinterpret_cast<avc_filming*>(f), now, nullptr);
    jfloat v[7];
    env->GetFloatArrayRegion(reading, 0, 7, v);
    const avc_face_reading r = {v[0], v[1], v[2], v[3], v[4], v[5], v[6]};
    avc_filming_reading(reinterpret_cast<avc_filming*>(f), now, &r);
}

// out: part, advice, ready, progress, turn, side, may_skip, seconds, then AVC_FILM_TURNS values of 0 or 1.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_filmingState(JNIEnv* env, jclass, jlong f, jfloatArray out) {
    avc_film_state s;
    avc_filming_state(reinterpret_cast<avc_filming*>(f), &s);
    unsigned char turned[AVC_FILM_TURNS];
    avc_filming_turns(reinterpret_cast<avc_filming*>(f), turned);
    jfloat v[8 + AVC_FILM_TURNS] = {float(s.part), float(s.advice), float(s.ready), s.progress, s.turn, float(s.side), float(s.may_skip), float(s.seconds)};
    for (int k = 0; k < AVC_FILM_TURNS; ++k) v[8 + k] = turned[k];
    if (env->GetArrayLength(out) >= 8 + AVC_FILM_TURNS) env->SetFloatArrayRegion(out, 0, 8 + AVC_FILM_TURNS, v);
}

// out: from and to, seconds. False: the part was not filmed.
JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_filmingPart(JNIEnv* env, jclass, jlong f, jint part, jdoubleArray out) {
    jdouble v[2];
    if (!avc_filming_part(reinterpret_cast<avc_filming*>(f), part, &v[0], &v[1])) return JNI_FALSE;
    env->SetDoubleArrayRegion(out, 0, 2, v);
    return JNI_TRUE;
}

JNIEXPORT jstring JNICALL Java_com_emrehan_avatarproto_Native_filmTitle(JNIEnv* env, jclass, jint part) { return env->NewStringUTF(avc_film_title(part)); }
JNIEXPORT jstring JNICALL Java_com_emrehan_avatarproto_Native_filmWords(JNIEnv* env, jclass, jint advice) { return env->NewStringUTF(avc_film_words(advice)); }

namespace {
// Twelve values a frame: seconds, found, the reading's seven, sharpness, eyes, mouth.
std::vector<avc_film_frame> film_frames(JNIEnv* env, jfloatArray values) {
    std::vector<float> v(size_t(env->GetArrayLength(values)));
    env->GetFloatArrayRegion(values, 0, jsize(v.size()), v.data());
    std::vector<avc_film_frame> frames(v.size() / 12);
    for (size_t i = 0; i < frames.size(); ++i) {
        const float* p = &v[12 * i];
        frames[i] = {p[0], p[1] > 0.5f, {p[2], p[3], p[4], p[5], p[6], p[7], p[8]}, p[9], p[10], p[11]};
    }
    return frames;
}
jintArray ints(JNIEnv* env, const std::vector<int>& v, int count) {
    jintArray out = env->NewIntArray(count);
    env->SetIntArrayRegion(out, 0, count, v.data());
    return out;
}
} // namespace

JNIEXPORT jintArray JNICALL
Java_com_emrehan_avatarproto_Native_chooseView(JNIEnv* env, jclass, jfloatArray frames, jfloat turn, jdouble near, jint most) {
    const auto all = film_frames(env, frames);
    std::vector<int> chosen(static_cast<size_t>(most));
    return ints(env, chosen, avc_film_choose_view(all.data(), int(all.size()), turn, near, most, chosen.data()));
}

JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_filmSteady(JNIEnv* env, jclass, jfloatArray frames, jint index) {
    const auto all = film_frames(env, frames);
    return avc_film_steady(all.data(), int(all.size()), index) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jintArray JNICALL
Java_com_emrehan_avatarproto_Native_chooseSpread(JNIEnv* env, jclass, jfloatArray frames, jint most) {
    const auto all = film_frames(env, frames);
    std::vector<int> chosen(static_cast<size_t>(most));
    const int count = avc_film_choose_spread(all.data(), int(all.size()), most, chosen.data());
    return ints(env, chosen, count);
}

JNIEXPORT jintArray JNICALL
Java_com_emrehan_avatarproto_Native_chooseRound(JNIEnv* env, jclass, jfloatArray frames, jint most) {
    const auto all = film_frames(env, frames);
    std::vector<int> chosen(static_cast<size_t>(most));
    const int count = avc_film_choose_round(all.data(), int(all.size()), most, chosen.data());
    return ints(env, chosen, count);
}

JNIEXPORT jintArray JNICALL
Java_com_emrehan_avatarproto_Native_chooseTop(JNIEnv* env, jclass, jfloatArray frames, jintArray taken, jint most) {
    const auto all = film_frames(env, frames);
    std::vector<int> have(static_cast<size_t>(env->GetArrayLength(taken))), chosen(static_cast<size_t>(most));
    env->GetIntArrayRegion(taken, 0, jsize(have.size()), have.data());
    const int count = avc_film_choose_top(all.data(), int(all.size()), have.data(), int(have.size()), most, chosen.data());
    return ints(env, chosen, count);
}

JNIEXPORT jintArray JNICALL
Java_com_emrehan_avatarproto_Native_chooseLinks(JNIEnv* env, jclass, jfloatArray frames, jintArray taken, jint most) {
    const auto all = film_frames(env, frames);
    std::vector<int> have(static_cast<size_t>(env->GetArrayLength(taken))), chosen(static_cast<size_t>(most));
    env->GetIntArrayRegion(taken, 0, jsize(have.size()), have.data());
    const int count = avc_film_choose_links(all.data(), int(all.size()), have.data(), int(have.size()), most, chosen.data());
    return ints(env, chosen, count);
}

JNIEXPORT jintArray JNICALL
Java_com_emrehan_avatarproto_Native_chooseAhead(JNIEnv* env, jclass, jfloatArray frames, jint most) {
    const auto all = film_frames(env, frames);
    std::vector<int> chosen(static_cast<size_t>(most));
    const int count = avc_film_choose_ahead(all.data(), int(all.size()), most, chosen.data());
    return ints(env, chosen, count);
}

JNIEXPORT jintArray JNICALL
Java_com_emrehan_avatarproto_Native_chooseTeeth(JNIEnv* env, jclass, jfloatArray frames, jint most) {
    const auto all = film_frames(env, frames);
    std::vector<int> chosen(static_cast<size_t>(most));
    const int count = avc_film_choose_teeth(all.data(), int(all.size()), most, chosen.data());
    return ints(env, chosen, count);
}

JNIEXPORT jfloat JNICALL
Java_com_emrehan_avatarproto_Native_sharpness(JNIEnv* env, jclass, jobject picture) {
    AndroidBitmapInfo info;
    void* pixels = nullptr;
    if (AndroidBitmap_getInfo(env, picture, &info) != 0 || info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 || AndroidBitmap_lockPixels(env, picture, &pixels) != 0) return 0;
    const float sharp = avc_film_sharpness(static_cast<const unsigned char*>(pixels), int(info.width), int(info.height), 4, int(info.stride));
    AndroidBitmap_unlockPixels(env, picture);
    return sharp;
}

// ---- an avatar from the frames of a whole video (avatar_core_make.h)

JNIEXPORT jlong JNICALL
Java_com_emrehan_avatarproto_Native_makerCreate(JNIEnv*, jclass, jdouble focal) { return reinterpret_cast<jlong>(avc_maker_create(focal)); }

JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_makerFree(JNIEnv*, jclass, jlong handle) { avc_maker_free(reinterpret_cast<avc_maker*>(handle)); }

JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_makerAdd(JNIEnv* env, jclass, jlong handle, jobject picture, jfloatArray landmarks, jobject hair, jobject body, jobject face, jobject clothes, jobject others,
                                             jint maskWidth, jint maskHeight, jfloat sharpness, jdouble seconds, jfloatArray eyes) {
    AndroidBitmapInfo info;
    void* pixels = nullptr;
    const jlong cells = jlong(maskWidth) * maskHeight * 4;
    for (jobject b : {hair, body, face, clothes, others}) if (!env->GetDirectBufferAddress(b) || env->GetDirectBufferCapacity(b) < cells) return JNI_FALSE;
    if ((landmarks && env->GetArrayLength(landmarks) < 956) || AndroidBitmap_getInfo(env, picture, &info) != 0 || info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 ||
        AndroidBitmap_lockPixels(env, picture, &pixels) != 0) return JNI_FALSE;
    const auto at = [&](jobject b) { return static_cast<const float*>(env->GetDirectBufferAddress(b)); };
    float look[3];
    const bool looks = eyes && env->GetArrayLength(eyes) >= 3;
    if (looks) env->GetFloatArrayRegion(eyes, 0, 3, look);
    jfloat* l = landmarks ? env->GetFloatArrayElements(landmarks, nullptr) : nullptr;        // none: a frame of the bent head
    const int failed = avc_maker_add(reinterpret_cast<avc_maker*>(handle), static_cast<const unsigned char*>(pixels), int(info.width), int(info.height), 4, int(info.stride), l,
                                     at(hair), at(body), at(face), at(clothes), at(others), maskWidth, maskHeight, sharpness, seconds, looks ? look : nullptr);
    if (l) env->ReleaseFloatArrayElements(landmarks, l, JNI_ABORT);
    AndroidBitmap_unlockPixels(env, picture);
    return failed == 0;
}

JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_makerAddLink(JNIEnv* env, jclass, jlong handle, jobject picture, jobject hair, jobject body, jobject face, jobject clothes, jobject others, jint maskWidth, jint maskHeight, jdouble seconds) {
    AndroidBitmapInfo info;
    void* pixels = nullptr;
    const jlong cells = jlong(maskWidth) * maskHeight * 4;
    for (jobject b : {hair, body, face, clothes, others}) if (!env->GetDirectBufferAddress(b) || env->GetDirectBufferCapacity(b) < cells) return JNI_FALSE;
    if (AndroidBitmap_getInfo(env, picture, &info) != 0 || info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 || AndroidBitmap_lockPixels(env, picture, &pixels) != 0) return JNI_FALSE;
    const auto at = [&](jobject b) { return static_cast<const float*>(env->GetDirectBufferAddress(b)); };
    const int failed = avc_maker_add_link(reinterpret_cast<avc_maker*>(handle), static_cast<const unsigned char*>(pixels), int(info.width), int(info.height), 4, int(info.stride),
                                          at(hair), at(body), at(face), at(clothes), at(others), maskWidth, maskHeight, seconds);
    AndroidBitmap_unlockPixels(env, picture);
    return failed == 0;
}

JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_makerAddLook(JNIEnv* env, jclass, jlong handle, jfloatArray landmarks, jfloatArray eyes) {
    if (env->GetArrayLength(landmarks) < 956) return;
    std::vector<float> marks(956);
    env->GetFloatArrayRegion(landmarks, 0, 956, marks.data());
    float look[3];
    const bool looks = eyes && env->GetArrayLength(eyes) >= 3;
    if (looks) env->GetFloatArrayRegion(eyes, 0, 3, look);
    avc_maker_add_look(reinterpret_cast<avc_maker*>(handle), marks.data(), looks ? look : nullptr);
}

JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_makerAddTeeth(JNIEnv* env, jclass, jlong handle, jobject picture, jfloatArray landmarks, jfloat jawOpen) {
    AndroidBitmapInfo info;
    void* pixels = nullptr;
    if (env->GetArrayLength(landmarks) < 956) return JNI_FALSE;
    std::vector<float> marks(956);
    env->GetFloatArrayRegion(landmarks, 0, 956, marks.data());
    if (AndroidBitmap_getInfo(env, picture, &info) != 0 || info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 || AndroidBitmap_lockPixels(env, picture, &pixels) != 0) return JNI_FALSE;
    const int shown = avc_maker_add_teeth(reinterpret_cast<avc_maker*>(handle), static_cast<const unsigned char*>(pixels), int(info.width), int(info.height), 4, int(info.stride), marks.data(), jawOpen);
    AndroidBitmap_unlockPixels(env, picture);
    return shown == 1;
}

// report: frames given, placed; views of the surface, of the fit, of the skin; focal, pixels off; the face's mm from the
// surface, the ears'; the surface's vertices; the skin's coverage; the five steps' seconds; the hair (0 none, 1 without a cap,
// 2 whole), its triangles, the bent head's frames given and placed; the frames the eyes were measured in and those that look into the
// lens, how far open the person's eyes and the avatar's are, the blink held at rest; the frames of the teeth, the upper and lower mm bare. progress: told each step as it begins.
JNIEXPORT jstring JNICALL
Java_com_emrehan_avatarproto_Native_makerMake(JNIEnv* env, jclass, jlong handle, jstring templatePath, jstring staticDir, jstring outDir, jobject progress, jdoubleArray report) {
    char error[256] = "";
    avc_template* tpl = avc_template_load(str(env, templatePath).c_str(), error, sizeof(error));
    if (!tpl) return env->NewStringUTF(error);
    struct Told { JNIEnv* env; jobject to; jmethodID step; } told{env, progress, env->GetMethodID(env->GetObjectClass(progress), "step", "(I)V")};
    avc_make_options options = avc_make_default_options();
    options.user = &told;
    options.progress = [](void* user, int step) {           // on this thread
        auto* t = static_cast<Told*>(user);
        t->env->CallVoidMethod(t->to, t->step, step);
        if (t->env->ExceptionCheck()) t->env->ExceptionClear();
    };
    avc_make_report r = {};
    const int failed = avc_maker_make(reinterpret_cast<avc_maker*>(handle), tpl, str(env, staticDir).c_str(), str(env, outDir).c_str(), &options, nullptr, &r, error, sizeof(error));
    avc_template_free(tpl);
    if (failed) return env->NewStringUTF(error);
    const jdouble values[29] = {double(r.frames), double(r.placed), double(r.surface_views), double(r.fit_views), double(r.skin_views), r.focal, r.camera_error, r.surface_mm,
                                r.ears_mm[0], r.ears_mm[1], double(r.surface_vertices), r.coverage, r.seconds[0], r.seconds[1], r.seconds[2], r.seconds[3], r.seconds[4],
                                double(r.hair), double(r.hair_triangles), double(r.top_frames), double(r.top_placed),
                                double(r.eye_frames), double(r.looking), r.eyes_person, r.eyes_avatar, r.lids, double(r.teeth_frames), r.teeth_mm[0], r.teeth_mm[1]};
    env->SetDoubleArrayRegion(report, 0, 29, values);
    return nullptr;
}

// avc_scan_head_mask: the segmenter's hair, body and face masks, three direct buffers of maskWidth x maskHeight floats, into
// width x height bytes of `out` from `offset` on.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_headMask(JNIEnv* env, jclass, jobject hair, jobject body, jobject face, jint maskWidth, jint maskHeight, jint width, jint height,
                                             jbyteArray out, jint offset) {
    const auto at = [&](jobject b) { return static_cast<const float*>(env->GetDirectBufferAddress(b)); };
    std::vector<unsigned char> inside(size_t(width) * size_t(height));
    if (at(hair) && at(body) && at(face)) avc_scan_head_mask(at(hair), at(body), at(face), maskWidth, maskHeight, width, height, inside.data());
    env->SetByteArrayRegion(out, offset, jsize(inside.size()), reinterpret_cast<const jbyte*>(inside.data()));
}

// avc_scan_find_focal over `count` frames of width x height: pixels 4 bytes each, red green blue first; where the head is
// in them (headMask, one after another); landmarks 478 x 2.
// out: the focal length in these frames' pixels and how many of them were placed. Returns what went wrong, or null.
JNIEXPORT jstring JNICALL
Java_com_emrehan_avatarproto_Native_findFocal(JNIEnv* env, jclass, jstring templatePath, jbyteArray pixels, jbyteArray masks, jfloatArray landmarks,
                                               jint count, jint width, jint height, jint threads, jdoubleArray out) {
    const size_t area = size_t(width) * size_t(height);
    if (size_t(env->GetArrayLength(pixels)) < size_t(count) * area * 4 || size_t(env->GetArrayLength(masks)) < size_t(count) * area ||
        env->GetArrayLength(landmarks) < count * 478 * 2) return env->NewStringUTF("too little was given");
    std::vector<unsigned char> rgb(size_t(count) * area * 3), inside(size_t(count) * area);
    {
        jbyte* p = env->GetByteArrayElements(pixels, nullptr);
        const auto* from = reinterpret_cast<const unsigned char*>(p);
        for (size_t k = 0; k < size_t(count) * area; ++k) for (int c = 0; c < 3; ++c) rgb[3 * k + size_t(c)] = from[4 * k + size_t(c)];
        env->ReleaseByteArrayElements(pixels, p, JNI_ABORT);
        env->GetByteArrayRegion(masks, 0, jsize(inside.size()), reinterpret_cast<jbyte*>(inside.data()));
    }
    char error[256] = "";
    avc_template* tpl = avc_template_load(str(env, templatePath).c_str(), error, sizeof(error));
    if (!tpl) return env->NewStringUTF(error);
    jfloat* l = env->GetFloatArrayElements(landmarks, nullptr);
    double focal = 0;
    int placed = 0;
    const int failed = avc_scan_find_focal(tpl, rgb.data(), inside.data(), l, count, width, height, threads, &focal, &placed, error, sizeof(error));
    env->ReleaseFloatArrayElements(landmarks, l, JNI_ABORT);
    avc_template_free(tpl);
    if (failed) return env->NewStringUTF(error);
    const jdouble values[2] = {focal, double(placed)};
    env->SetDoubleArrayRegion(out, 0, 2, values);
    return nullptr;
}

// 0..1: how much the live face counts right now.
JNIEXPORT jfloat JNICALL
Java_com_emrehan_avatarproto_Native_faceLiveActivity(JNIEnv*, jclass, jlong handle) {
    return avc_controller_live_activity(reinterpret_cast<Face*>(handle)->controller, AVC_FACE_LIVE);
}

// The feeling on the face and its idle life (avc_controller_set_mood): AVC_MOOD_*, or negative for none; pace and noise:
// how slowly and how unevenly the face goes over from one feeling to another (avc_controller_set_mood_feel).
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_setFaceMood(JNIEnv*, jclass, jlong handle, jint mood, jfloat intensity, jfloat pace, jfloat noise) {
    auto* c = reinterpret_cast<Face*>(handle)->controller;
    avc_controller_set_mood_feel(c, AVC_FACE_MOOD, pace, noise);
    if (mood < 0) avc_controller_clear_mood(c, AVC_FACE_MOOD);
    else avc_controller_set_mood(c, AVC_FACE_MOOD, mood, intensity);
}

// The head for the moment of the last faceWeights, degrees: yaw, pitch, roll of its motion with the speech in this style
// (avc_controller_head_pose; 0 for a negative style), then of the waiting (avc_controller_idle_head_pose). Six values.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_faceHead(JNIEnv* env, jclass, jlong handle, jint style, jfloat amount, jfloatArray out) {
    if (env->GetArrayLength(out) < 6) return;
    auto* face = reinterpret_cast<Face*>(handle);
    float pose[6] = {0, 0, 0, 0, 0, 0};
    if (style >= 0) avc_controller_head_pose(face->controller, face->speech, style, amount, pose);
    avc_controller_idle_head_pose(face->controller, AVC_FACE_MOOD, pose + 3);
    env->SetFloatArrayRegion(out, 0, 6, pose);
}

// Seconds into the waiting's round, the round in round[0]; negative without a mood (avc_controller_idle_time).
JNIEXPORT jdouble JNICALL
Java_com_emrehan_avatarproto_Native_faceIdleTime(JNIEnv* env, jclass, jlong handle, jintArray round) {
    int r = 0;
    double seconds = avc_controller_idle_time(reinterpret_cast<Face*>(handle)->controller, AVC_FACE_MOOD, &r);
    jint value = r;
    env->SetIntArrayRegion(round, 0, 1, &value);
    return seconds;
}

// What a feeling's round of the waiting does (avc_controller_idle_beats): start, length and kind of each, one after the other.
JNIEXPORT jfloatArray JNICALL
Java_com_emrehan_avatarproto_Native_faceIdleBeats(JNIEnv* env, jclass, jlong handle, jint mood, jint round) {
    auto* c = reinterpret_cast<Face*>(handle)->controller;
    int count = std::max(avc_controller_idle_beats(c, AVC_FACE_MOOD, mood, round, nullptr, 0), 0);
    std::vector<avc_idle_beat> beats(size_t(count) + 1);
    avc_controller_idle_beats(c, AVC_FACE_MOOD, mood, round, beats.data(), count);
    std::vector<float> flat;
    for (int i = 0; i < count; ++i) { flat.push_back(beats[i].start); flat.push_back(beats[i].length); flat.push_back(float(beats[i].kind)); }
    jfloatArray out = env->NewFloatArray(jsize(flat.size()));
    env->SetFloatArrayRegion(out, 0, jsize(flat.size()), flat.data());
    return out;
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

// The head turned on the neck, degrees (avatar::Renderer::setHeadPose), for the pictures drawn from here on.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_setHeadPose(JNIEnv*, jclass, jlong handle, jfloat yaw, jfloat pitch, jfloat roll) {
    reinterpret_cast<Screen*>(handle)->renderer->setHeadPose(yaw, pitch, roll);
}

// The camera led round him by hand (avatar::Renderer::setOrbit): degrees down on top of the scene's own view, how far from his middle to
// his face it looks (0 to 1), and whether it keeps off a room's walls smoothly.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_setOrbit(JNIEnv*, jclass, jlong handle, jfloat pitch, jfloat towardsFace, jboolean orbits) {
    reinterpret_cast<Screen*>(handle)->renderer->setOrbit(pitch, towardsFace, orbits);
}

// The camera's distance without loading the avatar again (avatar::Renderer::setDistance): from the face, metres, and for the views of the body.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_setDistance(JNIEnv*, jclass, jlong handle, jfloat metres, jfloat shotTimes) {
    reinterpret_cast<Screen*>(handle)->renderer->setDistance(metres, shotTimes);
}

// Which share of the picture's width was drawn last (avatar::Renderer::resolution).
JNIEXPORT jfloat JNICALL
Java_com_emrehan_avatarproto_Native_resolution(JNIEnv*, jclass, jlong handle) {
    return reinterpret_cast<Screen*>(handle)->renderer->resolution();
}

// ---- the body under the head

// The names of the body's controls (avatar::bodyControlNames) or, with gestures, of the movements he can be asked for
// (bodyGestureNames), in the renderer's order; none where the folder has no body.
JNIEXPORT jobjectArray JNICALL
Java_com_emrehan_avatarproto_Native_bodyNames(JNIEnv* env, jclass, jstring folder, jboolean gestures) {
    std::vector<std::string> names;
    try { names = gestures ? avatar::bodyGestureNames(str(env, folder)) : avatar::bodyControlNames(str(env, folder)); } catch (const std::exception& e) { LOG("BODY error: %s", e.what()); }
    jobjectArray out = env->NewObjectArray(jsize(names.size()), env->FindClass("java/lang/String"), nullptr);
    for (size_t i = 0; i < names.size(); ++i) {
        jstring name = env->NewStringUTF(names[i].c_str());
        env->SetObjectArrayElement(out, jsize(i), name);
        env->DeleteLocalRef(name);
    }
    return out;
}

JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_hasBody(JNIEnv*, jclass, jlong handle) {
    return reinterpret_cast<Screen*>(handle)->renderer->hasBody() ? JNI_TRUE : JNI_FALSE;
}

// The body living, talking with its hands and making gestures (avatar::Renderer::moveBody), `seconds` on from the last call, with the
// weights set by hand (-1 to 1, a value a control) added. It does not walk: on the phones the camera goes round him instead.
// head: three numbers, what to turn the head by on top of its own.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_moveBody(JNIEnv* env, jclass, jlong handle, jboolean alive, jfloat talk, jint gesture, jint gestures,
                                             jfloatArray weights, jfloat seconds, jfloatArray head) {
    avatar::BodyMotion motion;
    motion.alive = alive;
    motion.talk = talk;
    motion.gesture = gesture;
    motion.gestures = gestures;
    std::vector<float> w(size_t(env->GetArrayLength(weights)));
    env->GetFloatArrayRegion(weights, 0, jsize(w.size()), w.data());
    float turned[3] = {0, 0, 0};
    reinterpret_cast<Screen*>(handle)->renderer->moveBody(motion, w.data(), w.size(), seconds, turned);
    if (env->GetArrayLength(head) >= 3) env->SetFloatArrayRegion(head, 0, 3, turned);
}

// The scene's light as nine numbers (avatar::Lighting): azimuth, elevation, lux, red, green, blue, shadows (0 or 1),
// softness, the room's light.
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_lighting(JNIEnv* env, jclass, jlong handle, jfloatArray out) {
    if (env->GetArrayLength(out) < 9) return;
    const avatar::Lighting l = reinterpret_cast<Screen*>(handle)->renderer->lighting();
    const jfloat values[9] = {l.azimuth, l.elevation, l.lux, l.color[0], l.color[1], l.color[2], l.shadows ? 1.0f : 0.0f, l.softness, l.room};
    env->SetFloatArrayRegion(out, 0, 9, values);
}

JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_setLighting(JNIEnv* env, jclass, jlong handle, jfloatArray light) {
    if (env->GetArrayLength(light) < 9) return;
    jfloat v[9];
    env->GetFloatArrayRegion(light, 0, 9, v);
    avatar::Lighting l;
    l.azimuth = v[0]; l.elevation = v[1]; l.lux = v[2];
    l.color[0] = v[3]; l.color[1] = v[4]; l.color[2] = v[5];
    l.shadows = v[6] > 0.5f; l.softness = v[7]; l.room = v[8];
    reinterpret_cast<Screen*>(handle)->renderer->setLighting(l);
}

// The avatar's mesh instead of, or over, its picture (avatar::Renderer::MeshView, in its order). False: it cannot be drawn.
JNIEXPORT jboolean JNICALL
Java_com_emrehan_avatarproto_Native_setMeshView(JNIEnv*, jclass, jlong handle, jint view) {
    return reinterpret_cast<Screen*>(handle)->renderer->setMeshView(avatar::Renderer::MeshView(view)) ? JNI_TRUE : JNI_FALSE;
}

// What the mesh is made of (avatar::Renderer::meshParts), one part a line: name, vertices, points, triangles, moved, red, green, blue.
JNIEXPORT jstring JNICALL
Java_com_emrehan_avatarproto_Native_meshParts(JNIEnv* env, jclass, jlong handle) {
    std::string text;
    for (const auto& p : reinterpret_cast<Screen*>(handle)->renderer->meshParts()) {
        char line[256];
        std::snprintf(line, sizeof(line), "%s %zu %zu %zu %zu %.4f %.4f %.4f\n", p.name.c_str(), p.vertices, p.points, p.triangles, p.moved,
                      p.color[0], p.color[1], p.color[2]);
        text += line;
    }
    return env->NewStringUTF(text.c_str());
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

// The renderer's measures of this avatar's upper lip and teeth, for the speech (avc_controller_set_speech_teeth).
JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_setFaceTeeth(JNIEnv*, jclass, jlong handle, jlong rendererHandle) {
    auto* face = reinterpret_cast<Face*>(handle);
    auto* screen = reinterpret_cast<Screen*>(rendererHandle);
    if (!face || !screen) return;
    const size_t shapes = size_t(avc_controller_shape_count(face->controller));
    std::vector<float> upper(shapes, 0.0f), lips(shapes, 0.0f);
    float rest = 0;
    const bool measured = screen->renderer->upperTeeth(upper.data(), shapes, rest) == shapes && screen->renderer->lipOpening(lips.data(), shapes) == shapes;
    avc_controller_set_speech_teeth(face->controller, face->speech, upper.data(), lips.data(), measured ? int(shapes) : 0, rest);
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
