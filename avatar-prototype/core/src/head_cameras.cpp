// See avatar_core_scan.h, avc_scan_find_cameras.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <thread>
#include <vector>

#include "avatar_core_scan.h"
#include "internal.h"
#include "caught.h"

namespace {
double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void spread(int count, int threads, const std::function<void(int)>& work) {
    std::atomic<int> next{0};
    auto run = [&] { for (int i; (i = next++) < count;) work(i); };
    std::vector<std::thread> pool;
    for (int k = 1; k < std::min(threads, count); ++k) pool.emplace_back(run);
    run();
    for (auto& t : pool) t.join();
}

struct D3 { double x = 0, y = 0, z = 0; };
inline D3 operator+(D3 a, D3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline D3 operator-(D3 a, D3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline D3 operator*(D3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(D3 a, D3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline D3 cross(D3 a, D3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline D3 unit(D3 a) { const double n = std::sqrt(dot(a, a)); return n > 1e-20 ? a * (1 / n) : D3{0, 0, 1}; }

struct Lens { double f, cx, cy, k1; };
struct Cam {
    double R[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, t[3] = {0, 0, 1};
    bool ok = false;
    D3 to(D3 p) const { return {R[0] * p.x + R[1] * p.y + R[2] * p.z + t[0], R[3] * p.x + R[4] * p.y + R[5] * p.z + t[1], R[6] * p.x + R[7] * p.y + R[8] * p.z + t[2]}; }
    D3 turn(D3 p) const { return {R[0] * p.x + R[1] * p.y + R[2] * p.z, R[3] * p.x + R[4] * p.y + R[5] * p.z, R[6] * p.x + R[7] * p.y + R[8] * p.z}; }
    D3 centre() const { return {-(R[0] * t[0] + R[3] * t[1] + R[6] * t[2]), -(R[1] * t[0] + R[4] * t[1] + R[7] * t[2]), -(R[2] * t[0] + R[5] * t[1] + R[8] * t[2])}; }
    // A small turn w and shift v in the camera's own axes.
    void step(const double* w, const double* v) {
        const double a = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
        const double s = a > 1e-12 ? std::sin(a) / a : 1, c = a > 1e-12 ? (1 - std::cos(a)) / (a * a) : 0.5;
        const double K[9] = {0, -w[2], w[1], w[2], 0, -w[0], -w[1], w[0], 0};
        double E[9];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                double kk = 0;
                for (int q = 0; q < 3; ++q) kk += K[3 * i + q] * K[3 * q + j];
                E[3 * i + j] = (i == j) + s * K[3 * i + j] + c * kk;
            }
        double R2[9], t2[3];
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) R2[3 * i + j] = E[3 * i] * R[j] + E[3 * i + 1] * R[3 + j] + E[3 * i + 2] * R[6 + j];
            t2[i] = E[3 * i] * t[0] + E[3 * i + 1] * t[1] + E[3 * i + 2] * t[2] + v[i];
        }
        std::copy(R2, R2 + 9, R); std::copy(t2, t2 + 3, t);
    }
};

bool project(const Lens& l, D3 q, double& u, double& v) {
    if (q.z <= 1e-6) return false;
    const double x = q.x / q.z, y = q.y / q.z, d = 1 + l.k1 * (x * x + y * y);
    u = l.f * x * d + l.cx; v = l.f * y * d + l.cy;
    return true;
}

// Solves A x = b for a symmetric positive A (n x n), in place (Cholesky). False when it is not.
bool cholesky(std::vector<double>& A, std::vector<double>& b, int n) {
    for (int j = 0; j < n; ++j) {
        double d = A[size_t(j) * n + j];
        for (int k = 0; k < j; ++k) d -= A[size_t(j) * n + k] * A[size_t(j) * n + k];
        if (!(d > 0)) return false;
        d = std::sqrt(d);
        A[size_t(j) * n + j] = d;
        for (int i = j + 1; i < n; ++i) {
            double s = A[size_t(i) * n + j];
            const double *a = &A[size_t(i) * n], *c = &A[size_t(j) * n];
            for (int k = 0; k < j; ++k) s -= a[k] * c[k];
            A[size_t(i) * n + j] = s / d;
        }
    }
    for (int i = 0; i < n; ++i) { for (int k = 0; k < i; ++k) b[i] -= A[size_t(i) * n + k] * b[k]; b[i] /= A[size_t(i) * n + i]; }
    for (int i = n - 1; i >= 0; --i) { for (int k = i + 1; k < n; ++k) b[i] -= A[size_t(k) * n + i] * b[k]; b[i] /= A[size_t(i) * n + i]; }
    return true;
}

// How the picture's place changes with the camera (turn, shift), the point and the lens; r: seen minus given.
struct Slope { double r[2], C[2][6], X[2][3], L[2][4]; };
bool slope(const Lens& l, const Cam& c, D3 p, double u, double v, Slope& s) {
    const D3 q = c.to(p);
    if (q.z <= 1e-6) return false;
    const double iz = 1 / q.z, x = q.x * iz, y = q.y * iz, r2 = x * x + y * y, d = 1 + l.k1 * r2;
    s.r[0] = l.f * x * d + l.cx - u; s.r[1] = l.f * y * d + l.cy - v;
    // d(u, v) / d(x, y)
    const double a = l.f * (d + 2 * l.k1 * x * x), b = l.f * 2 * l.k1 * x * y, e = l.f * (d + 2 * l.k1 * y * y);
    const double J[2][3] = {{a * iz, b * iz, -(a * x + b * y) * iz}, {b * iz, e * iz, -(b * x + e * y) * iz}};
    for (int i = 0; i < 2; ++i) {
        // the turn: d q = w x q
        s.C[i][0] = J[i][2] * q.y - J[i][1] * q.z; s.C[i][1] = J[i][0] * q.z - J[i][2] * q.x; s.C[i][2] = J[i][1] * q.x - J[i][0] * q.y;
        for (int j = 0; j < 3; ++j) { s.C[i][3 + j] = J[i][j]; s.X[i][j] = J[i][0] * c.R[j] + J[i][1] * c.R[3 + j] + J[i][2] * c.R[6 + j]; }
    }
    s.L[0][0] = x * d; s.L[0][1] = 1; s.L[0][2] = 0; s.L[0][3] = l.f * x * r2;
    s.L[1][0] = y * d; s.L[1][1] = 0; s.L[1][2] = 1; s.L[1][3] = l.f * y * r2;
    return true;
}

// ---- pictures

// The grey of a part of a picture; places are the whole picture's.
struct Grey {
    int x0 = 0, y0 = 0, w = 0, h = 0;           // the part
    std::vector<float> g;
    bool holds(double left, double top, double right, double bottom) const { return left >= x0 && top >= y0 && right < x0 + w - 1 && bottom < y0 + h - 1; }
    float at(double x, double y) const {        // no check: the caller keeps inside
        const int i = int(x), j = int(y);
        const float a = float(x - i), b = float(y - j);
        const float* p = &g[size_t(j - y0) * w + (i - x0)];
        return (1 - b) * ((1 - a) * p[0] + a * p[1]) + b * ((1 - a) * p[w] + a * p[w + 1]);
    }
};
// The part of a frame that is there, in full: its bytes are the caller's. The grey is made of it where it is wanted: of all
// the frames at once, in floating point, it took half a gigabyte.
struct Held {
    const unsigned char* rgb;
    int x0, y0, w, h;
    explicit Held(const avc_scan_frame& f) : rgb(f.rgb), x0(f.held_width ? f.x : 0), y0(f.held_width ? f.y : 0), w(f.held_width ? f.held_width : f.width), h(f.held_width ? f.held_height : f.height) {}
    float grey(int x, int y) const {
        const unsigned char* p = rgb + (size_t(y - y0) * w + (x - x0)) * 3;
        return 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2];
    }
    bool holds(double left, double top, double right, double bottom) const { return left >= x0 && top >= y0 && right < x0 + w - 1 && bottom < y0 + h - 1; }
    // Full size, just round some places (they have to be held).
    void window(double left, double top, double right, double bottom, Grey& out) const {
        out.x0 = int(left); out.y0 = int(top); out.w = int(right) + 2 - out.x0; out.h = int(bottom) + 2 - out.y0;
        out.g.resize(size_t(out.w) * out.h);
        for (int y = 0; y < out.h; ++y) for (int x = 0; x < out.w; ++x) out.g[size_t(y) * out.w + x] = grey(x + out.x0, y + out.y0);
    }
    Grey half() const {                         // x0 and y0 are even
        Grey b;
        b.x0 = x0 / 2; b.y0 = y0 / 2; b.w = w / 2; b.h = h / 2;
        b.g.resize(size_t(b.w) * b.h);
        for (int y = 0; y < b.h; ++y) for (int x = 0; x < b.w; ++x) {
            const int u = x0 + 2 * x, v = y0 + 2 * y;
            const float p[4] = {grey(u, v), grey(u + 1, v), grey(u, v + 1), grey(u + 1, v + 1)};
            b.g[size_t(y) * b.w + x] = 0.25f * (p[0] + p[1] + p[2] + p[3]);
        }
        return b;
    }
};
// A place in the frame's pixels in a smaller picture's.
inline double small(double v, double s) { return (v + 0.5) * s - 0.5; }

struct Seen { int point, frame; double u, v; };
struct Patch { D3 p, p0, n; int from; double u, v; };     // where on the head, which way it faces, the frame it was picked in and where there
} // namespace

extern "C" void avc_scan_cameras_free(avc_scan_cameras* c) {
    if (!c) return;
    std::free(c->rotations); std::free(c->translations); std::free(c->placed); std::free(c->points);
    *c = {};
}

extern "C" int avc_scan_find_cameras(const avc_template* tpl, const avc_scan_frame* frames, int count, double focal, int threads,
                                     avc_scan_cameras* out, char* error, size_t errorSize) {
    avc_result fit = {};
    try {
        *out = {};
        const double began = now();
        if (count < 5) throw std::runtime_error("too few frames");
        if (threads <= 0) threads = std::max(1u, std::thread::hardware_concurrency());
        const int W = frames[0].width, H = frames[0].height;
        for (int k = 0; k < count; ++k) if (frames[k].width != W || frames[k].height != H) throw std::runtime_error("frames of different sizes");
        const bool known = focal > 0;
        Lens lens = {known ? focal : 0.92 * std::max(W, H), W / 2.0 - 0.5, H / 2.0 - 0.5, 0};

        // 1. The head's shape from the frames in which the face looks at the camera.
        std::vector<std::pair<double, int>> order;
        for (int k = 0; k < count; ++k) {
            auto at = [&](int i) { return D3{frames[k].landmarks[2 * i], frames[k].landmarks[2 * i + 1], 0}; };
            const D3 nose = at(1), l = at(234), r = at(454);
            const double a = std::sqrt(dot(nose - l, nose - l)), b = std::sqrt(dot(nose - r, nose - r));
            order.push_back({std::fabs(a - b) / (a + b), k});
        }
        std::sort(order.begin(), order.end());
        std::vector<avc_view> views;
        const int shapes = std::min(count, 14);
        for (int i = 0; i < shapes; ++i) {
            const int k = order[size_t(i) * std::min<size_t>(count - 1, size_t(count * 0.6)) / std::max(1, shapes - 1)].second;
            avc_view v = {};
            v.width = W; v.height = H; v.fx = v.fy = lens.f; v.cx = lens.cx; v.cy = lens.cy; v.landmarks = frames[k].landmarks; v.n_scale = 1;
            views.push_back(v);
        }
        avc_options options = avc_default_options();
        char why[256] = "";
        if (avc_fit(tpl, views.data(), int(views.size()), &options, &fit, why, sizeof(why)) != 0) throw std::runtime_error(why);
        std::vector<double> head(fit.points, fit.points + size_t(fit.vertex_count) * 3);
        std::vector<double> marks;
        tpl->landmark_positions(head.data(), marks);
        const int N = tpl->N;
        std::vector<D3> V(N), VN(N);
        for (int i = 0; i < N; ++i) V[i] = {head[3 * i], head[3 * i + 1], head[3 * i + 2]};
        std::vector<int> skin;                                              // triangles
        for (int t : tpl->skin_tris) skin.push_back(t);
        for (int t : skin) {
            const int* c = &tpl->tris[3 * size_t(t)];
            const D3 g = cross(V[c[1]] - V[c[0]], V[c[2]] - V[c[0]]);
            for (int j = 0; j < 3; ++j) VN[c[j]] = VN[c[j]] + g;
        }
        for (D3& n : VN) n = unit(n);
        std::vector<D3> markN(AVC_LANDMARKS);
        for (int l = 0; l < AVC_LANDMARKS; ++l) for (int j = 0; j < 3; ++j) markN[l] = markN[l] + VN[tpl->tris[3 * size_t(tpl->btri[l]) + j]] * tpl->bary[3 * size_t(l) + j];

        // 2. A camera for every frame, from its landmarks and that head.
        std::vector<Cam> cams(count);
        spread(count, threads, [&](int k) {
            Cam best;
            double least = 1e30;
            for (int tryout = 0; tryout < fit.view_count; tryout += 3) {     // from a few of the fit's own cameras
                Cam c;
                std::copy(fit.rotations + 9 * tryout, fit.rotations + 9 * tryout + 9, c.R);
                std::copy(fit.translations + 3 * tryout, fit.translations + 3 * tryout + 3, c.t);
                double cost = 0;
                for (int round = 0; round < 25; ++round) {
                    std::vector<double> A(36, 0.0), b(6, 0.0);
                    cost = 0;
                    double weights = 0;
                    const D3 eye = c.centre();
                    for (int l = 0; l < AVC_LANDMARKS; ++l) {
                        if (!tpl->valid[l]) continue;
                        const D3 p = {marks[3 * l], marks[3 * l + 1], marks[3 * l + 2]};
                        const double facing = dot(unit(markN[l]), unit(eye - p));
                        double w = round < 6 ? 1.0 : std::clamp(facing * 2.5, 0.0, 1.0);
                        Slope s;
                        if (!slope(lens, c, p, frames[k].landmarks[2 * l], frames[k].landmarks[2 * l + 1], s)) continue;
                        const double e = std::sqrt(s.r[0] * s.r[0] + s.r[1] * s.r[1]), soft = 0.006 * H;
                        w *= 1 / (1 + e * e / (soft * soft) * (round < 6 ? 0.02 : 1));
                        cost += w * e; weights += w;
                        for (int q = 0; q < 2; ++q) for (int i = 0; i < 6; ++i) { b[i] -= w * s.C[q][i] * s.r[q]; for (int j = 0; j < 6; ++j) A[6 * i + j] += w * s.C[q][i] * s.C[q][j]; }
                    }
                    for (int i = 0; i < 6; ++i) A[7 * i] *= 1.0001;
                    cost = weights > 5 ? cost / weights : 1e30;
                    if (!cholesky(A, b, 6)) { cost = 1e30; break; }
                    const double turn = std::sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
                    if (turn > 0.5) for (double& x : b) x *= 0.5 / turn;
                    c.step(b.data(), b.data() + 3);
                }
                if (cost < least) { least = cost; best = c; }
            }
            best.ok = least < 0.02 * H;
            cams[k] = best;
        });

        const std::vector<Held> held(frames, frames + count);
        std::vector<Grey> halves(count);
        spread(count, threads, [&](int k) { halves[k] = held[k].half(); });

        // Which of the skin's triangles each pixel of a frame shows, on a coarse picture (every 4th pixel).
        const int S = 4, sw = W / S, sh = H / S;
        auto drawn = [&](const Cam& c, std::vector<float>& depth, std::vector<int>& which) {
            depth.assign(size_t(sw) * sh, 1e30f); which.assign(depth.size(), -1);
            std::vector<D3> q(N);
            std::vector<double> u(N), v(N);
            for (int i = 0; i < N; ++i) { q[i] = c.to(V[i]); if (!project(lens, q[i], u[i], v[i])) q[i].z = -1; u[i] = small(u[i], 1.0 / S); v[i] = small(v[i], 1.0 / S); }
            for (int t : tpl->draw_tris) {
                const int* c3 = &tpl->tris[3 * size_t(t)];
                const int a = c3[0], b = c3[1], d = c3[2];
                if (q[a].z <= 0 || q[b].z <= 0 || q[d].z <= 0) continue;
                const double area = (u[b] - u[a]) * (v[d] - v[a]) - (u[d] - u[a]) * (v[b] - v[a]);
                if (std::fabs(area) < 1e-9) continue;
                const int x0 = std::max(0, int(std::ceil(std::min({u[a], u[b], u[d]})))), x1 = std::min(sw - 1, int(std::max({u[a], u[b], u[d]})));
                const int y0 = std::max(0, int(std::ceil(std::min({v[a], v[b], v[d]})))), y1 = std::min(sh - 1, int(std::max({v[a], v[b], v[d]})));
                for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
                    const double wb = ((x - u[a]) * (v[d] - v[a]) - (u[d] - u[a]) * (y - v[a])) / area, wd = ((u[b] - u[a]) * (y - v[a]) - (x - u[a]) * (v[b] - v[a])) / area, wa = 1 - wb - wd;
                    if (wa < 0 || wb < 0 || wd < 0) continue;
                    const float z = float(1 / (wa / q[a].z + wb / q[b].z + wd / q[d].z));
                    float& at = depth[size_t(y) * sw + x];
                    if (z < at) { at = z; which[size_t(y) * sw + x] = t; }
                }
            }
        };
        std::vector<char> isSkin(tpl->tris.size() / 3, 0);
        for (int t : skin) isSkin[t] = 1;
        // Not the eyes, which look about, nor the lips, which part.
        std::vector<char> restless(N, 0);
        auto mark = [&](int l) { return D3{marks[3 * l], marks[3 * l + 1], marks[3 * l + 2]}; };
        const std::pair<D3, double> away[3] = {{(mark(33) + mark(133)) * 0.5, 0.021}, {(mark(362) + mark(263)) * 0.5, 0.021}, {(mark(13) + mark(14)) * 0.5, 0.012}};
        for (int i = 0; i < N; ++i) for (auto& [c, r] : away) if (dot(V[i] - c, V[i] - c) < r * r) restless[i] = 1;

        // 3. Patches: the corners of the skin's own detail, some in every frame.
        std::vector<std::vector<float>> depths(count);
        std::vector<std::vector<Patch>> found(count);
        spread(count, threads, [&](int k) {
            if (!cams[k].ok) return;
            std::vector<int> which;
            drawn(cams[k], depths[k], which);
            const Grey& g = halves[k];
            const int gw = W / 2, gh = H / 2;
            struct Corner { float s; int x, y; };
            std::vector<Corner> cells;
            const int cell = 14;                                           // one of these at most in every 28 x 28 pixels of the frame
            for (int cy = 0; cy + cell <= gh; cy += cell) for (int cx = 0; cx + cell <= gw; cx += cell) {
                Corner best = {0, 0, 0};
                for (int y = std::max(cy, 6); y < std::min(cy + cell, gh - 6); y += 1) for (int x = std::max(cx, 6); x < std::min(cx + cell, gw - 6); x += 1) {
                    const int sx = std::min(x * 2 / S, sw - 1), sy = std::min(y * 2 / S, sh - 1);
                    const int t = which[size_t(sy) * sw + sx];
                    if (t < 0 || !isSkin[t] || !(frames[k].mask[frames[k].mask_half ? size_t(y) * gw + x : size_t(2 * y) * W + 2 * x] > 127) || !g.holds(x - 4, y - 4, x + 4, y + 4)) continue;
                    double a = 0, b = 0, c = 0;
                    for (int j = -3; j <= 3; ++j) for (int i = -3; i <= 3; ++i) {
                        const size_t o = size_t(y + j - g.y0) * g.w + (x + i - g.x0);
                        const double gx = g.g[o + 1] - g.g[o - 1], gy = g.g[o + g.w] - g.g[o - g.w];
                        a += gx * gx; b += gx * gy; c += gy * gy;
                    }
                    const float s = float((a + c) / 2 - std::sqrt((a - c) * (a - c) / 4 + b * b));
                    if (s > best.s) best = {s, x, y};
                }
                if (best.s > 250) cells.push_back(best);
            }
            std::sort(cells.begin(), cells.end(), [](auto& a, auto& b) { return a.s > b.s; });
            const D3 eye = cams[k].centre();
            for (auto& c : cells) {
                if (found[k].size() >= 110) break;
                const double u = 2 * c.x + 0.5, v = 2 * c.y + 0.5;
                const int t = which[size_t(std::min(c.y * 2 / S, sh - 1)) * sw + std::min(c.x * 2 / S, sw - 1)];
                const int* q = &tpl->tris[3 * size_t(t)];
                if (restless[q[0]] || restless[q[1]] || restless[q[2]]) continue;
                // The place on the triangle's plane that the pixel shows.
                const double x = (u - lens.cx) / lens.f, y = (v - lens.cy) / lens.f;
                const double* R = cams[k].R;
                const D3 ray = {R[0] * x + R[3] * y + R[6], R[1] * x + R[4] * y + R[7], R[2] * x + R[5] * y + R[8]};
                const D3 flat = unit(cross(V[q[1]] - V[q[0]], V[q[2]] - V[q[0]]));
                const double down = dot(flat, ray);
                if (std::fabs(down) < 1e-6) continue;
                const D3 p = eye + ray * (dot(flat, V[q[0]] - eye) / down);
                const D3 n = unit(VN[q[0]] + VN[q[1]] + VN[q[2]]);
                if (dot(n, unit(eye - p)) < 0.45) continue;
                found[k].push_back({p, p, n, k, u, v});
            }
        });
        std::vector<Patch> patches;
        for (auto& f : found) patches.insert(patches.end(), f.begin(), f.end());
        if (patches.size() < 200) throw std::runtime_error("too little detail on the skin to follow");

        // 4. Look for them in the other frames, solve for everything, and again with a smaller search.
        std::vector<Seen> seen;
        double median = 0;
        struct Round { int level, reach; double like; };
        const std::vector<Cam> guessed = cams;
        // From half the size on, looking far at first. (The first round used to be at a quarter: there a shadow or a patch of beard
        // is as like the next one as itself, and where the face moved the cameras were pulled astray. Against Object
        // Capture's cameras in five videos: README, "3B model telefonda".)
        for (const Round& round : {Round{1, 16, 0.80}, Round{1, 6, 0.80}, Round{1, 3, 0.82}, Round{0, 3, 0.80}}) {
            // A frame that was lost gets another chance: where its landmarks put it, set right as they had to be set right for the
            // placed frame that sees the head from nearest to there. (The landmarks are off alike in frames that are alike.)
            if (round.level > 0) for (int k = 0; k < count; ++k) {
                if (cams[k].ok || !guessed[k].ok) continue;
                int near = -1;
                double most = 0.85;
                for (int j = 0; j < count; ++j) {
                    if (!cams[j].ok) continue;
                    const double like = dot(unit(guessed[j].centre()), unit(guessed[k].centre()));
                    if (like > most) { most = like; near = j; }
                }
                if (near < 0) continue;
                // guessed_k o (guessed_near^-1 o cams_near)
                const Cam &a = guessed[k], &g = guessed[near], &c = cams[near];
                double D[9], d[3];
                for (int x = 0; x < 3; ++x) {
                    for (int y = 0; y < 3; ++y) { D[3 * x + y] = 0; for (int q = 0; q < 3; ++q) D[3 * x + y] += g.R[3 * q + x] * c.R[3 * q + y]; }
                    d[x] = 0;
                    for (int q = 0; q < 3; ++q) d[x] += g.R[3 * q + x] * (c.t[q] - g.t[q]);
                }
                for (int x = 0; x < 3; ++x) {
                    for (int y = 0; y < 3; ++y) { cams[k].R[3 * x + y] = 0; for (int q = 0; q < 3; ++q) cams[k].R[3 * x + y] += a.R[3 * x + q] * D[3 * q + y]; }
                    cams[k].t[x] = a.t[x];
                    for (int q = 0; q < 3; ++q) cams[k].t[x] += a.R[3 * x + q] * d[q];
                }
                cams[k].ok = true;
            }
            std::vector<std::vector<Seen>> lists(patches.size());
            const bool full = round.level == 0;
            const double s = full ? 1 : 0.5;
            const int gw = full ? W : W / 2, gh = full ? H : H / 2;
            spread(int(patches.size()), threads, [&](int i) {
                const Patch& a = patches[i];
                const Cam& ca = cams[a.from];
                if (!ca.ok) return;
                const D3 qa = ca.to(a.p), na = ca.turn(a.n);
                const double plane = dot(na, qa);
                if (std::fabs(plane) < 1e-9) return;
                const int half = 7, side = 8;                               // 8 x 8 samples, two pixels apart
                float ref[side * side];
                D3 place[side * side];
                double au = small(a.u, s), av = small(a.v, s);
                if (au < half + 2 || av < half + 2 || au > gw - half - 3 || av > gh - half - 3) return;
                Grey near_a, near_b;
                const double reach_a = half + 1;
                if (full ? !held[a.from].holds(au - reach_a, av - reach_a, au + reach_a, av + reach_a) : !halves[a.from].holds(au - reach_a, av - reach_a, au + reach_a, av + reach_a)) return;
                if (full) held[a.from].window(au - reach_a, av - reach_a, au + reach_a, av + reach_a, near_a);
                const Grey& ga = full ? near_a : halves[a.from];
                float mean = 0;
                for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
                    const double u = au - half + 2 * x, v = av - half + 2 * y;
                    ref[y * side + x] = ga.at(u, v);
                    mean += ref[y * side + x];
                    const D3 ray = {((u + 0.5) / s - 0.5 - lens.cx) / lens.f, ((v + 0.5) / s - 0.5 - lens.cy) / lens.f, 1};
                    const D3 q = ray * (plane / dot(na, ray));
                    const double* R = ca.R;
                    const D3 d = {q.x - ca.t[0], q.y - ca.t[1], q.z - ca.t[2]};
                    place[y * side + x] = {R[0] * d.x + R[3] * d.y + R[6] * d.z, R[1] * d.x + R[4] * d.y + R[7] * d.z, R[2] * d.x + R[5] * d.y + R[8] * d.z};
                }
                mean /= side * side;
                float power = 0;
                for (float& r : ref) { r -= mean; power += r * r; }
                if (power < side * side * 3.0f) return;
                lists[i].push_back({i, a.from, a.u, a.v});
                const D3 va = unit(ca.centre() - a.p);
                for (int k = 0; k < count; ++k) {
                    if (k == a.from || !cams[k].ok) continue;
                    const D3 vb = unit(cams[k].centre() - a.p);
                    if (dot(vb, a.n) < 0.4 || dot(va, vb) < 0.80) continue;                                 // seen aslant, or from too far round
                    double u0, v0;
                    const D3 qb = cams[k].to(a.p);
                    if (!project(lens, qb, u0, v0)) continue;
                    const int zx = int(u0 / S), zy = int(v0 / S);
                    if (zx < 0 || zy < 0 || zx >= sw || zy >= sh || depths[k][size_t(zy) * sw + zx] < qb.z - 0.012) continue;      // behind the nose, say
                    double x[side * side], y[side * side], x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
                    bool fine = true;
                    for (int j = 0; j < side * side && fine; ++j) {
                        fine = project(lens, cams[k].to(place[j]), x[j], y[j]);
                        x[j] = small(x[j], s); y[j] = small(y[j], s);
                        x0 = std::min(x0, x[j]); x1 = std::max(x1, x[j]); y0 = std::min(y0, y[j]); y1 = std::max(y1, y[j]);
                    }
                    const int r = round.reach;
                    if (!fine || x0 < r + 2 || y0 < r + 2 || x1 > gw - r - 3 || y1 > gh - r - 3) continue;
                    if (full ? !held[k].holds(x0 - r, y0 - r, x1 + r, y1 + r) : !halves[k].holds(x0 - r, y0 - r, x1 + r, y1 + r)) continue;     // off the head by far
                    if (full) held[k].window(x0 - r, y0 - r, x1 + r, y1 + r, near_b);
                    const Grey& gb = full ? near_b : halves[k];
                    const int row = 2 * r + 1;
                    float score[33 * 33], sums[33 * 33] = {}, squares[33 * 33] = {}, boths[33 * 33] = {};
                    static_assert(2 * 16 + 1 == 33);                                                        // (the widest search above)
                    float best = -1;
                    int bx = 0, by = 0;
                    // Every place, also in the wide first round: every other one and then those about the best took half the time,
                    // but missed rivals of the best, and in the hardest of five videos the cameras came out twice as far off.
                    // They are whole pixels apart, so each sample lies between its four pixels in the same way at all of them: sample by
                    // sample over all places, instead of place by place, the processor takes several at once. (Less the first patch's mean:
                    // the squares of bright pixels are so large that what a faint patch shows was lost in their rounding.)
                    for (int j = 0; j < side * side; ++j) {
                        const int i0 = int(x[j]), j0 = int(y[j]);
                        const float a = float(x[j] - i0), b = float(y[j] - j0), w00 = (1 - b) * (1 - a), w01 = (1 - b) * a, w10 = b * (1 - a), w11 = b * a, t = ref[j];
                        for (int q = 0; q < row; ++q) {
                            const float *p = &gb.g[size_t(j0 - r + q - gb.y0) * gb.w + (i0 - r - gb.x0)], *under = p + gb.w;
                            float *m = sums + q * row, *sq = squares + q * row, *both = boths + q * row;
                            for (int o = 0; o < row; ++o) {
                                const float g = w00 * p[o] + w01 * p[o + 1] + w10 * under[o] + w11 * under[o + 1] - mean;
                                m[o] += g; sq[o] += g * g; both[o] += g * t;
                            }
                        }
                    }
                    for (int oy = -r; oy <= r; ++oy) for (int ox = -r; ox <= r; ++ox) {
                        const int o = (oy + r) * row + ox + r;
                        const float m = sums[o], sq = squares[o], both = boths[o];
                        const float var = sq - m * m / (side * side);
                        const float like = var > 1 ? both / std::sqrt(var * power) : -1;
                        score[o] = like;
                        if (like > best) { best = like; bx = ox; by = oy; }
                    }
                    if (best < round.like || std::abs(bx) == r || std::abs(by) == r) continue;
                    // A second place nearly as good: which of the two is not known.
                    float second = -1;
                    for (int oy = -r; oy <= r; ++oy) for (int ox = -r; ox <= r; ++ox) if (std::abs(ox - bx) > 2 || std::abs(oy - by) > 2) second = std::max(second, score[size_t(oy + r) * (2 * r + 1) + ox + r]);
                    if (second > best - 0.04f) continue;
                    auto value = [&](int ox, int oy) { return score[size_t(oy + r) * (2 * r + 1) + ox + r]; };
                    auto peak = [](float a, float b, float c) { const float d = a - 2 * b + c; return d < -1e-6f ? std::clamp(0.5 * (a - c) / d, -0.5, 0.5) : 0.0; };
                    const double dx = bx + peak(value(bx - 1, by), best, value(bx + 1, by)), dy = by + peak(value(bx, by - 1), best, value(bx, by + 1));
                    lists[i].push_back({i, k, u0 + dx / s, v0 + dy / s});
                }
            });
            seen.clear();
            for (auto& l : lists) if (l.size() >= 3) seen.insert(seen.end(), l.begin(), l.end());
            if (seen.size() < 300) throw std::runtime_error("the skin's detail was not found again in the other frames");

            // Everything together: Gauss-Newton with the points taken out first (Schur complement).
            std::vector<int> per(count, 0);
            for (auto& o : seen) ++per[o.frame];
            std::vector<int> slot(count, -1);
            int used = 0;
            for (int k = 0; k < count; ++k) { if (per[k] >= 12) slot[k] = used++; else cams[k].ok = false; }
            const int n = 6 * used + 4;
            double damp = 1e-4, last = 1e300, soft = round.level == 1 ? 1.5 : 1.0;
            const Lens prior = lens;
            auto total = [&](const Lens& l, const std::vector<Cam>& c, const std::vector<Patch>& p, std::vector<double>* errors) {
                double sum = 0;
                for (auto& o : seen) {
                    if (slot[o.frame] < 0) continue;
                    double u, v;
                    if (!project(l, c[o.frame].to(p[o.point].p), u, v)) { sum += 10; continue; }
                    const double e2 = (u - o.u) * (u - o.u) + (v - o.v) * (v - o.v);
                    sum += std::log1p(e2 / (soft * soft));
                    if (errors) errors->push_back(std::sqrt(e2));
                }
                return sum * soft * soft;
            };
            for (int step = 0; step < 14; ++step) {
                std::vector<double> A(size_t(n) * n, 0.0), b(n, 0.0);
                struct Point { double H[9] = {}, g[3] = {}; };
                std::vector<Point> P(patches.size());
                std::vector<Slope> slopes(seen.size());
                std::vector<double> weight(seen.size(), 0.0);
                for (size_t i = 0; i < seen.size(); ++i) {
                    const Seen& o = seen[i];
                    if (slot[o.frame] < 0 || !slope(lens, cams[o.frame], patches[o.point].p, o.u, o.v, slopes[i])) continue;
                    const Slope& q = slopes[i];
                    const double w = weight[i] = 1 / (1 + (q.r[0] * q.r[0] + q.r[1] * q.r[1]) / (soft * soft));
                    const int c = 6 * slot[o.frame], l = 6 * used;
                    for (int r = 0; r < 2; ++r) {
                        for (int x = 0; x < 6; ++x) { b[c + x] -= w * q.C[r][x] * q.r[r]; for (int y = 0; y < 6; ++y) A[size_t(c + x) * n + c + y] += w * q.C[r][x] * q.C[r][y]; }
                        for (int x = 0; x < 4; ++x) {
                            b[l + x] -= w * q.L[r][x] * q.r[r];
                            for (int y = 0; y < 4; ++y) A[size_t(l + x) * n + l + y] += w * q.L[r][x] * q.L[r][y];
                            for (int y = 0; y < 6; ++y) { const double e = w * q.L[r][x] * q.C[r][y]; A[size_t(l + x) * n + c + y] += e; A[size_t(c + y) * n + l + x] += e; }
                        }
                        Point& p = P[o.point];
                        for (int x = 0; x < 3; ++x) { p.g[x] -= w * q.X[r][x] * q.r[r]; for (int y = 0; y < 3; ++y) p.H[3 * x + y] += w * q.X[r][x] * q.X[r][y]; }
                    }
                }
                // Held softly: every patch near the head the landmarks gave (that keeps the size and the place; held to 6 mm instead
                // of 30 it bent the whole round of cameras after the guessed face, by up to 6 degrees where the head turns
                // through the front), the focal length near its start. The lens's middle is the picture's and it does not bend:
                // phones straighten their videos, and left free the two took up errors that were not theirs.
                const double pin = 1 / (0.030 * 0.030);
                for (size_t i = 0; i < patches.size(); ++i) {
                    const D3 d = patches[i].p - patches[i].p0;
                    const double e[3] = {d.x, d.y, d.z};
                    for (int x = 0; x < 3; ++x) { P[i].H[4 * x] += pin; P[i].g[x] -= pin * e[x]; }
                }
                const double sigma[4] = {(known ? 0.01 : 0.08) * lens.f, 0.001 * W, 0.001 * W, 0.002}, at[4] = {lens.f - prior.f, lens.cx - (W / 2.0 - 0.5), lens.cy - (H / 2.0 - 0.5), lens.k1};
                for (int x = 0; x < 4; ++x) { A[size_t(6 * used + x) * n + 6 * used + x] += 25 / (sigma[x] * sigma[x]) ; b[6 * used + x] -= 25 * at[x] / (sigma[x] * sigma[x]); }
                for (int i = 0; i < n; ++i) A[size_t(i) * n + i] *= 1 + damp;
                std::vector<double> inverse(patches.size() * 9);
                std::vector<std::vector<size_t>> of(patches.size());
                for (size_t i = 0; i < seen.size(); ++i) if (weight[i] > 0) of[seen[i].point].push_back(i);
                for (size_t i = 0; i < patches.size(); ++i) {
                    if (of[i].empty()) continue;
                    double* h = P[i].H;
                    for (int x = 0; x < 3; ++x) h[4 * x] *= 1 + damp;
                    const double det = h[0] * (h[4] * h[8] - h[5] * h[7]) - h[1] * (h[3] * h[8] - h[5] * h[6]) + h[2] * (h[3] * h[7] - h[4] * h[6]);
                    double* v = &inverse[9 * i];
                    v[0] = (h[4] * h[8] - h[5] * h[7]) / det; v[1] = (h[2] * h[7] - h[1] * h[8]) / det; v[2] = (h[1] * h[5] - h[2] * h[4]) / det;
                    v[3] = v[1]; v[4] = (h[0] * h[8] - h[2] * h[6]) / det; v[5] = (h[2] * h[3] - h[0] * h[5]) / det;
                    v[6] = v[2]; v[7] = v[5]; v[8] = (h[0] * h[4] - h[1] * h[3]) / det;
                    // E: how this point ties the cameras (and the lens) that see it together.
                    std::vector<std::pair<int, std::array<double, 3>>> E;
                    std::array<std::array<double, 3>, 4> EL = {};
                    for (size_t o : of[i]) {
                        const Slope& q = slopes[o];
                        for (int x = 0; x < 6; ++x) { std::array<double, 3> e = {}; for (int r = 0; r < 2; ++r) for (int y = 0; y < 3; ++y) e[y] += weight[o] * q.C[r][x] * q.X[r][y]; E.push_back({6 * slot[seen[o].frame] + x, e}); }
                        for (int x = 0; x < 4; ++x) for (int r = 0; r < 2; ++r) for (int y = 0; y < 3; ++y) EL[x][y] += weight[o] * q.L[r][x] * q.X[r][y];
                    }
                    for (int x = 0; x < 4; ++x) E.push_back({6 * used + x, EL[x]});
                    for (auto& [row, e] : E) {
                        const double g[3] = {e[0] * v[0] + e[1] * v[3] + e[2] * v[6], e[0] * v[1] + e[1] * v[4] + e[2] * v[7], e[0] * v[2] + e[1] * v[5] + e[2] * v[8]};
                        b[row] -= g[0] * P[i].g[0] + g[1] * P[i].g[1] + g[2] * P[i].g[2];
                        double* a = &A[size_t(row) * n];
                        for (auto& [col, f] : E) a[col] -= g[0] * f[0] + g[1] * f[1] + g[2] * f[2];
                    }
                }
                if (!cholesky(A, b, n)) { damp *= 10; continue; }
                Lens l2 = lens;
                std::vector<Cam> c2 = cams;
                std::vector<Patch> p2 = patches;
                l2.f += b[6 * used]; l2.cx += b[6 * used + 1]; l2.cy += b[6 * used + 2]; l2.k1 += b[6 * used + 3];
                for (int k = 0; k < count; ++k) if (slot[k] >= 0) c2[k].step(&b[6 * slot[k]], &b[6 * slot[k] + 3]);
                for (size_t i = 0; i < patches.size(); ++i) {
                    if (of[i].empty()) continue;
                    double g[3] = {P[i].g[0], P[i].g[1], P[i].g[2]};
                    for (size_t o : of[i]) {
                        const Slope& q = slopes[o];
                        const double* c = &b[6 * slot[seen[o].frame]];
                        for (int r = 0; r < 2; ++r) {
                            double m = 0;
                            for (int x = 0; x < 6; ++x) m += q.C[r][x] * c[x];
                            for (int x = 0; x < 4; ++x) m += q.L[r][x] * b[6 * used + x];
                            for (int y = 0; y < 3; ++y) g[y] -= weight[o] * q.X[r][y] * m;
                        }
                    }
                    const double* v = &inverse[9 * i];
                    p2[i].p = p2[i].p + D3{v[0] * g[0] + v[1] * g[1] + v[2] * g[2], v[3] * g[0] + v[4] * g[1] + v[5] * g[2], v[6] * g[0] + v[7] * g[1] + v[8] * g[2]};
                }
                if (last > 1e299) last = total(lens, cams, patches, nullptr);
                const double cost = total(l2, c2, p2, nullptr);
                if (cost < last) {
                    const bool done = last - cost < 1e-4 * last;
                    lens = l2; cams = std::move(c2); patches = std::move(p2); last = cost; damp = std::max(damp * 0.3, 1e-8);
                    if (done) break;
                } else { damp *= 8; if (damp > 1e3) break; }
            }
            std::vector<double> errors;
            total(lens, cams, patches, &errors);
            std::nth_element(errors.begin(), errors.begin() + errors.size() / 2, errors.end());
            median = errors[errors.size() / 2];
            if (std::getenv("AVC_SCAN_VERBOSE")) std::fprintf(stderr, "  size 1/%d: %zu sightings of %zu patches in %d frames, %.2f px apart (median); f %.1f centre %.1f %.1f k1 %.4f\n",
                1 << round.level, seen.size(), patches.size(), used, median, lens.f, lens.cx, lens.cy, lens.k1);
            if (std::getenv("AVC_SCAN_VERBOSE")) for (int k = 0; k < count; ++k) if (!cams[k].ok) std::fprintf(stderr, "    frame %d lost: %d sightings, %zu patches of its own\n", k, per[k], found[k].size());
        }
        out->focal = lens.f; out->cx = lens.cx; out->cy = lens.cy; out->k1 = lens.k1;
        out->frame_count = count; out->vertex_count = N; out->patches = int(patches.size()); out->error = median;
        out->rotations = static_cast<double*>(std::malloc(sizeof(double) * 9 * count));
        out->translations = static_cast<double*>(std::malloc(sizeof(double) * 3 * count));
        out->placed = static_cast<int*>(std::malloc(sizeof(int) * count));
        out->points = static_cast<float*>(std::malloc(sizeof(float) * 3 * N));
        std::memcpy(out->points, fit.points, sizeof(float) * 3 * N);
        std::vector<int> per(count, 0);
        for (auto& o : seen) { double u, v; if (project(lens, cams[o.frame].to(patches[o.point].p), u, v) && std::hypot(u - o.u, v - o.v) < 2) ++per[o.frame]; }
        for (int k = 0; k < count; ++k) {
            std::copy(cams[k].R, cams[k].R + 9, out->rotations + 9 * k);
            std::copy(cams[k].t, cams[k].t + 3, out->translations + 3 * k);
            out->placed[k] = cams[k].ok && per[k] >= 25;
        }
        out->seconds = now() - began;
        avc_result_free(&fit);
        return 0;
    } catch (...) {
        const avc::Caught e;
        if (error && errorSize) std::snprintf(error, errorSize, "%s", e.what());
        avc_result_free(&fit);
        avc_scan_cameras_free(out);
        return 1;
    }
}

