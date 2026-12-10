// Makes the hair for a fitted head from a hair fixture (tools/compare_hair.py writes one), as the phone does.
//
//   hair_cli <template.pack> <hair_input.pack> <out dir> [no-depth] [carried]
//
// The pack holds view_count, points [N,3] and, per view, v{i}_size, v{i}_K, v{i}_R, v{i}_t, v{i}_image, v{i}_hair_mask,
// v{i}_face_mask and optionally v{i}_landmarks, v{i}_body_mask and v{i}_depth. The out dir gets what avc_add_hair
// writes; an avatar.job is made there when there is none.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "avatar_core_hair.h"
#include "pack.h"

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: hair_cli <template.pack> <hair_input.pack> <out dir> [no-depth] [carried]\n");
        return 2;
    }
    char error[256] = "";
    avc_template* tpl = avc_template_load(argv[1], error, sizeof(error));
    if (!tpl) { std::fprintf(stderr, "template: %s\n", error); return 1; }
    int status = 0;
    try {
        avc::Pack in = avc::read_pack(argv[2]);
        int count = in.at("view_count").i32()[0];
        std::vector<avc_hair_view> views(count);
        std::vector<std::vector<double>> R(count), t(count);
        for (int i = 0; i < count; ++i) {
            std::string p = "v" + std::to_string(i) + "_";
            const avc::Array& img = in.at(p + "image");
            const float *K = in.at(p + "K").f32(), *Rf = in.at(p + "R").f32(), *tf = in.at(p + "t").f32();
            R[i].assign(Rf, Rf + 9);
            t[i].assign(tf, tf + 3);
            avc_hair_view v = {};
            v.height = int(img.shape[0]); v.width = int(img.shape[1]); v.channels = int(img.shape[2]);
            v.pixels = img.u8();
            v.fx = K[0]; v.fy = K[1]; v.cx = K[2]; v.cy = K[3];
            v.R = R[i].data(); v.t = t[i].data();
            if (in.count(p + "landmarks")) v.landmarks = in.at(p + "landmarks").f32();
            const avc::Array &hair = in.at(p + "hair_mask"), &face = in.at(p + "face_mask");
            v.hair_mask = hair.f32(); v.hh = int(hair.shape[0]); v.hw = int(hair.shape[1]);
            v.face_mask = face.f32(); v.fh = int(face.shape[0]); v.fw = int(face.shape[1]);
            if (in.count(p + "body_mask")) {
                const avc::Array& body = in.at(p + "body_mask");
                v.body_mask = body.f32(); v.bh = int(body.shape[0]); v.bw = int(body.shape[1]);
            }
            if (in.count(p + "depth")) {
                const avc::Array& depth = in.at(p + "depth");
                v.depth = depth.f32(); v.dh = int(depth.shape[0]); v.dw = int(depth.shape[1]);
            }
            views[i] = v;
        }
        avc_hair_options options = avc_default_hair_options();
        for (int a = 4; a < argc; ++a) {
            if (!std::strcmp(argv[a], "no-depth")) options.use_depth = 0;
            if (!std::strcmp(argv[a], "carried")) options.carried = 1;
        }
        std::string job = std::string(argv[3]) + "/avatar.job";
        if (!std::ifstream(job)) std::ofstream(job) << "";
        avc_hair_report r = {};
        if (avc_add_hair(tpl, in.at("points").f32(), views.data(), count, &options, argv[3], &r, error, sizeof(error)) != 0) throw std::runtime_error(error);
        std::printf("hair %s: on %d of the head's %d vertices, measured on %d; typical thickness %.1f mm, most %.1f mm; %s; "
                    "shell %d vertices, %d triangles, %.0f %% of its texture from the photos; curtain %d triangles, %.0f %%; %.2f s\n",
                    r.made ? "made" : "none", r.hair_vertices, r.head_vertices, r.measured_vertices, r.typical_mm, r.most_mm,
                    r.hangs_down ? (r.curtain ? "hangs down, on a curtain" : "hangs down, carried by the neck") : "on the head only",
                    r.shell_vertices, r.shell_triangles, 100 * r.shell_from_photos, r.curtain_triangles, 100 * r.curtain_from_photos, r.seconds);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        status = 1;
    }
    avc_template_free(tpl);
    return status;
}
