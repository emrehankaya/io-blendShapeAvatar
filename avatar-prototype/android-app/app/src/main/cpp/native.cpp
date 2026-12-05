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
            views[i] = v;
        }
        const float* points = in.at("points").f32();
        avc_texture tex = {};
        if (avc_bake_texture(tpl, points, views.data(), count, nullptr, &tex, error, sizeof(error)) != 0) throw std::runtime_error(error);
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
        std::snprintf(line, sizeof(line), "fit %.0f ms, free surface %.0f ms, texture %.0f ms, write %.0f ms; %d photos, depth %s, normals %s, coefficient rms %.3f, coverage %.3f",
                      r.seconds_fit * 1000, r.seconds_refine * 1000, r.seconds_texture * 1000, r.seconds_write * 1000, r.view_count,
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

JNIEXPORT void JNICALL
Java_com_emrehan_avatarproto_Native_destroyRenderer(JNIEnv*, jclass, jlong handle) {
    auto* screen = reinterpret_cast<Screen*>(handle);
    delete screen->renderer;
    if (screen->window) ANativeWindow_release(screen->window);
    delete screen;
}

} // extern "C"
