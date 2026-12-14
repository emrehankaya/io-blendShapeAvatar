// Bakes the texture for a fixture and writes the drawable avatar, as the phone does.
//
//   avatar_cli <template.pack> <texture_input.pack> <static render dir> <out dir> [grain strength]
//
// With a grain strength above 0 the person's skin grain is laid where no photo reached (avc_add_skin_grain), as the
// phones do. Either way the photos' share of every texel is written beside the avatar as M_Face_reached.u8 (what
// tools/skin_detail.py reads), so that the Python can be run on the same avatar.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "avatar_core_avatar.h"
#include "pack.h"

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: avatar_cli <template.pack> <texture_input.pack> <static render dir> <out dir>\n");
        return 2;
    }
    char error[256] = "";
    avc_template* tpl = avc_template_load(argv[1], error, sizeof(error));
    if (!tpl) { std::fprintf(stderr, "template: %s\n", error); return 1; }
    try {
        avc::Pack in = avc::read_pack(argv[2]);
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
        // The same optional settings a capture pack may carry (avatar_core_capture.h); the defaults without them.
        avc_texture_options options = avc_default_texture_options();
        if (in.count("texture_reach")) options.reach = in.at("texture_reach").f32()[0];
        if (in.count("texture_below_chin")) options.below_chin = in.at("texture_below_chin").f32()[0];
        if (in.count("texture_detail_sigma")) options.detail_sigma = in.at("texture_detail_sigma").f32()[0];
        if (in.count("texture_detail_power")) options.detail_power = in.at("texture_detail_power").f32()[0];
        if (avc_bake_texture(tpl, points, views.data(), count, &options, &tex, error, sizeof(error)) != 0) throw std::runtime_error(error);
        float iris[3];
        avc_iris_color(views.data(), count, iris);
        if (avc_write_avatar(tpl, points, tex.rgb, tex.size, tex.skin_tone, iris, argv[3], argv[4], error, sizeof(error)) != 0) throw std::runtime_error(error);
        int picture = 0;
        if (avc_add_eyes(tpl, points, views.data(), count, argv[4], &picture, error, sizeof(error)) != 0) throw std::runtime_error(error);
        std::printf("eyes: %s\n", picture ? "the iris was read from the photo" : "too little of the eyes shows in the photo");
        if (FILE* f = std::fopen((std::string(argv[4]) + "/M_Face_reached.u8").c_str(), "wb")) {
            std::fwrite(tex.reached, 1, size_t(tex.size) * tex.size, f);
            std::fclose(f);
        }
        avc_skin_grain_options grain_options = avc_default_skin_grain_options();
        grain_options.strength = argc > 5 ? std::atof(argv[5]) : 0.0;
        if (grain_options.strength > 0) {
            avc_skin_grain_report g = {};
            if (avc_add_skin_grain(&tex, &grain_options, argv[3], argv[4], &g, error, sizeof(error)) != 0) throw std::runtime_error(error);
            std::printf("skin grain: %s; from %d texels of plain forehead skin (%.3f mm a texel), %d patches (%d left out), strength %.4f (log), "
                        "%d blotch patches; over %d texels of the face and %d of the back of the head; %.2f s\n",
                        g.laid ? "laid" : "none", g.plain_texels, g.source_mm, g.patches, g.left_out, g.grain_log, g.blotches, g.face_texels,
                        g.back_texels, g.seconds);
        }
        std::printf("wrote %s: skin tone %.0f %.0f %.0f, iris %.0f %.0f %.0f\n", argv[4], tex.skin_tone[0], tex.skin_tone[1], tex.skin_tone[2],
                    iris[0], iris[1], iris[2]);
        avc_texture_free(&tex);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    avc_template_free(tpl);
    return 0;
}
