// Turns a speech clip into blendshape weights (as the phone apps do), on the Mac.
//
//   speech_cli <speech_model.pack> <in.wav> <blendshapes.txt> <out.pack> [closures.json|-] [rig.txt|-] [speech_model.txt] [doses.txt]
//
// doses.txt: what the renderer's `export` leaves of an avatar; its teeth are then covered in control_weights as the apps do it.
//
// out.pack: model_scores [frames, model width], avatar_frames [frames, avatar width], mel [80, mel
// frames], and what the layered controller (avatar_core_control.h) gives with this take as its
// speech layer and blinks on top: control_times [n], control_clip_times [n], control_weights
// [n, avatar width]; the same clip handed over as a stream (stream_frames); the WAV as it was read
// (wav_samples, wav_rate). Compare with tools/compare_speech.py; tests/run.py runs it on its own clips.
//
// The program checks itself as it goes: the streamed clip must give the take's frames exactly, no
// frame may wait longer than the stream's stated look-ahead, and a controller fed a few frames at a
// time must agree with one given the whole clip. If any of that fails it says so and exits with 3.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

#include <cstring>
#include <string>
#include <vector>

#include "avatar_core_control.h"
#include "avatar_core_speech.h"
#include "pack.h"

// The avatar's shape names, one a line, read as the library reads them (speech.cpp, lines_of): a line's
// ending carriage return and spaces are not part of the name, and a line left empty is no name. Read any
// other way, a file with Windows line ends would give more names here than the take has columns.
static std::vector<std::string> names_of(const char* path) {
    std::vector<std::string> names;
    std::ifstream file(path);
    for (std::string line; std::getline(file, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) names.push_back(line);
    }
    return names;
}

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
    int failures = 0;
    avc_speech_take take = {};
    if (avc_speech_from_wav(model, argv[2], given(5) ? argv[5] : nullptr, argv[3], &options, &take, error, sizeof(error)) != 0) {
        std::fprintf(stderr, "error: %s\n", error);
        return 1;
    }
    if (names_of(argv[3]).size() != size_t(take.avatar_width)) {
        std::fprintf(stderr, "error: %s names %zu shapes, the take has %d\n", argv[3], names_of(argv[3]).size(), take.avatar_width);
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
        std::vector<std::string> names = names_of(argv[3]);
        std::vector<const char*> pointers;
        for (const std::string& n : names) pointers.push_back(n.c_str());
        int speech = 0;
        avc_controller* c = avc_controller_create_face(pointers.data(), int(pointers.size()), &speech);
        avc_controller_set_clip(c, speech, take.avatar_frames, take.frame_count, options.fps);
        if (given(8)) {
            std::ifstream in(argv[8]);
            std::string line, key;
            std::vector<float> upper(names.size(), 0.0f), lips(names.size(), 0.0f);
            float rest = 0;
            size_t read = 0;
            while (std::getline(in, line)) {
                std::istringstream words(line);
                size_t k = 0;
                float a = 0, b = 0;
                words >> key;
                if (key == "upper") words >> rest;
                else if (key == "lips" && words >> k >> a >> b && k < names.size()) { upper[k] = a; lips[k] = b; ++read; }
            }
            if (!read) return std::fprintf(stderr, "error: %s says nothing of the lips\n", argv[8]), 1;
            avc_controller_set_speech_teeth(c, speech, upper.data(), lips.data(), int(names.size()), rest);
        }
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
            // The same tracker with the person's face at rest measured first: a jaw that rests at 0.2 and the
            // person's left eye at 0.1. Held at rest the avatar must rest; half-way between rest and full it must be
            // half-way; full must stay full; and the rest belongs to the mirrored side like the values do.
            {
                c = avc_controller_create_face(pointers.data(), int(pointers.size()), &speech);
                const char* rest_names[] = {"jawOpen", "eyeBlink_L"};
                const float rest_values[] = {0.2f, 0.1f};
                avc_controller_set_live_rest(c, AVC_FACE_LIVE, rest_names, rest_values, 2, 1);
                int jaw = avc_controller_shape_index(c, "jawOpen"), right = avc_controller_shape_index(c, "eyeBlinkRight"), left = avc_controller_shape_index(c, "eyeBlinkLeft");
                const float cases[][4] = {{0.2f, 0.1f, 0.0f, 0.0f}, {0.6f, 0.55f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f, 1.0f}, {0.05f, 0.0f, 0.0f, 0.0f}};
                double now = 0, worst = 0;
                for (const auto& one : cases) {
                    for (int i = 0; i < 90; ++i) {              // a second and a half of the same measurement, for the smoothing to settle
                        now += 1 / 60.0;
                        float fed[] = {one[0], one[1]};
                        avc_controller_set_live(c, AVC_FACE_LIVE, rest_names, fed, 2, 1);
                        avc_controller_evaluate(c, now, row.data());
                    }
                    worst = std::max(worst, double(std::fabs(row[size_t(jaw)] - one[2])));
                    worst = std::max(worst, double(std::fabs(row[size_t(right)] - one[3])));
                    worst = std::max(worst, double(row[size_t(left)]));     // nothing was said about the person's right eye
                }
                avc_controller_free(c);
                std::printf("live layer with a measured rest: largest difference from the expected weights %.3g\n", worst);
                if (jaw < 0 || right < 0 || left < 0 || worst > 1e-4) {
                    std::fprintf(stderr, "SELF-CHECK FAILED: the live layer does not count from the measured rest (%.3g)\n", worst);
                    ++failures;
                }
            }
            // Lids with a gain, for a tracker whose blink stops well short of 1 for a shut eye: counted from the rest,
            // multiplied, and never past shut; a jaw with a gain may pass 1.
            {
                c = avc_controller_create_face(pointers.data(), int(pointers.size()), &speech);
                const char* lid_names[] = {"eyeBlink_L", "eyeBlink_R", "jawOpen"};
                const float lid_rest[] = {0.18f, 0.18f, 0.0f}, lid_gains[] = {2.4f, 2.4f, 1.5f};
                avc_controller_set_live_rest(c, AVC_FACE_LIVE, lid_names, lid_rest, 3, 1);
                avc_controller_set_live_gains(c, AVC_FACE_LIVE, lid_names, lid_gains, 3, 1);
                int jaw = avc_controller_shape_index(c, "jawOpen"), right = avc_controller_shape_index(c, "eyeBlinkRight"), left = avc_controller_shape_index(c, "eyeBlinkLeft");
                // fed: the person's left lid, right lid, jaw; expected: the avatar's right lid, left lid, jaw
                const float cases[][6] = {{0.18f, 0.18f, 0.0f, 0.0f, 0.0f, 0.0f}, {0.385f, 0.18f, 0.5f, 0.6f, 0.0f, 0.75f},
                                          {0.6f, 0.53f, 1.0f, 1.0f, 1.0f, 1.5f}, {1.0f, 0.1f, 0.2f, 1.0f, 0.0f, 0.3f}};
                double now = 0, worst = 0;
                for (const auto& one : cases) {
                    for (int i = 0; i < 90; ++i) {
                        now += 1 / 60.0;
                        float fed[] = {one[0], one[1], one[2]};
                        avc_controller_set_live(c, AVC_FACE_LIVE, lid_names, fed, 3, 1);
                        avc_controller_evaluate(c, now, row.data());
                    }
                    worst = std::max(worst, double(std::fabs(row[size_t(right)] - one[3])));
                    worst = std::max(worst, double(std::fabs(row[size_t(left)] - one[4])));
                    worst = std::max(worst, double(std::fabs(row[size_t(jaw)] - one[5])));
                }
                avc_controller_free(c);
                std::printf("live layer's lids with a gain (never past shut): largest difference from the expected weights %.3g\n", worst);
                if (jaw < 0 || right < 0 || left < 0 || worst > 1e-4) {
                    std::fprintf(stderr, "SELF-CHECK FAILED: the live layer's lids with a gain are not as expected (%.3g)\n", worst);
                    ++failures;
                }
            }
            // Brows. The tracker gives one value for both inner brows; an avatar with a shape for each side must get it on
            // the side whose outer brow is up, and on both when the outer brows are level. Gains multiply what is left
            // after the rest is taken off. Mirrored: the person's left is the avatar's right.
            {
                const char* brow_shapes[] = {"browInnerUp", "browInnerUpLeft", "browInnerUpRight", "browOuterUpLeft", "browOuterUpRight", "browDownLeft", "jawOpen"};
                c = avc_controller_create_face(brow_shapes, 7, &speech);
                const char* given[] = {"browInnerUp", "browOuterUp_L", "browOuterUp_R", "browDown_R", "jawOpen"};
                const float gains[] = {2.0f, 1.5f, 1.5f, 1.25f};
                const float rests[] = {0.2f, 0.0f, 0.0f, 0.2f, 0.0f};
                avc_controller_set_live_gains(c, AVC_FACE_LIVE, given, gains, 4, 1);
                avc_controller_set_live_rest(c, AVC_FACE_LIVE, given, rests, 5, 1);
                // fed: inner, the person's left outer, right outer, right down, jaw; expected: merged, inner left, inner right, outer left, outer right, down left, jaw
                const float cases[][12] = {
                    {0.6f, 0.0f, 0.0f, 0.2f, 0.3f,   0, 1.0f, 1.0f, 0, 0, 0, 0.3f},                            // both inner brows, outer level
                    {0.6f, 0.85f, 0.05f, 0.2f, 0.0f, 0, 0.2f, 1.0f, 0.075f, 1.275f, 0, 0},                     // the person's left brow: the avatar's right
                    {0.6f, 0.05f, 0.85f, 0.6f, 0.0f, 0, 1.0f, 0.2f, 1.275f, 0.075f, 0.625f, 0},                // the person's right brow, and that side's brow down
                    {0.2f, 0.4f, 0.4f, 0.2f, 1.0f,   0, 0, 0, 0.6f, 0.6f, 0, 1.0f},                            // inner at rest
                };
                std::vector<float> brow_row(7);
                double now = 0, worst = 0;
                for (const auto& one : cases) {
                    for (int i = 0; i < 90; ++i) {
                        now += 1 / 60.0;
                        avc_controller_set_live(c, AVC_FACE_LIVE, given, one, 5, 1);
                        avc_controller_evaluate(c, now, brow_row.data());
                    }
                    for (int k = 0; k < 7; ++k) worst = std::max(worst, double(std::fabs(brow_row[size_t(k)] - one[5 + k])));
                }
                avc_controller_free(c);
                // An avatar with one shape for both inner brows gets the value there, with its gain; and without gains nothing changes.
                const char* plain_shapes[] = {"browInnerUp", "browOuterUpLeft"};
                c = avc_controller_create_face(plain_shapes, 2, &speech);
                avc_controller_set_live_gains(c, AVC_FACE_LIVE, given, gains, 4, 1);
                const float fed[] = {0.5f, 0.0f, 0.8f, 0.0f, 0.0f};
                for (int i = 0; i < 90; ++i) {
                    now += 1 / 60.0;
                    avc_controller_set_live(c, AVC_FACE_LIVE, given, fed, 5, 1);
                    avc_controller_evaluate(c, now, brow_row.data());
                }
                worst = std::max({worst, double(std::fabs(brow_row[0] - 1.0f)), double(std::fabs(brow_row[1] - 1.2f))});
                avc_controller_set_live_gains(c, AVC_FACE_LIVE, nullptr, nullptr, 0, 1);
                for (int i = 0; i < 90; ++i) {
                    now += 1 / 60.0;
                    avc_controller_set_live(c, AVC_FACE_LIVE, given, fed, 5, 1);
                    avc_controller_evaluate(c, now, brow_row.data());
                }
                worst = std::max({worst, double(std::fabs(brow_row[0] - 0.5f)), double(std::fabs(brow_row[1] - 0.8f))});
                avc_controller_free(c);
                std::printf("live layer's brows (one inner value shared between the sides, gains): largest difference from the expected weights %.3g\n", worst);
                if (worst > 1e-4) {
                    std::fprintf(stderr, "SELF-CHECK FAILED: the live layer's brows are not as expected (%.3g)\n", worst);
                    ++failures;
                }
            }
            // The brows from a picture of the face. A tracker that gives both outer brows the same value whichever brow
            // is up (ARKit did), or misses a raise, is put right by how high each brow stands in the picture.
            {
                const char* brow_shapes[] = {"browInnerUpLeft", "browInnerUpRight", "browOuterUpLeft", "browOuterUpRight"};
                c = avc_controller_create_face(brow_shapes, 4, &speech);
                const char* given[] = {"browInnerUp", "browOuterUp_L", "browOuterUp_R"};
                const float gains[] = {2.0f, 1.5f, 1.5f};
                avc_controller_set_live_gains(c, AVC_FACE_LIVE, given, gains, 3, 1);
                // fed: inner, the person's left outer, right outer; the picture: rise of the person's left brow (outer half, inner
                // half) and of the right, seen; expected: inner left, inner right, outer left, outer right (the avatar's, mirrored)
                const float cases[][12] = {
                    {0.6f, 0.6f, 0.6f,   0.065f, 0.0875f, 0.015f, 0.015f, 1,   0, 1.2f, 0, 0.9f},             // the tracker says both, the picture the person's left
                    {0.0f, 0.0f, 0.0f,   0.0f, 0.0f, 0.065f, 0.0875f, 1,       1.0f, 0, 0.75f, 0},            // the tracker saw nothing, the picture the person's right half up
                    {0.8f, 0.7f, 0.7f,   0.10f, 0.12f, 0.09f, 0.11f, 1,        1.6f, 1.6f, 1.125f, 1.275f},   // both up; the picture sees the outer halves higher than the tracker
                    {0.5f, 0.4f, 0.4f,   0.01f, -0.02f, 0.0f, 0.01f, 1,        1.0f, 1.0f, 0.6f, 0.6f},       // the picture sees no rise: as the tracker says
                    {0.6f, 0.6f, 0.6f,   0.075f, 0.075f, 0.039f, 0.039f, 1,    0.6f, 1.2f, 0.45f, 0.9f},      // the right up 0.4 as far as the left: half a share
                    {0.0f, 0.0f, 0.0f,   0.0f, 0.0f, 0.115f, 0.01f, 1,         0, 0, 1.5f, 0},                // an arched brow: its outer half up, its inner half not
                    {0.6f, 0.85f, 0.05f, 0.14f, 0.14f, 0.14f, 0.14f, 0,        0.24f, 1.2f, 0.075f, 1.275f},  // no picture: the outer brows decide, as before
                };
                std::vector<float> brow_row(4);
                double now = 0, worst = 0;
                for (const auto& one : cases) {
                    avc_controller_set_live_brows(c, AVC_FACE_LIVE, one + 3, int(one[7]), 1);
                    for (int i = 0; i < 90; ++i) {
                        now += 1 / 60.0;
                        avc_controller_set_live(c, AVC_FACE_LIVE, given, one, 3, 1);
                        avc_controller_evaluate(c, now, brow_row.data());
                    }
                    for (int k = 0; k < 4; ++k) worst = std::max(worst, double(std::fabs(brow_row[size_t(k)] - one[8 + k])));
                }
                avc_controller_free(c);
                // How high the brows stand: a made-up face whose left brow is 0.35 (outer half) and 0.45 (inner half) of the eyes'
                // distance above the eyes and whose right brow 0.25 and 0.35, turned, tilted, scaled, moved and flipped (a picture's
                // y points down): the heights must not change.
                std::vector<float> face(478 * 3, 0.0f);
                auto put = [&](int i, float x, float y, float z) { face[size_t(3 * i)] = x; face[size_t(3 * i + 1)] = y; face[size_t(3 * i + 2)] = z; };
                put(33, -45, 0, 0); put(133, -15, 0, 0); put(362, 15, 0, 0); put(263, 45, 0, 0);
                put(168, 0, 5, 3); put(2, 0, -40, 3);
                const int halves[4][4] = {{300, 293, 276, 283}, {296, 336, 295, 285}, {70, 63, 46, 53}, {66, 107, 65, 55}};
                const float truth[4] = {0.35f, 0.45f, 0.25f, 0.35f};
                for (int h = 0; h < 4; ++h)
                    for (int k = 0; k < 4; ++k) {
                        float d = float(k) - 1.5f;
                        put(halves[h][k], (h < 2 ? 30.0f : -30.0f) + 3 * d, 60 * truth[h] + 0.5f * d, d);
                    }
                float heights[4] = {0, 0, 0, 0};
                int bad = avc_brow_heights(face.data(), heights);
                double off = 0;
                for (int h = 0; h < 4; ++h) off = std::max(off, double(std::fabs(heights[h] - truth[h])));
                const double yaw = 0.44, pitch = -0.26, roll = 0.17;
                for (int i = 0; i < 478; ++i) {
                    double x = face[size_t(3 * i)], y = face[size_t(3 * i + 1)], z = face[size_t(3 * i + 2)];
                    double x1 = std::cos(yaw) * x + std::sin(yaw) * z, z1 = -std::sin(yaw) * x + std::cos(yaw) * z;
                    double y2 = std::cos(pitch) * y - std::sin(pitch) * z1, z2 = std::sin(pitch) * y + std::cos(pitch) * z1;
                    double x3 = std::cos(roll) * x1 - std::sin(roll) * y2, y3 = std::sin(roll) * x1 + std::cos(roll) * y2;
                    put(i, float(3.7 * x3 + 210), float(-3.7 * y3 + 480), float(3.7 * z2 - 60));
                }
                bad += avc_brow_heights(face.data(), heights);
                for (int h = 0; h < 4; ++h) off = std::max(off, double(std::fabs(heights[h] - truth[h])));
                // Where a brow rests, from what it did: at 0.30 three fifths of the time, raised to 0.42 a quarter of it, pulled down
                // to 0.25 for the rest. Raises held early on must not be taken for the rest either.
                std::vector<float> seen_heights;
                for (int i = 0; i < 12; ++i) seen_heights.push_back(0.42f);
                for (int i = 0; i < 30; ++i) seen_heights.push_back(0.30f);
                for (int i = 0; i < 8; ++i) seen_heights.push_back(0.25f);
                off = std::max({off, double(std::fabs(avc_resting_value(seen_heights.data(), int(seen_heights.size())) - 0.30f)),
                                double(std::fabs(avc_resting_value(seen_heights.data(), 0)))});
                // Lips that part further than the tracker means: mouthClose is added per unit of the shapes named, after their
                // rest and gain; mirrored names; forgotten again with count 0.
                double seal_off = 0;
                {
                    const char* shapes[] = {"mouthClose", "mouthFunnel", "noseSneerLeft", "noseSneerRight", "jawOpen"};
                    c = avc_controller_create_face(shapes, 5, &speech);
                    const char* fed_names[] = {"mouthClose", "mouthFunnel", "noseSneer_L", "noseSneer_R", "jawOpen"};
                    const char* sealed[] = {"mouthFunnel", "noseSneer_L"};
                    const float per_unit[] = {0.1f, 0.2f}, rests[] = {0, 0.2f, 0, 0, 0}, fed[] = {0.05f, 0.6f, 0.5f, 0.9f, 0.3f};
                    avc_controller_set_live_seal(c, AVC_FACE_LIVE, sealed, per_unit, 2, 1.0f, 1);
                    avc_controller_set_live_rest(c, AVC_FACE_LIVE, fed_names, rests, 5, 1);
                    std::vector<float> row(5);
                    for (int i = 0; i < 90; ++i) {
                        now += 1 / 60.0;
                        avc_controller_set_live(c, AVC_FACE_LIVE, fed_names, fed, 5, 1);
                        avc_controller_evaluate(c, now, row.data());
                    }
                    // funnel (0.6 - 0.2) / 0.8 = 0.5; the person's left sneer is the avatar's right: 0.5; mouthClose 0.05 + 0.1 * 0.5 + 0.2 * 0.5
                    const float expected[] = {0.2f, 0.5f, 0.9f, 0.5f, 0.3f};
                    for (int k = 0; k < 5; ++k) seal_off = std::max(seal_off, double(std::fabs(row[size_t(k)] - expected[k])));
                    // No more than the most allowed: 0.15 would be added, 0.04 is.
                    avc_controller_set_live_seal(c, AVC_FACE_LIVE, sealed, per_unit, 2, 0.04f, 1);
                    for (int i = 0; i < 90; ++i) {
                        now += 1 / 60.0;
                        avc_controller_set_live(c, AVC_FACE_LIVE, fed_names, fed, 5, 1);
                        avc_controller_evaluate(c, now, row.data());
                    }
                    seal_off = std::max(seal_off, double(std::fabs(row[0] - 0.09f)));
                    avc_controller_set_live_seal(c, AVC_FACE_LIVE, nullptr, nullptr, 0, 0.04f, 1);
                    for (int i = 0; i < 90; ++i) {
                        now += 1 / 60.0;
                        avc_controller_set_live(c, AVC_FACE_LIVE, fed_names, fed, 5, 1);
                        avc_controller_evaluate(c, now, row.data());
                    }
                    seal_off = std::max(seal_off, double(std::fabs(row[0] - 0.05f)));
                    avc_controller_free(c);
                }
                std::printf("live layer's lips shut where the avatar parts them further than the tracker means: largest difference from the expected weights %.3g\n", seal_off);
                if (seal_off > 1e-4) {
                    std::fprintf(stderr, "SELF-CHECK FAILED: the live layer's lip seal is not as expected (%.3g)\n", seal_off);
                    ++failures;
                }
                // Lips bared over shut teeth: the picture's opening (0.15 of the eyes' distance: 12.54 mm) against what the
                // tracker's values part the avatar's lips (upper 0.8 per side at 3.9 mm, lower 0.1 at 3.7: 6.98 mm); the
                // lower lip makes up the 5.56 mm, 0.1 + 5.56 / 7.4 per side. With the jaw open (0.2: 13.48 mm) and the
                // picture's lips 0.3 apart (25.08 mm), the jaw makes up the 11.6 mm. A lower lip at 1 leaves the rest to the
                // jaw. Over shut teeth what the lower lip cannot take goes to the upper one, never to the jaw. Nothing unseen.
                double lips_off = 0;
                {
                    const char* shapes[] = {"jawOpen", "mouthLowerDownLeft", "mouthLowerDownRight", "mouthUpperUpLeft", "mouthUpperUpRight"};
                    c = avc_controller_create_face(shapes, 5, &speech);
                    const float mm[] = {32.5f, 3.7f, 3.7f, 3.9f, 3.9f};
                    avc_controller_set_live_lip_opening(c, AVC_FACE_LIVE, mm, 5);
                    std::vector<float> row(5);
                    auto run = [&](float jaw, float opening, int seen, float up = 0.8f) {
                        const float fed[] = {jaw, 0.1f, 0.1f, up, up};
                        for (int i = 0; i < 90; ++i) {
                            now += 1 / 60.0;
                            avc_controller_set_live_lips(c, AVC_FACE_LIVE, opening, seen);
                            avc_controller_set_live(c, AVC_FACE_LIVE, shapes, fed, 5, 0);
                            avc_controller_evaluate(c, now, row.data());
                        }
                    };
                    const float made_up = 0.1f + (0.15f * 83.6f - 6.98f) / 7.4f;
                    run(0.0f, 0.15f, 1);
                    lips_off = std::max({std::fabs(row[1] - made_up), std::fabs(row[2] - made_up), std::fabs(row[3] - 0.8f), std::fabs(row[0])});
                    run(0.2f, 0.3f, 1);
                    lips_off = std::max({lips_off, double(std::fabs(row[1] - 0.1f)), double(std::fabs(row[0] - (0.2f + (0.3f * 83.6f - 13.48f) / 32.5f)))});
                    run(0.2f, 0.15f, 1);                    // the avatar's lips already further apart: nothing taken back
                    lips_off = std::max({lips_off, double(std::fabs(row[1] - 0.1f)), double(std::fabs(row[0] - 0.2f))});
                    run(0.0f, 0.15f, 0);
                    lips_off = std::max({lips_off, double(std::fabs(row[1] - 0.1f)), double(std::fabs(row[0]))});
                    run(0.0f, 0.4f, 1);                     // more than the lips can give over shut teeth: lower 1.4, upper stays at its 0.8, the jaw stays
                    lips_off = std::max({lips_off, double(std::fabs(row[2] - 1.4f)), double(std::fabs(row[3] - 0.8f)), double(std::fabs(row[0]))});
                    run(0.0f, 0.4f, 1, 0.2f);               // the same from an upper lip at 0.2: it is raised to 0.5, no further
                    lips_off = std::max({lips_off, double(std::fabs(row[2] - 1.4f)), double(std::fabs(row[3] - 0.5f)), double(std::fabs(row[0]))});
                    // Teeth the picture shows apart (0.1: 8.36 mm) under a jaw the tracker calls shut: the jaw opens by
                    // 8.36 / 29, and by what the lips still miss (0.2: 16.72 mm). Teeth together (0) change nothing; nor does a jaw already open further.
                    auto teeth = [&](float apart, int seen) { avc_controller_set_live_teeth(c, AVC_FACE_LIVE, apart, 0, seen); };
                    teeth(0.1f, 1);
                    run(0.0f, 0.2f, 1, 0.2f);
                    const float held = 0.1f * 83.6f / 29.0f, parted = held * 32.5f + 2 * 0.1f * 3.7f + 2 * 0.2f * 3.9f;
                    lips_off = std::max({lips_off, double(std::fabs(row[0] - (held + std::max(0.2f * 83.6f - parted, 0.0f) / 32.5f))),
                                         double(std::fabs(row[1] - 0.1f)), double(std::fabs(row[3] - 0.2f))});
                    teeth(0.0f, 1);
                    run(0.0f, 0.15f, 1);
                    lips_off = std::max({lips_off, double(std::fabs(row[1] - made_up)), double(std::fabs(row[0]))});
                    teeth(0.1f, 1);
                    run(0.6f, 0.1f, 1);
                    lips_off = std::max({lips_off, double(std::fabs(row[0] - 0.6f)), double(std::fabs(row[1] - 0.1f))});
                    // As much of the upper teeth as the person shows: at 0.5 the avatar's upper lip uncovers 1.8 + 0.5 * 7 =
                    // 5.3 mm; the picture shows 0.05 (4.18 mm): the lip comes down to (4.18 - 1.8) / 7. Of 0.15 (12.54 mm) it
                    // goes up to 0.7 and no further; with the lips shut in the picture it stays as tracked.
                    const float upper_mm[] = {0, 0, 0, 3.5f, 3.5f};
                    avc_controller_set_live_upper_teeth(c, AVC_FACE_LIVE, upper_mm, 5, 1.8f);
                    avc_controller_set_live_teeth(c, AVC_FACE_LIVE, 0, 0.05f, 1);
                    run(0.0f, 0.15f, 1, 0.5f);
                    lips_off = std::max({lips_off, double(std::fabs(row[3] - (0.05f * 83.6f - 1.8f) / 7)), double(std::fabs(row[4] - row[3]))});
                    // The upper row alone (the lips 0.09 apart: 7.52 mm): the lower lip goes to its edge and half a mm, no further.
                    run(0.0f, 0.09f, 1, 0.5f);
                    const float to_edge = 0.05f * 83.6f + 0.5f - 2 * 3.9f * row[3] - 0.2f * 3.7f;
                    lips_off = std::max(lips_off, double(std::fabs(row[1] - (0.1f + (to_edge > 0.5f ? to_edge / 7.4f : 0.0f)))));
                    avc_controller_set_live_teeth(c, AVC_FACE_LIVE, 0, 0.15f, 1);
                    run(0.0f, 0.15f, 1, 0.5f);
                    lips_off = std::max(lips_off, double(std::fabs(row[3] - 0.7f)));
                    avc_controller_set_live_teeth(c, AVC_FACE_LIVE, 0, 0, 1);
                    run(0.0f, 0.01f, 1, 0.5f);
                    lips_off = std::max(lips_off, double(std::fabs(row[3] - 0.5f)));
                    avc_controller_free(c);
                    // The teeth in a made-up picture: a grey-brown face, lips 60 px apart with eyes 200 px apart; teeth (pale) from
                    // both edges, a red dark band of 24 px between them; then the teeth together; then a picture too dark.
                    const int W = 400, H = 400;
                    std::vector<unsigned char> picture(size_t(W * H * 3));
                    std::vector<float> at(478 * 3, 0.0f);
                    auto point = [&](int i, float x, float y) { at[size_t(3 * i)] = x; at[size_t(3 * i + 1)] = y; };
                    point(33, 100, 100); point(263, 300, 100); point(13, 200, 250); point(14, 200, 310);
                    for (int i : {50, 280, 205, 425, 151}) point(i, i == 151 ? 200.0f : i % 2 ? 320.0f : 80.0f, i == 151 ? 60.0f : 180.0f);
                    auto paint = [&](int from, int to, float dim) {
                        for (int y = 0; y < H; ++y)
                            for (int x = 0; x < W; ++x) {
                                const bool mouth = y >= 250 && y < 310 && x > 130 && x < 270, inside = mouth && y >= from && y < to;
                                const int c[3] = {inside ? 90 : mouth ? 215 : 190, inside ? 30 : mouth ? 160 : 125, inside ? 30 : mouth ? 110 : 95};
                                for (int k = 0; k < 3; ++k) picture[size_t((y * W + x) * 3 + k)] = (unsigned char) (float(c[k]) * dim);
                            }
                    };
                    float apart[2] = {-1, -1};
                    paint(270, 294, 1);
                    int wrong = avc_mouth_teeth(picture.data(), W, H, W * 3, at.data(), apart);
                    const double band = 24.0 / 200 - 0.036;
                    lips_off = std::max(lips_off, wrong || std::fabs(apart[0] - band) > 0.02 || std::fabs(apart[1] - 0.1) > 0.02 ? 1.0 : 0.0);
                    paint(0, 0, 1);
                    wrong = avc_mouth_teeth(picture.data(), W, H, W * 3, at.data(), apart);
                    lips_off = std::max(lips_off, wrong || apart[0] != 0 || std::fabs(apart[1] - 0.15) > 0.02 ? 1.0 : 0.0);
                    paint(270, 294, 0.05f);
                    if (avc_mouth_teeth(picture.data(), W, H, W * 3, at.data(), apart) == 0) lips_off = 1;
                }
                std::printf("live layer's lips as far apart as the picture's (made up with the lips over shut teeth, the jaw when open): largest difference from the expected weights %.3g\n", lips_off);
                if (lips_off > 1e-4) {
                    std::fprintf(stderr, "SELF-CHECK FAILED: the live layer's lip opening is not as expected (%.3g)\n", lips_off);
                    ++failures;
                }
                std::printf("live layer's brows from a picture: largest difference from the expected weights %.3g, "
                            "from the brows' heights on a turned face %.3g\n", worst, off);
                // The lips' rounding from a picture: a made-up face whose eyes' outer corners are 90 apart, whose mouth is 54 wide and
                // whose lips are 4.5 apart, as it stands and turned, tilted, scaled, moved and flipped: width 0.6, opening 0.05.
                double mouth_off = 0;
                {
                    std::vector<float> made(478 * 3, 0.0f);
                    auto set = [&](int i, float x, float y, float z) { made[size_t(3 * i)] = x; made[size_t(3 * i + 1)] = y; made[size_t(3 * i + 2)] = z; };
                    set(33, -45, 0, 0); set(263, 45, 0, 0); set(61, -27, -70, 4); set(291, 27, -70, 4); set(13, 0, -67.75f, 9); set(14, 0, -72.25f, 9);
                    float m[2] = {0, 0};
                    int wrong = avc_mouth_measure(made.data(), m);
                    mouth_off = std::max({double(wrong), double(std::fabs(m[0] - 0.6f)), double(std::fabs(m[1] - 0.05f))});
                    const double yaw = 0.44, pitch = -0.26, roll = 0.17;
                    for (int i = 0; i < 478; ++i) {
                        double x = made[size_t(3 * i)], y = made[size_t(3 * i + 1)], z = made[size_t(3 * i + 2)];
                        double x1 = std::cos(yaw) * x + std::sin(yaw) * z, z1 = -std::sin(yaw) * x + std::cos(yaw) * z;
                        double y2 = std::cos(pitch) * y - std::sin(pitch) * z1, z2 = std::sin(pitch) * y + std::cos(pitch) * z1;
                        double x3 = std::cos(roll) * x1 - std::sin(roll) * y2, y3 = std::sin(roll) * x1 + std::cos(roll) * y2;
                        set(i, float(3.7 * x3 + 210), float(-3.7 * y3 + 480), float(3.7 * z2 - 60));
                    }
                    wrong = avc_mouth_measure(made.data(), m);
                    mouth_off = std::max({mouth_off, double(wrong), double(std::fabs(m[0] - 0.6f)), double(std::fabs(m[1] - 0.05f))});
                    std::vector<float> none(478 * 3, 0.0f);            // no face: every point in one place
                    if (avc_mouth_measure(none.data(), m) == 0) mouth_off = 1;
                    // width, opening, resting width, mouth to the left, to the right, the tracker's pucker; expected pucker, funnel
                    const float cases[][8] = {
                        {0.60f, 0.00f, 0.60f, 0, 0, 0,        0, 0},                    // the resting mouth
                        {0.66f, 0.00f, 0.60f, 0, 0, 0,        0, 0},                    // a smile: wider
                        {0.54f, 0.00f, 0.60f, 0, 0, 0,        0.315f, 0},               // a tenth narrower, lips together: 3.5 * 0.09
                        {0.54f, 0.10f, 0.60f, 0, 0, 0,        0, 0.5f},                 // lips apart: 8 * 0.09, stopped at 0.5
                        {0.57f, 0.05f, 0.60f, 0, 0, 0,        0.07f, 0.16f},            // half apart: 0.04 narrower, half to each
                        {0.54f, 0.00f, 0.60f, 0.2f, 0.1f, 0,  0.1575f, 0},              // half pulled to one side: half counts
                        {0.45f, 0.00f, 0.60f, 0, 0.6f, 0,     0, 0},                    // pulled to one side: none counts
                        {0.54f, 0.00f, 0.60f, 0, 0, 0.6f,     0.126f, 0},               // the tracker's own pucker at 0.6 leaves 0.4 of it
                        {0.30f, 0.00f, 0.60f, 0, 0, 0,        0.5f, 0},                 // never above 0.5
                        {0.54f, 0.00f, 0.00f, 0, 0, 0,        0, 0},                    // the resting width not known
                    };
                    for (const auto& one : cases) {
                        float r[2] = {9, 9};
                        avc_lip_rounding(one[0], one[1], one[2], one[3], one[4], one[5], r);
                        mouth_off = std::max({mouth_off, double(std::fabs(r[0] - one[6])), double(std::fabs(r[1] - one[7]))});
                    }
                }
                std::printf("the lips' rounding from a picture (the mouth's width on a turned face, and what it says of pucker and funnel): "
                            "largest difference from the truth %.3g\n", mouth_off);
                if (mouth_off > 1e-4) {
                    std::fprintf(stderr, "SELF-CHECK FAILED: the lips' rounding from a picture is not as expected (%.3g)\n", mouth_off);
                    ++failures;
                }
                if (worst > 1e-4 || off > 1e-4 || bad) {
                    std::fprintf(stderr, "SELF-CHECK FAILED: the brows from a picture are not as expected (%.3g, %.3g)\n", worst, off);
                    ++failures;
                }
            }
            out["live_times"] = avc::make_f32({uint32_t(live_times.size())}, live_times.data());
            out["live_activity"] = avc::make_f32({uint32_t(live_times.size())}, live_activity.data());
            out["live_weights"] = avc::make_f32({uint32_t(live_times.size()), uint32_t(names.size())}, live_weights.data());
        }
        out["control_times"] = avc::make_f32({uint32_t(times.size())}, times.data());
        out["control_clip_times"] = avc::make_f32({uint32_t(times.size())}, clip_times.data());
        out["control_weights"] = avc::make_f32({uint32_t(times.size()), uint32_t(names.size())}, weights.data());
    }
    // The same clip as a stream: pushed in pieces of uneven sizes (from one sample to a quarter of a
    // second), then whole in one piece, then in tenths of a second. All must give the frames the take has. While the pieces come
    // in, every frame must exist by the time the sound has arrived up to its own moment plus the
    // look-ahead the stream states.
    {
        std::vector<std::string> names = names_of(argv[3]);
        std::vector<const char*> pointers;
        for (const std::string& n : names) pointers.push_back(n.c_str());
        float* samples = nullptr;
        size_t count = 0;
        double rate = 0;
        if (avc_wav_read(argv[2], &samples, &count, &rate, error, sizeof(error)) != 0) {
            std::fprintf(stderr, "error: %s\n", error);
            return 1;
        }
        const size_t sizes[] = {1, 37, 160, 1024, 4000, 311, 2, 799, 3200, 53};
        std::vector<float> streamed;
        const char* const ways[] = {"in uneven pieces", "in one piece", "in tenths of a second"};
        for (int way = 0; way < 3; ++way) {
            bool whole = way == 1;
            avc_speech_stream* stream = avc_speech_stream_create(model, rate, pointers.data(), int(pointers.size()), &options, error, sizeof(error));
            if (!stream) {
                std::fprintf(stderr, "error: %s\n", error);
                return 1;
            }
            if (given(5)) avc_speech_stream_add_closures_json(stream, argv[5], error, sizeof(error));
            double lookahead = avc_speech_stream_lookahead(stream), fps = avc_speech_stream_fps(stream), worst_wait = 0, worst_push = 0;
            int late = 0, pieces = 0;
            for (size_t at = 0, k = 0; at < count; ++k, ++pieces) {
                size_t n = whole ? count : std::min(way == 2 ? size_t(rate / 10) : sizes[k % 10], count - at);
                auto began = std::chrono::steady_clock::now();
                int made = avc_speech_stream_push(stream, samples + at, n);
                worst_push = std::max(worst_push, std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count());
                at += n;
                if (made < 0) {
                    std::fprintf(stderr, "error: the stream refused a piece\n");
                    return 1;
                }
                // The first frame that does not exist yet: the sound must not have arrived past its moment + look-ahead.
                double arrived = double(at) / rate, waiting_for = made / fps + lookahead;
                if (arrived > waiting_for + 1e-9) ++late;
                worst_wait = std::max(worst_wait, arrived - made / fps);
            }
            int total = avc_speech_stream_finish(stream, error, sizeof(error));
            if (total < 0) {
                std::fprintf(stderr, "error: %s\n", error);
                return 1;
            }
            std::vector<float> got(size_t(total) * names.size());
            avc_speech_stream_read(stream, 0, total, got.data());
            double worst = 0;
            int compared = std::min(total, take.frame_count);
            for (size_t i = 0; i < size_t(compared) * names.size(); ++i) worst = std::max(worst, double(std::fabs(got[i] - take.avatar_frames[i])));
            std::printf("stream %s: %d frames (take: %d), largest difference from the take %.3g; look-ahead %.4f s",
                        ways[way], total, take.frame_count, worst, lookahead);
            if (!whole) std::printf("; %d pieces, %d of them left a frame waiting longer than the look-ahead (longest wait %.4f s), slowest piece %.2f ms", pieces, late, worst_wait, worst_push * 1000);
            std::printf("\n");
            if (total != take.frame_count || worst > 0 || late > 0) {
                std::fprintf(stderr, "SELF-CHECK FAILED: the stream %s does not give the take (frames %d vs %d, difference %.3g, late pieces %d)\n",
                             ways[way], total, take.frame_count, worst, late);
                ++failures;
            }
            if (way == 0) streamed = got;
            avc_speech_stream_free(stream);
        }
        out["stream_frames"] = avc::make_f32({uint32_t(streamed.size() / names.size()), uint32_t(names.size())}, streamed.data());

        // The controller with frames appended a few at a time gives what it gives with the whole clip set at once.
        int speech = 0;
        avc_controller* whole_clip = avc_controller_create_face(pointers.data(), int(pointers.size()), &speech);
        avc_controller* grown = avc_controller_create_face(pointers.data(), int(pointers.size()), &speech);
        avc_controller_set_clip(whole_clip, speech, take.avatar_frames, take.frame_count, options.fps);
        for (int at = 0; at < take.frame_count; at += 7)
            avc_controller_append_clip(grown, speech, take.avatar_frames + size_t(at) * names.size(), std::min(7, take.frame_count - at), options.fps);
        std::vector<float> one(names.size()), other(names.size());
        double worst = 0;
        for (int i = 0; i / 60.0 < take.frame_count / options.fps + 0.5; ++i) {
            double now = (i + 0.25) / 60.0;
            avc_controller_set_clip_time(whole_clip, speech, now);
            avc_controller_set_clip_time(grown, speech, now);
            avc_controller_evaluate(whole_clip, now, one.data());
            avc_controller_evaluate(grown, now, other.data());
            for (size_t k = 0; k < names.size(); ++k) worst = std::max(worst, double(std::fabs(one[k] - other[k])));
        }
        std::printf("controller with appended frames: largest difference from the whole clip %.3g\n", worst);
        if (worst > 0) {
            std::fprintf(stderr, "SELF-CHECK FAILED: a controller given frames a few at a time differs from one given the whole clip (%.3g)\n", worst);
            ++failures;
        }

        // The shaping alone (avc_speech_shape, what the Core ML path of the apps uses) on the take's own network
        // scores gives the take's frames exactly. The closures are read here as the library reads them: every
        // "t0" and "t1" number in the file, in pairs.
        std::vector<double> t0, t1;
        if (given(5)) {
            std::ifstream file(argv[5]);
            std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            for (size_t at = 0;;) {
                size_t a = text.find("\"t0\"", at);
                if (a == std::string::npos) break;
                size_t b = text.find("\"t1\"", a);
                if (b == std::string::npos) break;
                t0.push_back(std::strtod(text.c_str() + text.find(':', a) + 1, nullptr));
                t1.push_back(std::strtod(text.c_str() + text.find(':', b) + 1, nullptr));
                at = b + 4;
            }
        }
        std::vector<std::string> outputs;
        std::vector<const char*> output_pointers;
        for (int c = 0; c < take.model_width; ++c) outputs.emplace_back(avc_speech_model_name(model, c));
        for (const std::string& n : outputs) output_pointers.push_back(n.c_str());
        std::vector<float> shaped(size_t(take.frame_count) * names.size());
        if (avc_speech_shape(take.model_scores, take.frame_count, output_pointers.data(), int(output_pointers.size()),
                             t0.data(), t1.data(), int(t0.size()), pointers.data(), int(pointers.size()), &options,
                             shaped.data(), error, sizeof(error)) != 0) {
            std::fprintf(stderr, "SELF-CHECK FAILED: avc_speech_shape: %s\n", error);
            ++failures;
        } else {
            double off = 0;
            for (size_t i = 0; i < shaped.size(); ++i) off = std::max(off, double(std::fabs(shaped[i] - take.avatar_frames[i])));
            std::printf("shaping alone on the take's network scores: largest difference from the take %.3g\n", off);
            if (off > 0) {
                std::fprintf(stderr, "SELF-CHECK FAILED: avc_speech_shape differs from the take (%.3g)\n", off);
                ++failures;
            }
        }
        float rate_value = float(rate);
        out["wav_samples"] = avc::make_f32({uint32_t(count)}, samples);
        out["wav_rate"] = avc::make_f32({1}, &rate_value);
        avc_controller_free(whole_clip);
        avc_controller_free(grown);
        avc_wav_free(samples);
    }
    try {
        avc::write_pack(argv[4], out);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    std::printf("%d frames (%.2f s of audio, %d mel frames), %d values -> %d avatar shapes, jaw gain %.4f, %d closures; mel %.0f ms, model %.0f ms\n",
                take.frame_count, take.sample_count / 16000.0, take.mel_frames, take.model_width, take.avatar_width, take.jaw_gain,
                take.closure_count, take.seconds_mel * 1000, take.seconds_model * 1000);
    avc_speech_take_free(&take);
    avc_speech_model_free(model);
    return failures ? 3 : 0;
}
