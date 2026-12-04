// Port of the per-person part of avatarproto/export_scn.py and of texture.iris_color.
#include "avatar_core_avatar.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "internal.h"

namespace {

using std::vector;

void write_file(const std::string& path, const void* data, size_t bytes) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) throw std::runtime_error("cannot write " + path);
    size_t done = std::fwrite(data, 1, bytes, f);
    std::fclose(f);
    if (done != bytes) throw std::runtime_error("short write: " + path);
}

double percentile(vector<double> v, double q) {          // numpy's default: linear between ranks
    std::sort(v.begin(), v.end());
    double pos = q / 100.0 * (v.size() - 1);
    size_t lo = size_t(std::floor(pos)), hi = std::min(lo + 1, v.size() - 1);
    return v[lo] + (v[hi] - v[lo]) * (pos - lo);
}

double median(vector<double> v) {
    std::sort(v.begin(), v.end());
    size_t m = v.size() / 2;
    return v.size() % 2 ? v[m] : 0.5 * (v[m - 1] + v[m]);
}

} // namespace

void avc_iris_color(const avc_texture_view* views, int view_count, float rgb[3]) {
    rgb[0] = 90.0f; rgb[1] = 65.0f; rgb[2] = 45.0f;        // a plain brown when the photo gives too little
    if (!views || view_count < 1) return;
    // The most frontal photo: the head's forward axis (-Y) points straight at the camera.
    int best = 0;
    double best_yaw = 1e9;
    for (int k = 0; k < view_count; ++k) {
        const double* R = views[k].R;
        double yaw = std::fabs(std::atan2(-R[1], R[7]));   // forward = R * (0,-1,0); yaw = atan2(fx, -fz)
        if (yaw < best_yaw) { best_yaw = yaw; best = k; }
    }
    const avc_texture_view& v = views[best];
    if (!v.landmarks || !v.pixels) return;
    const int centres[2] = {468, 473}, rings[2][4] = {{469, 470, 471, 472}, {474, 475, 476, 477}};
    vector<double> px[3];
    for (int e = 0; e < 2; ++e) {
        double cx = v.landmarks[2 * centres[e]], cy = v.landmarks[2 * centres[e] + 1], radius = 0;
        for (int i : rings[e]) radius += std::hypot(v.landmarks[2 * i] - cx, v.landmarks[2 * i + 1] - cy) / 4.0;
        int r = int(std::ceil(radius)), x0 = int(cx), y0 = int(cy);
        for (int y = std::max(y0 - r, 0); y <= std::min(y0 + r, v.height - 1); ++y)
            for (int x = std::max(x0 - r, 0); x <= std::min(x0 + r, v.width - 1); ++x) {
                double d = std::hypot(x - cx, y - cy) / std::max(radius, 1.0);
                if (!(d > 0.45 && d < 0.85)) continue;
                const unsigned char* p = v.pixels + (size_t(y) * v.width + x) * v.channels;
                for (int c = 0; c < 3; ++c) px[c].push_back(p[c]);
            }
    }
    if (px[0].size() < 20) return;
    vector<double> lum(px[0].size());
    for (size_t i = 0; i < lum.size(); ++i) lum[i] = (px[0][i] + px[1][i] + px[2][i]) / 3.0;
    double lo = percentile(lum, 20), hi = percentile(lum, 85);       // drop lashes and highlights
    vector<double> keep[3];
    for (size_t i = 0; i < lum.size(); ++i)
        if (lum[i] > lo && lum[i] < hi)
            for (int c = 0; c < 3; ++c) keep[c].push_back(px[c][i]);
    if (keep[0].empty()) return;
    for (int c = 0; c < 3; ++c) rgb[c] = float(median(keep[c]));
}

