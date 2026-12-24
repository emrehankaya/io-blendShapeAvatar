// What the making of an avatar from a video's frames is built of (head_make.cpp, head_track.cpp, head_hair.cpp): points and
// turns, the measured surface with its nearest places, the template's head, the frames and their cameras.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "avatar_core_make.h"
#include "avatar_core_scan.h"
#include "internal.h"

struct avc_maker;

namespace avc::head {

using std::vector;

inline double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct V3 {
    double x = 0, y = 0, z = 0;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 unit(V3 a) { const double l = length(a); return l > 1e-15 ? a * (1 / l) : V3{0, 0, 0}; }
inline double clamp01(double v) { return std::min(std::max(v, 0.0), 1.0); }
inline double ramp(double v) { v = clamp01(v); return v * v * (3 - 2 * v); }

inline double middle_of(vector<double> v, double share = 0.5) {
    if (v.empty()) return 0;
    const size_t k = std::min(v.size() - 1, size_t(share * double(v.size())));
    std::nth_element(v.begin(), v.begin() + long(k), v.end());
    return v[k];
}

inline void side_by_side(int count, int threads, const std::function<void(int, int)>& work) {
    const int lanes = std::max(1, std::min(threads, count));
    const int piece = std::max(1, count / (lanes * 4));
    std::atomic<int> next{0};
    auto run = [&] { for (int a; (a = next.fetch_add(piece)) < count;) work(a, std::min(count, a + piece)); };
    vector<std::thread> pool;
    for (int k = 1; k < lanes; ++k) pool.emplace_back(run);
    run();
    for (auto& t : pool) t.join();
}

// ---------------------------------------------------------------- a turn, a size and a shift

struct Lay {
    double R[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, s = 1;
    V3 t;
    V3 turn(V3 p) const { return {R[0] * p.x + R[1] * p.y + R[2] * p.z, R[3] * p.x + R[4] * p.y + R[5] * p.z, R[6] * p.x + R[7] * p.y + R[8] * p.z}; }
    V3 operator()(V3 p) const { return turn(p) * s + t; }
    Lay then(const Lay& b) const {              // b after this
        Lay o;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) { o.R[3 * i + j] = 0; for (int k = 0; k < 3; ++k) o.R[3 * i + j] += b.R[3 * i + k] * R[3 * k + j]; }
        o.s = s * b.s;
        o.t = b(t);
        return o;
    }
};

// What carries a onto b with the least squared distance (Horn: the turn is the largest eigenvector of a 4 x 4 matrix).
inline Lay similarity(const vector<V3>& a, const vector<V3>& b, bool sized = true) {
    Lay out;
    const size_t n = a.size();
    if (n < 3) return out;
    V3 ma, mb;
    for (size_t i = 0; i < n; ++i) { ma = ma + a[i]; mb = mb + b[i]; }
    ma = ma * (1.0 / double(n)); mb = mb * (1.0 / double(n));
    double S[3][3] = {}, aa = 0;
    for (size_t i = 0; i < n; ++i) {
        const V3 p = a[i] - ma, q = b[i] - mb;
        const double P[3] = {p.x, p.y, p.z}, Q[3] = {q.x, q.y, q.z};
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) S[r][c] += P[r] * Q[c];
        aa += dot(p, p);
    }
    double M[4][4] = {{S[0][0] + S[1][1] + S[2][2], S[1][2] - S[2][1], S[2][0] - S[0][2], S[0][1] - S[1][0]},
                      {0, S[0][0] - S[1][1] - S[2][2], S[0][1] + S[1][0], S[2][0] + S[0][2]},
                      {0, 0, -S[0][0] + S[1][1] - S[2][2], S[1][2] + S[2][1]},
                      {0, 0, 0, -S[0][0] - S[1][1] + S[2][2]}};
    for (int r = 0; r < 4; ++r) for (int c = 0; c < r; ++c) M[r][c] = M[c][r];
    double E[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    for (int sweep = 0; sweep < 60; ++sweep) {          // Jacobi
        double off = 0, on = 0;
        for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) (r == c ? on : off) += M[r][c] * M[r][c];
        if (off <= 1e-28 * on) break;
        for (int p = 0; p < 3; ++p) for (int q = p + 1; q < 4; ++q) {
            if (std::fabs(M[p][q]) < 1e-300) continue;
            const double th = (M[q][q] - M[p][p]) / (2 * M[p][q]), t = (th >= 0 ? 1 : -1) / (std::fabs(th) + std::sqrt(th * th + 1)), c = 1 / std::sqrt(t * t + 1), s = t * c;
            for (int k = 0; k < 4; ++k) { const double x = M[k][p], y = M[k][q]; M[k][p] = c * x - s * y; M[k][q] = s * x + c * y; }
            for (int k = 0; k < 4; ++k) { const double x = M[p][k], y = M[q][k]; M[p][k] = c * x - s * y; M[q][k] = s * x + c * y; }
            for (int k = 0; k < 4; ++k) { const double x = E[k][p], y = E[k][q]; E[k][p] = c * x - s * y; E[k][q] = s * x + c * y; }
        }
    }
    int best = 0;
    for (int k = 1; k < 4; ++k) if (M[k][k] > M[best][best]) best = k;
    const double w = E[0][best], x = E[1][best], y = E[2][best], z = E[3][best];
    const double R[9] = {w * w + x * x - y * y - z * z, 2 * (x * y - w * z), 2 * (x * z + w * y), 2 * (x * y + w * z), w * w - x * x + y * y - z * z, 2 * (y * z - w * x),
                         2 * (x * z - w * y), 2 * (y * z + w * x), w * w - x * x - y * y + z * z};
    std::copy(R, R + 9, out.R);
    if (sized) {
        double both = 0;
        for (size_t i = 0; i < n; ++i) both += dot(out.turn(a[i] - ma), b[i] - mb);
        out.s = both / std::max(aa, 1e-15);
    }
    out.t = mb - out.turn(ma) * out.s;
    return out;
}

// ---------------------------------------------------------------- the measured surface

// The nearest place of a surface to a point: its triangles in a grid of cells by their middles.
class Surface {
public:
    const vector<V3>* p = nullptr;
    vector<int> t;                      // triangles, three vertices each
    vector<V3> facing;                  // of each triangle, length one