extern "C" int avc_scan_find_focal(const avc_template* tpl, const unsigned char* rgb, const unsigned char* masks, const float* landmarks,
                                   int count, int width, int height, int threads, double* focal, int* placed, char* error, size_t error_size) {
    // One frame whose landmarks lie badly can lead the whole search astray, and which one that is is not known: when the
    // search over all of them fails, it is made again without every third frame, three times over.
    const size_t area = size_t(width) * size_t(height);
    double found = 0;
    int good = 0, tried = 0;
    char why[256] = "";
    for (int leave = -1; leave < 3; ++leave) {
        std::vector<avc_scan_frame> frames;
        for (int k = 0; k < count; ++k)
            if (leave < 0 || k % 3 != leave) frames.push_back({rgb + size_t(k) * area * 3, masks + size_t(k) * area, landmarks + size_t(k) * 2 * AVC_LANDMARKS, width, height, 0, 0, 0, 0, 0});
        avc_scan_cameras cameras = {};
        if (avc_scan_find_cameras(tpl, frames.data(), int(frames.size()), 0, threads, &cameras, why, sizeof(why)) != 0) continue;
        good = 0;
        for (int k = 0; k < cameras.frame_count; ++k) good += cameras.placed[k];
        found = cameras.focal;
        tried = int(frames.size());
        avc_scan_cameras_free(&cameras);
        // A lens far from any phone's (0.55 to 1.6 of the picture's long side) means the search went astray.
        const double share = found / std::max(width, height);
        if (good >= 8 && share >= 0.55 && share <= 1.6) {
            *focal = found;
            if (placed) *placed = good;
            return 0;
        }
        std::snprintf(why, sizeof(why), "the lens could not be found (%d of %d frames placed, focal %.0f)", good, tried, found);
    }
    if (error && error_size) std::snprintf(error, error_size, "%s", why);
    return 1;
}

