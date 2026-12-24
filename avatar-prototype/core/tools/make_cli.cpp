// An avatar from a pack of a video's frames, as the phones make it (avatar_core_make.h):
//   make_cli <template.pack> <frames.pack> <static render dir> <out dir> [views] [thorough 0|1] [focal] [debug folder] [hair 0|1] [grid]
// frames.pack: rgb uint8 [n,h,w,3], landmarks float32 [n,478,2], hair, body, face uint8 [n,mh,mw] (0..255), sharpness float32 [n];
// seconds float32 [n] and usable uint8 [n] (0: no usable face, the head is bent to show its top) when the hair is wanted;
// eyes float32 [n,3] (eyeLookDown, eyeLookUp, eyeBlink); look_landmarks and look_eyes of further frames from straight on; teeth_rgb, teeth_landmarks and teeth_jaw float32 [t] of the frames that bare the teeth.
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "avatar_core_make.h"
#include "pack.h"

int main(int argc, char** argv) {
    if (argc < 5) return std::fprintf(stderr, "usage: make_cli <template.pack> <frames.pack> <static dir> <out dir> [views] [thorough] [focal] [debug folder] [hair] [grid]\n"), 2;
    try {
        char error[256] = "";
        avc_template* tpl = avc_template_load(argv[1], error, sizeof(error));
        if (!tpl) return std::fprintf(stderr, "error: %s\n", error), 1;
        avc_maker* maker = avc_maker_create(argc > 7 ? std::atof(argv[7]) : 0);
        {
            avc::Pack in = avc::read_pack(argv[2]);
            const avc::Array &rgb = in.at("rgb"), &marks = in.at("landmarks"), &face = in.at("face");
            const int n = int(rgb.shape[0]), h = int(rgb.shape[1]), w = int(rgb.shape[2]), mh = int(face.shape[1]), mw = int(face.shape[2]);
            const size_t cells = size_t(mw) * size_t(mh);
            std::vector<float> part[4];
            const char* names[4] = {"hair", "body", "face", "worn"};
            for (int k = 0; k < n; ++k) {
                for (int c = 0; c < 4; ++c) if (in.count(names[c])) { part[c].resize(cells); const unsigned char* p = in.at(names[c]).u8() + size_t(k) * cells; for (size_t i = 0; i < cells; ++i) part[c][i] = p[i] / 255.0f; }
                if (avc_maker_add(maker, rgb.u8() + size_t(k) * size_t(h) * size_t(w) * 3, w, h, 3, w * 3, in.count("usable") && !in.at("usable").u8()[k] ? nullptr : marks.f32() + size_t(k) * 956, part[0].data(), part[1].data(), part[2].data(), part[3].empty() ? nullptr : part[3].data(), nullptr, mw, mh, in.at("sharpness").f32()[k], in.count("seconds") ? in.at("seconds").f32()[k] : k, in.count("eyes") ? in.at("eyes").f32() + size_t(k) * 3 : nullptr))
                    return std::fprintf(stderr, "error: frame %d was not taken\n", k), 1;
            }
            if (in.count("link_rgb")) {
                const avc::Array& l = in.at("link_rgb");
                const int lh = int(l.shape[1]), lw = int(l.shape[2]);
                for (int k = 0; k < int(l.shape[0]); ++k) {
                    const char* names[4] = {"link_hair", "link_body", "link_face", "link_worn"};
                    std::vector<float> part[4];
                    const size_t cells = size_t(lw / 2) * size_t(lh / 2);
                    for (int c = 0; c < 4; ++c) if (in.count(names[c])) { part[c].resize(cells); const unsigned char* p = in.at(names[c]).u8() + size_t(k) * cells; for (size_t i = 0; i < cells; ++i) part[c][i] = p[i] / 255.0f; }
                    if (avc_maker_add_link(maker, l.u8() + size_t(k) * size_t(lh) * size_t(lw) * 3, lw, lh, 3, lw * 3, part[0].data(), part[1].data(), part[2].data(), part[3].empty() ? nullptr : part[3].data(), nullptr, lw / 2, lh / 2, in.at("link_seconds").f32()[k])) return std::fprintf(stderr, "error: link %d was not taken\n", k), 1;
                }
            }
            if (in.count("look_eyes")) for (int k = 0; k < int(in.at("look_eyes").shape[0]); ++k) avc_maker_add_look(maker, in.at("look_landmarks").f32() + size_t(k) * 956, in.at("look_eyes").f32() + size_t(k) * 3);
            if (in.count("teeth_rgb")) {
                const avc::Array& t = in.at("teeth_rgb");
                const int th = int(t.shape[1]), tw = int(t.shape[2]);
                for (int k = 0; k < int(t.shape[0]); ++k) avc_maker_add_teeth(maker, t.u8() + size_t(k) * size_t(th) * size_t(tw) * 3, tw, th, 3, tw * 3, in.at("teeth_landmarks").f32() + size_t(k) * 956, in.at("teeth_jaw").f32()[k]);
            }
        }
        avc_make_options o = avc_make_default_options();
        if (argc > 5) o.surface_views = std::atoi(argv[5]);
        if (argc > 6) o.thorough = std::atoi(argv[6]);
        if (argc > 8 && *argv[8]) o.debug_folder = argv[8];
        if (argc > 9) o.hair = std::atoi(argv[9]);
        if (argc > 10) o.surface_grid = std::atoi(argv[10]);
        avc_make_report r = {};
        if (avc_maker_make(maker, tpl, argv[3], argv[4], &o, nullptr, &r, error, sizeof(error)) != 0) return std::fprintf(stderr, "error: %s\n", error), 1;
        std::printf("%d of %d frames placed, %.2f px, focal %.0f; surface from %d frames, %d vertices; face %.2f mm from it, ears %.2f and %.2f; skin from %d frames, %.0f%% covered\n",
                    r.placed, r.frames, r.camera_error, r.focal, r.surface_views, r.surface_vertices, r.surface_mm, r.ears_mm[0], r.ears_mm[1], r.skin_views, 100 * r.coverage);
        if (r.top_frames) std::printf("%d of %d frames of the bent head placed, %.2f px\n", r.top_placed, r.top_frames, r.top_error);
        std::printf("eyes %.3f open in %d frames (%d look into the lens), the avatar's %.3f: %.2f of the blink at rest; teeth in %d frames, bare %.1f and %.1f mm\n",
                    r.eyes_person, r.eye_frames, r.looking, r.eyes_avatar, r.lids, r.teeth_frames, r.teeth_mm[0], r.teeth_mm[1]);
        std::printf("seconds: cameras %.1f, surface %.1f, shape %.1f, skin %.1f, hair %.1f (%s, %d triangles)\n", r.seconds[0], r.seconds[1], r.seconds[2], r.seconds[3], r.seconds[4],
                    r.hair == 2 ? "with a cap" : r.hair ? "no cap" : "none", r.hair_triangles);
        avc_maker_free(maker);
        avc_template_free(tpl);
    } catch (const std::exception& e) { return std::fprintf(stderr, "error: %s\n", e.what()), 1; }
    return 0;
}