    struct Hit { int tri = -1; double far = 1e9; V3 at; double w[3] = {0, 0, 0}; };

    void build(const vector<V3>& points, vector<int> triangles) {
        p = &points;
        t = std::move(triangles);
        const int n = int(t.size() / 3);
        facing.resize(size_t(n));
        lo = {1e9, 1e9, 1e9};
        V3 hi = {-1e9, -1e9, -1e9};
        vector<V3> mid(static_cast<size_t>(n));
        reach = 0;
        for (int k = 0; k < n; ++k) {
            const V3 a = points[size_t(t[3 * size_t(k)])], b = points[size_t(t[3 * size_t(k) + 1])], c = points[size_t(t[3 * size_t(k) + 2])];
            facing[size_t(k)] = unit(cross(b - a, c - a));
            const V3 m = mid[size_t(k)] = (a + b + c) * (1.0 / 3);
            reach = std::max({reach, length(a - m), length(b - m), length(c - m)});
            lo = {std::min(lo.x, m.x), std::min(lo.y, m.y), std::min(lo.z, m.z)};
            hi = {std::max(hi.x, m.x), std::max(hi.y, m.y), std::max(hi.z, m.z)};
        }
        if (n == 0) { nx = ny = nz = 1; start.assign(2, 0); return; }
        nx = int((hi.x - lo.x) / CELL) + 1; ny = int((hi.y - lo.y) / CELL) + 1; nz = int((hi.z - lo.z) / CELL) + 1;
        start.assign(size_t(nx) * ny * nz + 1, 0);
        auto cell = [&](V3 m) { return size_t(int((m.z - lo.z) / CELL)) * ny * nx + size_t(int((m.y - lo.y) / CELL)) * nx + size_t(int((m.x - lo.x) / CELL)); };
        for (auto& m : mid) ++start[cell(m) + 1];
        for (size_t k = 1; k < start.size(); ++k) start[k] += start[k - 1];
        in.resize(size_t(n));
        vector<int> fill(start.begin(), start.end() - 1);
        for (int k = 0; k < n; ++k) in[size_t(fill[cell(mid[size_t(k)])]++)] = k;
    }