extern "C" void avc_scan_head_mask(const float* hair, const float* body, const float* face, int mw, int mh, int width, int height, unsigned char* mask) {
    const size_t area = size_t(width) * size_t(height);
    std::vector<unsigned char> inside(area);
    for (int y = 0; y < height; ++y) {
        const float v = std::min(std::max((y + 0.5f) * mh / height - 0.5f, 0.0f), float(mh - 1));
        const int y0 = int(v), y1 = std::min(y0 + 1, mh - 1);
        for (int x = 0; x < width; ++x) {
            const float u = std::min(std::max((x + 0.5f) * mw / width - 0.5f, 0.0f), float(mw - 1));
            const int x0 = int(u), x1 = std::min(x0 + 1, mw - 1);
            auto at = [&](int i, int j) { const size_t k = size_t(j) * mw + i; return hair[k] + body[k] + face[k]; };
            const float fu = u - x0, fv = v - y0;
            const float sum = (at(x0, y0) * (1 - fu) + at(x1, y0) * fu) * (1 - fv) + (at(x0, y1) * (1 - fu) + at(x1, y1) * fu) * fv;
            inside[size_t(y) * width + x] = sum > 0.5f;
        }
    }
    // The largest piece.
    std::vector<int> piece(area, -1), queue;
    int best = -1, most = 0, pieces = 0;
    for (size_t s = 0; s < area; ++s) {
        if (!inside[s] || piece[s] >= 0) continue;
        queue.assign(1, int(s));
        piece[s] = pieces;
        for (size_t q = 0; q < queue.size(); ++q) {
            const int k = queue[q], x = k % width, y = k / width;
            const int near[4] = {x > 0 ? k - 1 : -1, x + 1 < width ? k + 1 : -1, y > 0 ? k - width : -1, y + 1 < height ? k + width : -1};
            for (int n : near) if (n >= 0 && inside[size_t(n)] && piece[size_t(n)] < 0) { piece[size_t(n)] = pieces; queue.push_back(n); }
        }
        if (int(queue.size()) > most) { most = int(queue.size()); best = pieces; }
        ++pieces;
    }
    // Its edge drawn in: across, then down.
    const int inset = std::max(1, int(std::lround(4.0 * width / 1080)));
    std::vector<unsigned char> across(area);
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        bool all = best >= 0;
        for (int d = -inset; d <= inset && all; ++d) { const int i = x + d; if (i >= 0 && i < width) all = piece[size_t(y) * width + i] == best; }
        across[size_t(y) * width + x] = all;
    }
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        bool all = true;
        for (int d = -inset; d <= inset && all; ++d) { const int j = y + d; if (j >= 0 && j < height) all = across[size_t(j) * width + x]; }
        mask[size_t(y) * width + x] = all ? 255 : 0;
    }
}
