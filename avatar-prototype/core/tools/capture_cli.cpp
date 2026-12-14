// Makes an avatar from a capture pack (as the phone apps do), on the Mac.
//
//   capture_cli <template.pack> <capture.pack> <static render dir> <out dir> [result.pack]
#include <cstdio>

#include "avatar_core_capture.h"

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: capture_cli <template.pack> <capture.pack> <static render dir> <out dir> [result.pack]\n");
        return 2;
    }
    char error[256] = "";
    avc_capture_report r = {};
    if (avc_avatar_from_capture(argv[1], argv[2], argv[3], argv[4], argc > 5 ? argv[5] : nullptr, &r, error, sizeof(error)) != 0) {
        std::fprintf(stderr, "error: %s\n", error);
        return 1;
    }
    std::printf("%d photos%s%s: read %.2f s, fit %.2f s, free surface %.2f s, texture %.2f s, write %.2f s, skin grain %.2f s (%s), hair %.2f s (%s); coefficient rms %.3f, coverage %.3f\n",
                r.view_count, r.with_normals ? ", normals" : "", r.with_depth ? ", depth" : "", r.seconds_read, r.seconds_fit, r.seconds_refine,
                r.seconds_texture, r.seconds_write, r.seconds_grain, r.skin_grain < 0 ? "failed" : r.skin_grain ? "laid" : "none", r.seconds_hair,
                r.hair < 0 ? "failed" : !r.hair ? "none" : r.hair_curtain ? "shell and curtain" : "shell", r.coefficient_rms, r.texture_coverage);
    return 0;
}