    bool empty() const { return t.empty(); }

    Hit nearest(V3 q, double most) const {
        Hit best;
        best.far = most;
        if (t.empty()) return best;
        const int cx = int(std::floor((q.x - lo.x) / CELL)), cy = int(std::floor((q.y - lo.y) / CELL)), cz = int(std::floor((q.z - lo.z) / CELL));
        const int rings = int(std::ceil((most + reach) / CELL)) + 1;
        for (int r = 0; r <= rings; ++r) {
            if ((r - 1) * CELL - reach > best.far) break;       // nothing further out can be nearer
            for (int z = std::max(cz - r, 0); z <= std::min(cz + r, nz - 1); ++z) for (int y = std::max(cy - r, 0); y <= std::min(cy + r, ny - 1); ++y) {
                const bool shell = std::abs(z - cz) == r || std::abs(y - cy) == r;
                for (int x = cx - r; x <= cx + r; x += shell ? 1 : std::max(2 * r, 1)) {
                    if (x < 0 || x >= nx) continue;
                    const size_t c = size_t(z) * ny * nx + size_t(y) * nx + size_t(x);
                    for (int k = start[c]; k < start[c + 1]; ++k) closest(in[size_t(k)], q, best);
                }
            }
        }
        return best;
    }

    // The first place of the surface along a line, facing the way the line goes: from p + from n to p + to n. far: how far along.
    Hit along(V3 p0, V3 n, double from, double to) const {
        Hit best;
        if (t.empty()) return best;
        double least = to;
        const int steps = int(std::ceil((to - from) / CELL));
        int lx = -9999, ly = -9999, lz = -9999;
        for (int i = 0; i <= steps; ++i) {
            const double s = std::min(from + i * CELL, to);
            if (best.tri >= 0 && s - CELL - reach > least) break;
            const V3 q = p0 + n * s;
            const int cx = int(std::floor((q.x - lo.x) / CELL)), cy = int(std::floor((q.y - lo.y) / CELL)), cz = int(std::floor((q.z - lo.z) / CELL));
            if (cx == lx && cy == ly && cz == lz) continue;
            const int px = lx, py = ly, pz = lz;            // what was round the last step has been looked at
            lx = cx; ly = cy; lz = cz;
            for (int z = std::max(cz - 1, 0); z <= std::min(cz + 1, nz - 1); ++z) for (int y = std::max(cy - 1, 0); y <= std::min(cy + 1, ny - 1); ++y) for (int x = std::max(cx - 1, 0); x <= std::min(cx + 1, nx - 1); ++x) {
                if (std::abs(x - px) <= 1 && std::abs(y - py) <= 1 && std::abs(z - pz) <= 1) continue;
                const size_t c = size_t(z) * size_t(ny) * size_t(nx) + size_t(y) * size_t(nx) + size_t(x);
                for (int k = start[c]; k < start[c + 1]; ++k) {
                    const int tr = in[size_t(k)];
                    if (dot(facing[size_t(tr)], n) < 0.3) continue;
                    const V3 a = (*p)[size_t(t[3 * size_t(tr)])], e1 = (*p)[size_t(t[3 * size_t(tr) + 1])] - a, e2 = (*p)[size_t(t[3 * size_t(tr) + 2])] - a;
                    const V3 h = cross(n, e2);
                    const double det = dot(e1, h);
                    if (std::fabs(det) < 1e-16) continue;
                    const V3 g = p0 - a;
                    const double u = dot(g, h) / det;
                    if (u < -1e-6 || u > 1 + 1e-6) continue;
                    const V3 r = cross(g, e1);
                    const double v = dot(n, r) / det, far = dot(e2, r) / det;
                    if (v < -1e-6 || u + v > 1 + 1e-6 || far < from || far > least) continue;
                    least = far;
                    best.tri = tr; best.far = far; best.at = p0 + n * far;
                    best.w[0] = 1 - u - v; best.w[1] = u; best.w[2] = v;
                }
            }
        }
        return best;
    }

