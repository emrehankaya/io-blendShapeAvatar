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
#include "caught.h"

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

// The lids' outline in MediaPipe's landmarks, one ring per eye (texture.EYE_OUTLINES).
const int kEyeOutlines[2][16] = {{33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246},
                                 {362, 382, 381, 380, 374, 373, 390, 249, 263, 466, 388, 387, 386, 385, 384, 398}};
const double kIrisReach = 1.3;          // the iris picture reaches this many iris radii from its centre
const int kIrisRings = 26, kIrisSide = 128;

// Inside the closed outline (16 x,y pairs) and at least `margin` away from it (texture._inside_outline).
bool inside_outline(double x, double y, const double* outline, double margin) {
    bool inside = false;
    double near = 1e300;
    for (int i = 0; i < 16; ++i) {
        double ax = outline[2 * i], ay = outline[2 * i + 1], bx = outline[2 * ((i + 1) % 16)], by = outline[2 * ((i + 1) % 16) + 1];
        if ((ay > y) != (by > y) && x < ax + (y - ay) * (bx - ax) / (by == ay ? 1e-12 : by - ay)) inside = !inside;
        double along = ((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / std::max((bx - ax) * (bx - ax) + (by - ay) * (by - ay), 1e-12);
        along = std::min(std::max(along, 0.0), 1.0);
        near = std::min(near, std::hypot(x - ax - along * (bx - ax), y - ay - along * (by - ay)));
    }
    return inside && near >= margin;
}

double smoothstep(double a, double b, double x) {
    double t = std::min(std::max((x - a) / (b - a), 0.0), 1.0);
    return t * t * (3 - 2 * t);
}

struct Eyes {
    bool picture = false;
    vector<unsigned char> rgba;                         // kIrisSide x kIrisSide x 4
    double sclera[3] = {196.0, 186.0, 178.0};           // texture.SCLERA_FALLBACK
    double radius = 0;                                  // of the iris, as a share of the distance between the two iris centres
};

// texture.eye_picture and texture.paint_iris.
Eyes read_eyes(const avc_texture_view* views, int view_count) {
    Eyes out;
    if (!views || view_count < 1) return out;
    int best = 0;
    double best_yaw = 1e9;
    for (int k = 0; k < view_count; ++k) {
        const double* R = views[k].R;
        double yaw = std::fabs(std::atan2(-R[1], R[7]));
        if (yaw < best_yaw) { best_yaw = yaw; best = k; }
    }
    const avc_texture_view& v = views[best];
    if (!v.landmarks || !v.pixels) return out;
    auto P = [&](int i, int d) { return double(v.landmarks[2 * i + d]); };
    const int centres[2] = {468, 473}, rings[2][4] = {{469, 470, 471, 472}, {474, 475, 476, 477}};
    double across = std::max(std::hypot(P(473, 0) - P(468, 0), P(473, 1) - P(468, 1)), 1e-9);
    vector<double> ring_px[kIrisRings][3], white[3], skin_lum;
    double radius_sum = 0;
    for (int e = 0; e < 2; ++e) {
        double cx = P(centres[e], 0), cy = P(centres[e], 1), radius = 0;
        for (int i : rings[e]) radius += std::hypot(P(i, 0) - cx, P(i, 1) - cy) / 4.0;
        radius = std::max(radius, 1.0);
        radius_sum += radius;
        double outline[32], nearest = 1e300;                // the lids' outline whose middle is nearest this iris
        for (const auto& ring : kEyeOutlines) {
            double mx = 0, my = 0;
            for (int i : ring) { mx += P(i, 0) / 16.0; my += P(i, 1) / 16.0; }
            double d = std::hypot(mx - cx, my - cy);
            if (d < nearest) {
                nearest = d;
                for (int i = 0; i < 16; ++i) { outline[2 * i] = P(ring[i], 0); outline[2 * i + 1] = P(ring[i], 1); }
            }
        }
        int reach = int(std::ceil(2.4 * radius));
        int x0 = std::max(int(cx) - reach, 0), x1 = std::min(int(cx) + reach, v.width - 1);
        int y0 = std::max(int(cy) - reach, 0), y1 = std::min(int(cy) + reach, v.height - 1);
        if (x1 < x0 || y1 < y0) continue;
        const int w = x1 - x0 + 1, h = y1 - y0 + 1;
        vector<unsigned char> seen(size_t(w) * h, 0);
        vector<double> rho(size_t(w) * h), lum(size_t(w) * h), iris_lum;
        auto pixel = [&](int x, int y) { return v.pixels + (size_t(y) * v.width + x) * v.channels; };
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                size_t i = size_t(y - y0) * w + (x - x0);
                const unsigned char* p = pixel(x, y);
                rho[i] = std::hypot(x - cx, y - cy) / radius;
                lum[i] = (double(p[0]) + p[1] + p[2]) / 3.0;
                seen[i] = inside_outline(x, y, outline, 0.07 * radius) && std::fabs(y - cy) < 0.4 * radius;
                if (!inside_outline(x, y, outline, 0.0) && std::fabs(y - cy) > 0.9 * radius) skin_lum.push_back(lum[i]);
                if (seen[i] && rho[i] < 0.9) iris_lum.push_back(lum[i]);
            }
        if (iris_lum.size() < 12) continue;
        // Reflections of the screen and the room: far brighter than the iris they sit on.
        double glint = 1.8 * median(iris_lum) + 12.0;
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                size_t i = size_t(y - y0) * w + (x - x0);
                if (!seen[i]) continue;
                const unsigned char* p = pixel(x, y);
                for (int k = 0; k < kIrisRings; ++k) {
                    double lo = k * kIrisReach / kIrisRings, hi = (k + 1) * kIrisReach / kIrisRings;
                    if (rho[i] >= lo && rho[i] < hi && !(lum[i] > glint && rho[i] < 1.0))
                        for (int c = 0; c < 3; ++c) ring_px[k][c].push_back(p[c]);
                }
                if (rho[i] >= 1.15 && rho[i] < 2.3)
                    for (int c = 0; c < 3; ++c) white[c].push_back(p[c]);
            }
    }
    out.radius = radius_sum / 2.0 / across;
    double profile[kIrisRings][3];
    vector<int> have;
    for (int k = 0; k < kIrisRings; ++k)
        if (ring_px[k][0].size() >= 6) {
            for (int c = 0; c < 3; ++c) profile[k][c] = median(ring_px[k][c]);
            have.push_back(k);
        }
    if (int(have.size()) < kIrisRings / 2) return out;             // too little of the eyes shows in the photo
    for (int k = 0; k < kIrisRings; ++k) {                         // a ring nothing was read from takes its nearest neighbour's colour
        if (ring_px[k][0].size() >= 6) continue;
        int from = have[0];
        for (int j : have)
            if (std::abs(j - k) < std::abs(from - k)) from = j;
        for (int c = 0; c < 3; ++c) profile[k][c] = profile[from][c];
    }
    double smooth[kIrisRings][3];
    for (int k = 0; k < kIrisRings; ++k)
        for (int c = 0; c < 3; ++c)
            smooth[k][c] = k == 0 || k == kIrisRings - 1 ? profile[k][c] : 0.25 * profile[k - 1][c] + 0.5 * profile[k][c] + 0.25 * profile[k + 1][c];
    if (white[0].size() >= 30 && skin_lum.size() >= 30) {
        // The brighter part of what lies beside the iris (not lashes, not the lids' shadow), and the least coloured of that (not skin).
        vector<double> lum(white[0].size());
        for (size_t i = 0; i < lum.size(); ++i) lum[i] = (white[0][i] + white[1][i] + white[2][i]) / 3.0;
        double floor = percentile(lum, 60);
        vector<double> bright[3], chroma;
        for (size_t i = 0; i < lum.size(); ++i) {
            if (lum[i] < floor) continue;
            double hi = std::max({white[0][i], white[1][i], white[2][i]}), lo = std::min({white[0][i], white[1][i], white[2][i]});
            chroma.push_back((hi - lo) / std::max(hi, 1.0));
            for (int c = 0; c < 3; ++c) bright[c].push_back(white[c][i]);
        }
        double ceiling = percentile(chroma, 40);
        vector<double> keep[3];
        for (size_t i = 0; i < chroma.size(); ++i)
            if (chroma[i] <= ceiling)
                for (int c = 0; c < 3; ++c) keep[c].push_back(bright[c][i]);
        double s[3], mean = 0;
        for (int c = 0; c < 3; ++c) { s[c] = median(keep[c]); mean += s[c] / 3.0; }
        for (int c = 0; c < 3; ++c) s[c] = 0.5 * s[c] + 0.5 * mean;      // half of its colour is the light's and the lids'
        double around = median(skin_lum);
        double level = std::min(std::max(mean, 1.2 * around), 1.6 * around);
        for (int c = 0; c < 3; ++c) out.sclera[c] = std::min(std::max(s[c] * level / std::max(mean, 1.0), 0.0), 255.0);
    }
    // The round picture: the rings' colours, faint fibres, a pupil that is always dark, the white beyond the edge.
    out.rgba.assign(size_t(kIrisSide) * kIrisSide * 4, 255);
    for (int r = 0; r < kIrisSide; ++r)
        for (int c = 0; c < kIrisSide; ++c) {
            double x = ((c + 0.5) / kIrisSide * 2 - 1) * kIrisReach, y = ((r + 0.5) / kIrisSide * 2 - 1) * kIrisReach;
            double rho = std::hypot(x, y), phi = std::atan2(y, x);
            double at = std::min(std::max(rho / kIrisReach * kIrisRings - 0.5, 0.0), kIrisRings - 1.0);
            int lo = std::min(int(at), kIrisRings - 2);
            double f = at - lo;
            double fibres = 1 + (0.06 * std::sin(19 * phi + 4 * rho) + 0.04 * std::sin(43 * phi - 7 * rho)) * smoothstep(0.3, 0.45, rho) * (1 - smoothstep(0.85, 1.0, rho));
            double pupil = 1 - smoothstep(0.24, 0.36, rho), beyond = smoothstep(1.1, 1.25, rho);
            for (int k = 0; k < 3; ++k) {
                double col = (smooth[lo][k] * (1 - f) + smooth[lo + 1][k] * f) * fibres * (1 - 0.8 * pupil);
                col = col * (1 - beyond) + out.sclera[k] * beyond;
                out.rgba[(size_t(r) * kIrisSide + c) * 4 + k] = (unsigned char) std::min(std::max(std::nearbyint(col), 0.0), 255.0);
            }
        }
    out.picture = true;
    return out;
}

} // namespace

