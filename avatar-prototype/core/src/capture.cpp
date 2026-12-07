#include "avatar_core_capture.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "avatar_core.h"
#include "avatar_core_avatar.h"
#include "avatar_core_fixture.h"
#include "avatar_core_texture.h"
#include "pack.h"

namespace {
double since(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}
} // namespace

int avc_avatar_from_capture(const char* template_path, const char* capture_pack_path, const char* static_dir, const char* out_dir,
                            const char* result_pack_path, avc_capture_report* report, char* error, size_t error_size) {
    auto fail = [&](const std::string& message) {
        if (error && error_size > 0) {
            std::strncpy(error, message.c_str(), error_size - 1);
            error[error_size - 1] = '\0';
        }
        return 1;
    };
    avc_template* tpl = nullptr;
    avc_result fit = {};
    avc_texture texture = {};
    int status = 0;
    try {
        auto t0 = std::chrono::steady_clock::now();
        tpl = avc_template_load(template_path, error, error_size);
        if (!tpl) return 1;
        avc::Pack in = avc::read_pack(capture_pack_path);
        const int count = in.at("view_count").i32()[0];
        std::vector<avc_view> views(count);
        bool any_depth = false, any_normals = false;
        for (int i = 0; i < count; ++i) {
            std::string p = "v" + std::to_string(i) + "_";
            avc_view v = {};
            v.width = in.at(p + "size").i32()[0];
            v.height = in.at(p + "size").i32()[1];
            const float* K = in.at(p + "K").f32();
            v.fx = K[0]; v.fy = K[1]; v.cx = K[2]; v.cy = K[3];
            v.landmarks = in.at(p + "landmarks").f32();
            v.n_scale = 1;
            if (in.count(p + "normals")) {
                const avc::Array& n = in.at(p + "normals");
                v.normals = n.f32();
                v.nh = int(n.shape[0]);
                v.nw = int(n.shape[1]);
                if (in.count(p + "normal_mask")) v.normal_mask = in.at(p + "normal_mask").f32();
                if (in.count(p + "normal_rect")) {
                    const float* r = in.at(p + "normal_rect").f32();
                    v.n_origin_x = r[0]; v.n_origin_y = r[1]; v.n_scale = r[2];
                }
                any_normals = true;
            }
            if (in.count(p + "depth")) {
                const avc::Array& d = in.at(p + "depth");
                const float* DK = in.at(p + "depth_K").f32();
                v.depth = d.f32();
                v.dh = int(d.shape[0]);
                v.dw = int(d.shape[1]);
                v.dfx = DK[0]; v.dfy = DK[1]; v.dcx = DK[2]; v.dcy = DK[3];
                any_depth = true;
            }
            views[i] = v;
        }
        double seconds_read = since(t0);

        avc_options options = avc_default_options();
        if (avc_fit(tpl, views.data(), count, &options, &fit, error, error_size) != 0) throw std::runtime_error(error);
        if (result_pack_path) avc_save_capture(result_pack_path, views.data(), count, &fit, error, error_size);

        std::vector<avc_texture_view> photos(count);
        for (int i = 0; i < count; ++i) {
            std::string p = "v" + std::to_string(i) + "_";
            const avc::Array& img = in.at(p + "image");
            avc_texture_view v = {};
            v.width = views[i].width;
            v.height = views[i].height;
            if (int(img.shape[0]) != v.height || int(img.shape[1]) != v.width) throw std::runtime_error("a photo's size does not match its entry");
            v.fx = views[i].fx; v.fy = views[i].fy; v.cx = views[i].cx; v.cy = views[i].cy;
            v.R = fit.rotations + 9 * i;
            v.t = fit.translations + 3 * i;
            v.pixels = img.u8();
            v.channels = int(img.shape[2]);
            v.landmarks = views[i].landmarks;
            if (in.count(p + "skin_mask")) {
                const avc::Array& m = in.at(p + "skin_mask");
                v.skin_mask = m.f32();
                v.mh = int(m.shape[0]);
                v.mw = int(m.shape[1]);
            }
            if (in.count(p + "hair_mask")) {
                const avc::Array& hair = in.at(p + "hair_mask");
                v.hair_mask = hair.f32();
                v.hh = int(hair.shape[0]);
                v.hw = int(hair.shape[1]);
            }
            photos[i] = v;
        }
        avc_texture_options texture_options = avc_default_texture_options();
        if (in.count("texture_reach")) texture_options.reach = in.at("texture_reach").f32()[0];
        if (in.count("texture_below_chin")) texture_options.below_chin = in.at("texture_below_chin").f32()[0];
        if (in.count("texture_detail_sigma")) texture_options.detail_sigma = in.at("texture_detail_sigma").f32()[0];
        if (in.count("texture_detail_power")) texture_options.detail_power = in.at("texture_detail_power").f32()[0];
        if (avc_bake_texture(tpl, fit.points, photos.data(), count, &texture_options, &texture, error, error_size) != 0) throw std::runtime_error(error);

        auto t1 = std::chrono::steady_clock::now();
        float iris[3];
        avc_iris_color(photos.data(), count, iris);
        if (avc_write_avatar(tpl, fit.points, texture.rgb, texture.size, texture.skin_tone, iris, static_dir, out_dir, error, error_size) != 0 ||
            avc_add_eyes(tpl, fit.points, photos.data(), count, out_dir, nullptr, error, error_size) != 0)
            throw std::runtime_error(error);
        if (FILE* f = std::fopen((std::string(out_dir) + "/texture.rgb").c_str(), "wb")) {      // for comparing textures across devices
            std::fwrite(texture.rgb, 1, size_t(texture.size) * texture.size * 3, f);
            std::fclose(f);
        }
        if (report) {
            double sum = 0;
            for (int m = 0; m < fit.mode_count; ++m) sum += fit.coefficients[m] * fit.coefficients[m];
            report->view_count = count;
            report->with_depth = any_depth;
            report->with_normals = any_normals;
            report->seconds_read = seconds_read;
            report->seconds_fit = fit.seconds_fit;
            report->seconds_refine = fit.seconds_refine;
            report->seconds_texture = texture.seconds;
            report->seconds_write = since(t1);
            report->coefficient_rms = std::sqrt(sum / (fit.mode_count > 0 ? fit.mode_count : 1));
            report->texture_coverage = texture.coverage;
        }
    } catch (const std::exception& e) {
        status = fail(e.what());
    }
    avc_texture_free(&texture);
    avc_result_free(&fit);
    avc_template_free(tpl);
    return status;
}