    // A value kept at the vertices, at the place that was hit.
    template <class T> double value(const vector<T>& v, const Hit& h) const {
        double s = 0;
        for (int j = 0; j < 3; ++j) s += h.w[j] * double(v[size_t(t[3 * size_t(h.tri) + size_t(j)])]);
        return s;
    }

private:
    static constexpr double CELL = 0.005;
    V3 lo;
    int nx = 1, ny = 1, nz = 1;
    double reach = 0;
    vector<int> start, in;

    void closest(int k, V3 q, Hit& best) const {            // Ericson, Real-Time Collision Detection, 5.1.5
        const V3 a = (*p)[size_t(t[3 * size_t(k)])], b = (*p)[size_t(t[3 * size_t(k) + 1])], c = (*p)[size_t(t[3 * size_t(k) + 2])];
        const V3 ab = b - a, ac = c - a, ap = q - a;
        double v = 0, w = 0;
        const double d1 = dot(ab, ap), d2 = dot(ac, ap);
        const V3 bp = q - b, cp = q - c;
        const double d3 = dot(ab, bp), d4 = dot(ac, bp), d5 = dot(ab, cp), d6 = dot(ac, cp);
        const double va = d3 * d6 - d5 * d4, vb = d5 * d2 - d1 * d6, vc = d1 * d4 - d3 * d2;
        if (d1 <= 0 && d2 <= 0) {
        } else if (d3 >= 0 && d4 <= d3) { v = 1; }
        else if (vc <= 0 && d1 >= 0 && d3 <= 0) { v = d1 / (d1 - d3); }
        else if (d6 >= 0 && d5 <= d6) { w = 1; }
        else if (vb <= 0 && d2 >= 0 && d6 <= 0) { w = d2 / (d2 - d6); }
        else if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { w = (d4 - d3) / ((d4 - d3) + (d5 - d6)); v = 1 - w; }
        else { const double d = va + vb + vc; if (std::fabs(d) < 1e-30) return; v = vb / d; w = vc / d; }
        const V3 at = a + ab * v + ac * w;
        const double far = length(q - at);
        if (far < best.far || best.tri < 0) {
            if (far > best.far) return;
            best.tri = k; best.far = far; best.at = at;
            best.w[0] = 1 - v - w; best.w[1] = v; best.w[2] = w;
        }
    }
};

// Points in a grid, for how far the nearest of them is.
class Dots {
public:
    explicit Dots(vector<V3> points, double cell = 0.01) : p(std::move(points)), size(cell) {
        for (size_t i = 0; i < p.size(); ++i) cells[key(p[i], 0, 0, 0)].push_back(int(i));
    }
    double nearest(V3 q, double most) const {
        double best = most;
        const int r = int(std::ceil(most / size));
        for (int z = -r; z <= r; ++z) for (int y = -r; y <= r; ++y) for (int x = -r; x <= r; ++x) {
            auto it = cells.find(key(q, x, y, z));
            if (it == cells.end()) continue;
            for (int i : it->second) best = std::min(best, length(p[size_t(i)] - q));
        }
        return best;
    }
    int which(V3 q, double most) const {                // the nearest one, or -1
        int at = -1;
        double best = most;
        within(q, most, [&](int i) { const double d = length(p[size_t(i)] - q); if (d < best || at < 0) { best = d; at = i; } });
        return at;
    }
    template <class F> void within(V3 q, double most, F&& each) const {
        const int r = int(std::ceil(most / size));
        for (int z = -r; z <= r; ++z) for (int y = -r; y <= r; ++y) for (int x = -r; x <= r; ++x) {
            auto it = cells.find(key(q, x, y, z));
            if (it == cells.end()) continue;
            for (int i : it->second) if (length(p[size_t(i)] - q) < most) each(i);
        }
    }
private:
    vector<V3> p;
    double size;
    std::unordered_map<long long, vector<int>> cells;
    long long key(V3 q, int x, int y, int z) const {
        const long long a = (long long)std::floor(q.x / size) + x, b = (long long)std::floor(q.y / size) + y, c = (long long)std::floor(q.z / size) + z;
        return ((a & 0x1fffff) << 42) | ((b & 0x1fffff) << 21) | (c & 0x1fffff);
    }
};

// ---------------------------------------------------------------- the template's head

// Moves of some of the head's vertices solved together: near what each wants, by its weight, and alike among neighbours.
class Cloth {
public:
    vector<int> verts, slot;            // the vertices taken in; per vertex of the template its place among them, or -1
    vector<int> start, next;            // each one's neighbours

