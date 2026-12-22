// See avatar_core_make.h. The shape's steps are those of tools/avatar_from_video.py (fit_ears, reshape, smooth_neck,
// fit_under_chin, tone_by_place), where their reasons are told; what is different here is said beside each.
#include "avatar_core_make.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "avatar_core_avatar.h"
#include "avatar_core_scan.h"
#include "avatar_core_texture.h"
#include "caught.h"
#include "internal.h"

namespace {

using std::vector;

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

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

double middle_of(vector<double> v, double share = 0.5) {
    if (v.empty()) return 0;
    const size_t k = std::min(v.size() - 1, size_t(share * double(v.size())));
    std::nth_element(v.begin(), v.begin() + long(k), v.end());
    return v[k];
}

void side_by_side(int count, int threads, const std::function<void(int, int)>& work) {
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
Lay similarity(const vector<V3>& a, const vector<V3>& b, bool sized = true) {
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

const int JAW_LINE[] = {172, 136, 150, 149, 176, 148, 152, 377, 400, 378, 379, 365, 397};
const int EYE_RINGS[2][16] = {{263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466},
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

struct Frame {
    vector<unsigned char> rgb;                          // full size
    vector<unsigned char> small, mask;                  // half size: the picture, and where the head is
    vector<unsigned char> part[3];                      // half size, 0..255: hair, skin of the body, skin of the face
    vector<float> marks;                                // 478 x 2
    float sharpness = 0;
};

struct Camera {
    double R[9], t[3];
    V3 to(V3 p) const { return {R[0] * p.x + R[1] * p.y + R[2] * p.z + t[0], R[3] * p.x + R[4] * p.y + R[5] * p.z + t[1], R[6] * p.x + R[7] * p.y + R[8] * p.z + t[2]}; }
    V3 eye() const { return {-(R[0] * t[0] + R[3] * t[1] + R[6] * t[2]), -(R[1] * t[0] + R[4] * t[1] + R[7] * t[2]), -(R[2] * t[0] + R[5] * t[1] + R[8] * t[2])}; }
};

// How far the surface is along every pixel's ray, 0 where there is none.
void draw_depth(const vector<V3>& p, const vector<int>& t, const Camera& cam, double f, double cx, double cy, int w, int h, vector<float>& depth) {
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

double sample(const vector<unsigned char>& picture, int w, int h, int channels, int c, double u, double v) {
    const double x = std::min(std::max(u, 0.0), w - 1.001), y = std::min(std::max(v, 0.0), h - 1.001);
    const int x0 = int(x), y0 = int(y);
    const double fx = x - x0, fy = y - y0;
    const unsigned char* p = &picture[(size_t(y0) * size_t(w) + size_t(x0)) * size_t(channels) + size_t(c)];
    const size_t down = size_t(w) * size_t(channels), right = size_t(channels);
    return (p[0] * (1 - fx) + p[right] * fx) * (1 - fy) + (p[down] * (1 - fx) + p[down + right] * fx) * fy;
}

} // namespace

struct avc_maker {
    double focal;
    int width = 0, height = 0, hw = 0, hh = 0;          // full and half size
    vector<Frame> frames;
};

avc_maker* avc_maker_create(double focal) { auto* m = new avc_maker(); m->focal = focal; return m; }
void avc_maker_free(avc_maker* maker) { delete maker; }

int avc_maker_add(avc_maker* m, const unsigned char* pixels, int width, int height, int channels, int row_bytes, const float* landmarks,
                  const float* hair, const float* body, const float* face, int mw, int mh, float sharpness) {
    if (!m || !pixels || !landmarks || !hair || !body || !face || width < 64 || height < 64 || (channels != 3 && channels != 4 && channels != -4) || mw < 2 || mh < 2) return 1;
    if (m->frames.empty()) { m->width = width; m->height = height; m->hw = width / 2; m->hh = height / 2; }
    if (width != m->width || height != m->height) return 1;
    try {
        Frame f;
        const size_t w = size_t(width), h = size_t(height), hw = size_t(m->hw), hh = size_t(m->hh);
        f.rgb.resize(w * h * 3);
        for (size_t y = 0; y < h; ++y) {
            const unsigned char* from = pixels + y * size_t(row_bytes);
            unsigned char* to = &f.rgb[y * w * 3];
            if (channels == 3) std::memcpy(to, from, w * 3);
            else for (size_t x = 0; x < w; ++x, from += 4, to += 3) { to[0] = from[channels < 0 ? 2 : 0]; to[1] = from[1]; to[2] = from[channels < 0 ? 0 : 2]; }
        }
        f.small.resize(hw * hh * 3);
        for (size_t y = 0; y < hh; ++y) for (size_t x = 0; x < hw; ++x) for (size_t c = 0; c < 3; ++c) {
            const unsigned char* p = &f.rgb[(2 * y * w + 2 * x) * 3 + c];
            f.small[(y * hw + x) * 3 + c] = (unsigned char)((p[0] + p[3] + p[3 * w] + p[3 * w + 3] + 2) / 4);
        }
        f.mask.resize(hw * hh);
        avc_scan_head_mask(hair, body, face, mw, mh, m->hw, m->hh, f.mask.data());
        const float* given[3] = {hair, body, face};
        for (int k = 0; k < 3; ++k) {
            f.part[k].resize(hw * hh);
            for (size_t y = 0; y < hh; ++y) for (size_t x = 0; x < hw; ++x) {
                const double u = std::min(std::max((double(x) + 0.5) * mw / double(hw) - 0.5, 0.0), mw - 1.001), v = std::min(std::max((double(y) + 0.5) * mh / double(hh) - 0.5, 0.0), mh - 1.001);
                const size_t a = size_t(v) * size_t(mw) + size_t(u);
                const double fu = u - std::floor(u), fv = v - std::floor(v);
                const float* q = given[k] + a;
                f.part[k][y * hw + x] = (unsigned char)std::lround(255 * clamp01((q[0] * (1 - fu) + q[1] * fu) * (1 - fv) + (q[mw] * (1 - fu) + q[mw + 1] * fu) * fv));
            }
        }
        f.marks.assign(landmarks, landmarks + 2 * AVC_LANDMARKS);
        f.sharpness = sharpness;
        m->frames.push_back(std::move(f));
        return 0;
    } catch (...) { return 1; }
}

avc_make_options avc_make_default_options(void) {
    avc_make_options o = {};
    o.surface_views = 24;
    o.surface_grid = 170;
    o.thorough = 0;
    return o;
}

namespace {

// Everything one making needs; the steps in order.
struct Making {
    avc_maker& m;
    const avc_template* tpl;
    avc_make_options opt;
    avc_make_report& rep;
    int threads;
    Head head;
    double f = 0, cx = 0, cy = 0;
    vector<Camera> cams;                // of every frame, in the measured surface's axes; then in the finished head's
    vector<char> good;                  // its camera was found and the neck is straight in it
    vector<double> yaw, up;             // where each frame looks from, degrees; up: the camera's height
    vector<V3> S, SN;                   // the measured surface's vertices and normals
    vector<int> ST;                     // its triangles (the largest piece)
    vector<float> skin, haired;         // per vertex of it, 0..1
    vector<vector<float>> depth;        // half size, per frame that is used
    vector<int> fitting, painting;      // frames

    Making(avc_maker& maker, const avc_template* t, const avc_make_options& o, avc_make_report& r) : m(maker), tpl(t), opt(o), rep(r), head(t) {
        threads = o.threads > 0 ? o.threads : std::max(1, int(std::thread::hardware_concurrency()));
    }

    void find_cameras() {
        const int n = int(m.frames.size());
        // Of the masks the search only asks whether a corner of the skin's detail lies on the head: full size, from the half.
        vector<vector<unsigned char>> masks(static_cast<size_t>(n));
        vector<avc_scan_frame> list(static_cast<size_t>(n));
        for (int k = 0; k < n; ++k) {
            const Frame& fr = m.frames[size_t(k)];
            auto& big = masks[size_t(k)];
            big.resize(size_t(m.width) * size_t(m.height));
            for (int y = 0; y < m.height; ++y) for (int x = 0; x < m.width; ++x)
                big[size_t(y) * size_t(m.width) + size_t(x)] = fr.mask[size_t(std::min(y / 2, m.hh - 1)) * size_t(m.hw) + size_t(std::min(x / 2, m.hw - 1))];
            list[size_t(k)] = {fr.rgb.data(), big.data(), fr.marks.data(), m.width, m.height};
        }
        avc_scan_cameras c = {};
        char why[256] = "";
        if (avc_scan_find_cameras(tpl, list.data(), n, m.focal, threads, &c, why, sizeof(why)) != 0) throw std::runtime_error(why);
        f = c.focal; cx = c.cx; cy = c.cy;
        rep.focal = f; rep.camera_error = c.error;
        for (int i = 0; i < head.N; ++i) head.P[size_t(i)] = {c.points[3 * i], c.points[3 * i + 1], c.points[3 * i + 2]};
        V3 centre;
        int marks = 0;
        for (int l = 0; l < 468; ++l) if (head.sound(l)) { centre = centre + head.mark(l); ++marks; }
        centre = centre * (1.0 / std::max(marks, 1));
        cams.resize(size_t(n)); good.assign(size_t(n), 0); yaw.assign(size_t(n), 0); up.assign(size_t(n), 0);
        rep.frames = n;
        for (int k = 0; k < n; ++k) {
            std::copy(c.rotations + 9 * k, c.rotations + 9 * k + 9, cams[size_t(k)].R);
            std::copy(c.translations + 3 * k, c.translations + 3 * k + 3, cams[size_t(k)].t);
            const V3 e = cams[size_t(k)].eye() - centre;
            yaw[size_t(k)] = std::atan2(e.x, -e.y) * 57.29578;
            up[size_t(k)] = std::asin(e.z / std::max(length(e), 1e-9)) * 57.29578;
            rep.placed += c.placed[k];
            // With the chin raised far the neck bends under the head: no longer one solid thing.
            good[size_t(k)] = c.placed[k] && up[size_t(k)] > -32;
        }
        avc_scan_cameras_free(&c);
        if (std::count(good.begin(), good.end(), 1) < 8) throw std::runtime_error("too few frames whose place round the head could be found");
    }

    // The sharpest good frame near a direction, or -1. level: the camera's height wanted.
    int seen_from(double way, double level, double reach) const {
        int best = -1;
        double most = -1;
        for (size_t k = 0; k < cams.size(); ++k) {
            const double a = yaw[k] - way, b = up[k] - level;
            if (!good[k] || std::fabs(a) > reach || std::fabs(b) > 18) continue;
            const double s = m.frames[k].sharpness * std::exp(-0.5 * a * a / 36 - 0.5 * b * b / 64);
            if (s > most) { most = s; best = int(k); }
        }
        return best;
    }

    void measure_surface() {
        // Frames spread over the directions: the most frontal first, then always the one furthest from those taken.
        vector<V3> way(cams.size());
        for (size_t k = 0; k < cams.size(); ++k) { const double a = yaw[k] / 57.29578, b = up[k] / 57.29578; way[k] = {std::sin(a) * std::cos(b), -std::cos(a) * std::cos(b), std::sin(b)}; }
        vector<int> views;
        vector<double> gap(cams.size(), 1e9);
        int at = -1;
        for (size_t k = 0; k < cams.size(); ++k) if (good[k] && (at < 0 || way[k].y < way[size_t(at)].y)) at = int(k);
        while (at >= 0 && int(views.size()) < opt.surface_views) {
            views.push_back(at);
            int far = -1;
            for (size_t k = 0; k < cams.size(); ++k) {
                if (!good[k]) continue;
                gap[k] = std::min(gap[k], length(way[k] - way[size_t(at)]));
                if (gap[k] > 0 && (far < 0 || gap[k] > gap[size_t(far)])) far = int(k);
            }
            at = far;
        }
        rep.surface_views = int(views.size());
        vector<avc_scan_view> list;
        for (int k : views) {
            const Frame& fr = m.frames[size_t(k)];
            avc_scan_view v = {};
            v.rgb = fr.small.data(); v.mask = fr.mask.data(); v.width = m.hw; v.height = m.hh;
            v.fx = v.fy = f / 2; v.cx = (cx + 0.5) / 2 - 0.5; v.cy = (cy + 0.5) / 2 - 0.5;
            std::copy(cams[size_t(k)].R, cams[size_t(k)].R + 9, v.R);
            std::copy(cams[size_t(k)].t, cams[size_t(k)].t + 3, v.t);
            list.push_back(v);
        }
        avc_scan_options o = avc_scan_default_options();
        if (!opt.thorough) { o.neighbours = 4; o.iterations = 2; o.window = 4; }
        o.grid = opt.surface_grid;
        o.threads = threads;
        avc_scan_mesh mesh = {};
        char why[256] = "";
        if (avc_scan_head(list.data(), int(list.size()), &o, &mesh, nullptr, why, sizeof(why)) != 0) throw std::runtime_error(why);
        S.resize(size_t(mesh.vertex_count)); SN.resize(S.size());
        for (size_t i = 0; i < S.size(); ++i) {
            S[i] = {mesh.positions[3 * i], mesh.positions[3 * i + 1], mesh.positions[3 * i + 2]};
            SN[i] = {mesh.normals[3 * i], mesh.normals[3 * i + 1], mesh.normals[3 * i + 2]};
        }
        // Its largest piece.
        vector<int> root(S.size());
        for (size_t i = 0; i < root.size(); ++i) root[i] = int(i);
        std::function<int(int)> top = [&](int i) { while (root[size_t(i)] != i) { root[size_t(i)] = root[size_t(root[size_t(i)])]; i = root[size_t(i)]; } return i; };
        for (int k = 0; k < mesh.triangle_count; ++k) for (int j = 1; j < 3; ++j) root[size_t(top(mesh.triangles[3 * k + j]))] = top(mesh.triangles[3 * k]);
        vector<int> count(S.size(), 0);
        for (int k = 0; k < mesh.triangle_count; ++k) ++count[size_t(top(mesh.triangles[3 * k]))];
        const int largest = int(std::max_element(count.begin(), count.end()) - count.begin());
        for (int k = 0; k < mesh.triangle_count; ++k) if (top(mesh.triangles[3 * k]) == largest) ST.insert(ST.end(), mesh.triangles + 3 * k, mesh.triangles + 3 * k + 3);
        avc_scan_mesh_free(&mesh);
        rep.surface_vertices = int(S.size());
        if (ST.size() < 3000) throw std::runtime_error("the frames gave no surface of the head");

        // How far the surface is in every frame that will be looked at, and what each of its places is.
        depth.resize(cams.size());
        side_by_side(int(cams.size()), threads, [&](int a, int b) {
            for (int k = a; k < b; ++k) if (good[size_t(k)]) draw_depth(S, ST, cams[size_t(k)], f / 2, (cx + 0.5) / 2 - 0.5, (cy + 0.5) / 2 - 0.5, m.hw, m.hh, depth[size_t(k)]);
        });
        skin.assign(S.size(), 0); haired.assign(S.size(), 0);
        side_by_side(int(S.size()), threads, [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                double sum[3] = {0, 0, 0}, weight = 0;
                for (int k : views) {
                    int x, y;
                    const double facing = sees(k, S[size_t(i)], SN[size_t(i)], x, y);
                    if (facing < 0.2) continue;
                    const size_t at = size_t(y) * size_t(m.hw) + size_t(x);
                    for (int c = 0; c < 3; ++c) sum[c] += facing * m.frames[size_t(k)].part[c][at] / 255.0;
                    weight += facing;
                }
                if (weight <= 0) continue;
                haired[size_t(i)] = float(sum[0] / weight);
                skin[size_t(i)] = float(clamp01((sum[1] + sum[2] - sum[0]) / weight));
            }
        });
        if (opt.debug_folder) leave_surface();
    }

    // How squarely frame k sees a place of the surface (0: not at all), and where, in its half-size picture.
    double sees(int k, V3 p, V3 n, int& x, int& y) const {
        const Camera& c = cams[size_t(k)];
        const V3 q = c.to(p);
        if (q.z < 0.02) return 0;
        x = int(std::lround(f / 2 * q.x / q.z + (cx + 0.5) / 2 - 0.5)); y = int(std::lround(f / 2 * q.y / q.z + (cy + 0.5) / 2 - 0.5));
        if (x < 2 || y < 2 || x >= m.hw - 2 || y >= m.hh - 2) return 0;
        const float d = depth[size_t(k)][size_t(y) * size_t(m.hw) + size_t(x)];
        if (!(d > 0) || std::fabs(d - q.z) > 0.004) return 0;
        return std::max(0.0, dot(unit(c.eye() - p), n));
    }

    void leave_surface() const {
        const std::string name = std::string(opt.debug_folder) + "/surface.obj";
        FILE* o = std::fopen(name.c_str(), "w");
        if (!o) return;
        for (size_t i = 0; i < S.size(); ++i) std::fprintf(o, "v %.5f %.5f %.5f %.3f %.3f 0\n", S[i].x, S[i].y, S[i].z, skin[i], haired[i]);
        for (size_t k = 0; k < ST.size(); k += 3) std::fprintf(o, "f %d %d %d\n", ST[k] + 1, ST[k + 1] + 1, ST[k + 2] + 1);
        std::fclose(o);
    }

    // The template's head fitted to real frames: their landmarks, and the surface as each frame's depth.
    void fit() {
        vector<double> levels;
        for (size_t k = 0; k < cams.size(); ++k) if (good[k] && std::fabs(yaw[k]) < 20 && std::fabs(up[k]) < 22) levels.push_back(up[k]);
        const double level = std::min(std::max(middle_of(levels), -5.0), 12.0);
        for (double way : {0.0, 35.0, -35.0, 20.0, -20.0}) {
            const int k = seen_from(way, level, 15);
            if (k >= 0 && std::find(fitting.begin(), fitting.end(), k) == fitting.end()) fitting.push_back(k);
        }
        if (fitting.size() < 2 || std::fabs(yaw[size_t(fitting[0])]) > 15) throw std::runtime_error("no frame that shows the face from the front");
        rep.fit_views = int(fitting.size());
        vector<avc_view> views;
        for (int k : fitting) {
            avc_view v = {};
            v.width = m.width; v.height = m.height;
            v.fx = v.fy = f; v.cx = cx + 0.5; v.cy = cy + 0.5;
            v.landmarks = m.frames[size_t(k)].marks.data();
            v.n_scale = 1;
            v.depth = depth[size_t(k)].data(); v.dw = m.hw; v.dh = m.hh;
            v.dfx = v.dfy = f / 2; v.dcx = (cx + 0.5) / 2; v.dcy = (cy + 0.5) / 2;
            views.push_back(v);
        }
        avc_options o = avc_default_options();
        avc_result r = {};
        char why[256] = "";
        const vector<V3> before = head.P;
        if (avc_fit(tpl, views.data(), int(views.size()), &o, &r, why, sizeof(why)) != 0) throw std::runtime_error(why);
        vector<V3> from, to;
        for (int l = 0; l < 468; ++l) if (head.sound(l)) from.push_back(head.mark(l));
        for (int i = 0; i < head.N; ++i) head.P[size_t(i)] = {r.points[3 * i], r.points[3 * i + 1], r.points[3 * i + 2]};
        avc_result_free(&r);
        for (int l = 0; l < 468; ++l) if (head.sound(l)) to.push_back(head.mark(l));
        lay_surface(similarity(from, to));
    }

    // The surface, its cameras and its depths carried onto the fitted face: by the landmarks, then by sliding (ICP).
    void lay_surface(Lay lay) {
        vector<V3> marks;
        V3 centre;
        for (int l = 0; l < 468; ++l) if (head.sound(l)) { marks.push_back(head.mark(l)); centre = centre + marks.back(); }
        centre = centre * (1.0 / double(marks.size()));
        const Dots spots(marks, 0.012);
        vector<V3> face;
        for (int v : tpl->skin) if (spots.nearest(head.P[size_t(v)], 0.012) < 0.012) face.push_back(head.P[size_t(v)]);
        const vector<V3> own = S;
        vector<double> far(face.size());
        for (int round = 0; round < 15; ++round) {
            for (size_t i = 0; i < S.size(); ++i) S[i] = lay(own[i]);
            vector<int> near;
            for (size_t k = 0; k < ST.size(); k += 3) if (length(S[size_t(ST[k])] - centre) < 0.16) near.insert(near.end(), {ST[k], ST[k + 1], ST[k + 2]});
            Surface cloud;
            cloud.build(S, near);
            vector<Surface::Hit> hits(face.size());
            side_by_side(int(face.size()), threads, [&](int a, int b) { for (int i = a; i < b; ++i) { hits[size_t(i)] = cloud.nearest(face[size_t(i)], 0.03); far[size_t(i)] = hits[size_t(i)].far; } });
            const double limit = std::min(0.008, 2.5 * middle_of(far));
            vector<V3> a, b;
            for (size_t i = 0; i < face.size(); ++i) if (hits[i].tri >= 0 && far[i] < limit) { a.push_back(hits[i].at); b.push_back(face[i]); }
            if (a.size() < 200) throw std::runtime_error("the surface does not lie on the face");
            lay = lay.then(similarity(a, b));
        }
        for (size_t i = 0; i < S.size(); ++i) { S[i] = lay(own[i]); SN[i] = lay.turn(SN[i]); }
        for (size_t k = 0; k < cams.size(); ++k) {          // x' = s (R x + t), with x = Q^T (X - T) / s
            Camera c = cams[k], o;
            for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) { o.R[3 * i + j] = 0; for (int q = 0; q < 3; ++q) o.R[3 * i + j] += c.R[3 * i + q] * lay.R[3 * j + q]; }
            const double T[3] = {lay.t.x, lay.t.y, lay.t.z};
            for (int i = 0; i < 3; ++i) o.t[i] = lay.s * c.t[i] - (o.R[3 * i] * T[0] + o.R[3 * i + 1] * T[1] + o.R[3 * i + 2] * T[2]);
            cams[k] = o;
            for (float& d : depth[k]) d = float(d * lay.s);
        }
    }

    // Triangles of the surface near the head whose vertices pass.
    template <class F> vector<int> pieces(F&& passes) const {
        vector<int> out;
        for (size_t k = 0; k < ST.size(); k += 3) if (passes(size_t(ST[k]), size_t(ST[k + 1]), size_t(ST[k + 2]))) out.insert(out.end(), {ST[k], ST[k + 1], ST[k + 2]});
        return out;
    }

    void fit_ears() {
        const vector<char> ears = head.ears();
        Surface cloud;
        cloud.build(S, pieces([&](size_t a, size_t b, size_t c) { return skin[a] + skin[b] + skin[c] > 1.5; }));
        const vector<V3> old_normals = head.normals();
        rep.ears_mm[0] = rep.ears_mm[1] = -1;
        for (int side = 0; side < 2; ++side) {
            vector<char> region(size_t(head.N), 0);
            int cores = 0;
            for (int v : head.verts) if (ears[size_t(v)] && (head.P[size_t(v)].x > 0) == (side == 1)) { region[size_t(v)] = 1; ++cores; }
            if (cores < 50 || cloud.empty()) continue;
            const vector<char> core = region;
            auto anywhere = [](int) { return true; };
            for (int k = 0; k < 3; ++k) head.grow(region, anywhere);
            vector<char> all = region;
            head.grow(all, anywhere);
            vector<int> idx;
            for (int v : head.verts) if (all[size_t(v)]) idx.push_back(v);
            const Cloth cloth(head.N, idx, head.edges);
            const size_t n = idx.size();
            vector<V3> P(n), Q(n);
            for (size_t i = 0; i < n; ++i) P[i] = head.P[size_t(idx[i])];

            // As one piece.
            Lay lay;
            auto apart = [&](const vector<V3>& x) { vector<double> d; for (size_t i = 0; i < n; ++i) if (core[size_t(idx[i])]) d.push_back(cloud.nearest(x[i], 0.04).far); return middle_of(d); };
            const double before = apart(P);
            for (int round = 0; round < 40; ++round) {
                vector<Surface::Hit> hits(n);
                vector<double> far;
                side_by_side(int(n), threads, [&](int a, int b) { for (int i = a; i < b; ++i) { Q[size_t(i)] = lay(P[size_t(i)]); if (core[size_t(idx[size_t(i)])]) hits[size_t(i)] = cloud.nearest(Q[size_t(i)], 0.04); } });
                for (size_t i = 0; i < n; ++i) if (core[size_t(idx[i])]) far.push_back(hits[i].far);
                const double limit = std::min(0.015, std::max(0.004, 2.5 * middle_of(far)));
                vector<V3> a, b;
                for (size_t i = 0; i < n; ++i) if (core[size_t(idx[i])] && hits[i].tri >= 0 && hits[i].far < limit && dot(cloud.facing[size_t(hits[i].tri)], lay.turn(old_normals[size_t(idx[i])])) > 0.2) { a.push_back(Q[i]); b.push_back(hits[i].at); }
                if (a.size() < 50) break;
                Lay step = similarity(a, b);
                const double size = std::min(std::max(step.s * lay.s, 0.6), 1.4) / lay.s;
                if (size != step.s) {               // held: the shift goes with the size
                    V3 ma, mb;
                    for (size_t i = 0; i < a.size(); ++i) { ma = ma + a[i]; mb = mb + b[i]; }
                    step.s = size;
                    step.t = mb * (1.0 / double(a.size())) - step.turn(ma * (1.0 / double(a.size()))) * size;
                }
                lay = lay.then(step);
            }
            for (size_t i = 0; i < n; ++i) Q[i] = lay(P[i]);
            if (apart(Q) >= before) Q = P;

            // Vertex by vertex, the neighbours' moves held alike, ever less stiffly. The border stays.
            vector<double> move[3];
            for (auto& c : move) c.assign(n, 0);
            const double stages[7][2] = {{20, 0}, {10, 0}, {6, 0.008}, {3, 0.006}, {1.5, 0.005}, {1.5, 0.004}, {1.5, 0.004}};
            const vector<V3> start = head.P;
            for (auto& stage : stages) {
                for (size_t i = 0; i < n; ++i) head.P[size_t(idx[i])] = P[i] + V3{move[0][i], move[1][i], move[2][i]};
                const vector<V3> normal = head.normals();
                vector<V3> want(n);
                vector<double> weight(n, 0), hold(n);
                side_by_side(int(n), threads, [&](int a, int b) {
                    for (int i_ = a; i_ < b; ++i_) {
                        const size_t i = size_t(i_), v = size_t(idx[i]);
                        if (stage[1] == 0) { want[i] = Q[i]; weight[i] = core[v] ? 1 : 0; continue; }
                        if (!region[v]) continue;
                        const auto h = cloud.nearest(head.P[v], stage[1]);
                        if (h.tri < 0 || dot(cloud.facing[size_t(h.tri)], normal[v]) < 0.2) continue;
                        want[i] = h.at; weight[i] = 1;
                    }
                });
                for (size_t i = 0; i < n; ++i) hold[i] = weight[i] + (region[size_t(idx[i])] ? 0 : 1000) + 1e-4;
                for (int c = 0; c < 3; ++c) {
                    vector<double> b(n);
                    for (size_t i = 0; i < n; ++i) { const V3 d = want[i] - P[i]; b[i] = weight[i] * (c == 0 ? d.x : c == 1 ? d.y : d.z); }
                    cloth.solve(hold, stage[0], 0, b, move[c]);
                }
            }
            for (size_t i = 0; i < n; ++i) head.P[size_t(idx[i])] = P[i] + V3{move[0][i], move[1][i], move[2][i]};
            vector<V3> done(n);
            for (size_t i = 0; i < n; ++i) done[i] = head.P[size_t(idx[i])];
            const double after = apart(done);
            if (after > before) head.P = start; else rep.ears_mm[side] = after * 1000;
        }
    }

    // The rest of the bare skin brought to the surface along its normals. Unlike on the Mac, nothing is learnt from the
    // hair's surface (these avatars show the skull, and it came out dented), and skin within 7 mm of hair is not asked: strands
    // over it had made bumps of the forehead.
    void reshape() {
        vector<V3> hair;
        for (size_t i = 0; i < S.size(); ++i) if (haired[i] > 0.3f) hair.push_back(S[i]);
        const Dots strands(hair, 0.007);
        vector<float> bare(S.size());
        for (size_t i = 0; i < S.size(); ++i) bare[i] = skin[i] > 0.05f && strands.nearest(S[i], 0.007) >= 0.007 ? skin[i] : 0;
        Surface cloud;
        cloud.build(S, ST);
        const Cloth cloth(head.N, head.verts, head.edges);
        const size_t n = head.verts.size();
        const vector<char> ears = head.ears(), sockets = head.sockets();
        vector<char> held(n, 0);
        const std::pair<V3, double> away[] = {{(head.mark(33) + head.mark(133)) * 0.5, 0.020}, {(head.mark(362) + head.mark(263)) * 0.5, 0.020}, {(head.mark(13) + head.mark(14)) * 0.5, 0.018},
                                             {head.mark(98), 0.014}, {head.mark(327), 0.014}, {head.mark(2), 0.014}};
        for (size_t i = 0; i < n; ++i) {
            held[i] = ears[size_t(head.verts[i])] || sockets[size_t(head.verts[i])];
            for (auto& [c, r] : away) if (length(head.P[size_t(head.verts[i])] - c) < r) held[i] = 1;
        }
        vector<double> moved(n, 0);
        for (int round = 0; round < 3; ++round) {
            const vector<V3> normal = head.normals();
            vector<double> weight(n, 0), b(n, 0), shift;
            side_by_side(int(n), threads, [&](int from, int to) {
                for (int i_ = from; i_ < to; ++i_) {
                    const size_t i = size_t(i_), v = size_t(head.verts[i]);
                    if (held[i]) continue;
                    const auto h = cloud.nearest(head.P[v], 0.020);
                    if (h.tri < 0 || cloud.value(bare, h) < 0.6 || dot(cloud.facing[size_t(h.tri)], normal[v]) < 0.4) continue;
                    const V3 d = h.at - head.P[v];
                    const double along = dot(d, normal[v]);
                    if (length(d - normal[v] * along) > 0.004 + 0.5 * std::fabs(along)) continue;
                    weight[i] = 1; b[i] = along;
                }
            });
            for (size_t i = 0; i < n; ++i) weight[i] += 0.02 + (held[i] ? 1000 : 0);
            cloth.solve(weight, 2, 6, b, shift);
            for (size_t i = 0; i < n; ++i) {
                const double whole = std::min(std::max(moved[i] + shift[i], -0.025), 0.025), step = whole - moved[i];
                moved[i] = whole;
                head.P[size_t(head.verts[i])] = head.P[size_t(head.verts[i])] + normal[size_t(head.verts[i])] * step;
            }
        }
    }

    void smooth_neck() {
        const size_t N = size_t(head.N);
        vector<V3> base(N);
        for (size_t i = 0; i < N; ++i) base[i] = {tpl->P[3 * i], tpl->P[3 * i + 1], tpl->P[3 * i + 2]};
        const Lay lay = similarity(base, head.P);
        vector<V3> own(N), next(N);
        for (size_t i = 0; i < N; ++i) { base[i] = lay(base[i]); own[i] = head.P[i] - base[i]; }
        const double chin = head.mark(152).z;
        vector<int> every(N);
        for (size_t i = 0; i < N; ++i) every[i] = int(i);
        const Cloth mesh(head.N, every, head.all_edges);
        vector<double> share(N);
        for (size_t i = 0; i < N; ++i) share[i] = ramp((chin - 0.005 - head.P[i].z) / 0.025);
        for (int round = 0; round < 200; ++round) {
            for (size_t i = 0; i < N; ++i) {
                next[i] = own[i];
                if (share[i] <= 0 || mesh.degree(i) == 0) continue;
                V3 sum;
                for (int e = mesh.start[i]; e < mesh.start[i + 1]; ++e) sum = sum + own[size_t(mesh.next[size_t(e)])];
                next[i] = own[i] + (sum * (1.0 / mesh.degree(i)) - own[i]) * (0.5 * share[i]);
            }
            own.swap(next);
        }
        for (size_t i = 0; i < N; ++i) head.P[i] = base[i] + own[i];
    }

    // The surface's open edge, where the masks cut it: ragged, and nothing near it counts.
    Dots rim() const {
        vector<std::array<int, 2>> e;
        for (size_t k = 0; k < ST.size(); k += 3) for (int j = 0; j < 3; ++j) { const int a = ST[k + size_t(j)], b = ST[k + size_t((j + 1) % 3)]; e.push_back({std::min(a, b), std::max(a, b)}); }
        std::sort(e.begin(), e.end());
        vector<V3> at;
        for (size_t i = 0; i < e.size();) { size_t j = i; while (j < e.size() && e[j] == e[i]) ++j; if (j - i == 1) at.push_back(S[size_t(e[i][0])]); i = j; }
        // The grid closes the surface where the masks end, so there is no open edge to find in most scans: there the edge is where
        // the surface turns to clothing, which is neither skin nor hair.
        for (size_t i = 0; i < S.size(); ++i) if (skin[i] < 0.15f && haired[i] < 0.3f) at.push_back(S[i]);
        return Dots(at, 0.01);
    }

    void fit_under_chin() {
        const Jaw jaw(head);
        const Dots edge = rim();
        vector<char> near(S.size());
        side_by_side(int(S.size()), threads, [&](int a, int b) { for (int i = a; i < b; ++i) near[size_t(i)] = edge.nearest(S[size_t(i)], 0.010) < 0.010; });
        Surface cloud, whole;
        cloud.build(S, pieces([&](size_t a, size_t b, size_t c) { return !near[a] && !near[b] && !near[c]; }));
        whole.build(S, ST);
        if (cloud.empty()) return;
        const Cloth cloth(head.N, head.verts, head.edges);
        const size_t n = head.verts.size();
        vector<double> region(n), beyond(n), hold(n);
        side_by_side(int(n), threads, [&](int a, int b) {
            for (int i_ = a; i_ < b; ++i_) {
                const size_t i = size_t(i_);
                const V3 p = head.P[size_t(head.verts[i])];
                region[i] = ramp((jaw(p.x) + 0.010 - p.z) / 0.010);
                const auto h = whole.nearest(p, 0.025);
                beyond[i] = h.tri < 0 || edge.nearest(h.at, 0.006) < 0.006 ? 1 : 0;
            }
        });
        for (int round = 0; round < 6; ++round) {
            const vector<double> was = beyond;
            for (size_t i = 0; i < n; ++i) {
                double sum = 0;
                for (int e = cloth.start[i]; e < cloth.start[i + 1]; ++e) sum += was[size_t(cloth.next[size_t(e)])];
                beyond[i] = std::max(was[i], 0.7 * sum / std::max(cloth.degree(i), 1));
            }
        }
        for (size_t i = 0; i < n; ++i) hold[i] = 0.02 + 100 * std::max(1 - region[i], beyond[i]);
        for (int round = 0; round < 6; ++round) {
            const vector<V3> normal = head.normals();
            vector<double> weight(n, 0), full(n);
            vector<V3> to(n);
            side_by_side(int(n), threads, [&](int a, int b) {
                for (int i_ = a; i_ < b; ++i_) {
                    const size_t i = size_t(i_), v = size_t(head.verts[i]);
                    if (region[i] <= 0) continue;
                    const auto h = cloud.nearest(head.P[v], 0.040);
                    if (h.tri < 0 || dot(cloud.facing[size_t(h.tri)], normal[v]) < 0.3) continue;
                    weight[i] = region[i]; to[i] = h.at - head.P[v];
                }
            });
            vector<double> shift[3];
            for (size_t i = 0; i < n; ++i) full[i] = weight[i] + hold[i];
            for (int c = 0; c < 3; ++c) {
                vector<double> b(n);
                for (size_t i = 0; i < n; ++i) b[i] = weight[i] * (c == 0 ? to[i].x : c == 1 ? to[i].y : to[i].z);
                cloth.solve(full, 3, 14, b, shift[c]);
            }
            for (size_t i = 0; i < n; ++i) { V3& p = head.P[size_t(head.verts[i])]; p = p + V3{shift[0][i], shift[1][i], shift[2][i]}; }
        }
    }

    void measure_face() {
        vector<V3> marks;
        for (int l = 0; l < 468; ++l) if (head.sound(l)) marks.push_back(head.mark(l));
        const Dots spots(marks, 0.012);
        Surface whole;
        whole.build(S, ST);
        vector<double> far;
        for (int v : tpl->skin) if (spots.nearest(head.P[size_t(v)], 0.012) < 0.012) far.push_back(whole.nearest(head.P[size_t(v)], 0.03).far);
        rep.surface_mm = middle_of(far) * 1000;
    }

    // ---- the skin

    // Which place of the head every texel of a part shows: the triangle (index into the template's), and where in it.
    struct Texels { vector<int> tri; vector<float> w; };
    Texels texels(const vector<int>& part, int size) const {
        Texels o;
        o.tri.assign(size_t(size) * size_t(size), -1);
        o.w.assign(o.tri.size() * 2, 0);
        double least = 1e9;             // the back of the head lies on the texture's second tile: u from 1 to 2
        for (int t : part) for (int j = 0; j < 3; ++j) least = std::min(least, double(tpl->uv[2 * size_t(tpl->tri_corners[3 * size_t(t) + size_t(j)])]));
        const double tile = std::floor(least + 1e-4);
        for (int t : part) {
            double x[3], y[3];
            for (int j = 0; j < 3; ++j) { const float* uv = &tpl->uv[2 * size_t(tpl->tri_corners[3 * size_t(t) + size_t(j)])]; x[j] = (uv[0] - tile) * size - 0.5; y[j] = (1.0 - uv[1]) * size - 0.5; }
            const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (std::fabs(area) < 1e-12) continue;
            const int c0 = std::max(int(std::floor(std::min({x[0], x[1], x[2]}))), 0), c1 = std::min(int(std::ceil(std::max({x[0], x[1], x[2]}))), size - 1);
            const int r0 = std::max(int(std::floor(std::min({y[0], y[1], y[2]}))), 0), r1 = std::min(int(std::ceil(std::max({y[0], y[1], y[2]}))), size - 1);
            for (int r = r0; r <= r1; ++r) for (int c = c0; c <= c1; ++c) {
                const double b0 = ((x[1] - c) * (y[2] - r) - (x[2] - c) * (y[1] - r)) / area, b1 = ((x[2] - c) * (y[0] - r) - (x[0] - c) * (y[2] - r)) / area;
                if (b0 < -1e-9 || b1 < -1e-9 || b0 + b1 > 1 + 1e-9) continue;
                const size_t at = size_t(r) * size_t(size) + size_t(c);
                o.tri[at] = t; o.w[2 * at] = float(b0); o.w[2 * at + 1] = float(b1);
            }
        }
        return o;
    }
    template <class T> T mixed(const Texels& x, size_t at, const vector<T>& v) const {
        const int* c = &tpl->tris[3 * size_t(x.tri[at])];
        const double a = x.w[2 * at], b = x.w[2 * at + 1];
        return v[size_t(c[0])] * a + v[size_t(c[1])] * b + v[size_t(c[2])] * (1 - a - b);
    }

    // A frame's hair made wider by `by` metres on the head, and its border soft: the segmenter's cells are coarse, and the roots, the
    // loose strands and their shadow lie just outside what it calls hair. 0..1, half size.
    vector<float> wide_hair(size_t k, double by) const {
        const int w = m.hw, h = m.hh;
        const V3 middle = cams[k].to((head.mark(10) + head.mark(152)) * 0.5);
        const int r = std::max(1, int(std::lround(f / 2 * by / std::max(middle.z, 0.05))));
        vector<float> a(size_t(w) * size_t(h)), b(a.size());
        for (size_t i = 0; i < a.size(); ++i) a[i] = float(clamp01((m.frames[k].part[0][i] / 255.0 - 0.12) / 0.3));
        auto lines = [&](bool across, const std::function<void(const float*, float*, int, int)>& work, const vector<float>& from, vector<float>& to) {
            side_by_side(across ? h : w, threads, [&](int p, int q) { for (int i = p; i < q; ++i) { const size_t at = across ? size_t(i) * size_t(w) : size_t(i); work(&from[at], &to[at], across ? w : h, across ? 1 : w); } });
        };
        auto widest = [&](const float* from, float* to, int n, int step) {
            for (int i = 0; i < n; ++i) { float v = 0; for (int j = std::max(0, i - r); j <= std::min(n - 1, i + r); ++j) v = std::max(v, from[long(j) * step]); to[long(i) * step] = v; }
        };
        const int s = std::max(1, r / 2);
        auto soft = [&](const float* from, float* to, int n, int step) {
            double sum = 0; int count = 0;
            for (int j = 0; j < std::min(n, s); ++j) { sum += from[long(j) * step]; ++count; }
            for (int i = 0; i < n; ++i) {
                if (i + s < n) { sum += from[long(i + s) * step]; ++count; }
                if (i - s - 1 >= 0) { sum -= from[long(i - s - 1) * step]; --count; }
                to[long(i) * step] = float(sum / count);
            }
        };
        lines(true, widest, a, b); lines(false, widest, b, a);
        for (int round = 0; round < 2; ++round) { lines(true, soft, a, b); lines(false, soft, b, a); }
        return a;
    }

    // The frame from about the front in which most of the irises shows between the lids, sharply.
    size_t eyes_seen(size_t otherwise) const {
        size_t best = otherwise;
        double most = 0;
        for (size_t k = 0; k < cams.size(); ++k) {
            if (!good[k] || std::fabs(yaw[k]) > 14 || std::fabs(up[k]) > 20) continue;
            const float* l = m.frames[k].marks.data();
            auto apart = [&](int a, int b) { return std::hypot(double(l[2 * a] - l[2 * b]), double(l[2 * a + 1] - l[2 * b + 1])); };
            double seen = 1e9;                      // of the eye that is less open: the lids' gap over the iris' width
            for (auto& e : {std::array<int, 4>{159, 145, 469, 471}, std::array<int, 4>{386, 374, 474, 476}}) seen = std::min(seen, apart(e[0], e[1]) / std::max(apart(e[2], e[3]), 1.0));
            const double score = std::pow(std::min(seen, 0.95), 2) * apart(469, 471) * std::sqrt(double(m.frames[k].sharpness)) * std::exp(-0.5 * yaw[k] * yaw[k] / 64);
            if (score > most) { most = score; best = k; }
        }
        return best;
    }

    void paint(const std::string& static_dir, const std::string& out_dir) {
        const double level = up[size_t(fitting[0])];
        const int front = fitting[0];
        painting = {front};
        auto take = [&](int k) { if (k >= 0 && std::find(painting.begin(), painting.end(), k) == painting.end()) painting.push_back(k); };
        take(seen_from(35, std::min(level, 12.0), 15)); take(seen_from(-35, std::min(level, 12.0), 15));
        take(seen_from(60, 0, 20)); take(seen_from(-60, 0, 20));
        int low = -1;                           // the lowest camera: under the chin
        for (size_t k = 0; k < cams.size(); ++k) if (good[k] && std::fabs(yaw[k]) < 28 && (low < 0 || std::fabs(up[k] + 25) - m.frames[k].sharpness < std::fabs(up[size_t(low)] + 25) - m.frames[size_t(low)].sharpness)) low = int(k);
        take(low);
        rep.skin_views = int(painting.size());

        const size_t count = painting.size(), half = size_t(m.hw) * size_t(m.hh);
        vector<avc_texture_view> views(count);
        vector<vector<float>> marks(count), bare(count), strands(count);
        vector<V3> land(AVC_LANDMARKS);
        for (int l = 0; l < AVC_LANDMARKS; ++l) land[size_t(l)] = head.mark(l);
        double brows = -1e9;
        for (int l : {70, 63, 105, 66, 107, 336, 296, 334, 293, 300}) brows = std::max(brows, land[size_t(l)].z);
        brows += 0.004;
        for (size_t i = 0; i < count; ++i) {
            const size_t k = size_t(painting[i]);
            const Frame& fr = m.frames[k];
            // MediaPipe's own landmarks where it is sure (the eyes are read from them), the finished head's elsewhere. Not every
            // landmark has a place on the head: the strays go to the middle of their eye's sound ones, or of the face's.
            if (std::fabs(yaw[k]) < 40 && up[k] > -20) marks[i] = fr.marks;
            else {
                marks[i].resize(2 * AVC_LANDMARKS);
                double sum[2] = {0, 0}; int n = 0;
                for (int l = 0; l < AVC_LANDMARKS; ++l) {
                    const V3 q = cams[k].to(land[size_t(l)]);
                    marks[i][2 * size_t(l)] = float(f * q.x / q.z + cx + 0.5); marks[i][2 * size_t(l) + 1] = float(f * q.y / q.z + cy + 0.5);
                    if (tpl->valid[size_t(l)]) { sum[0] += marks[i][2 * size_t(l)]; sum[1] += marks[i][2 * size_t(l) + 1]; ++n; }
                }
                for (int l = 0; l < AVC_LANDMARKS; ++l) if (!tpl->valid[size_t(l)]) for (int c = 0; c < 2; ++c) marks[i][2 * size_t(l) + size_t(c)] = float(sum[c] / std::max(n, 1));
                for (auto& ring : EYE_RINGS) {
                    double at[2] = {0, 0}; int sound = 0;
                    for (int l : ring) if (tpl->valid[size_t(l)]) { at[0] += marks[i][2 * size_t(l)]; at[1] += marks[i][2 * size_t(l) + 1]; ++sound; }
                    if (sound) for (int l : ring) if (!tpl->valid[size_t(l)]) for (int c = 0; c < 2; ++c) marks[i][2 * size_t(l) + size_t(c)] = float(at[c] / sound);
                }
            }
            bare[i].resize(half); strands[i].resize(half);
            for (size_t q = 0; q < half; ++q) { bare[i][q] = std::min((fr.part[1][q] + fr.part[2][q]) / 255.0f, 1.0f); strands[i][q] = fr.part[0][q] / 255.0f; }
            // Above the brows what lies near hair counts as hair (its roots and shadow stayed on the bald forehead as marks and as a
            // line); below them the mask is left alone, for the beard.
            const vector<float> wide = wide_hair(k, 0.006);
            const Camera& c = cams[k];
            const V3 eye = c.eye();
            side_by_side(m.hh, threads, [&](int r0, int r1) {
                for (int y = r0; y < r1; ++y) for (int x = 0; x < m.hw; ++x) {
                    const size_t q = size_t(y) * size_t(m.hw) + size_t(x);
                    if (wide[q] <= strands[i][q] || !(depth[k][q] > 0)) continue;
                    const double u = (2 * x + 0.5 - cx) / f, v = (2 * y + 0.5 - cy) / f;
                    const double height = eye.z + depth[k][q] * (c.R[2] * u + c.R[5] * v + c.R[8]);
                    strands[i][q] = std::max(strands[i][q], float(wide[q] * ramp((height - brows) / 0.008)));
                }
            });
            avc_texture_view v = {};
            v.width = m.width; v.height = m.height;
            v.fx = v.fy = f; v.cx = cx + 0.5; v.cy = cy + 0.5;
            v.R = cams[k].R; v.t = cams[k].t;
            v.pixels = fr.rgb.data(); v.channels = 3;
            v.landmarks = marks[i].data();
            v.skin_mask = bare[i].data(); v.hair_mask = strands[i].data();
            v.mw = v.hw = m.hw; v.mh = v.hh = m.hh;
            views[i] = v;
        }
        vector<float> points(size_t(head.N) * 3);
        for (size_t i = 0; i < size_t(head.N); ++i) { points[3 * i] = float(head.P[i].x); points[3 * i + 1] = float(head.P[i].y); points[3 * i + 2] = float(head.P[i].z); }
        avc_texture_options o = avc_default_texture_options();
        o.reach = 0.075;
        o.below_chin = 0.022;
        o.below_fade = 0.022;
        o.detail_sigma = 8;
        o.plain_tone = 1;               // the tone follows the skin beside it in tone_by_place
        avc_texture tex = {};
        char why[256] = "";
        auto must = [&](int failed) { if (failed) { avc_texture_free(&tex); throw std::runtime_error(why); } };
        must(avc_bake_texture(tpl, points.data(), views.data(), int(count), &o, &tex, why, sizeof(why)));
        rep.coverage = tex.coverage;
        vector<unsigned char> back;
        const int back_size = 512;
        try {
            lift_jaw(tex);
            tone_by_place(tex, back, back_size);
            ear_colour(tex);
        } catch (...) { avc_texture_free(&tex); throw; }
        // The eyes are read from the frame that shows them best, which need not be the one the skin's front comes from.
        avc_texture_view look = views[0];
        const size_t open = eyes_seen(size_t(front));
        look.pixels = m.frames[open].rgb.data(); look.landmarks = m.frames[open].marks.data();
        look.R = cams[open].R; look.t = cams[open].t;
        look.skin_mask = look.hair_mask = nullptr;
        float iris[3];
        avc_iris_color(&look, 1, iris);
        std::remove((out_dir + "/iris.rgba").c_str());                      // of an earlier making
        must(avc_write_avatar(tpl, points.data(), tex.rgb, tex.size, tex.skin_tone, iris, static_dir.c_str(), out_dir.c_str(), why, sizeof(why)));
        int picture = 0;
        must(avc_add_eyes(tpl, points.data(), &look, 1, out_dir.c_str(), &picture, why, sizeof(why)));
        avc_skin_grain_options g = avc_default_skin_grain_options();
        g.back_base = back.data();
        g.back_size = back_size * 2;
        g.back_base_size = back_size;
        must(avc_add_skin_grain(&tex, &g, static_dir.c_str(), out_dir.c_str(), nullptr, why, sizeof(why)));
        avc_texture_free(&tex);
    }

    // The edge of the jaw and what lies under it turn away from the room's light, and the frames show them dark: laid on the skin, that
    // is a black band along the beard that stays whatever light the avatar stands in. There the picture is made as bright as
    // the skin or the beard a little higher up on the same side of the face, less a little; its hairs stay, since a place
    // is raised by what lies about it, not by itself. What was dark is also the video's noise, in colour above all: raised, it
    // came out purple and green. So the colour there is that of the skin and beard higher up, and the contrast a third less.
    void lift_jaw(avc_texture& tex) {
        const int size = tex.size;
        const Texels on = texels(tpl->skin_tris, size);
        const Jaw jaw(head);
        const V3 middle = (head.mark(234) + head.mark(454)) * 0.5;
        const int BINS = 48;                            // round the head's upright axis, from ear to ear and a little on
        auto bin = [&](V3 p) { return (std::atan2(p.x - middle.x, middle.y - p.y) + 1.9) / 3.8 * BINS - 0.5; };
        vector<double> above[48];
        V3 colour;                                      // of what lies higher up, over its brightness
        double coloured = 0;
        vector<V3> spots;
        vector<double> light;
        for (int y = 1; y < size; y += 5) for (int x = 1; x < size; x += 5) {
            const size_t at = size_t(y) * size_t(size) + size_t(x);
            if (on.tri[at] < 0 || tex.reached[at] < 60) continue;
            const V3 p = mixed(on, at, head.P);
            const double over = p.z - jaw(p.x);
            if (over > 0.030 || over < -0.05) continue;
            const unsigned char* c = tex.rgb + 3 * at;
            const double l = std::log(0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2] + 4.0);
            spots.push_back(p);
            light.push_back(l);
            const int k = int(std::lround(bin(p)));
            if (over > 0.012 && over < 0.028 && k >= 0 && k < BINS && tex.reached[at] > 200) {
                above[k].push_back(l);
                colour = colour + V3{double(c[0]), double(c[1]), double(c[2])};
                coloured += 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
            }
        }
        if (coloured <= 0) return;
        colour = colour * (1 / coloured);
        // How bright it is higher up, by direction, evened out.
        double wanted[48], known[48];
        for (int k = 0; k < BINS; ++k) { known[k] = std::min(double(above[k].size()) / 40, 1.0); wanted[k] = known[k] > 0 ? middle_of(above[k], 0.4) : 0; }
        for (int round = 0; round < 3; ++round) {
            double w2[48], k2[48];
            for (int k = 0; k < BINS; ++k) {
                double sum = 0, weight = 0;
                for (int j = std::max(k - 2, 0); j <= std::min(k + 2, BINS - 1); ++j) { const double w = known[j] / (1 + std::abs(j - k)); sum += w * wanted[j]; weight += w; }
                w2[k] = weight > 0 ? sum / weight : 0; k2[k] = std::min(weight, 1.0);
            }
            std::copy(w2, w2 + BINS, wanted); std::copy(k2, k2 + BINS, known);
        }
        const Dots near(spots, 0.007);
        const size_t N = size_t(head.N);
        vector<double> raise(N, 0), mean(N, 0);         // by how much, and how bright it is about there now (both logarithms)
        side_by_side(int(head.verts.size()), threads, [&](int from, int to) {
            for (int i = from; i < to; ++i) {
                const size_t v = size_t(head.verts[size_t(i)]);
                const V3 p = head.P[v];
                const double over = p.z - jaw(p.x);
                if (over > 0.022 || over < -0.05) continue;
                const double b = bin(p);
                const int k = std::min(std::max(int(b), 0), BINS - 2);
                const double f = clamp01(b - k), sure = known[k] * (1 - f) + known[k + 1] * f;
                if (b < -0.5 || b > BINS - 0.5 || sure < 0.3) continue;
                double sum = 0; int found = 0;
                near.within(p, 0.007, [&](int j) { sum += light[size_t(j)]; ++found; });
                if (found < 6) continue;
                mean[v] = sum / found;
                const double lack = wanted[k] * (1 - f) + wanted[k + 1] * f + std::log(0.85) - sum / found;
                raise[v] = std::min(std::max(lack, 0.0), std::log(3.2)) * ramp((0.022 - over) / 0.014);
            }
        });
        const Cloth cloth(head.N, head.verts, head.edges);
        for (int round = 0; round < 6; ++round) {
            const vector<double> was = raise;
            for (size_t i = 0; i < cloth.size(); ++i) {
                double sum = 0;
                for (int e = cloth.start[i]; e < cloth.start[i + 1]; ++e) sum += was[size_t(cloth.verts[size_t(cloth.next[size_t(e)])])];
                const size_t v = size_t(cloth.verts[i]);
                raise[v] = 0.5 * was[v] + 0.5 * sum / std::max(cloth.degree(i), 1);
            }
        }
        side_by_side(size, threads, [&](int r0, int r1) {
            for (size_t at = size_t(r0) * size_t(size); at < size_t(r1) * size_t(size); ++at) {
                if (on.tri[at] < 0) continue;
                const double g = mixed(on, at, raise) * tex.reached[at] / 255.0;
                if (g < 0.004) continue;
                unsigned char* to = tex.rgb + 3 * at;
                const double y = 0.2126 * to[0] + 0.7152 * to[1] + 0.0722 * to[2], share = ramp(g / 0.5), m0 = mixed(on, at, mean);
                double l = std::log(y + 4.0);
                if (m0 > 0) l += 0.35 * share * (m0 - l);
                const double bright = std::max(std::exp(l + g) - 4.0, 0.0), k = bright / std::max(y, 1.0), hue[3] = {colour.x, colour.y, colour.z};
                for (size_t c = 0; c < 3; ++c) to[c] = (unsigned char)std::lround(std::min((1 - 0.8 * share) * to[c] * k + 0.8 * share * bright * hue[c], 255.0));
            }
        });
    }

    // The flat tone beyond the frames' reach made to follow the skin beside it.
    void tone_by_place(avc_texture& tex, vector<unsigned char>& back, int back_size) {
        const int size = tex.size;
        const Texels on = texels(tpl->skin_tris, size);
        const double L[3] = {0.2126, 0.7152, 0.0722}, tone[3] = {tex.skin_tone[0], tex.skin_tone[1], tex.skin_tone[2]};
        const double bright = 0.8 * (L[0] * tone[0] + L[1] * tone[1] + L[2] * tone[2]);
        vector<V3> spots, tints;
        for (int y = 1; y < size; y += 6) for (int x = 1; x < size; x += 6) {
            const size_t at = size_t(y) * size_t(size) + size_t(x);
            const unsigned char* c = tex.rgb + 3 * at;
            if (on.tri[at] < 0 || tex.reached[at] < 250 || L[0] * c[0] + L[1] * c[1] + L[2] * c[2] < bright) continue;
            spots.push_back(mixed(on, at, head.P));
            tints.push_back({double(c[0]), double(c[1]), double(c[2])});
        }
        const Dots near(spots, 0.012);
        const Cloth cloth(head.N, head.verts, head.edges);
        const size_t n = head.verts.size();
        vector<double> weight(n), b[3];
        for (auto& c : b) c.resize(n);
        side_by_side(int(n), threads, [&](int from, int to) {
            for (int i_ = from; i_ < to; ++i_) {
                const size_t i = size_t(i_);
                V3 sum; int found = 0;
                near.within(head.P[size_t(head.verts[i])], 0.012, [&](int k) { sum = sum + tints[size_t(k)]; ++found; });
                const bool known = found >= 5;
                const V3 c = known ? sum * (1.0 / found) : V3{tone[0], tone[1], tone[2]};
                weight[i] = 0.003 + (known ? 1000 : 0);
                b[0][i] = 0.003 * tone[0] + (known ? 1000 * c.x : 0); b[1][i] = 0.003 * tone[1] + (known ? 1000 * c.y : 0); b[2][i] = 0.003 * tone[2] + (known ? 1000 * c.z : 0);
            }
        });
        vector<V3> field(size_t(head.N), V3{tone[0], tone[1], tone[2]});
        vector<double> x[3];
        for (int c = 0; c < 3; ++c) cloth.solve(weight, 1, 0, b[c], x[c]);
        for (size_t i = 0; i < n; ++i) field[size_t(head.verts[i])] = {x[0][i], x[1][i], x[2][i]};
        side_by_side(size, threads, [&](int r0, int r1) {
            for (size_t at = size_t(r0) * size_t(size); at < size_t(r1) * size_t(size); ++at) {
                if (on.tri[at] < 0 || tex.reached[at] == 255) continue;
                const V3 c = mixed(on, at, field);
                const double share = 1 - tex.reached[at] / 255.0, d[3] = {c.x - tone[0], c.y - tone[1], c.z - tone[2]};
                for (int k = 0; k < 3; ++k) tex.rgb[3 * at + size_t(k)] = (unsigned char)std::lround(std::min(std::max(tex.rgb[3 * at + size_t(k)] + share * d[k], 0.0), 255.0));
            }
        });
        // The bake left a rim of the one tone round the part, which showed as a line where it meets the back of the head.
        vector<unsigned char> face(tex.rgb, tex.rgb + size_t(size) * size_t(size) * 3);
        vector<char> drawn(size_t(size) * size_t(size));
        for (size_t at = 0; at < drawn.size(); ++at) drawn[at] = on.tri[at] >= 0;
        spread_out(face, drawn, size, 12);
        for (size_t at = 0; at < drawn.size(); ++at) if (drawn[at] && on.tri[at] < 0) std::copy(&face[3 * at], &face[3 * at] + 3, tex.rgb + 3 * at);
        // The back of the head and the neck: a picture of the tone of each place, carried on past the part's edges.
        const Texels behind = texels(tpl->skin_extra_tris, back_size);
        back.assign(size_t(back_size) * size_t(back_size) * 3, 0);
        vector<char> has(size_t(back_size) * size_t(back_size), 0);
        for (size_t at = 0; at < has.size(); ++at) {
            const V3 c = behind.tri[at] >= 0 ? mixed(behind, at, field) : V3{tone[0], tone[1], tone[2]};
            has[at] = behind.tri[at] >= 0;
            const double v[3] = {c.x, c.y, c.z};
            for (int k = 0; k < 3; ++k) back[3 * at + size_t(k)] = (unsigned char)std::lround(std::min(std::max(v[k], 0.0), 255.0));
        }
        spread_out(back, has, back_size, 6);
    }

    // Colours carried outwards, a texel a round, from where there are some.
    static void spread_out(vector<unsigned char>& rgb, vector<char>& has, int size, int rounds) {
        for (int round = 0; round < rounds; ++round) {
            const vector<char> was = has;
            for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
                const size_t at = size_t(y) * size_t(size) + size_t(x);
                if (was[at]) continue;
                const int near[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
                for (auto& q : near) {
                    if (q[0] < 0 || q[1] < 0 || q[0] >= size || q[1] >= size) continue;
                    const size_t from = size_t(q[1]) * size_t(size) + size_t(q[0]);
                    if (!was[from]) continue;
                    for (size_t c = 0; c < 3; ++c) rgb[3 * at + c] = rgb[3 * from + c];
                    has[at] = 1;
                    break;
                }
            }
        }
    }

    // Each ear's colour from the one frame that sees it best: an ear is all folds, and several frames do not agree on it. The frame
    // is brought to the skin beside the ear, and what it does not see of the ear takes the nearest colour it does.
    void ear_colour(avc_texture& tex) {
        const int size = tex.size;
        const Texels on = texels(tpl->skin_tris, size);
        const vector<char> ears = head.ears();
        const vector<V3> normal = head.normals();
        vector<vector<float>> own(cams.size());             // the finished head's own depth in each frame that is tried
        vector<int> skin_faces;
        for (int t : tpl->draw_tris) for (int j = 0; j < 3; ++j) skin_faces.push_back(tpl->tris[3 * size_t(t) + size_t(j)]);
        for (int side = 0; side < 2; ++side) {
            vector<double> share(size_t(head.N), 0);
            vector<int> ear;
            for (int v : head.verts) if (ears[size_t(v)] && (head.P[size_t(v)].x > 0) == (side == 1)) { share[size_t(v)] = 1; ear.push_back(v); }
            if (ear.size() < 50 || rep.ears_mm[side] < 0) continue;
            for (auto& e : head.edges) for (int j = 0; j < 2; ++j) if (share[size_t(e[size_t(j)])] == 1 && share[size_t(e[size_t(1 - j)])] < 0.5) share[size_t(e[size_t(1 - j)])] = 0.5;
            int best = -1;
            double most = 0;
            for (size_t k = 0; k < cams.size(); ++k) {
                if (!good[k] || (yaw[k] > 0) != (side == 1) || std::fabs(yaw[k]) < 25) continue;
                double sum = 0;
                const V3 eye = cams[k].eye();
                for (int v : ear) {
                    int x, y;
                    if (sees(int(k), head.P[size_t(v)], normal[size_t(v)], x, y) <= 0) continue;
                    if (m.frames[k].mask[size_t(y) * size_t(m.hw) + size_t(x)] < 128) continue;
                    sum += std::max(0.0, dot(unit(eye - head.P[size_t(v)]), normal[size_t(v)]));
                }
                sum *= m.frames[k].sharpness;
                if (sum > most) { most = sum; best = int(k); }
            }
            if (best < 0) continue;
            const size_t k = size_t(best);
            const Camera& cam = cams[k];
            const V3 eye = cam.eye();
            draw_depth(head.P, skin_faces, cam, f / 2, (cx + 0.5) / 2 - 0.5, (cy + 0.5) / 2 - 0.5, m.hw, m.hh, own[k]);
            const vector<float> strands = wide_hair(k, 0.002);
            const double dark = 0.25 * (0.2126 * tex.skin_tone[0] + 0.7152 * tex.skin_tone[1] + 0.0722 * tex.skin_tone[2]);
            // Seen by the frame: on the finished head, and on the picture's head. Returns the colour there.
            auto look = [&](V3 p, V3 n, double least, V3& colour) {
                const V3 q = cam.to(p);
                const double u = f * q.x / q.z + cx, v = f * q.y / q.z + cy;
                if (u < 4 || v < 4 || u > m.width - 5 || v > m.height - 5) return false;
                const size_t at = size_t(std::min(int(v / 2 + 0.25), m.hh - 1)) * size_t(m.hw) + size_t(std::min(int(u / 2 + 0.25), m.hw - 1));
                if (m.frames[k].mask[at] < 128 || strands[at] > 0.5f || !(own[k][at] > 0) || q.z > own[k][at] + 0.0025) return false;
                if (dot(unit(eye - p), n) < least) return false;
                colour = {sample(m.frames[k].rgb, m.width, m.height, 3, 0, u, v), sample(m.frames[k].rgb, m.width, m.height, 3, 1, u, v), sample(m.frames[k].rgb, m.width, m.height, 3, 2, u, v)};
                return 0.2126 * colour.x + 0.7152 * colour.y + 0.0722 * colour.z > dark;      // darker: hair behind the ear
            };
            // Beside the ear, on skin the frames reached: how the texture's colours stand to this frame's.
            V3 centre;
            for (int v : ear) centre = centre + head.P[size_t(v)];
            centre = centre * (1.0 / double(ear.size()));
            vector<double> ratio[3];
            for (int y = 2; y < size; y += 5) for (int x = 2; x < size; x += 5) {
                const size_t at = size_t(y) * size_t(size) + size_t(x);
                if (on.tri[at] < 0 || tex.reached[at] < 230) continue;
                const V3 p = mixed(on, at, head.P);
                if (length(p - centre) > 0.075) continue;
                V3 c;
                if (!look(p, unit(mixed(on, at, normal)), 0.5, c) || std::min({c.x, c.y, c.z}) < 20) continue;
                ratio[0].push_back(tex.rgb[3 * at] / c.x); ratio[1].push_back(tex.rgb[3 * at + 1] / c.y); ratio[2].push_back(tex.rgb[3 * at + 2] / c.z);
            }
            double gain[3] = {1, 1, 1};
            if (ratio[0].size() > 60) for (int c = 0; c < 3; ++c) gain[c] = std::min(std::max(middle_of(ratio[c]), 0.6), 1.7);

            int x0 = size, x1 = -1, y0 = size, y1 = -1;
            for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
                const size_t at = size_t(y) * size_t(size) + size_t(x);
                if (on.tri[at] >= 0 && mixed(on, at, share) > 0.01) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
            }
            if (x1 < x0) continue;
            const int w = x1 - x0 + 1, h = y1 - y0 + 1;
            vector<float> colour(size_t(w) * size_t(h) * 3, 0), amount(size_t(w) * size_t(h), 0), seen(size_t(w) * size_t(h), 0);
            side_by_side(h, threads, [&](int r0, int r1) {
                for (int r = r0; r < r1; ++r) for (int c = 0; c < w; ++c) {
                    const size_t at = size_t(r + y0) * size_t(size) + size_t(c + x0), i = size_t(r) * size_t(w) + size_t(c);
                    if (on.tri[at] < 0) continue;
                    const double s = mixed(on, at, share);
                    if (s <= 0.01) continue;
                    amount[i] = float(ramp(s));
                    V3 got;
                    const V3 p = mixed(on, at, head.P), n = unit(mixed(on, at, normal));
                    if (!look(p, n, 0.12, got)) continue;
                    seen[i] = float(ramp((dot(unit(eye - p), n) - 0.12) / 0.2) + 0.02);
                    colour[3 * i] = float(got.x * gain[0]); colour[3 * i + 1] = float(got.y * gain[1]); colour[3 * i + 2] = float(got.z * gain[2]);
                }
            });
            // What it does not see: the colours beside it, carried in ever wider rounds (a pyramid of sums).
            vector<vector<float>> sums = {vector<float>(colour.size())}, weights = {seen};
            for (size_t i = 0; i < seen.size(); ++i) for (size_t c = 0; c < 3; ++c) sums[0][3 * i + c] = colour[3 * i + c] * seen[i];
            vector<std::array<int, 2>> dims = {{w, h}};
            while (dims.back()[0] > 2 || dims.back()[1] > 2) {
                const int pw = dims.back()[0], ph = dims.back()[1], qw = (pw + 1) / 2, qh = (ph + 1) / 2;
                vector<float> s(size_t(qw) * size_t(qh) * 3, 0), g(size_t(qw) * size_t(qh), 0);
                for (int y = 0; y < ph; ++y) for (int x = 0; x < pw; ++x) {
                    const size_t from = size_t(y) * size_t(pw) + size_t(x), to = size_t(y / 2) * size_t(qw) + size_t(x / 2);
                    g[to] += weights.back()[from];
                    for (size_t c = 0; c < 3; ++c) s[3 * to + c] += sums.back()[3 * from + c];
                }
                sums.push_back(s); weights.push_back(g); dims.push_back({qw, qh});
            }
            side_by_side(h, threads, [&](int r0, int r1) {
                for (int r = r0; r < r1; ++r) for (int c = 0; c < w; ++c) {
                    const size_t i = size_t(r) * size_t(w) + size_t(c);
                    if (amount[i] <= 0) continue;
                    double got[3] = {0, 0, 0}, left = 1;
                    for (size_t level = 0; level < sums.size() && left > 0.01; ++level) {
                        const size_t at = size_t(r >> level) * size_t(dims[level][0]) + size_t(c >> level);
                        const double g = weights[level][at];
                        if (g <= 1e-6) continue;
                        const double use = left * (level == 0 ? std::min(g, 1.0) : 1.0 - std::exp(-g));
                        for (size_t q = 0; q < 3; ++q) got[q] += use * sums[level][3 * at + q] / g;
                        left -= use;
                    }
                    if (left > 0.5) continue;
                    unsigned char* to = tex.rgb + 3 * (size_t(r + y0) * size_t(size) + size_t(c + x0));
                    for (size_t q = 0; q < 3; ++q) to[q] = (unsigned char)std::lround(std::min(std::max(to[q] * (1 - amount[i]) + amount[i] * got[q] / (1 - left), 0.0), 255.0));
                    unsigned char& reached = tex.reached[size_t(r + y0) * size_t(size) + size_t(c + x0)];
                    reached = std::max(reached, (unsigned char)std::lround(255 * amount[i]));       // no grain of the forehead over it
                }
            });
        }
    }
};

} // namespace