int avc_write_avatar(const avc_template* tpl, const float* points, const unsigned char* texture_rgb, int texture_size,
                     const float skin_tone[3], const float iris_rgb[3], const char* static_dir, const char* out_dir,
                     char* error, size_t error_size) {
    try {
        if (!tpl || !points || !static_dir || !out_dir) throw std::runtime_error("nothing to write");
        if (tpl->render_src_v.empty() || tpl->eye_vertices[0].empty()) throw std::runtime_error("the template pack has no drawing data (re-export it)");
        const int N = tpl->N;
        const std::string out = out_dir, shared = static_dir;

        // Smooth vertex normals of the fitted head.
        vector<double> vn(size_t(N) * 3, 0.0);
        for (size_t t = 0; t < tpl->tris.size(); t += 3) {
            const float *a = points + 3 * tpl->tris[t], *b = points + 3 * tpl->tris[t + 1], *c = points + 3 * tpl->tris[t + 2];
            double u[3] = {double(b[0]) - a[0], double(b[1]) - a[1], double(b[2]) - a[2]}, v[3] = {double(c[0]) - a[0], double(c[1]) - a[1], double(c[2]) - a[2]};
            double fn[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
            for (int k = 0; k < 3; ++k)
                for (int d = 0; d < 3; ++d) vn[3 * tpl->tris[t + k] + d] += fn[d];
        }
        // Template axes (X right, Y back, Z up) -> renderer axes (X right, Y up, Z towards the viewer).
        const size_t M = tpl->render_src_v.size();
        vector<float> pos(M * 3), nrm(M * 3);
        for (size_t i = 0; i < M; ++i) {
            int v = tpl->render_src_v[i];
            const float* p = points + 3 * v;
            const double* n = &vn[3 * size_t(v)];
            double len = std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-12);
            pos[3 * i] = p[0]; pos[3 * i + 1] = p[2]; pos[3 * i + 2] = -p[1];
            nrm[3 * i] = float(n[0] / len); nrm[3 * i + 1] = float(n[2] / len); nrm[3 * i + 2] = float(-n[1] / len);
        }
        write_file(out + "/positions.f32", pos.data(), pos.size() * sizeof(float));
        write_file(out + "/normals.f32", nrm.data(), nrm.size() * sizeof(float));

        if (texture_rgb && texture_size > 0) {
            size_t px = size_t(texture_size) * texture_size;
            vector<unsigned char> rgba(px * 4);
            for (size_t i = 0; i < px; ++i) {
                rgba[4 * i] = texture_rgb[3 * i]; rgba[4 * i + 1] = texture_rgb[3 * i + 1]; rgba[4 * i + 2] = texture_rgb[3 * i + 2];
                rgba[4 * i + 3] = 255;
            }
            write_file(out + "/M_Face.rgba", rgba.data(), rgba.size());
        }

        // Where the camera looks: between the eyes, a little below them (scene.head_center).
        double lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9}, eyes[3] = {0, 0, 0};
        for (int v : tpl->skin)
            for (int d = 0; d < 3; ++d) { lo[d] = std::min(lo[d], double(points[3 * v + d])); hi[d] = std::max(hi[d], double(points[3 * v + d])); }
        for (const auto& group : tpl->eye_vertices) {
            double c[3] = {0, 0, 0};
            for (int v : group)
                for (int d = 0; d < 3; ++d) c[d] += points[3 * v + d] / double(group.size());
            for (int d = 0; d < 3; ++d) eyes[d] += c[d] / 2.0;
        }
        double centre[3] = {eyes[0], (lo[1] + hi[1]) / 2, eyes[2] - 0.03};

        std::ifstream mesh(shared + "/mesh.txt"), parts(shared + "/parts.txt");
        if (!mesh || !parts) throw std::runtime_error("drawing data not found in " + shared);
        std::string mesh_line, line;
        std::getline(mesh, mesh_line);
        std::ostringstream job;
        job << "dir " << out << "\n" << "static " << shared << "\n" << "mesh " << mesh_line << "\n";
        // The renderer's camera line lowers the look-at point by 12 mm (filament_scene.render).
        job << "target " << centre[0] << " " << centre[2] - 0.012 << " " << -centre[1] << "\n";
        while (std::getline(parts, line)) {
            std::istringstream in(line);
            std::string name, material, kind;
            size_t offset, count;
            float color[3], roughness;
            if (!(in >> name >> material >> offset >> count >> color[0] >> color[1] >> color[2] >> roughness >> kind)) continue;
            std::string texture = "-";
            int tw = 0, th = 0;
            if (kind == "texture" && texture_rgb) {
                texture = out + "/M_Face.rgba";
                tw = th = texture_size;
            } else if (kind == "tone" || kind == "texture") {
                for (int c = 0; c < 3; ++c) color[c] = skin_tone[c] / 255.0f;
            } else if (kind == "iris") {
                for (int c = 0; c < 3; ++c) color[c] = iris_rgb[c] / 255.0f;
            }
            job << "part " << name << " " << material << " " << offset << " " << count << " " << color[0] << " " << color[1] << " "
                << color[2] << " " << roughness << " " << texture << " " << tw << " " << th << "\n";
        }
        std::string text = job.str();
        write_file(out + "/avatar.job", text.data(), text.size());
        return 0;
    } catch (const std::exception& e) {
        if (error && error_size > 0) {
            std::strncpy(error, e.what(), error_size - 1);
            error[error_size - 1] = '\0';
        }
        return 1;
    }
}
