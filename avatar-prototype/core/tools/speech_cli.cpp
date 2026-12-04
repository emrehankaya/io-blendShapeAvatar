// Turns a speech clip into blendshape weights (as the phone apps do), on the Mac.
//
//   speech_cli <speech_model.pack> <in.wav> <blendshapes.txt> <out.pack> [closures.json|-] [rig.txt|-] [speech_model.txt]
//
// out.pack: model_scores [frames, model width], avatar_frames [frames, avatar width], mel [80, mel
// frames], and what the layered controller (avatar_core_control.h) gives with this take as its
// speech layer and blinks on top: control_times [n], control_clip_times [n], control_weights
// [n, avatar width]. Compare with tools/compare_speech.py.
#include <cmath>
#include <cstdio>
#include <fstream>

#include <cstring>
#include <string>
#include <vector>

#include "avatar_core_control.h"
#include "avatar_core_speech.h"
#include "pack.h"

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: speech_cli <speech_model.pack> <in.wav> <blendshapes.txt> <out.pack> [closures.json|-] [rig.txt|-] [speech_model.txt]\n");
        return 2;
    }
    char error[256] = "";
    avc_speech_model* model = avc_speech_model_load(argv[1], error, sizeof(error));
    if (!model) {
        std::fprintf(stderr, "error: %s\n", error);
        return 1;
    }
    avc_speech_options options;
    avc_speech_default_options(&options);
    auto given = [&](int i) { return argc > i && std::strcmp(argv[i], "-") != 0; };
    if (argc > 7) options.config_path = argv[7];
    if (given(6)) {
        std::ifstream rig(argv[6]);
        if (!(rig >> options.jaw_mm_per_unit >> options.seal_ratio)) {
            std::fprintf(stderr, "error: cannot read two numbers from %s\n", argv[6]);
            return 1;
        }
    }
    avc_speech_take take = {};
    if (avc_speech_from_wav(model, argv[2], given(5) ? argv[5] : nullptr, argv[3], &options, &take, error, sizeof(error)) != 0) {
        std::fprintf(stderr, "error: %s\n", error);
        return 1;
    }
    avc::Pack out;
    auto frames = uint32_t(take.frame_count);
    out["model_scores"] = avc::make_f32({frames, uint32_t(take.model_width)}, take.model_scores);
    out["avatar_frames"] = avc::make_f32({frames, uint32_t(take.avatar_width)}, take.avatar_frames);
    out["mel"] = avc::make_f32({80, uint32_t(take.mel_frames)}, take.mel);
    // The controller as the apps use it: the take as a clip that starts 0.5 s in, blinks on top,
    // looked at 60 times a second (a quarter of a refresh off the frame boundaries, so rounding
    // cannot decide which frame a moment belongs to) until a second after the clip has ended.
    {
        std::vector<std::string> names;
        std::ifstream file(argv[3]);
        for (std::string line; std::getline(file, line);)
            if (!line.empty()) names.push_back(line);
        std::vector<const char*> pointers;
        for (const std::string& n : names) pointers.push_back(n.c_str());
        int speech = 0;
        avc_controller* c = avc_controller_create_face(pointers.data(), int(pointers.size()), &speech);
        avc_controller_set_clip(c, speech, take.avatar_frames, take.frame_count, options.fps);
        double length = take.frame_count / options.fps;
        std::vector<float> times, clip_times, weights;
        std::vector<float> row(names.size());
        for (int i = 0; i / 60.0 < length + 1.5; ++i) {
            double now = (i + 0.25) / 60.0, heard = now - 0.5;
            if (heard < 0 || heard >= length) heard = -1;
            avc_controller_set_clip_time(c, speech, heard);
            avc_controller_evaluate(c, now, row.data());
            times.push_back(float(now));
            clip_times.push_back(float(heard));
            weights.insert(weights.end(), row.begin(), row.end());
        }
        avc_controller_free(c);

        // The live layer: a "tracker" that reports, 30 times a second and in ARKit's spelling, a jaw that
        // opens and closes and a wink of the person's left eye, from 1 s to 3 s; the avatar mirrors it.
        // Looked at 60 times a second for 4.5 s, with nothing playing.
        {
            c = avc_controller_create_face(pointers.data(), int(pointers.size()), &speech);
            const char* tracked[] = {"jawOpen", "eyeBlink_L", "mouthSmile_R", "noSuchShape"};
            std::vector<float> live_times, live_weights, live_activity;
            for (int i = 0; i < 270; ++i) {
                double now = (i + 0.25) / 60.0;
                if (now >= 1 && now < 3 && i % 2 == 0) {
                    float fed[] = {float(0.5 + 0.5 * std::sin(now * 6)), 1.0f, 0.4f, 0.9f};
                    avc_controller_set_live(c, AVC_FACE_LIVE, tracked, fed, 4, 1);
                }
                avc_controller_evaluate(c, now, row.data());
                live_times.push_back(float(now));
                live_activity.push_back(avc_controller_live_activity(c, AVC_FACE_LIVE));
                live_weights.insert(live_weights.end(), row.begin(), row.end());
            }
            avc_controller_free(c);
            out["live_times"] = avc::make_f32({uint32_t(live_times.size())}, live_times.data());
            out["live_activity"] = avc::make_f32({uint32_t(live_times.size())}, live_activity.data());
            out["live_weights"] = avc::make_f32({uint32_t(live_times.size()), uint32_t(names.size())}, live_weights.data());
        }
        out["control_times"] = avc::make_f32({uint32_t(times.size())}, times.data());
        out["control_clip_times"] = avc::make_f32({uint32_t(times.size())}, clip_times.data());
        out["control_weights"] = avc::make_f32({uint32_t(times.size()), uint32_t(names.size())}, weights.data());
    }
    avc::write_pack(argv[4], out);
    std::printf("%d frames (%.2f s of audio, %d mel frames), %d values -> %d avatar shapes, jaw gain %.4f, %d closures; mel %.0f ms, model %.0f ms\n",
                take.frame_count, take.sample_count / 16000.0, take.mel_frames, take.model_width, take.avatar_width, take.jaw_gain,
                take.closure_count, take.seconds_mel * 1000, take.seconds_model * 1000);
    avc_speech_take_free(&take);
    avc_speech_model_free(model);
    return 0;
}