    Cloth(int N, const vector<int>& chosen, const vector<std::array<int, 2>>& edges) : verts(chosen), slot(size_t(N), -1) {
        for (size_t i = 0; i < verts.size(); ++i) slot[size_t(verts[i])] = int(i);
        start.assign(verts.size() + 1, 0);
        for (auto& e : edges) if (slot[size_t(e[0])] >= 0 && slot[size_t(e[1])] >= 0) { ++start[size_t(slot[size_t(e[0])]) + 1]; ++start[size_t(slot[size_t(e[1])]) + 1]; }
        for (size_t i = 1; i < start.size(); ++i) start[i] += start[i - 1];
        next.resize(size_t(start.back()));
        vector<int> fill(start.begin(), start.end() - 1);
        for (auto& e : edges) {
            const int a = slot[size_t(e[0])], b = slot[size_t(e[1])];
            if (a >= 0 && b >= 0) { next[size_t(fill[size_t(a)]++)] = b; next[size_t(fill[size_t(b)]++)] = a; }
        }
    }
    size_t size() const { return verts.size(); }
    int degree(size_t i) const { return start[i + 1] - start[i]; }

    void laplace(const vector<double>& x, vector<double>& out) const {
        for (size_t i = 0; i < size(); ++i) {
            double s = degree(i) * x[i];
            for (int e = start[i]; e < start[i + 1]; ++e) s -= x[size_t(next[size_t(e)])];
            out[i] = s;
        }
    }

    // (weight + alike L + bend L L) x = b, by conjugate gradients.
    void solve(const vector<double>& weight, double alike, double bend, const vector<double>& b, vector<double>& x) const {
        const size_t n = size();
        x.assign(n, 0.0);
        vector<double> r = b, z(n), p(n), Ap(n), L(n), LL(n), d(n);
        double norm = 0, rz = 0;
        for (size_t i = 0; i < n; ++i) {
            const double g = degree(i);
            d[i] = weight[i] + alike * g + bend * (g * g + g);
            norm += b[i] * b[i] / d[i];
            z[i] = r[i] / d[i];
            rz += r[i] * z[i];
        }
        if (norm <= 0) return;
        p = z;
        for (int it = 0; it < 4000; ++it) {
            laplace(p, L);
            if (bend > 0) laplace(L, LL);
            double pAp = 0;
            for (size_t i = 0; i < n; ++i) { Ap[i] = weight[i] * p[i] + alike * L[i] + (bend > 0 ? bend * LL[i] : 0); pAp += p[i] * Ap[i]; }
            if (!(pAp > 0)) break;
            const double a = rz / pAp;
            double after = 0;
            for (size_t i = 0; i < n; ++i) { x[i] += a * p[i]; r[i] -= a * Ap[i]; z[i] = r[i] / d[i]; after += r[i] * z[i]; }
            if (after < 1e-14 * norm) break;
            const double beta = after / rz;
            rz = after;
            for (size_t i = 0; i < n; ++i) p[i] = z[i] + beta * p[i];
        }
    }
};

struct Head {
    const avc_template* tpl;
    int N;
    vector<V3> P;
    vector<int> tris;                   // of the head's skin, back of the head included
    vector<int> verts;
    vector<char> on;
    vector<std::array<int, 2>> edges, all_edges;