int avc_add_eyes(const avc_template* tpl, const float* points, const avc_texture_view* views, int view_count,
                 const char* out_dir, int* made_picture, char* error, size_t error_size) {
    try {
        if (!tpl || !points || !out_dir) throw std::runtime_error("nothing to write");
        if (tpl->eye_vertices[0].empty() || tpl->eye_vertices[1].empty()) throw std::runtime_error("the template pack has no drawing data (re-export it)");
        const std::string out = out_dir;
        Eyes eyes = read_eyes(views, view_count);
        if (made_picture) *made_picture = eyes.picture ? 1 : 0;
        // The photo gives the iris' size next to the distance between the eyes; the fitted head gives that distance in metres.
        double centre[2][3] = {{0, 0, 0}, {0, 0, 0}};
        for (int e = 0; e < 2; ++e)
            for (int v : tpl->eye_vertices[e])
                for (int d = 0; d < 3; ++d) centre[e][d] += points[3 * v + d] / double(tpl->eye_vertices[e].size());
        double apart = std::sqrt((centre[0][0] - centre[1][0]) * (centre[0][0] - centre[1][0]) + (centre[0][1] - centre[1][1]) * (centre[0][1] - centre[1][1]) +
                                 (centre[0][2] - centre[1][2]) * (centre[0][2] - centre[1][2]));
        std::ostringstream lines;
        if (eyes.picture) {
            write_file(out + "/iris.rgba", eyes.rgba.data(), eyes.rgba.size());
            lines << "iris iris.rgba " << kIrisSide << " " << eyes.radius * apart << "\n";
        }
        lines << "sclera " << eyes.sclera[0] / 255.0 << " " << eyes.sclera[1] / 255.0 << " " << eyes.sclera[2] / 255.0 << "\n";
        std::string text = lines.str();
        FILE* f = std::fopen((out + "/avatar.job").c_str(), "ab");
        if (!f) throw std::runtime_error("no avatar.job in " + out + " (write the avatar first)");
        size_t done = std::fwrite(text.data(), 1, text.size(), f);
        std::fclose(f);
        if (done != text.size()) throw std::runtime_error("short write: " + out + "/avatar.job");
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
    } catch (...) {
        const avc::Caught e;
        if (error && error_size > 0) {
            std::strncpy(error, e.what(), error_size - 1);
            error[error_size - 1] = '\0';
        }
        return 1;
    }
}
