#include "avatar_core_fixture.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "avatar_core.h"
#include "pack.h"
#include "caught.h"

int avc_run_fixture(const char* template_path, const char* fixture_path, int use_depth, int repeat,
                    const char* output_path, avc_fixture_timing* timing, char* error, size_t error_size) {
    auto fail = [&](const std::string& message) {
        if (error && error_size > 0) {
            std::strncpy(error, message.c_str(), error_size - 1);
            error[error_size - 1] = '\0';
        }
        return 1;
    };
    auto start = std::chrono::steady_clock::now();
    avc_template* tpl = avc_template_load(template_path, error, error_size);
    if (!tpl) return 1;
    double load_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    int status = 0;
    try {
        avc::Pack in = avc::read_pack(fixture_path);
        int count = in.at("view_count").i32()[0];
        std::vector<avc_view> views(count);
        for (int i = 0; i < count; ++i) {
            std::string p = "v" + std::to_string(i) + "_";
            avc_view v = {};
            v.width = in.at(p + "size").i32()[0];
            v.height = in.at(p + "size").i32()[1];
            const float* K = in.at(p + "K").f32();
            v.fx = K[0]; v.fy = K[1]; v.cx = K[2]; v.cy = K[3];
            v.landmarks = in.at(p + "landmarks").f32();
            v.n_scale = 1;
            auto normals = in.find(p + "normals");          // absent when the capture had no normal model
            if (normals != in.end()) {
                v.normals = normals->second.f32();
                v.nh = int(normals->second.shape[0]);
                v.nw = int(normals->second.shape[1]);
                auto mask = in.find(p + "normal_mask");
                if (mask != in.end()) v.normal_mask = mask->second.f32();
            }
            auto rect = in.find(p + "normal_rect"); // the normal map may cover only the face
            if (rect != in.end()) {
                v.n_origin_x = rect->second.f32()[0];
                v.n_origin_y = rect->second.f32()[1];
                v.n_scale = rect->second.f32()[2];
            }
            if (use_depth && in.count(p + "depth")) {
                const avc::Array& d = in.at(p + "depth");
                const float* DK = in.at(p + "depth_K").f32();
                v.depth = d.f32();
                v.dh = int(d.shape[0]);
                v.dw = int(d.shape[1]);
                v.dfx = DK[0]; v.dfy = DK[1]; v.dcx = DK[2]; v.dcy = DK[3];
            }
            views[i] = v;
        }
        avc_options opt = avc_default_options();
        avc_result res = {};
        double best_fit = 1e9, best_refine = 1e9;
        for (int k = 0; k < std::max(repeat, 1) && status == 0; ++k) {
            avc_result_free(&res);
            status = avc_fit(tpl, views.data(), count, &opt, &res, error, error_size);
            if (status == 0) {
                best_fit = std::min(best_fit, res.seconds_fit);
                best_refine = std::min(best_refine, res.seconds_refine);
            }
        }
        if (status == 0) {
            double sum = 0;
            for (int m = 0; m < res.mode_count; ++m) sum += res.coefficients[m] * res.coefficients[m];
            if (timing) {
                timing->seconds_load_template = load_seconds;
                timing->seconds_fit = best_fit;
                timing->seconds_refine = best_refine;
                timing->vertex_count = res.vertex_count;
                timing->view_count = count;
                timing->coefficient_rms = std::sqrt(sum / std::max(res.mode_count, 1));
            }
            if (output_path) {
                std::vector<float> coeff(res.coefficients, res.coefficients + res.mode_count);
                std::vector<float> R(res.rotations, res.rotations + 9 * count), t(res.translations, res.translations + 3 * count);
                float seconds[2] = {float(best_fit), float(best_refine)};
                avc::Pack out;
                out["coefficients"] = avc::make_f32({uint32_t(res.mode_count)}, coeff.data());
                out["points_basis"] = avc::make_f32({uint32_t(res.vertex_count), 3}, res.points_basis);
                out["points"] = avc::make_f32({uint32_t(res.vertex_count), 3}, res.points);
                out["R"] = avc::make_f32({uint32_t(count), 3, 3}, R.data());
                out["t"] = avc::make_f32({uint32_t(count), 3}, t.data());
                out["seconds"] = avc::make_f32({2}, seconds);
                avc::write_pack(output_path, out);
            }
        }
        avc_result_free(&res);
    } catch (...) {
        const avc::Caught e;
        status = fail(e.what());
    }
    avc_template_free(tpl);
    return status;
}

int avc_save_capture(const char* path, const avc_view* views, int view_count, const avc_result* result,
                     char* error, size_t error_size) {
    try {
        avc::Pack out;
        avc::Array count;
        count.type = 1;
        count.shape = {1};
        count.data.resize(4);
        int32_t n = view_count;
        std::memcpy(count.data.data(), &n, 4);
        out["view_count"] = count;
        for (int i = 0; i < view_count; ++i) {
            const avc_view& v = views[i];
            std::string p = "v" + std::to_string(i) + "_";
            avc::Array size;
            size.type = 1;
            size.shape = {2};
            size.data.resize(8);
            int32_t wh[2] = {v.width, v.height};
            std::memcpy(size.data.data(), wh, 8);
            out[p + "size"] = size;
            float K[4] = {float(v.fx), float(v.fy), float(v.cx), float(v.cy)};
            out[p + "K"] = avc::make_f32({4}, K);
            out[p + "landmarks"] = avc::make_f32({AVC_LANDMARKS, 2}, v.landmarks);
            if (v.normals) {
                out[p + "normals"] = avc::make_f32({uint32_t(v.nh), uint32_t(v.nw), 3}, v.normals);
                float rect[3] = {float(v.n_origin_x), float(v.n_origin_y), float(v.n_scale)};
                out[p + "normal_rect"] = avc::make_f32({3}, rect);
                if (v.normal_mask) out[p + "normal_mask"] = avc::make_f32({uint32_t(v.nh), uint32_t(v.nw)}, v.normal_mask);
            }
            if (v.depth) {
                out[p + "depth"] = avc::make_f32({uint32_t(v.dh), uint32_t(v.dw)}, v.depth);
                float DK[4] = {float(v.dfx), float(v.dfy), float(v.dcx), float(v.dcy)};
                out[p + "depth_K"] = avc::make_f32({4}, DK);
            }
        }
        if (result && result->points) {
            std::vector<float> coeff(result->coefficients, result->coefficients + result->mode_count);
            std::vector<float> R(result->rotations, result->rotations + 9 * result->view_count);
            std::vector<float> t(result->translations, result->translations + 3 * result->view_count);
            out["coefficients"] = avc::make_f32({uint32_t(result->mode_count)}, coeff.data());
            out["points_basis"] = avc::make_f32({uint32_t(result->vertex_count), 3}, result->points_basis);
            out["points"] = avc::make_f32({uint32_t(result->vertex_count), 3}, result->points);
            out["R"] = avc::make_f32({uint32_t(result->view_count), 3, 3}, R.data());
            out["t"] = avc::make_f32({uint32_t(result->view_count), 3}, t.data());
        }
        avc::write_pack(path, out);
        return 0;
    } catch (...) {
        const avc::Caught e;
        if (error && error_size > 0) {
            std::strncpy(error, e.what(), error_size - 1);
            error[error_size - 1] = '\0';
        }
        return 1;
    }
}