    explicit Head(const avc_template* t) : tpl(t), N(t->N), P(size_t(t->N)), on(size_t(t->N), 0) {
        for (const vector<int>* list : {&t->skin_tris, &t->skin_extra_tris}) for (int k : *list) for (int j = 0; j < 3; ++j) tris.push_back(t->tris[3 * size_t(k) + size_t(j)]);
        for (int v : tris) on[size_t(v)] = 1;
        for (int i = 0; i < N; ++i) if (on[size_t(i)]) verts.push_back(i);
        edges = edges_of(tris);
        all_edges = edges_of(t->tris);
    }
    static vector<std::array<int, 2>> edges_of(const vector<int>& t) {
        vector<std::array<int, 2>> e;
        for (size_t k = 0; k < t.size(); k += 3) for (int j = 0; j < 3; ++j) { const int a = t[k + size_t(j)], b = t[k + size_t((j + 1) % 3)]; e.push_back({std::min(a, b), std::max(a, b)}); }
        std::sort(e.begin(), e.end());
        e.erase(std::unique(e.begin(), e.end()), e.end());
        return e;
    }
    vector<V3> normals() const {
        vector<V3> n(static_cast<size_t>(N));
        for (size_t k = 0; k < tpl->tris.size(); k += 3) {
            const int a = tpl->tris[k], b = tpl->tris[k + 1], c = tpl->tris[k + 2];
            const V3 f = cross(P[size_t(b)] - P[size_t(a)], P[size_t(c)] - P[size_t(a)]);
            for (int v : {a, b, c}) n[size_t(v)] = n[size_t(v)] + f;
        }
        for (V3& v : n) v = unit(v);
        return n;
    }
    V3 mark(int l) const {
        V3 o;
        for (int j = 0; j < 3; ++j) o = o + P[size_t(tpl->tris[3 * size_t(tpl->btri[size_t(l)]) + size_t(j)])] * tpl->bary[3 * size_t(l) + size_t(j)];
        return o;
    }
    bool sound(int l) const { return tpl->valid[size_t(l)] && l < 468; }

    // The ears (avatarproto/hair.py ear_vertices): the head's thin parts at its sides, and two rings round them.
    vector<char> ears() const {
        const vector<V3> n = normals();
        vector<V3> at;
        vector<double> xs;
        for (int v : verts) { at.push_back(P[size_t(v)]); xs.push_back(P[size_t(v)].x); }
        const Dots near(at, 0.006);
        const double middle = middle_of(xs);
        vector<char> ear(size_t(N), 0);
        auto side = [&](int v) { return std::fabs(P[size_t(v)].x - middle) > 0.055; };
        for (int v : verts) {
            if (!side(v)) continue;
            near.within(P[size_t(v)], 0.012, [&](int i) {
                const int q = verts[size_t(i)];
                const V3 d = P[size_t(q)] - P[size_t(v)];
                const double behind = -dot(d, n[size_t(v)]);
                if (behind > 0.001 && behind < 0.009 && length(d + n[size_t(v)] * behind) < 0.004 && dot(n[size_t(q)], n[size_t(v)]) < -0.2) ear[size_t(v)] = 1;
            });
        }
        for (int round = 0; round < 2; ++round) grow(ear, [&](int v) { return side(v); });
        return ear;
    }
    // What lies round the eyeballs behind the lids. It belongs to the balls, fits them closely, and shows through them when moved.
    vector<char> sockets() const {
        vector<char> in(size_t(N), 0);
        auto base = [&](int v) { return V3{tpl->P[3 * size_t(v)], tpl->P[3 * size_t(v) + 1], tpl->P[3 * size_t(v) + 2]}; };
        for (auto& ball : tpl->eye_vertices) {
            V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
            for (int v : ball) { const V3 p = base(v); lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}; hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)}; }
            for (int v : verts) if (length(base(v) - (lo + hi) * 0.5) < 0.019) in[size_t(v)] = 1;
        }
        return in;
    }
    void grow(vector<char>& flags, const std::function<bool(int)>& allowed) const {
        const vector<char> was = flags;
        for (auto& e : edges) for (int j = 0; j < 2; ++j) if (was[size_t(e[size_t(j)])] && allowed(e[size_t(1 - j)])) flags[size_t(e[size_t(1 - j)])] = 1;
    }
};

inline const int JAW_LINE[] = {172, 136, 150, 149, 176, 148, 152, 377, 400, 378, 379, 365, 397};
inline const int EYE_RINGS[2][16] = {{263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466},
                              {33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246}};

// The height of the jaw's line over a place across the head.
struct Jaw {
    vector<std::pair<double, double>> line;
    explicit Jaw(const Head& h) { for (int l : JAW_LINE) { const V3 m = h.mark(l); line.push_back({m.x, m.z}); } std::sort(line.begin(), line.end()); }
    double operator()(double x) const {
        if (x <= line.front().first) return line.front().second;
        for (size_t j = 1; j < line.size(); ++j) if (x <= line[j].first) {
            const double f = (x - line[j - 1].first) / std::max(line[j].first - line[j - 1].first, 1e-12);
            return line[j - 1].second + f * (line[j].second - line[j - 1].second);
        }
        return line.back().second;
    }
};