int avc_maker_make(avc_maker* maker, const avc_template* tpl, const char* static_dir, const char* out_dir, const avc_make_options* options,
                   float* points, avc_make_report* report, char* error, size_t error_size) {
    avc_make_report rep = {};
    try {
        if (!maker || !tpl || !static_dir || !out_dir) throw std::runtime_error("nothing to make an avatar from");
        if (maker->frames.size() < 8) throw std::runtime_error("too few frames");
        const avc_make_options opt = options ? *options : avc_make_default_options();
        Making make(*maker, tpl, opt, rep);
        double began = now();
        auto step = [&](int k, const std::function<void()>& work) {
            if (opt.progress) opt.progress(opt.user, k);
            work();
            const double t = now();
            rep.seconds[k] = t - began;
            began = t;
        };
        step(AVC_MAKE_CAMERAS, [&] { make.find_cameras(); });
        step(AVC_MAKE_SURFACE, [&] { make.measure_surface(); });
        step(AVC_MAKE_SHAPE, [&] { make.fit(); make.fit_ears(); make.reshape(); make.smooth_neck(); make.fit_under_chin(); make.measure_face(); });
        step(AVC_MAKE_SKIN, [&] { make.paint(static_dir, out_dir); });
        if (points) for (int i = 0; i < make.head.N; ++i) { points[3 * i] = float(make.head.P[size_t(i)].x); points[3 * i + 1] = float(make.head.P[size_t(i)].y); points[3 * i + 2] = float(make.head.P[size_t(i)].z); }
        if (report) *report = rep;
        return 0;
    } catch (...) {
        const avc::Caught e;
        if (report) *report = rep;
        if (error && error_size) std::snprintf(error, error_size, "%s", e.what());
        return 1;
    }
}
