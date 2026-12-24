// The filming guide and the choice of frames on a video that was filmed before, on the Mac:
//
//   film_cli <readings.pack>
//
// seconds float32 [n]; found int32 [n]; and either points float32 [n,478,3], pose float32 [n,16] and size int32 [2] (what
// MediaPipe gives for the video's pictures) or face float32 [n,7] (avc_face_reading's values); optional quality float32
// [n,3] (sharpness, eyes, mouth). Filming begins with the first picture that is ready for it. Prints what the guide would have said and when, and
// which frames would be used.
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <vector>

#include "avatar_core_film.h"
#include "pack.h"

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: film_cli <readings.pack>\n"); return 2; }
    try {
        avc::Pack in = avc::read_pack(argv[1]);
        const float* seconds = in.at("seconds").f32();
        const int n = int(in.at("seconds").count());
        const int32_t* found = in.at("found").i32();
        std::vector<avc_film_frame> frames(n);
        for (int i = 0; i < n; ++i) {
            avc_film_frame& f = frames[i];
            f.seconds = seconds[i];
            f.found = found[i];
            if (in.count("face")) {
                const float* v = in.at("face").f32() + 7 * i;
                f.face = {v[0], v[1], v[2], v[3], v[4], v[5], v[6]};
            } else if (found[i]) {
                const int32_t* size = in.at("size").i32();
                f.found = avc_read_face(in.at("points").f32() + 478 * 3 * i, in.at("pose").f32() + 16 * i, size[0], size[1], &f.face);
            }
            if (in.count("quality")) {
                const float* q = in.at("quality").f32() + 3 * i;
                f.sharpness = q[0]; f.eyes_open = q[1]; f.mouth_open = q[2];
            } else { f.sharpness = 1; f.eyes_open = 0.3f; f.mouth_open = 0; }
        }
        avc_filming* filming = avc_filming_create();
        avc_film_state s;
        bool started = false;
        int part = -1, advice = -1;
        for (int i = 0; i < n; ++i) {
            avc_filming_reading(filming, seconds[i], frames[i].found ? &frames[i].face : nullptr);
            avc_filming_state(filming, &s);
            if (!started && s.ready) { avc_filming_start(filming, seconds[i]); started = true; std::printf("%6.1f s  filming begins\n", seconds[i]); continue; }
            if (s.part != part || s.advice != advice) {
                std::printf("%6.1f s  part %d %3.0f%%  turn %4.0f  pitch %4.0f  lips %.2f  %s | %s%s\n", seconds[i], s.part, 100 * s.progress, s.turn,
                            frames[i].face.pitch, frames[i].face.lips, avc_film_title(s.part), avc_film_words(s.advice), s.may_skip ? "  (may skip)" : "");
                part = s.part; advice = s.advice;
            }
            if (s.may_skip && s.part >= AVC_FILM_BELOW) { std::printf("%6.1f s  part %d left out\n", seconds[i], s.part); avc_filming_skip(filming, seconds[i]); }
            if (s.part == AVC_FILM_DONE) break;
        }
        unsigned char turned[AVC_FILM_TURNS];
        avc_filming_turns(filming, turned);
        std::string bar;
        for (unsigned char t : turned) bar += t ? '#' : '.';
        std::printf("part %d reached, turns %s, %.1f s\n", s.part, bar.c_str(), s.seconds);
        for (int p = 0; p < AVC_FILM_PARTS; ++p) {
            double from, to;
            if (avc_filming_part(filming, p, &from, &to)) std::printf("part %d filmed %.2f-%.2f\n", p, from, to);
        }
        avc_filming_free(filming);
        int chosen[64];
        double front = -1;
        for (float turn : {0.0f, 35.0f, -35.0f}) {
            int k = avc_film_choose_view(frames.data(), n, turn, front, 4, chosen);
            if (turn == 0 && k > 0) front = frames[chosen[0]].seconds;
            std::printf("view %+.0f:", turn);
            for (int j = 0; j < k; ++j) std::printf("  %.1f s (yaw %.0f pitch %.0f sharp %.2f)", seconds[chosen[j]], frames[chosen[j]].face.yaw, frames[chosen[j]].face.pitch, frames[chosen[j]].sharpness);
            std::printf("\n");
        }
        int k = avc_film_choose_spread(frames.data(), n, 24, chosen);
        std::printf("spread %d:", k);
        for (int j = 0; j < k; ++j) std::printf(" %.0f/%.0f", frames[chosen[j]].face.yaw, frames[chosen[j]].face.pitch);
        std::printf("\n");
        std::vector<int> round(static_cast<size_t>(argc > 2 ? std::atoi(argv[2]) : 48));
        k = avc_film_choose_round(frames.data(), n, int(round.size()), round.data());
        std::printf("round %d:", k);                    // seconds, and yaw/pitch
        for (int j = 0; j < k; ++j) std::printf(" %.3f %.0f/%.0f", seconds[round[size_t(j)]], frames[round[size_t(j)]].face.yaw, frames[round[size_t(j)]].face.pitch);
        std::printf("\n");
        std::vector<int> top(40);
        const int above = avc_film_choose_top(frames.data(), n, round.data(), k, int(top.size()), top.data());
        std::printf("top %d:", above);                  // seconds
        for (int j = 0; j < above; ++j) std::printf(" %.3f", seconds[top[size_t(j)]]);
        std::printf("\n");
        std::vector<int> have(round.begin(), round.begin() + k), links(200);
        have.insert(have.end(), top.begin(), top.begin() + above);
        const int between = avc_film_choose_links(frames.data(), n, have.data(), int(have.size()), int(links.size()), links.data());
        std::printf("links %d:", between);              // seconds
        for (int j = 0; j < between; ++j) std::printf(" %.3f", seconds[links[size_t(j)]]);
        std::printf("\n");
        int ahead[16];
        const int straight = avc_film_choose_ahead(frames.data(), n, 16, ahead);
        std::printf("ahead %d:", straight);             // seconds
        for (int j = 0; j < straight; ++j) std::printf(" %.3f", seconds[ahead[j]]);
        std::printf("\n");
        int bare[24];
        const int shown = avc_film_choose_teeth(frames.data(), n, 24, bare);
        std::printf("teeth %d:", shown);                // seconds
        for (int j = 0; j < shown; ++j) std::printf(" %.3f", seconds[bare[j]]);
        std::printf("\n");
    } catch (const std::exception& e) { std::fprintf(stderr, "error: %s\n", e.what()); return 1; }
    return 0;
}