// ---------------------------------------------------------------- frames

inline double sample(const vector<unsigned char>& picture, int w, int h, int channels, int c, double u, double v) {
    const double x = std::min(std::max(u, 0.0), w - 1.001), y = std::min(std::max(v, 0.0), h - 1.001);
    const int x0 = int(x), y0 = int(y);
    const double fx = x - x0, fy = y - y0;
    const unsigned char* p = &picture[(size_t(y0) * size_t(w) + size_t(x0)) * size_t(channels) + size_t(c)];
    const size_t down = size_t(w) * size_t(channels), right = size_t(channels);
    return (p[0] * (1 - fx) + p[right] * fx) * (1 - fy) + (p[down] * (1 - fx) + p[down + right] * fx) * fy;
}

// How far open the eyes are in MediaPipe's landmarks: the gap between the lids over the eye's width, both eyes' mean.
inline double eyes_open(const float* marks) {
    static const int EYES[2][6] = {{33, 133, 160, 144, 158, 153}, {362, 263, 385, 380, 387, 373}};       // the corners, two pairs of upper and lower lid
    const auto gap = [&](int a, int b) { return std::hypot(double(marks[2 * a] - marks[2 * b]), double(marks[2 * a + 1] - marks[2 * b + 1])); };
    double open = 0;
    for (auto& e : EYES) open += (gap(e[2], e[3]) + gap(e[4], e[5])) / (4 * std::max(gap(e[0], e[1]), 1e-9));
    return open;
}
// Whether they look into the lens (eyeLookDown, eyeLookUp, eyeBlink).
inline bool into_lens(const float* eyes) { return eyes[0] < 0.15f && eyes[1] < 0.15f && eyes[2] < 0.2f; }

// A point of detail and what it looks like about it (head_track.cpp).
struct Spot { float x, y; std::array<uint8_t, 128> d; };

struct Frame {
    // Of the picture only the part round the head is kept, from (x0, y0) on, w x h: an avatar takes some eighty frames, and
    // with whole ones an iPhone ran out of the 2 GB an app may have (README, "3B model telefonda").
    int x0 = 0, y0 = 0, w = 0, h = 0;                   // x0 and y0 are even
    vector<unsigned char> rgb;                          // that part, full size
    vector<unsigned char> small, mask;                  // half size, the whole picture (measuring the surface looks beyond the head, too), and where the head
                                                        // is: over 127; AVC_SCAN_COVERED where clothes are, which may lie before hair
    vector<unsigned char> part[3];                      // the same part, half size, 0..255: hair, skin of the body, skin of the face
    vector<float> marks;                                // 478 x 2
    float sharpness = 0;
    double seconds = 0;                                 // in the video
    bool gaze = false;                                  // eyes is known
    float eyes[3] = {0, 0, 0};                          // eyeLookDown, eyeLookUp, eyeBlink, both eyes' mean
    bool face = true;                                   // its landmarks are known; otherwise it is there for the hair
    bool link = false;                                  // only its spots are kept: it leads the camera on to the next frame
    vector<Spot> spots;

    // How surely a place of the half-size picture is hair, skin of the body or of the face (c), 0..255; next to nothing beyond the part.
    int part_at(int c, int x, int y) const {
        x -= x0 / 2; y -= y0 / 2;
        return x < 0 || y < 0 || x >= w / 2 || y >= h / 2 ? 0 : part[c][size_t(y) * size_t(w / 2) + size_t(x)];
    }
    // The colour at a place of the whole picture. Beyond the part that is kept its edge goes on.
    V3 colour(double u, double v) const { return {sample(rgb, w, h, 3, 0, u - x0, v - y0), sample(rgb, w, h, 3, 1, u - x0, v - y0), sample(rgb, w, h, 3, 2, u - x0, v - y0)}; }
    // The whole picture again, W x H, for what asks for one.
    vector<unsigned char> whole(int W, int H) const {
        vector<unsigned char> out(size_t(W) * size_t(H) * 3);
        for (int y = 0; y < H; ++y) {
            const unsigned char* from = &rgb[size_t(std::min(std::max(y - y0, 0), h - 1)) * size_t(w) * 3];
            unsigned char* to = &out[size_t(y) * size_t(W) * 3];
            for (int x = 0; x < x0; ++x) std::copy(from, from + 3, to + 3 * x);
            std::copy(from, from + 3 * w, to + 3 * x0);
            for (int x = x0 + w; x < W; ++x) std::copy(from + 3 * (w - 1), from + 3 * w, to + 3 * x);
        }
        return out;
    }
};

