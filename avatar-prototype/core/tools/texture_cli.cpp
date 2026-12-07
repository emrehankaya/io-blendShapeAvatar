// Bakes a texture from a fixture written by tools/export_core.py texture.
//
//   texture_cli <template.pack> <texture_input.pack> <output.pack>
#include <cstdio>
#include <string>
#include <vector>

#include "avatar_core_texture.h"
#include "pack.h"

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: texture_cli <template.pack> <texture_input.pack> <output.pack>\n");
        return 2;
    }
    char error[256] = "";
    avc_template* tpl = avc_template_load(argv[1], error, sizeof(error));
    if (!tpl) {
        std::fprintf(stderr, "template: %s\n", error);
        return 1;
    }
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
            v.height = int(img.shape[0]);
            v.width = int(img.shape[1]);
            v.channels = int(img.shape[2]);
            v.pixels = img.u8();
            v.fx = K[0]; v.fy = K[1]; v.cx = K[2]; v.cy = K[3];
            v.R = R[i].data();
            v.t = t[i].data();
            v.landmarks = in.at(p + "landmarks").f32();
            const avc::Array& m = in.at(p + "skin_mask");
            v.skin_mask = m.f32();
            v.mh = int(m.shape[0]);
            v.mw = int(m.shape[1]);
            if (in.count(p + "hair_mask")) {
                const avc::Array& hair = in.at(p + "hair_mask");
                v.hair_mask = hair.f32(); v.hh = int(hair.shape[0]); v.hw = int(hair.shape[1]);
            }
            views[i] = v;
        }
        avc_texture tex = {};
        avc_texture_options options = avc_default_texture_options();
        if (in.count("texture_reach")) options.reach = in.at("texture_reach").f32()[0];
        if (in.count("texture_below_chin")) options.below_chin = in.at("texture_below_chin").f32()[0];
        if (in.count("texture_detail_sigma")) options.detail_sigma = in.at("texture_detail_sigma").f32()[0];
        if (in.count("texture_detail_power")) options.detail_power = in.at("texture_detail_power").f32()[0];
        if (avc_bake_texture(tpl, in.at("points").f32(), views.data(), count, &options, &tex, error, sizeof(error)) != 0) {
            std::fprintf(stderr, "bake: %s\n", error);
            return 1;
        }
        avc::Array a;
        a.type = 2;
        a.shape = {uint32_t(tex.size), uint32_t(tex.size), 3};
        a.data.assign(tex.rgb, tex.rgb + size_t(tex.size) * tex.size * 3);
        avc::Pack out;
        out["texture"] = a;
        float info[5] = {tex.coverage, float(tex.seconds), tex.skin_tone[0], tex.skin_tone[1], tex.skin_tone[2]};
        out["info"] = avc::make_f32({5}, info);
        avc::write_pack(argv[3], out);
        std::printf("texture %d px in %.2f s, coverage %.3f, skin tone %.0f %.0f %.0f\n", tex.size, tex.seconds, tex.coverage,
                    tex.skin_tone[0], tex.skin_tone[1], tex.skin_tone[2]);
        avc_texture_free(&tex);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    avc_template_free(tpl);
    return 0;
}
