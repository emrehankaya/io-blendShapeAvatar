// The cameras of a pack of frames (rgb, mask, landmarks), for trying avc_scan_find_cameras on the Mac:
//   cameras_cli <template.pack> <frames.pack> <cameras.pack> [focal, 0: not known] [threads]
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "avatar_core_scan.h"
#include "pack.h"

int main(int argc, char** argv) {
    if (argc < 4) return std::fprintf(stderr, "usage: cameras_cli <template.pack> <frames.pack> <cameras.pack> [focal] [threads]\n"), 2;
    try {
        char error[256] = "";
        avc_template* tpl = avc_template_load(argv[1], error, sizeof(error));
        if (!tpl) return std::fprintf(stderr, "error: %s\n", error), 1;
        avc::Pack in = avc::read_pack(argv[2]);
        const avc::Array &rgb = in.at("rgb"), &mask = in.at("mask"), &marks = in.at("landmarks");
        const int count = int(rgb.shape[0]), h = int(rgb.shape[1]), w = int(rgb.shape[2]);
        std::vector<avc_scan_frame> frames(count);
        for (int k = 0; k < count; ++k) frames[k] = {rgb.u8() + size_t(k) * h * w * 3, mask.u8() + size_t(k) * h * w, marks.f32() + size_t(k) * 2 * AVC_LANDMARKS, w, h, 0, 0, 0, 0, 0};
        avc_scan_cameras c = {};
        if (avc_scan_find_cameras(tpl, frames.data(), count, argc > 4 ? std::atof(argv[4]) : 0, argc > 5 ? std::atoi(argv[5]) : 0, &c, error, sizeof(error)) != 0)
            return std::fprintf(stderr, "error: %s\n", error), 1;
        int placed = 0;
        std::vector<float> pose, ok;
        for (int k = 0; k < count; ++k) {
            placed += c.placed[k]; ok.push_back(float(c.placed[k]));
            for (int i = 0; i < 3; ++i) { for (int j = 0; j < 3; ++j) pose.push_back(float(c.rotations[9 * k + 3 * i + j])); pose.push_back(float(c.translations[3 * k + i])); }
        }
        std::printf("%d of %d frames placed in %.1f s; %d patches, %.2f px apart (median); f %.1f centre %.1f %.1f k1 %.4f\n", placed, count, c.seconds, c.patches, c.error, c.focal, c.cx, c.cy, c.k1);
        const float lens[4] = {float(c.focal), float(c.cx), float(c.cy), float(c.k1)};
        avc::Pack out;
        out["pose"] = avc::make_f32({uint32_t(count), 12}, pose.data());
        out["placed"] = avc::make_f32({uint32_t(count)}, ok.data());
        out["lens"] = avc::make_f32({4}, lens);
        out["points"] = avc::make_f32({uint32_t(c.vertex_count), 3}, c.points);
        avc::write_pack(argv[3], out);
        avc_scan_cameras_free(&c);
        avc_template_free(tpl);
    } catch (const std::exception& e) {
        return std::fprintf(stderr, "error: %s\n", e.what()), 1;
    }
}