struct Camera {
    double R[9], t[3];
    V3 to(V3 p) const { return {R[0] * p.x + R[1] * p.y + R[2] * p.z + t[0], R[3] * p.x + R[4] * p.y + R[5] * p.z + t[1], R[6] * p.x + R[7] * p.y + R[8] * p.z + t[2]}; }
    V3 eye() const { return {-(R[0] * t[0] + R[3] * t[1] + R[6] * t[2]), -(R[1] * t[0] + R[4] * t[1] + R[7] * t[2]), -(R[2] * t[0] + R[5] * t[1] + R[8] * t[2])}; }
};

// How far the surface is along every pixel's ray, 0 where there is none.
inline void draw_depth(const vector<V3>& p, const vector<int>& t, const Camera& cam, double f, double cx, double cy, int w, int h, vector<float>& depth) {
    depth.assign(size_t(w) * size_t(h), 0.0f);
    vector<float> u(p.size()), v(p.size()), z(p.size());
    for (size_t i = 0; i < p.size(); ++i) {
        const V3 q = cam.to(p[i]);
        z[i] = float(q.z);
        if (q.z > 0.02) { u[i] = float(f * q.x / q.z + cx); v[i] = float(f * q.y / q.z + cy); }
    }
    for (size_t k = 0; k < t.size(); k += 3) {
        const size_t a = size_t(t[k]), b = size_t(t[k + 1]), c = size_t(t[k + 2]);
        if (z[a] <= 0.02f || z[b] <= 0.02f || z[c] <= 0.02f) continue;
        const double area = double(u[b] - u[a]) * (v[c] - v[a]) - double(u[c] - u[a]) * (v[b] - v[a]);
        if (std::fabs(area) < 1e-9) continue;
        const int x0 = std::max(0, int(std::ceil(std::min({u[a], u[b], u[c]})))), x1 = std::min(w - 1, int(std::floor(std::max({u[a], u[b], u[c]}))));
        const int y0 = std::max(0, int(std::ceil(std::min({v[a], v[b], v[c]})))), y1 = std::min(h - 1, int(std::floor(std::max({v[a], v[b], v[c]}))));
        for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
            const double wb = ((x - u[a]) * (v[c] - v[a]) - (u[c] - u[a]) * (y - v[a])) / area, wc = ((u[b] - u[a]) * (y - v[a]) - (x - u[a]) * (v[b] - v[a])) / area, wa = 1 - wb - wc;
            if (wa < -1e-6 || wb < -1e-6 || wc < -1e-6) continue;
            const float d = float(1 / (wa / z[a] + wb / z[b] + wc / z[c]));
            float& at = depth[size_t(y) * size_t(w) + size_t(x)];
            if (at == 0 || d < at) at = d;
        }
    }
}

// The cameras of frames whose face is not seen (the head bent down to show its top), from the detail of hair and skin they share
// with frames whose cameras are known (head_track.cpp). cams: head -> camera; placed: those that are known, and then those
// that were found. Returns how many were found; error: the sightings' median distance from where the cameras put them, pixels.
vector<Spot> find_spots(const Frame& frame, int width, int height);
int track_frames(const avc_maker& maker, double f, double cx, double cy, vector<Camera>& cams, vector<char>& placed, int threads, double& error);

} // namespace avc::head

struct avc_maker {
    double focal;
    int width = 0, height = 0, hw = 0, hh = 0;          // full and half size
    std::vector<avc::head::Frame> frames;
    struct Look { double open; bool lens; };
    std::vector<Look> looks;                            // how far open the eyes are in further frames from straight on
    std::vector<double> bare[2];                        // the upper and the lower teeth that show, in pupils' distances, per frame that bares them
    std::mutex adding;                                  // frames may come from several threads
};
