// Runs the fitting core on a fixture written by tools/export_core.py.
//
//   fit_cli <template.pack> <input.pack> <output.pack> [photo|depth] [repeat]
//
// "photo" ignores the depth maps (the Android path); "depth" uses them (iPhone TrueDepth).
#include <cstdio>
#include <cstdlib>
#include <string>

#include "avatar_core_fixture.h"

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: fit_cli <template.pack> <input.pack> <output.pack> [photo|depth] [repeat]\n");
        return 2;
    }
    bool use_depth = argc < 5 || std::string(argv[4]) == "depth";
    int repeat = argc > 5 ? std::atoi(argv[5]) : 1;
    char error[256] = "";
    avc_fixture_timing t = {};
    if (avc_run_fixture(argv[1], argv[2], use_depth ? 1 : 0, repeat, argv[3], &t, error, sizeof(error)) != 0) {
        std::fprintf(stderr, "error: %s\n", error);
        return 1;
    }
    std::printf("%s: template %.3f s, fit %.3f s, free surface %.3f s\n", use_depth ? "depth" : "photo",
                t.seconds_load_template, t.seconds_fit, t.seconds_refine);
    return 0;
}
