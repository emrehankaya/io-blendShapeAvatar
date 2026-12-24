// The person's hair from the surface the frames gave (avatar_core_make.h): what tools/hair_from_capture.py and
// tools/join_hair.py do with Object Capture's model on the Mac, where the reasons for each step are told. Two things are simpler
// here: the surface already lies on the head, in its axes, and what is hair on it is known from the frames' own masks.
//
//   the front piece   the hair of the surface measured with the head upright: its front and its sides
//   the scalp         short hair painted on the head's own skin
//   the crown piece   a cap for the top, from the frames of the bent head, and for the back, which no frame shows, from the sides
#include "head_hair.h"

#include <queue>
#include <random>

namespace avc::head {
namespace {

struct Lab { double L, a, b; };         // as OpenCV gives it for bytes: 0..255, grey at 128

Lab lab_of(double r, double g, double b) {
    auto lin = [](double c) { c = clamp01(c / 255); return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    const double R = lin(r), G = lin(g), B = lin(b);
    const double X = (0.412453 * R + 0.357580 * G + 0.180423 * B) / 0.950456, Y = 0.212671 * R + 0.715160 * G + 0.072169 * B, Z = (0.019334 * R + 0.119193 * G + 0.950227 * B) / 1.088754;
    auto f = [](double t) { return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116; };
    return {(Y > 0.008856 ? 116 * std::cbrt(Y) - 16 : 903.3 * Y) * 2.55, 500 * (f(X) - f(Y)) + 128, 200 * (f(Y) - f(Z)) + 128};
}

V3 rgb_of(Lab c) {
    const double L = c.L / 2.55, fy = (L + 16) / 116, fx = fy + (c.a - 128) / 500, fz = fy - (c.b - 128) / 200;
    auto g = [](double t) { return t > 0.206893 ? t * t * t : (t - 16.0 / 116) / 7.787; };
    const double X = 0.950456 * g(fx), Y = L > 7.9996 ? fy * fy * fy : L / 903.3, Z = 1.088754 * g(fz);
    auto out = [](double v) { v = std::max(v, 0.0); return 255 * clamp01(v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055); };
    return {out(3.240479 * X - 1.537150 * Y - 0.498535 * Z), out(-0.969256 * X + 1.875991 * Y + 0.041556 * Z), out(0.055648 * X - 0.204043 * Y + 1.057311 * Z)};
}

double step(double lo, double hi, double x) { return ramp((x - lo) / (hi - lo)); }

// A colour's likeness to one of two kinds, each a middle and a spread learnt from samples (like_hair_colour).
struct Kinds {
    double m[2][3], inv[2][9], ld[2];
    void learn(int k, const vector<Lab>& s) {
        double c[9] = {4, 0, 0, 0, 4, 0, 0, 0, 4};
        std::fill(m[k], m[k] + 3, 0.0);
        for (const Lab& q : s) { m[k][0] += q.L; m[k][1] += q.a; m[k][2] += q.b; }
        for (double& v : m[k]) v /= std::max<size_t>(s.size(), 1);
        for (const Lab& q : s) { const double d[3] = {q.L - m[k][0], q.a - m[k][1], q.b - m[k][2]}; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) c[3 * i + j] += d[i] * d[j] / double(std::max<size_t>(s.size(), 1)); }
        const double det = c[0] * (c[4] * c[8] - c[5] * c[7]) - c[1] * (c[3] * c[8] - c[5] * c[6]) + c[2] * (c[3] * c[7] - c[4] * c[6]);
        double* v = inv[k];
        v[0] = (c[4] * c[8] - c[5] * c[7]) / det; v[1] = (c[2] * c[7] - c[1] * c[8]) / det; v[2] = (c[1] * c[5] - c[2] * c[4]) / det;
        v[3] = v[1]; v[4] = (c[0] * c[8] - c[2] * c[6]) / det; v[5] = (c[2] * c[3] - c[0] * c[5]) / det;
        v[6] = v[2]; v[7] = v[5]; v[8] = (c[0] * c[4] - c[1] * c[3]) / det;
        ld[k] = std::log(det);
    }
    double apart(int k, Lab q) const {
        const double d[3] = {q.L - m[k][0], q.a - m[k][1], q.b - m[k][2]};
        double s = 0;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) s += d[i] * inv[k][3 * i + j] * d[j];
        return s;
    }
    double first(Lab q) const { return 1 / (1 + std::exp(std::min(std::max(-0.25 * (apart(1, q) - apart(0, q) + ld[1] - ld[0]), -40.0), 40.0))); }
};

// ---------------------------------------------------------------- pictures

using Field = vector<float>;
using Mask = vector<unsigned char>;

struct Canvas {                         // pictures of one size, and what is done with them side by side
    int w, h, threads;
    size_t size() const { return size_t(w) * size_t(h); }

    void rows(const std::function<void(int, int)>& work) const { side_by_side(h, threads, work); }

    Field blur(const Field& in, double sigma) const {
        if (sigma > 2.5) {              // three running means
            Field a = in, b(in.size());
            const double ideal = std::sqrt(12 * sigma * sigma / 3 + 1);
            int lo = int(ideal);
            if (lo % 2 == 0) --lo;
            const int m = int(std::lround((12 * sigma * sigma - 3.0 * lo * lo - 12.0 * lo - 9) / (-4.0 * lo - 4)));
            for (int pass = 0; pass < 3; ++pass) { const int r = ((pass < m ? lo : lo + 2) - 1) / 2; mean(a, b, r, true); mean(b, a, r, false); }
            return a;
        }
        const int r = std::max(1, int(std::ceil(4 * sigma)));
        vector<float> k(size_t(2 * r + 1));
        float sum = 0;
        for (int i = -r; i <= r; ++i) sum += k[size_t(i + r)] = float(std::exp(-0.5 * i * i / (sigma * sigma)));
        for (float& v : k) v /= sum;
        Field mid(in.size()), out(in.size());
        rows([&](int a, int b) { for (int y = a; y < b; ++y) for (int x = 0; x < w; ++x) { float s = 0; for (int i = -r; i <= r; ++i) s += k[size_t(i + r)] * in[size_t(y) * size_t(w) + size_t(std::clamp(x + i, 0, w - 1))]; mid[size_t(y) * size_t(w) + size_t(x)] = s; } });
        rows([&](int a, int b) { for (int y = a; y < b; ++y) { float* o = &out[size_t(y) * size_t(w)]; for (int i = -r; i <= r; ++i) { const float* p = &mid[size_t(std::clamp(y + i, 0, h - 1)) * size_t(w)]; const float g = k[size_t(i + r)]; for (int x = 0; x < w; ++x) o[x] += g * p[x]; } } });
        return out;
    }
    void mean(const Field& in, Field& out, int r, bool across) const {
        const int n = across ? w : h, lines = across ? h : w;
        const size_t st = across ? 1 : size_t(w), ln = across ? size_t(w) : 1;
        side_by_side(lines, threads, [&](int a, int b) {
            for (int q = a; q < b; ++q) {
                const float* p = &in[size_t(q) * ln];
                float* o = &out[size_t(q) * ln];
                double s = 0;
                for (int i = -r; i <= r; ++i) s += p[size_t(std::clamp(i, 0, n - 1)) * st];
                for (int i = 0; i < n; ++i) {
                    o[size_t(i) * st] = float(s / (2 * r + 1));
                    s += p[size_t(std::min(i + r + 1, n - 1)) * st] - p[size_t(std::max(i - r, 0)) * st];
                }
            }
        });
    }

    // How far every pixel is from the nearest one that is set, and which that is (Felzenszwalb and Huttenlocher).
    void away(const Mask& set, Field& far, vector<int>* which = nullptr) const {
        const float BIG = 1e12f;
        vector<float> g(size());
        vector<int> from(size());
        side_by_side(w, threads, [&](int a, int b) {
            for (int x = a; x < b; ++x) {
                int last = -1;
                for (int y = 0; y < h; ++y) { const size_t i = size_t(y) * size_t(w) + size_t(x); if (set[i]) last = y; from[i] = last; g[i] = last < 0 ? BIG : float(y - last) * float(y - last); }
                last = -1;
                for (int y = h - 1; y >= 0; --y) { const size_t i = size_t(y) * size_t(w) + size_t(x); if (set[i]) last = y; if (last >= 0 && float(last - y) * float(last - y) < g[i]) { g[i] = float(last - y) * float(last - y); from[i] = last; } }
            }
        });
        far.assign(size(), 0);
        if (which) which->assign(size(), -1);
        rows([&](int a, int b) {
            vector<int> v(static_cast<size_t>(w));
            vector<double> z(size_t(w) + 1);
            for (int y = a; y < b; ++y) {
                const float* p = &g[size_t(y) * size_t(w)];
                int k = -1;
                for (int q = 0; q < w; ++q) {
                    if (p[q] >= BIG) continue;
                    double s = -1e18;
                    while (k >= 0) { s = ((p[q] + double(q) * q) - (p[v[size_t(k)]] + double(v[size_t(k)]) * v[size_t(k)])) / (2.0 * (q - v[size_t(k)])); if (s <= z[size_t(k)]) --k; else break; }
                    ++k; v[size_t(k)] = q; z[size_t(k)] = k == 0 ? -1e18 : s; z[size_t(k) + 1] = 1e18;
                }
                for (int q = 0, j = 0; q < w; ++q) {
                    const size_t i = size_t(y) * size_t(w) + size_t(q);
                    if (k < 0) { far[i] = 1e6f; continue; }
                    while (z[size_t(j) + 1] < q) ++j;
                    const int c = v[size_t(j)];
                    far[i] = float(std::sqrt(double(q - c) * (q - c) + p[c]));
                    if (which) (*which)[i] = from[size_t(y) * size_t(w) + size_t(c)] * w + c;
                }
            }
        });
    }
    static Mask no(const Mask& m) { Mask o(m.size()); for (size_t i = 0; i < m.size(); ++i) o[i] = !m[i]; return o; }
    Mask grown(const Mask& m, double r) const { Field d; away(m, d); Mask o(m.size()); for (size_t i = 0; i < m.size(); ++i) o[i] = d[i] <= r; return o; }
    Mask shrunk(const Mask& m, double r) const { return no(grown(no(m), r)); }
    Mask closed(const Mask& m, double r) const { return shrunk(grown(m, r), r); }
    Mask opened(const Mask& m, double r) const { return grown(shrunk(m, r), r); }
    Mask filled(const Mask& m) const {                                  // its holes too
        Mask out(m.size(), 1);
        vector<int> next;
        auto add = [&](int x, int y) { if (x < 0 || y < 0 || x >= w || y >= h) return; const size_t i = size_t(y) * size_t(w) + size_t(x); if (out[i] && !m[i]) { out[i] = 0; next.push_back(int(i)); } };
        for (int x = 0; x < w; ++x) { add(x, 0); add(x, h - 1); }
        for (int y = 0; y < h; ++y) { add(0, y); add(w - 1, y); }
        while (!next.empty()) { const int i = next.back(); next.pop_back(); const int x = i % w, y = i / w; add(x - 1, y); add(x + 1, y); add(x, y - 1); add(x, y + 1); }
        return out;
    }

    // Smoothly from the known pixels into `where`: coarse to fine.
    void spread(vector<Field*> values, const Mask& known, const Mask& where) const {
        struct Level { int w, h; vector<Field> v; Field k; };
        vector<Level> levels;
        const size_t C = values.size();
        Level now{w, h, vector<Field>(C), Field(size())};
        for (size_t i = 0; i < size(); ++i) now.k[i] = known[i] ? 1.0f : 0.0f;
        for (size_t c = 0; c < C; ++c) { now.v[c] = *values[c]; for (size_t i = 0; i < size(); ++i) if (!known[i]) now.v[c][i] = 0; }
        while (std::min(now.w, now.h) > 8) {
            Level half{now.w / 2, now.h / 2, vector<Field>(C, Field(size_t(now.w / 2) * size_t(now.h / 2))), Field(size_t(now.w / 2) * size_t(now.h / 2))};
            for (int y = 0; y < half.h; ++y) for (int x = 0; x < half.w; ++x) {
                const size_t o = size_t(y) * size_t(half.w) + size_t(x), i = size_t(2 * y) * size_t(now.w) + size_t(2 * x), q[4] = {i, i + 1, i + size_t(now.w), i + size_t(now.w) + 1};
                float n = 0;
                for (size_t p : q) n += now.k[p];
                half.k[o] = n > 0 ? 1.0f : 0.0f;
                if (n > 0) for (size_t c = 0; c < C; ++c) { float s = 0; for (size_t p : q) s += now.k[p] * now.v[c][p]; half.v[c][o] = s / n; }
            }
            levels.push_back(std::move(now));
            now = std::move(half);
        }
        vector<Field> out(C);
        for (size_t c = 0; c < C; ++c) {
            double s = 0, n = 0;
            for (size_t i = 0; i < now.k.size(); ++i) { s += now.k[i] * now.v[c][i]; n += now.k[i]; }
            out[c] = now.v[c];
            for (size_t i = 0; i < now.k.size(); ++i) if (now.k[i] == 0) out[c][i] = float(s / std::max(n, 1.0));
        }
        int ow = now.w, oh = now.h;
        for (size_t l = levels.size(); l-- > 0;) {
            const Level& at = levels[l];
            for (size_t c = 0; c < C; ++c) {
                Field big(at.k.size());
                side_by_side(at.h, threads, [&](int a, int b) {
                    for (int y = a; y < b; ++y) for (int x = 0; x < at.w; ++x) {
                        const size_t i = size_t(y) * size_t(at.w) + size_t(x);
                        if (at.k[i] > 0) { big[i] = at.v[c][i]; continue; }
                        const float u = std::clamp((x + 0.5f) * ow / at.w - 0.5f, 0.0f, ow - 1.0f), v = std::clamp((y + 0.5f) * oh / at.h - 0.5f, 0.0f, oh - 1.0f);
                        const int x0 = std::min(int(u), ow - 2), y0 = std::min(int(v), oh - 2);
                        const float fu = u - x0, fv = v - y0, *p = &out[c][size_t(y0) * size_t(ow) + size_t(x0)];
                        big[i] = (p[0] * (1 - fu) + p[1] * fu) * (1 - fv) + (p[ow] * (1 - fu) + p[ow + 1] * fu) * fv;
                    }
                });
                Field next = big;
                const int rounds = at.w <= 256 ? 60 : 25;
                for (int r = 0; r < rounds; ++r) {
                    side_by_side(at.h, threads, [&](int a, int b) {
                        for (int y = a; y < b; ++y) for (int x = 0; x < at.w; ++x) {
                            const size_t i = size_t(y) * size_t(at.w) + size_t(x);
                            if (at.k[i] > 0) continue;
                            float s = 0;
                            for (int dy = -1; dy <= 1; ++dy) { const float* p = &big[size_t(std::clamp(y + dy, 0, at.h - 1)) * size_t(at.w)]; s += p[std::max(x - 1, 0)] + p[x] + p[std::min(x + 1, at.w - 1)]; }
                            next[i] = s / 9;
                        }
                    });
                    big.swap(next);
                }
                out[c].swap(big);
            }
            ow = at.w; oh = at.h;
        }
        for (size_t c = 0; c < C; ++c) for (size_t i = 0; i < size(); ++i) if (!known[i] && where[i]) (*values[c])[i] = out[c][i];
    }
};

// ---------------------------------------------------------------- the hair's part of a surface, with a texture

struct Piece {
    vector<V3> P, N;                    // three to a triangle
    vector<int> source;                 // the surface's vertex each one is
    int side = 2048, per = 1, q = 1;
    vector<unsigned char> rgba, raw;    // the hair's; and as the frames show it, skin and all (three bytes)
    vector<char> gone;                  // per triangle: a crumb that is not drawn; empty: none
    bool empty() const { return P.empty(); }
    int count() const { return int(P.size() / 3); }

    // Two triangles to a small square of the texture. The corners of triangle k in it, pixels.
    void corners(int k, double (*c)[2]) const {
        const double x = (k / 2 % per) * q, y = (k / 2 / per) * q, e = q - 2;
        const double L[3][2] = {{1, 1}, {e - 1.5, 1}, {1, e - 1.5}}, U[3][2] = {{e, e}, {2.5, e}, {e, 2.5}};
        for (int j = 0; j < 3; ++j) { c[j][0] = x + (k % 2 ? U : L)[j][0]; c[j][1] = y + (k % 2 ? U : L)[j][1]; }
    }
    // Every texel of a triangle's half of its square, with its place in the triangle.
    template <class F> void texels(int k, F&& each) const {
        double c[3][2];
        corners(k, c);
        const int x0 = (k / 2 % per) * q, y0 = (k / 2 / per) * q;
        const double area = (c[1][0] - c[0][0]) * (c[2][1] - c[0][1]) - (c[2][0] - c[0][0]) * (c[1][1] - c[0][1]);
        for (int y = 0; y < q; ++y) for (int x = 0; x < q; ++x) {
            if ((x + y < q - 1) == (k % 2 == 1)) continue;
            const double X = x0 + x, Y = y0 + y;
            const double b = ((X - c[0][0]) * (c[2][1] - c[0][1]) - (c[2][0] - c[0][0]) * (Y - c[0][1])) / area, d = ((c[1][0] - c[0][0]) * (Y - c[0][1]) - (X - c[0][0]) * (c[1][1] - c[0][1])) / area;
            each(size_t(y0 + y) * size_t(side) + size_t(x0 + x), 1 - b - d, b, d);
        }
    }
    size_t texel(int k, const double* w) const {
        double c[3][2];
        corners(k, c);
        const int x = std::clamp(int(std::lround(c[0][0] * w[0] + c[1][0] * w[1] + c[2][0] * w[2])), 0, side - 1), y = std::clamp(int(std::lround(c[0][1] * w[0] + c[1][1] * w[1] + c[2][1] * w[2])), 0, side - 1);
        return size_t(y) * size_t(side) + size_t(x);
    }
};

// ---------------------------------------------------------------- fewer triangles

// The surface has a triangle every millimetre or so, flat or not, and each frame drawn moves all of the hair's. This takes corners away where
// the shape misses them least (Garland and Heckbert's measure: the squared distances from the planes of the triangles that went) until `want`
// triangles are left. A corner only ever moves onto a neighbour, so all that stay are the surface's own, with all that is known of them.
void thin(const vector<V3>& P, vector<int>& T, int want) {
    struct Planes {                     // the sum of w (n.x + d)^2 over planes
        double a[10] = {0};
        void add(V3 n, double d, double w) {
            const double v[4] = {n.x, n.y, n.z, d};
            for (int i = 0, k = 0; i < 4; ++i) for (int j = i; j < 4; ++j) a[k++] += w * v[i] * v[j];
        }
        double at(V3 p) const {
            return a[0] * p.x * p.x + 2 * a[1] * p.x * p.y + 2 * a[2] * p.x * p.z + 2 * a[3] * p.x + a[4] * p.y * p.y + 2 * a[5] * p.y * p.z + 2 * a[6] * p.y + a[7] * p.z * p.z + 2 * a[8] * p.z + a[9];
        }
    };
    int left = int(T.size() / 3);
    if (left <= want) return;
    vector<Planes> q(P.size());
    vector<vector<int>> of(P.size());   // the triangles at each corner
    auto corner = [&](int t, int j) -> int& { return T[3 * size_t(t) + size_t(j)]; };
    auto across = [&](int t) { return cross(P[size_t(corner(t, 1))] - P[size_t(corner(t, 0))], P[size_t(corner(t, 2))] - P[size_t(corner(t, 0))]); };
    vector<std::array<int, 3>> sides;
    for (int t = 0; t < left; ++t) {
        const V3 c = across(t);
        const double twice = length(c);
        for (int j = 0; j < 3; ++j) {
            const int a = corner(t, j), b = corner(t, (j + 1) % 3);
            of[size_t(a)].push_back(t);
            sides.push_back({std::min(a, b), std::max(a, b), t});
            if (twice > 0) { const V3 n = c * (1 / twice); q[size_t(a)].add(n, -dot(n, P[size_t(a)]), twice); }
        }
    }
    std::sort(sides.begin(), sides.end());
    for (size_t i = 0; i < sides.size();) {             // the hair's edge holds its line: a plane through each side that is open, upright on its triangle
        size_t j = i;
        while (j < sides.size() && sides[j][0] == sides[i][0] && sides[j][1] == sides[i][1]) ++j;
        if (j - i == 1) {
            const V3 along = P[size_t(sides[i][1])] - P[size_t(sides[i][0])], n = cross(along, across(sides[i][2]));
            const double far = length(n);
            if (far > 0) for (int k = 0; k < 2; ++k) q[size_t(sides[i][size_t(k)])].add(n * (1 / far), -dot(n * (1 / far), P[size_t(sides[i][0])]), 4 * dot(along, along));
        }
        i = j;
    }
    struct Step { double cost; int from, to, age; bool operator<(const Step& o) const { return cost != o.cost ? cost > o.cost : from != o.from ? from > o.from : to > o.to; } };
    vector<int> age(P.size(), 0);
    std::priority_queue<Step> next;
    auto offer = [&](int a, int b) {
        Planes both = q[size_t(a)];
        for (int i = 0; i < 10; ++i) both.a[i] += q[size_t(b)].a[i];
        // (A little for the length as well: on a flat place the short sides go first.)
        const V3 d = P[size_t(a)] - P[size_t(b)];
        const double small = 1e-6 * dot(d, d) * dot(d, d);
        next.push({both.at(P[size_t(b)]) + small, a, b, age[size_t(a)] + age[size_t(b)]});
        next.push({both.at(P[size_t(a)]) + small, b, a, age[size_t(a)] + age[size_t(b)]});
    };
    for (size_t i = 0; i < sides.size(); ++i) if (!i || sides[i][0] != sides[i - 1][0] || sides[i][1] != sides[i - 1][1]) offer(sides[i][0], sides[i][1]);
    auto round = [&](int v) {
        vector<int> n;
        for (int t : of[size_t(v)]) for (int j = 0; j < 3; ++j) if (corner(t, j) != v) n.push_back(corner(t, j));
        std::sort(n.begin(), n.end());
        n.erase(std::unique(n.begin(), n.end()), n.end());
        return n;
    };
    while (left > want && !next.empty()) {
        const Step s = next.top();
        next.pop();
        const int a = s.from, b = s.to;
        if (of[size_t(a)].empty() || of[size_t(b)].empty() || s.age != age[size_t(a)] + age[size_t(b)]) continue;
        int shared = 0;
        bool good = true;
        for (int t : of[size_t(a)]) {
            if (corner(t, 0) == b || corner(t, 1) == b || corner(t, 2) == b) { ++shared; continue; }
            V3 c[3];
            for (int j = 0; j < 3; ++j) c[j] = P[size_t(corner(t, j) == a ? b : corner(t, j))];
            const V3 was = across(t), is = cross(c[1] - c[0], c[2] - c[0]);
            const double size = std::max({dot(c[1] - c[0], c[1] - c[0]), dot(c[2] - c[1], c[2] - c[1]), dot(c[0] - c[2], c[0] - c[2])});
            if (dot(was, is) < 0.4 * length(was) * length(is) || length(is) < 0.15 * size) { good = false; break; }       // turned over, or a sliver
        }
        if (!good || !shared) continue;
        const vector<int> na = round(a), nb = round(b);
        vector<int> common;
        std::set_intersection(na.begin(), na.end(), nb.begin(), nb.end(), std::back_inserter(common));
        if (int(common.size()) != shared) continue;     // two sheets would grow together
        for (int t : of[size_t(a)]) {
            if (corner(t, 0) == b || corner(t, 1) == b || corner(t, 2) == b) {
                for (int j = 0; j < 3; ++j) if (corner(t, j) != a) { auto& l = of[size_t(corner(t, j))]; l.erase(std::find(l.begin(), l.end(), t)); }
                corner(t, 0) = -1;
                --left;
            } else {
                for (int j = 0; j < 3; ++j) if (corner(t, j) == a) corner(t, j) = b;
                of[size_t(b)].push_back(t);
            }
        }
        of[size_t(a)].clear();
        for (int i = 0; i < 10; ++i) q[size_t(b)].a[i] += q[size_t(a)].a[i];
        ++age[size_t(b)];
        for (int n : round(b)) offer(b, n);
    }
    size_t kept = 0;
    for (size_t t = 0; t < T.size() / 3; ++t) if (T[3 * t] >= 0) { for (size_t j = 0; j < 3; ++j) T[3 * kept + j] = T[3 * t + j]; ++kept; }
    T.resize(3 * kept);
}

// ---------------------------------------------------------------- the disc: directions from the middle of the head, flattened about the crown

struct Disc {
    static constexpr int SIDE = 1024;
    const double REACH = 145 / 57.29578, BACK = 28 / 57.29578;
    V3 c{0, 0.060, 0.020}, axis[3];
    double mm;                          // of a pixel, on the hair
    Disc() {
        axis[0] = {1, 0, 0};
        axis[1] = {0, std::cos(BACK), -std::sin(BACK)};
        axis[2] = {0, std::sin(BACK), std::cos(BACK)};
        mm = 0.11 * REACH / (SIDE / 2) * 1000;
    }
    double px(double millimetres) const { return millimetres / mm; }
    void polar(int x, int y, double& phi, double& rho) const {
        const double u = (x + 0.5) / SIDE * 2 - 1, v = (y + 0.5) / SIDE * 2 - 1;
        rho = std::hypot(u, v); phi = std::atan2(u, v);
    }
    V3 way(double x, double y) const {
        const double u = (x + 0.5) / SIDE * 2 - 1, v = (y + 0.5) / SIDE * 2 - 1, a = std::hypot(u, v) * REACH, phi = std::atan2(u, v);
        return axis[0] * (std::sin(a) * std::sin(phi)) + axis[1] * (std::sin(a) * std::cos(phi)) + axis[2] * std::cos(a);
    }
    void at(V3 p, double& x, double& y, double& r) const {
        const V3 q = p - c;
        const double d[3] = {dot(q, axis[0]), dot(q, axis[1]), dot(q, axis[2])};
        r = length(q);
        const double a = std::acos(std::min(std::max(d[2] / std::max(r, 1e-9), -1.0), 1.0)) / REACH, f = std::atan2(d[0], d[1]);
        x = (a * std::sin(f) + 1) / 2 * SIDE - 0.5; y = (a * std::cos(f) + 1) / 2 * SIDE - 0.5;
    }
};

struct Flat { Field r; Mask have; Field c[3]; };        // how far out a mesh reaches in every direction, and its colour

void lay_flat(const Disc& disc, V3 a, V3 b, V3 c, Flat& out, const std::function<bool(double, double, double, double*)>& colour) {
    const double S = 0.11 * disc.REACH / (Disc::SIDE / 2) * 0.6;
    const int n = std::min(60, int(std::ceil(std::max({length(a - b), length(b - c), length(c - a)}) / S)));
    for (int i = 0; i <= n; ++i) for (int j = 0; i + j <= n; ++j) {
        const double u = double(i) / std::max(n, 1), v = double(j) / std::max(n, 1), w = 1 - u - v;
        double x, y, r, rgb[3];
        disc.at(a * u + b * v + c * w, x, y, r);
        const int X = int(std::lround(x)), Y = int(std::lround(y));
        if (X < 0 || Y < 0 || X >= Disc::SIDE || Y >= Disc::SIDE) continue;
        const size_t at = size_t(Y) * Disc::SIDE + size_t(X);
        if (out.have[at] && r <= out.r[at]) continue;
        if (colour) { if (!colour(u, v, w, rgb)) continue; for (int k = 0; k < 3; ++k) out.c[k][at] = float(rgb[k]); }
        out.r[at] = float(r); out.have[at] = 1;
    }
}

Flat blank(bool coloured) { Flat f; const size_t n = size_t(Disc::SIDE) * Disc::SIDE; f.r.assign(n, 0); f.have.assign(n, 0); if (coloured) for (auto& c : f.c) c.assign(n, 0); return f; }

void close_dots(const Canvas& cv, Flat& f, bool coloured) {
    Field d;
    vector<int> from;
    cv.away(f.have, d, &from);
    const Mask solid = cv.closed(f.have, 3);
    for (size_t i = 0; i < solid.size(); ++i) if (solid[i] && !f.have[i] && from[i] >= 0) { f.r[i] = f.r[size_t(from[i])]; if (coloured) for (auto& c : f.c) c[i] = c[size_t(from[i])]; }
    f.have = solid;
}

// ---------------------------------------------------------------- the making

struct HairMaker {
    const HairInput& in;
    const Head& head;
    Disc disc;
    Canvas cv{Disc::SIDE, Disc::SIDE, 1};
    Surface skin;                       // the head's, by triangles of head.tris
    vector<char> ear, ear_core;
    Field skull;                        // how far out the head reaches, on the disc
    vector<std::array<double, 3>> gain; // per frame, to the front frame's light

    explicit HairMaker(const HairInput& i) : in(i), head(*i.head) {
        cv.threads = in.threads;
        skin.build(head.P, head.tris);
        ear = head.ears();
        ear_core = ear;
        for (int round = 0; round < 2; ++round) {
            const vector<char> was = ear_core;
            for (auto& e : head.edges) for (int j = 0; j < 2; ++j) if (!was[size_t(e[size_t(j)])]) ear_core[size_t(e[size_t(1 - j)])] = 0;
        }
        Flat f = blank(false);
        for (size_t k = 0; k < head.tris.size(); k += 3) lay_flat(disc, head.P[size_t(head.tris[k])], head.P[size_t(head.tris[k + 1])], head.P[size_t(head.tris[k + 2])], f, nullptr);
        close_dots(cv, f, false);
        const Mask all(f.have.size(), 1);
        cv.spread({&f.r}, f.have, all);
        skull = f.r;
    }
    double skull_at(V3 p, double& r) const {
        double x, y;
        disc.at(p, x, y, r);
        return skull[size_t(std::clamp(int(std::lround(y)), 0, Disc::SIDE - 1)) * Disc::SIDE + size_t(std::clamp(int(std::lround(x)), 0, Disc::SIDE - 1))];
    }

    // How squarely frame k sees a place of a surface (0: not at all) whose depth in it is known.
    double sees(const HairSurface& s, int k, V3 p, V3 n, double& u, double& v) const {
        const Camera& c = (*in.cams)[size_t(k)];
        // (With the head bent long hair hangs elsewhere: such a frame tells of the crown alone.)
        if (in.long_hair && (*in.bent)[size_t(k)] && unit(p - disc.c).z < 0.6) return 0;
        const V3 q = c.to(p);
        if (q.z < 0.02) return 0;
        u = in.f * q.x / q.z + in.cx; v = in.f * q.y / q.z + in.cy;
        const int W = in.maker->width, H = in.maker->height, hw = in.maker->hw, hh = in.maker->hh;
        if (u < 8 || v < 8 || u > W - 9 || v > H - 9) return 0;
        const size_t at = size_t(std::min(int(v / 2 + 0.25), hh - 1)) * size_t(hw) + size_t(std::min(int(u / 2 + 0.25), hw - 1));
        const float d = s.depth[size_t(k)][at];
        const Frame& fr = in.maker->frames[size_t(k)];
        if (!(d > 0) || std::fabs(d - q.z) > 0.004 || fr.mask[at] < 128 || fr.mask[at - 3] < 128 || fr.mask[at + 3] < 128 || fr.mask[at - size_t(3 * hw)] < 128 || fr.mask[at + size_t(3 * hw)] < 128) return 0;
        return std::max(0.0, dot(unit(c.eye() - p), n));
    }
    V3 small_colour(int k, double u, double v) const {
        const Frame& fr = in.maker->frames[size_t(k)];
        const double x = u / 2 - 0.25, y = v / 2 - 0.25;
        return {sample(fr.small, in.maker->hw, in.maker->hh, 3, 0, x, y), sample(fr.small, in.maker->hw, in.maker->hh, 3, 1, x, y), sample(fr.small, in.maker->hw, in.maker->hh, 3, 2, x, y)};
    }

    // The frames' light brought to one, from places two of them see squarely.
    void even_light(const HairSurface& s, const vector<int>& frames) {
        const size_t F = frames.size();
        gain.resize(in.cams->size(), {1, 1, 1});
        vector<vector<float>> look(F);
        vector<int> spots;
        for (size_t i = 0; i < s.P.size(); i += 9) spots.push_back(int(i));
        side_by_side(int(F), in.threads, [&](int a, int b) {
            for (int j = a; j < b; ++j) {
                look[size_t(j)].assign(spots.size() * 3, -1);
                for (size_t i = 0; i < spots.size(); ++i) {
                    double u, v;
                    if (sees(s, frames[size_t(j)], s.P[size_t(spots[i])], s.N[size_t(spots[i])], u, v) < 0.6) continue;
                    const V3 c = small_colour(frames[size_t(j)], u, v);
                    if (std::min({c.x, c.y, c.z}) < 25) continue;
                    look[size_t(j)][3 * i] = float(std::log(c.x)); look[size_t(j)][3 * i + 1] = float(std::log(c.y)); look[size_t(j)][3 * i + 2] = float(std::log(c.z));
                }
            }
        });
        const int n = int(F);
        for (int ch = 0; ch < 3; ++ch) {
            vector<double> A(F * F, 0), b(F, 0);
            for (int i = 0; i < n; ++i) { A[size_t(i) * F + size_t(i)] = 25; if (frames[size_t(i)] == in.front) A[size_t(i) * F + size_t(i)] = 1e6; }
            for (int i = 0; i < n; ++i) for (int j = 0; j < i; ++j) {
                vector<double> d;
                for (size_t k = 0; k < spots.size(); ++k) if (look[size_t(i)][3 * k] > 0 && look[size_t(j)][3 * k] > 0) d.push_back(look[size_t(j)][3 * k + size_t(ch)] - look[size_t(i)][3 * k + size_t(ch)]);
                if (d.size() < 40) continue;
                const double w = double(std::min<size_t>(d.size() * 9, 4000)), m = middle_of(d);
                A[size_t(i) * F + size_t(i)] += w; A[size_t(j) * F + size_t(j)] += w; A[size_t(i) * F + size_t(j)] -= w; A[size_t(j) * F + size_t(i)] -= w;
                b[size_t(i)] += w * m; b[size_t(j)] -= w * m;
            }
            for (int i = 0; i < n; ++i) {           // Gauss, on a positive matrix
                const double p = A[size_t(i) * F + size_t(i)];
                for (int r = i + 1; r < n; ++r) { const double q = A[size_t(r) * F + size_t(i)] / p; if (q == 0) continue; for (int c = i; c < n; ++c) A[size_t(r) * F + size_t(c)] -= q * A[size_t(i) * F + size_t(c)]; b[size_t(r)] -= q * b[size_t(i)]; }
            }
            for (int i = n - 1; i >= 0; --i) { for (int c = i + 1; c < n; ++c) b[size_t(i)] -= A[size_t(i) * F + size_t(c)] * b[size_t(c)]; b[size_t(i)] /= A[size_t(i) * F + size_t(i)]; }
            for (int i = 0; i < n; ++i) gain[size_t(frames[size_t(i)])][size_t(ch)] = std::exp(std::min(std::max(b[size_t(i)], -0.7), 0.7));
        }
        // One gain for the three colours: a channel at a time, two rooms' lights carried from frame to frame turned one side blue.
        for (int k : frames) { auto& q = gain[size_t(k)]; const double one = std::cbrt(q[0] * q[1] * q[2]); q = {one, one, one}; }
    }

    // What the piece leaves for painting the scalp.
    struct Marks { vector<float> score, deep; vector<V3> colour, pure; Kinds kinds; };

    static constexpr int TRIANGLES = 36000;     // of a piece, at most
    Piece make_piece(const HairSurface& s, const vector<int>& frames, Marks& mk) {
        const size_t N = s.P.size();
        // ---- what is hair
        vector<float>& score = mk.score;
        score = s.hair;
        vector<std::array<int, 2>> edges = Head::edges_of(s.T);
        vector<int> root(N), count(N, 0);
        for (size_t i = 0; i < N; ++i) root[i] = int(i);
        auto top = [&](int i) { while (root[size_t(i)] != i) { root[size_t(i)] = root[size_t(root[size_t(i)])]; i = root[size_t(i)]; } return i; };
        for (auto& e : edges) if (score[size_t(e[0])] <= 0.5f && score[size_t(e[1])] <= 0.5f) root[size_t(top(e[0]))] = top(e[1]);
        size_t hairs = 0;
        for (size_t i = 0; i < N; ++i) { if (score[i] <= 0.5f) ++count[size_t(top(int(i)))]; else ++hairs; }
        vector<double> touch(N, 0), hairy(N, 0);
        for (auto& e : edges) for (int j = 0; j < 2; ++j) { const int a = e[size_t(j)], b = e[size_t(1 - j)]; if (score[size_t(a)] <= 0.5f && score[size_t(b)] > 0.5f) { hairy[size_t(top(a))] += 1; } }
        for (auto& e : edges) for (int j = 0; j < 2; ++j) { const int a = e[size_t(j)]; if (score[size_t(a)] <= 0.5f && s.seen[size_t(e[size_t(1 - j)])] && score[size_t(e[size_t(1 - j)])] > 0.5f) touch[size_t(top(a))] += 1; }
        for (size_t i = 0; i < N; ++i) if (score[i] <= 0.5f) { const size_t t = size_t(top(int(i))); if (count[t] < 0.03 * double(std::max<size_t>(hairs, 1)) && hairy[t] > 3) root[i] = int(t); }
        vector<char> shut(N, 0);
        for (size_t i = 0; i < N; ++i) if (score[i] <= 0.5f) { const size_t t = size_t(top(int(i))); shut[i] = count[t] < 0.03 * double(std::max<size_t>(hairs, 1)) && hairy[t] > 0; }
        for (size_t i = 0; i < N; ++i) if (shut[i]) score[i] = 1;

        // ---- a lock that moved about on the forehead is measured as a lump that touches no other hair: islands are none, but for large ones
        if (in.long_hair) {
            for (size_t i = 0; i < N; ++i) root[i] = int(i);
            for (auto& e : edges) if (score[size_t(e[0])] > 0.5f && score[size_t(e[1])] > 0.5f) root[size_t(top(e[0]))] = top(e[1]);
            std::fill(count.begin(), count.end(), 0);
            for (size_t i = 0; i < N; ++i) if (score[i] > 0.5f) ++count[size_t(top(int(i)))];
            const int main = *std::max_element(count.begin(), count.end());
            vector<V3> lone;
            for (size_t i = 0; i < N; ++i) if (score[i] > 0.5f && 40 * count[size_t(top(int(i)))] < main) lone.push_back(s.P[i]);
            if (!lone.empty()) {                // with its soft edge
                vector<V3> rest;
                for (size_t i = 0; i < N; ++i) if (score[i] > 0.5f && 40 * count[size_t(top(int(i)))] >= main) rest.push_back(s.P[i]);
                const Dots dlone(lone, 0.01), drest(rest, 0.01);
                for (size_t i = 0; i < N; ++i) if (score[i] > 0.05f) { const double far = dlone.nearest(s.P[i], 0.012); if (far < 0.012 && far < drest.nearest(s.P[i], 0.013)) score[i] = 0; }
            }
        }

        // ---- long hair lies on the shoulders and the clothes, and is measured with them: narrow strips and rags of it stood about its ends. Below
        // the jaw only what is wide enough to be a lock stays: the places 9 mm and more inside the hair, and what lies within 12 mm of them.
        // (Not of what hangs down the back, seen from behind.) tools/hair_from_capture.py does the same for the Mac.
        double lobe = 1e9, behind = 0;
        { vector<double> back; for (int v : head.verts) if (ear[size_t(v)]) { lobe = std::min(lobe, head.P[size_t(v)].z); back.push_back(head.P[size_t(v)].y); } behind = middle_of(back, 0.9); }
        if (in.long_hair) {
            // (Short hair seen from all round: from the ears' middle down, on every side. Its nape ends in a clean line, and under that the shadow in
            // the neck's folds was taken for hair.)
            const double below = in.all_round ? lobe + 0.03 : lobe - 0.03, inside = in.all_round ? 0.006 : 0.009, about = in.all_round ? 0.008 : 0.012;
            vector<V3> on, off;
            for (size_t i = 0; i < N; ++i) (score[i] > 0.5f ? on : off).push_back(s.P[i]);
            const Dots doff(off, 0.01);
            vector<V3> solid;
            for (size_t i = 0; i < N; ++i) if (score[i] > 0.5f && doff.nearest(s.P[i], 0.012) > inside) solid.push_back(s.P[i]);
            const Dots dsolid(solid, 0.01);
            if (solid.size() > 300) for (size_t i = 0; i < N; ++i) {
                const V3 p = s.P[i];
                if (p.z > below || score[i] <= (in.all_round ? 0.02f : 0.2f) || (!in.all_round && p.y > behind && s.N[i].y > 0.2)) continue;
                if (dsolid.nearest(p, 0.013) > about) score[i] = 0;
            }
            // What was cut off leaves a jagged edge, and threads a frame's edge drew over the skin: the crop's line is made even, over some 5 mm.
            if (in.all_round) for (int round = 0; round < 12; ++round) {
                vector<float> sum(score);
                vector<int> n(N, 1);
                for (auto& e : edges) for (size_t j = 0; j < 2; ++j) { sum[size_t(e[j])] += score[size_t(e[1 - j])]; ++n[size_t(e[j])]; }
                for (size_t i = 0; i < N; ++i) if (s.P[i].z < below) score[i] = sum[i] / float(n[i]);
            }
        }

        // ---- the ear is measured from frames that do not agree on it to the millimetre, and flakes of hair stood on its rim
        if (in.all_round) {
            double top = -1e9, out_to[2] = {0, 0}, from = 1e9, to = -1e9;
            for (int v : head.verts) if (ear[size_t(v)]) { const V3 q = head.P[size_t(v)]; top = std::max(top, q.z); from = std::min(from, q.y); to = std::max(to, q.y); out_to[q.x > 0] = std::max(out_to[q.x > 0], std::fabs(q.x)); }
            side_by_side(int(N), in.threads, [&](int a, int b) {
                for (int i = a; i < b; ++i) {
                    const V3 p = s.P[size_t(i)];
                    if (score[size_t(i)] <= 0.02f) continue;
                    if (p.z < top + 0.015 && p.y > from && p.y < to + 0.03 && std::fabs(p.x) > out_to[p.x > 0] - 0.002) { score[size_t(i)] = 0; continue; }      // farther out than the ear
                    if (p.z > top - 0.006) continue;
                    const auto h = skin.nearest(s.P[size_t(i)], 0.015);
                    if (h.tri < 0) continue;
                    int on = 0;
                    for (size_t j = 0; j < 3; ++j) on += ear_core[size_t(head.tris[3 * size_t(h.tri) + j])];
                    if (on >= 2) score[size_t(i)] = 0;
                }
            });
        }

        // ---- how far inside the hair each place is; outside it, less than nothing
        vector<V3> ins, outs;
        for (size_t i = 0; i < N; ++i) (score[i] > 0.5f ? ins : outs).push_back(s.P[i]);
        Piece out;
        if (ins.size() < 300) return out;
        const Dots din(ins, 0.01), dout(outs, 0.01);
        mk.deep.assign(N, 0);
        side_by_side(int(N), in.threads, [&](int a, int b) {
            for (int i = a; i < b; ++i) mk.deep[size_t(i)] = float(score[size_t(i)] > 0.5f ? dout.nearest(s.P[size_t(i)], 0.05) : -din.nearest(s.P[size_t(i)], 0.03));
        });
        const vector<float>& deep = mk.deep;

        // ---- every vertex' colour; what no frame saw has none, and is left out of the piece
        mk.colour.assign(N, V3{});
        vector<char> coloured(N, 0);
        side_by_side(int(N), in.threads, [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                V3 sum; double weight = 0;
                for (int k : frames) {
                    double u, v;
                    const double facing = sees(s, k, s.P[size_t(i)], s.N[size_t(i)], u, v);
                    if (facing < 0.2) continue;
                    const V3 c = small_colour(k, u, v);
                    const double w = std::pow(facing, 6);
                    sum = sum + V3{c.x * gain[size_t(k)][0], c.y * gain[size_t(k)][1], c.z * gain[size_t(k)][2]} * w;
                    weight += w;
                }
                if (weight > 0) { mk.colour[size_t(i)] = sum * (1 / weight); coloured[size_t(i)] = 1; }
            }
        });

        // A few steps on from what was seen the colour is its neighbours': else small folds were holes. (Long hair: only where hair that was seen
        // lies all round. A patch no frame saw that is open to one side is no hair but the measured surface going on without it, and stood
        // on the forehead and about the ends as flat, single-coloured flakes: of those one step.)
        vector<char> shown = coloured, open(N, 0);
        if (in.long_hair) {
            for (size_t i = 0; i < N; ++i) root[i] = int(i);
            for (auto& e : edges) if (!coloured[size_t(e[0])] && !coloured[size_t(e[1])] && deep[size_t(e[0])] > 0 && deep[size_t(e[1])] > 0) root[size_t(top(e[0]))] = top(e[1]);
            vector<int> size(N, 0), sides(N, 0), free(N, 0);
            for (size_t i = 0; i < N; ++i) if (!coloured[i] && deep[i] > 0) ++size[size_t(top(int(i)))];
            for (auto& e : edges) for (size_t j = 0; j < 2; ++j) {
                const size_t a = size_t(e[j]), b = size_t(e[1 - j]);
                if (coloured[a] || deep[a] <= 0 || (!coloured[b] && deep[b] > 0)) continue;
                ++sides[size_t(top(int(a)))];
                free[size_t(top(int(a)))] += deep[b] <= 0;
            }
            for (size_t i = 0; i < N; ++i) if (!coloured[i]) { const size_t t = size_t(top(int(i))); open[i] = deep[i] <= 0 || 5 * free[t] > sides[t]; }
        }
        for (int round = 0; round < (in.long_hair ? 40 : 5); ++round) {      // (under a bow, between two locks: some centimetres)
            vector<V3> sum(N);
            vector<int> n(N, 0);
            for (auto& e : edges) for (size_t j = 0; j < 2; ++j) if (!shown[size_t(e[j])] && shown[size_t(e[1 - j])] && (round < 1 || !open[size_t(e[j])])) { sum[size_t(e[j])] = sum[size_t(e[j])] + mk.colour[size_t(e[1 - j])]; ++n[size_t(e[j])]; }
            for (size_t i = 0; i < N; ++i) if (n[i]) { mk.colour[i] = sum[i] * (1.0 / n[i]); shown[i] = 1; }
        }

        // ---- the triangles kept: the large joined pieces
        vector<int> keep;
        for (size_t k = 0; k < s.T.size() / 3; ++k) if (std::max({deep[size_t(s.T[3 * k])], deep[size_t(s.T[3 * k + 1])], deep[size_t(s.T[3 * k + 2])]}) > -0.008f && shown[size_t(s.T[3 * k])] && shown[size_t(s.T[3 * k + 1])] && shown[size_t(s.T[3 * k + 2])]) keep.push_back(int(k));
        for (size_t i = 0; i < N; ++i) root[i] = int(i);
        for (int k : keep) for (size_t j = 1; j < 3; ++j) root[size_t(top(s.T[3 * size_t(k) + j]))] = top(s.T[3 * size_t(k)]);
        std::fill(count.begin(), count.end(), 0);
        for (int k : keep) ++count[size_t(top(s.T[3 * size_t(k)]))];
        const int large = std::max(20, *std::max_element(count.begin(), count.end()) / 10);
        keep.erase(std::remove_if(keep.begin(), keep.end(), [&](int k) { return count[size_t(top(s.T[3 * size_t(k)]))] < large; }), keep.end());
        if (keep.size() < 500) return out;
        vector<int> tri;
        for (int k : keep) for (size_t j = 0; j < 3; ++j) tri.push_back(s.T[3 * size_t(k) + j]);
        thin(s.P, tri, in.long_hair ? TRIANGLES * 4 / 3 : TRIANGLES);
        const int T = int(tri.size() / 3);
        out.per = int(std::ceil(std::sqrt((T + 1) / 2)));
        out.q = out.side / out.per;
        for (int v : tri) { out.source.push_back(v); out.P.push_back(s.P[size_t(v)]); out.N.push_back(s.N[size_t(v)]); }

        // A crop is lit as the head's round is: every small step in the measured surface turned a side to the window and shone, a white line across
        // dark hair.
        if (in.all_round) {
            const Dots dots(s.P, 0.008);
            vector<V3> lit(N);
            vector<char> asked(N, 0);
            for (int v : out.source) asked[size_t(v)] = 1;
            side_by_side(int(N), in.threads, [&](int a, int b) {
                for (int i = a; i < b; ++i) {
                    if (!asked[size_t(i)]) continue;
                    V3 sum;
                    dots.within(s.P[size_t(i)], 0.012, [&](int j) { sum = sum + s.N[size_t(j)]; });
                    const V3 outwards = unit(s.P[size_t(i)] - disc.c);
                    lit[size_t(i)] = unit(unit(sum + outwards * 1e-6) * 0.6 + outwards * 0.25 + s.N[size_t(i)] * 0.15);
                }
            });
            for (size_t i = 0; i < out.N.size(); ++i) out.N[i] = lit[size_t(out.source[i])];
            // (In a fold a triangle's own side looks inwards: drawn, it took its light from behind and was a pale fleck. It is turned over.)
            for (size_t i = 0; i < out.P.size(); i += 3) if (dot(cross(out.P[i + 1] - out.P[i], out.P[i + 2] - out.P[i]), out.N[i] + out.N[i + 1] + out.N[i + 2]) < 0) { std::swap(out.P[i + 1], out.P[i + 2]); std::swap(out.N[i + 1], out.N[i + 2]); std::swap(out.source[i + 1], out.source[i + 2]); }
        }

        // ---- the texture: each triangle from the frames that see it most squarely
        const size_t F = frames.size();
        vector<float> W(F * size_t(T), 0);
        side_by_side(T, in.threads, [&](int a, int b) {
            for (int t = a; t < b; ++t) {
                const V3 p = (out.P[3 * size_t(t)] + out.P[3 * size_t(t) + 1] + out.P[3 * size_t(t) + 2]) * (1.0 / 3), n = unit(cross(out.P[3 * size_t(t) + 1] - out.P[3 * size_t(t)], out.P[3 * size_t(t) + 2] - out.P[3 * size_t(t)]));
                for (size_t j = 0; j < F; ++j) { double u, v; const double g = sees(s, frames[j], p, n, u, v); W[size_t(t) * F + j] = g > 0.2 ? float(std::pow(g, 12)) : 0; }
            }
        });
        vector<std::array<int, 3>> beside(size_t(T), {-1, -1, -1});     // the triangles across each one's sides
        {
            vector<std::array<int, 3>> e;
            for (int t = 0; t < T; ++t) for (int j = 0; j < 3; ++j) { const int a = out.source[3 * size_t(t) + size_t(j)], b = out.source[3 * size_t(t) + size_t((j + 1) % 3)]; e.push_back({std::min(a, b), std::max(a, b), 3 * t + j}); }
            std::sort(e.begin(), e.end());
            for (size_t i = 1; i < e.size(); ++i) if (e[i][0] == e[i - 1][0] && e[i][1] == e[i - 1][1]) { beside[size_t(e[i][2] / 3)][size_t(e[i][2] % 3)] = e[i - 1][2] / 3; beside[size_t(e[i - 1][2] / 3)][size_t(e[i - 1][2] % 3)] = e[i][2] / 3; }
        }
        const vector<float> own = W;
        const int rounds = std::max(3, int(std::lround(12.0 * T / double(keep.size()))));      // as far on the head, however large the triangles
        for (int round = 0; round < rounds; ++round) {
            const vector<float> was = W;
            side_by_side(T, in.threads, [&](int a, int b) {
                for (int t = a; t < b; ++t) {
                    int n = 1;
                    for (int q : beside[size_t(t)]) n += q >= 0;
                    for (size_t j = 0; j < F; ++j) { float v = was[size_t(t) * F + j]; for (int q : beside[size_t(t)]) if (q >= 0) v += was[size_t(q) * F + j]; W[size_t(t) * F + j] = v / float(n); }
                }
            });
        }
        const size_t area = size_t(out.side) * size_t(out.side);
        out.rgba.assign(area * 4, 0);
        out.raw.assign(area * 3, 0);
        side_by_side(T, in.threads, [&](int a, int b) {
            for (int t = a; t < b; ++t) {
                vector<std::pair<int, float>> use;
                float most = 0, sum = 0;
                for (size_t j = 0; j < F; ++j) if (own[size_t(t) * F + j] > 0) most = std::max(most, W[size_t(t) * F + j]);
                for (size_t j = 0; j < F; ++j) if (own[size_t(t) * F + j] > 0 && W[size_t(t) * F + j] >= 0.45f * most && most > 0) { use.push_back({frames[j], W[size_t(t) * F + j]}); sum += W[size_t(t) * F + j]; }
                const V3 *P = &out.P[3 * size_t(t)];
                const int* src = &out.source[3 * size_t(t)];
                out.texels(t, [&](size_t at, double w0, double w1, double w2) {
                    V3 c;
                    if (!use.empty()) {
                        const V3 p = P[0] * w0 + P[1] * w1 + P[2] * w2;
                        for (auto& [k, w] : use) {
                            const V3 q = (*in.cams)[size_t(k)].to(p);
                            const double u = in.f * q.x / q.z + in.cx, v = in.f * q.y / q.z + in.cy;
                            const V3 there = in.maker->frames[size_t(k)].colour(u, v);
                            c = c + V3{there.x * gain[size_t(k)][0], there.y * gain[size_t(k)][1], there.z * gain[size_t(k)][2]} * (w / sum);
                        }
                    } else c = mk.colour[size_t(src[0])] * clamp01(w0) + mk.colour[size_t(src[1])] * clamp01(w1) + mk.colour[size_t(src[2])] * clamp01(w2);
                    const double v[3] = {c.x, c.y, c.z};
                    for (size_t j = 0; j < 3; ++j) out.raw[3 * at + j] = (unsigned char)std::lround(std::min(std::max(v[j], 0.0), 255.0));
                });
            }
        });

        // ---- where the hair ends: round the masks' edge the colours decide, texel by texel
        vector<Lab> vl(N);
        for (size_t i = 0; i < N; ++i) vl[i] = lab_of(mk.colour[i].x, mk.colour[i].y, mk.colour[i].z);
        size_t thick = 0;
        for (size_t i = 0; i < N; ++i) thick += coloured[i] && deep[i] > 0.04f;
        const float well = thick > 500 ? 0.04f : 0.02f;
        vector<Lab> hs, ss;
        for (int t = 0; t < T; ++t) {
            const float d = std::min({deep[size_t(out.source[3 * size_t(t)])], deep[size_t(out.source[3 * size_t(t) + 1])], deep[size_t(out.source[3 * size_t(t) + 2])]});
            if (d < well || !coloured[size_t(out.source[3 * size_t(t)])]) continue;
            for (double w0 : {0.6, 0.2}) { const double w[3] = {w0, (1 - w0) / 2, (1 - w0) / 2}; const unsigned char* p = &out.raw[3 * out.texel(t, w)]; if (p[0] | p[1] | p[2]) hs.push_back(lab_of(p[0], p[1], p[2])); }
        }
        for (size_t i = 0; i < N; ++i) if (coloured[i] && score[i] < 0.05f && s.skin[i] > 0.6f) ss.push_back(vl[i]);
        if (hs.size() < 200 || ss.size() < 200) { out.P.clear(); return out; }
        Kinds& kinds = mk.kinds;
        kinds.learn(0, hs);
        kinds.learn(1, ss);
        // The bare skin beside every place, and the plainest hair near it.
        vector<V3> bare, plain;
        vector<int> bare_at, plain_at;
        for (size_t i = 0; i < N; ++i) if (coloured[i]) {
            const double like = kinds.first(vl[i]);
            if (score[i] < 0.2f && like < 0.3) { bare.push_back(s.P[i]); bare_at.push_back(int(i)); }
            if (score[i] > 0.5f && deep[i] > 0.004f && like > 0.7) { plain.push_back(s.P[i]); plain_at.push_back(int(i)); }
        }
        const Dots dbare(bare, 0.012), dplain(plain, 0.012);
        vector<double> l_, a_, b_;
        for (const Lab& q : ss) { l_.push_back(q.L); a_.push_back(q.a); b_.push_back(q.b); }
        const Lab face = {middle_of(l_), middle_of(a_), middle_of(b_)}, hm = {kinds.m[0][0], kinds.m[0][1], kinds.m[0][2]};
        const V3 usual = rgb_of(hm);
        vector<Lab> next_skin(N);
        mk.pure.assign(N, usual);
        side_by_side(int(N), in.threads, [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                if (deep[size_t(i)] < -0.012f) { next_skin[size_t(i)] = face; continue; }
                const double far = dbare.nearest(s.P[size_t(i)], 0.04);
                const double close = clamp01((0.04 - far) / 0.02);
                Lab q{0, 0, 0}; double n = 0;
                if (close > 0) dbare.within(s.P[size_t(i)], far + 0.006, [&](int j) { const Lab& c = vl[size_t(bare_at[size_t(j)])]; q.L += c.L; q.a += c.a; q.b += c.b; n += 1; });
                if (n > 0) next_skin[size_t(i)] = {close * q.L / n + (1 - close) * face.L, close * q.a / n + (1 - close) * face.a, close * q.b / n + (1 - close) * face.b};
                else next_skin[size_t(i)] = face;
                const double f2 = dplain.nearest(s.P[size_t(i)], 0.03);
                if (f2 < 0.03) { V3 c; double m = 0; dplain.within(s.P[size_t(i)], f2 + 0.003, [&](int j) { c = c + mk.colour[size_t(plain_at[size_t(j)])]; m += 1; }); if (m > 0) mk.pure[size_t(i)] = c * (1 / m); }
            }
        });
        // Long hair ends where the frames end or the clothes begin, in a straight cut: how far each place is from where, going down, the hair is over.
        // Over the last 3 cm it thins out strand by strand.
        vector<float> tail(N, 1);
        if (in.long_hair) side_by_side(int(N), in.threads, [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                const V3 p = s.P[size_t(i)];
                if (p.z > lobe - 0.02 || score[size_t(i)] <= 0.2f) continue;
                // (Hair again further down: a gap between curls, no end.)
                int last = 0;
                for (int k = 1; k <= 20; ++k) if (din.nearest({p.x, p.y, p.z - 0.006 * k - 0.004}, 0.007) <= 0.006) last = k;
                if (last < 6) tail[size_t(i)] = float(last / 5.0 < 1 ? last / 5.0 : 1.0);
            }
        });
        // How high the hair stands over the head: what lies on it is the skin's to carry, what stands off it the mesh's.
        vector<float> stands(N, 1);
        side_by_side(int(N), in.threads, [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                const auto h = skin.nearest(s.P[size_t(i)], 0.03);
                if (h.tri < 0) continue;
                stands[size_t(i)] = float(ramp((dot(s.P[size_t(i)] - h.at, skin.facing[size_t(h.tri)]) - 0.0015) / 0.0025));
            }
        });
        side_by_side(T, in.threads, [&](int a, int b) {
            for (int t = a; t < b; ++t) {
                const int* v = &out.source[3 * size_t(t)];
                auto mix = [&](const vector<float>& f, const double* w) { return f[size_t(v[0])] * w[0] + f[size_t(v[1])] * w[1] + f[size_t(v[2])] * w[2]; };
                out.texels(t, [&](size_t at, double w0, double w1, double w2) {
                    double w[3] = {clamp01(w0), clamp01(w1), clamp01(w2)};
                    const double n = w[0] + w[1] + w[2];
                    for (double& q : w) q /= n;
                    const unsigned char* p = &out.raw[3 * at];
                    const Lab c = lab_of(p[0], p[1], p[2]);
                    const double like = kinds.first(c), d = mix(deep, w), amount = mix(score, w), high = mix(stands, w);
                    Lab k{0, 0, 0};
                    for (int j = 0; j < 3; ++j) { const Lab& q = next_skin[size_t(v[j])]; k.L += w[j] * q.L; k.a += w[j] * q.a; k.b += w[j] * q.b; }
                    const double way = ((k.L - c.L) / std::max(k.L - hm.L, 25.0) + (k.a - c.a) / std::max(k.a - hm.a, 8.0) + (k.b - c.b) / std::max(k.b - hm.b, 8.0)) / 3;
                    const double surely = step(0.030, 0.045, d), shade = std::pow(clamp01(way / 0.9), 0.7) * step(0, 0.008, d), sure = clamp01((amount - 0.6) / 0.3) * step(0, 0.008, d);
                    double strand = (std::max({like, shade, 0.45 * sure}) * (1 - surely) + surely) * step(-0.006, -0.004, d);
                    if (in.long_hair) {
                        const double left = mix(tail, w);
                        if (left < 0.999) {             // a strand is a little lighter or darker than the hair about it
                            const V3 about = mk.colour[size_t(v[0])] * w[0] + mk.colour[size_t(v[1])] * w[1] + mk.colour[size_t(v[2])] * w[2];
                            const double fine = std::log((p[0] + p[1] + p[2] + 12.0) / (about.x + about.y + about.z + 12.0));
                            strand *= step(0.15, 0.75, left + std::min(std::max(1.2 * fine, -0.3), 0.3));
                        }
                    }
                    V3 rgb{double(p[0]), double(p[1]), double(p[2])};
                    if (like < 0.6 && d < 0.045) rgb = mk.pure[size_t(v[0])] * w[0] + mk.pure[size_t(v[1])] * w[1] + mk.pure[size_t(v[2])] * w[2];
                    const double held = std::max(high, clamp01((strand - 0.75) / 0.2));
                    unsigned char* o = &out.rgba[4 * at];
                    o[0] = (unsigned char)std::lround(clamp01(rgb.x / 255) * 255); o[1] = (unsigned char)std::lround(clamp01(rgb.y / 255) * 255); o[2] = (unsigned char)std::lround(clamp01(rgb.z / 255) * 255);
                    o[3] = (unsigned char)std::lround(255 * clamp01(strand * held));
                });
            }
        });
        // ---- crumbs: what is seen of the hair beside its large pieces, tied to them by nothing that is seen
        if (in.all_round) {
            vector<char> shows(size_t(T), 0);
            side_by_side(T, in.threads, [&](int a, int b) {
                for (int t = a; t < b; ++t) { size_t n = 0, sum = 0; out.texels(t, [&](size_t at, double, double, double) { ++n; sum += out.rgba[4 * at + 3]; }); shows[size_t(t)] = n && sum > 90 * n; }
            });
            vector<int> of(size_t(T), -1), size, stack;
            for (int t = 0; t < T; ++t) {
                if (!shows[size_t(t)] || of[size_t(t)] >= 0) continue;
                const int id = int(size.size());
                size.push_back(0);
                stack.assign(1, t);
                of[size_t(t)] = id;
                while (!stack.empty()) {
                    const int q = stack.back();
                    stack.pop_back();
                    ++size[size_t(id)];
                    for (int w : beside[size_t(q)]) if (w >= 0 && shows[size_t(w)] && of[size_t(w)] < 0) { of[size_t(w)] = id; stack.push_back(w); }
                }
            }
            const int most = size.empty() ? 0 : *std::max_element(size.begin(), size.end());
            // (With the see-through triangles about it; those that touch a large piece stay with that.)
            vector<char> drop(size_t(T), 0), stay(size_t(T), 0);
            for (int t = 0; t < T; ++t) if (of[size_t(t)] >= 0) (20 * size[size_t(of[size_t(t)])] < most ? drop : stay)[size_t(t)] = 1;
            for (int round = 0; round < 4; ++round) {
                const vector<char> d = drop, k = stay;
                for (int t = 0; t < T; ++t) if (!d[size_t(t)] && !k[size_t(t)]) for (int w : beside[size_t(t)]) if (w >= 0) { if (k[size_t(w)]) { stay[size_t(t)] = 1; drop[size_t(t)] = 0; break; } if (d[size_t(w)]) drop[size_t(t)] = 1; }
            }
            out.gone.assign(size_t(T), 0);
            for (int t = 0; t < T; ++t) if (drop[size_t(t)] || !(stay[size_t(t)] || shows[size_t(t)])) out.gone[size_t(t)] = 1;
            for (int t = 0; t < T; ++t) if (out.gone[size_t(t)]) out.texels(t, [&](size_t at, double, double, double) { out.rgba[4 * at + 3] = 0; });
        }
        amount_ = &score;
        return out;
    }
    const vector<float>* amount_ = nullptr;

    // The hair off the head wherever it lies in or under it: the skull is a guess where no frame saw it.
    void hold_off(Piece& piece) const {
        side_by_side(int(piece.P.size()), in.threads, [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                V3& p = piece.P[size_t(i)];
                double r;
                const double least = skull_at(p, r) + 0.002;
                const V3 d = p - disc.c;
                if (r < least && d.z / std::max(r, 1e-9) > -0.2 && std::fabs(p.x) < 0.075) p = disc.c + d * (least / std::max(r, 1e-9));
                for (int round = 0; round < 2; ++round) {
                    const auto h = skin.nearest(p, 0.012);
                    if (h.tri < 0) break;
                    const double over = dot(p - h.at, skin.facing[size_t(h.tri)]);
                    if (over >= 0.0015) break;
                    p = p + skin.facing[size_t(h.tri)] * (0.0015 - over);
                }
            }
        });
    }

    // Held off the skin, neighbours on the ear's rim and on the head behind it went different ways, and the triangles between them lay
    // across the gap as pale threads. At the crop's lower edge the same: below the ears' tops what is several times as long as its like is not drawn.
    void drop_stretched(Piece& piece) const {
        double top = -1e9;
        for (int v : head.verts) if (ear[size_t(v)]) top = std::max(top, head.P[size_t(v)].z);
        const int T = piece.count();
        const auto side = [&](int t) { const V3* p = &piece.P[3 * size_t(t)]; return std::max({length(p[0] - p[1]), length(p[1] - p[2]), length(p[2] - p[0])}); };
        vector<double> all;
        for (int t = 0; t < T; t += 7) all.push_back(side(t));
        const double usual = middle_of(all);
        side_by_side(T, in.threads, [&](int a, int b) {
            for (int t = a; t < b; ++t) {
                const V3* p = &piece.P[3 * size_t(t)];
                const double at = std::min({p[0].z, p[1].z, p[2].z}), edge = side(t);
                if (at > top || edge < 1.6 * usual) continue;
                bool by_ear = false;
                for (int j = 0; j < 3 && !by_ear; ++j) {
                    const auto h = skin.nearest(p[j], 0.006);
                    if (h.tri >= 0) for (size_t q = 0; q < 3; ++q) by_ear = by_ear || ear[size_t(head.tris[3 * size_t(h.tri) + q])];
                }
                if (by_ear || edge > 3 * usual) piece.gone[size_t(t)] = 1;
            }
        });
    }

    // The avatar's light, place by place (tools/hair_from_capture.py, local_gain). A head is filmed with a lamp on one side of it and a window
    // on the other: the skin's step takes that out of the skin, and hair left as the frames show it came out blue on the window's side.
    // Where the frames and the avatar both show bare skin the two are compared, a channel at a time; every place of the hair takes what
    // the nearest such skin says, and the farther that is, the more the whole face's.
    vector<float> light[3];             // per vertex of the front surface
    void light_by_place(const HairSurface& s, const Marks& mk, const vector<unsigned char>& picture) {
        const size_t N = s.P.size();
        for (auto& l : light) l.assign(N, 1);
        Surface own;
        own.build(s.P, s.T);
        const vector<V3> normal = head.normals();
        vector<float> shown[3];
        for (int c = 0; c < 3; ++c) { shown[c].resize(N); for (size_t i = 0; i < N; ++i) shown[c][i] = float(c == 0 ? mk.colour[i].x : c == 1 ? mk.colour[i].y : mk.colour[i].z); }
        vector<size_t> spots;
        for (size_t at = 0; at < in.face->tri.size(); at += 101) if (in.face->tri[at] >= 0 && (*in.reached)[at] > 230) spots.push_back(at);
        struct Seen { V3 p, avatar, frames; };
        vector<Seen> found(spots.size());
        vector<char> fine(spots.size(), 0);
        side_by_side(int(spots.size()), in.threads, [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                const size_t at = spots[size_t(i)];
                const V3 p = in.face->mixed(at, head.P);
                const auto h = own.along(p, unit(in.face->mixed(at, normal)), -0.0035, 0.0035);
                if (h.tri < 0 || own.value(s.hair, h) > 0.05) continue;
                const V3 c{own.value(shown[0], h), own.value(shown[1], h), own.value(shown[2], h)};
                if (std::min({c.x, c.y, c.z}) < 15) continue;
                found[size_t(i)] = {p, {double(picture[4 * at]), double(picture[4 * at + 1]), double(picture[4 * at + 2])}, c};
                fine[size_t(i)] = 1;
            }
        });
        vector<Seen> all;
        for (size_t i = 0; i < found.size(); ++i) if (fine[i]) all.push_back(found[i]);
        if (all.size() < 300) return;
        const size_t every = std::max<size_t>(1, all.size() / 2500);
        vector<Seen> some;
        for (size_t i = 0; i < all.size(); i += every) some.push_back(all[i]);
        vector<double> r[3];
        for (const Seen& q : some) { r[0].push_back(q.avatar.x / q.frames.x); r[1].push_back(q.avatar.y / q.frames.y); r[2].push_back(q.avatar.z / q.frames.z); }
        const double whole[3] = {middle_of(r[0]), middle_of(r[1]), middle_of(r[2])}, S2 = 2 * 0.02 * 0.02;
        side_by_side(int(N), in.threads, [&](int a, int b) {
            vector<double> d(some.size());
            for (int i = a; i < b; ++i) {
                double least = 1e9;
                for (size_t k = 0; k < some.size(); ++k) { const V3 q = some[k].p - s.P[size_t(i)]; d[k] = dot(q, q); least = std::min(least, d[k]); }
                V3 want, got;
                for (size_t k = 0; k < some.size(); ++k) { const double x = (d[k] - least) / S2; if (x > 6) continue; const double w = std::exp(-x); want = want + some[k].avatar * w; got = got + some[k].frames * w; }
                const double sure = 1 - std::exp(-48 * std::exp(-least / S2)), g[3] = {want.x / got.x, want.y / got.y, want.z / got.z};
                for (int c = 0; c < 3; ++c) light[c][size_t(i)] = float(std::min(std::max(sure * g[c] + (1 - sure) * whole[c], 0.6), 1.6));
            }
        });
    }
    // A window also shows in the hair as a sheen, which no skin tells of: dark hair is blue there. The hair's own tone is that of its warmer
    // texels; what is bluer than that by more than hair varies is drawn back to it, and loses the light the window added. (Hair that is dyed
    // blue has that tone all over and is left.)
    double tone_a = 0, tone_b = -200, tone_l = 0;
    void learn_tone(const Piece& piece) {
        vector<double> a, b, l;
        for (int t = 0; t < piece.count(); ++t) {
            const double w[3] = {0.34, 0.33, 0.33};
            const size_t at = piece.texel(t, w);
            const int* v = &piece.source[3 * size_t(t)];
            if (piece.rgba[4 * at + 3] < 200) continue;
            double c[3];
            for (size_t j = 0; j < 3; ++j) c[j] = piece.rgba[4 * at + j] * (light[j].empty() ? 1.0 : (light[j][size_t(v[0])] + light[j][size_t(v[1])] + light[j][size_t(v[2])]) / 3.0);
            const Lab q = lab_of(c[0], c[1], c[2]);
            a.push_back(q.a); b.push_back(q.b); l.push_back(q.L);
        }
        if (a.size() < 200) return;
        tone_l = middle_of(l, 0.25);
        tone_a = middle_of(a); tone_b = middle_of(b, 0.7);
    }
    V3 toned(V3 c) const {
        const Lab q = lab_of(c.x, c.y, c.z);
        const double over = tone_b - 2 - q.b;
        if (over <= 0) return c;
        // (What is black in hair that is not is no hair in a window's light but a bow or a clip, and stays black. tone_l: the hair's own dark.)
        const double how = clamp01(over / 6) * (in.long_hair && !in.all_round ? clamp01((q.L - 0.55 * tone_l) / (0.35 * tone_l + 1e-6)) : 1.0), keep = 1 - 0.85 * how;
        return rgb_of({q.L * (1 - std::min(0.012 * over, 0.3) * (how > 0 ? 1.0 : 0.0)), tone_a + (q.a - tone_a) * keep, tone_b - 2 - over * keep});
    }
    void tone(vector<unsigned char>& rgba) const {
        side_by_side(int(rgba.size() / 4), in.threads, [&](int a, int b) {
            for (size_t i = size_t(a); i < size_t(b); ++i) {
                unsigned char* o = &rgba[4 * i];
                if (!o[3]) continue;
                const V3 c = toned({double(o[0]), double(o[1]), double(o[2])});
                o[0] = (unsigned char)std::lround(clamp01(c.x / 255) * 255); o[1] = (unsigned char)std::lround(clamp01(c.y / 255) * 255); o[2] = (unsigned char)std::lround(clamp01(c.z / 255) * 255);
            }
        });
    }

    // The same light on the piece's own texture.
    void lit(Piece& piece) const {
        if (light[0].empty()) return;
        side_by_side(piece.count(), in.threads, [&](int a, int b) {
            for (int t = a; t < b; ++t) {
                const int* v = &piece.source[3 * size_t(t)];
                piece.texels(t, [&](size_t at, double w0, double w1, double w2) {
                    for (size_t c = 0; c < 3; ++c) {
                        const double g = light[c][size_t(v[0])] * w0 + light[c][size_t(v[1])] * w1 + light[c][size_t(v[2])] * w2;
                        piece.rgba[4 * at + c] = (unsigned char)std::lround(std::min(std::max(piece.rgba[4 * at + c] * g, 0.0), 255.0));
                        piece.raw[3 * at + c] = (unsigned char)std::lround(std::min(std::max(piece.raw[3 * at + c] * g, 0.0), 255.0));
                    }
                });
            }
        });
    }

    // ---- the short hair, on the head's own skin
    void paint_scalp(const HairSurface& s, const Piece& piece, const Marks& mk, vector<unsigned char>* picture, int* size) {
        Surface hair;
        hair.build(s.P, s.T);
        Surface drawn;                      // the piece itself: fewer triangles than the surface it is made from
        vector<int> own(piece.P.size());
        for (size_t i = 0; i < own.size(); ++i) own[i] = int(i);
        drawn.build(piece.P, own);
        double lobe = 1e9;
        for (int v : head.verts) if (ear[size_t(v)]) lobe = std::min(lobe, head.P[size_t(v)].z);
        const vector<V3> normal = head.normals();
        // Behind the ears the frames show the ear's shadow, as dark as hair: painted, it was a black band on the ear's back and on the head beside
        // it. No hair is painted there but above the ear, where it does come down to it.
        vector<float> open(size_t(head.N), 1);
        for (int side = -1; side <= 1; side += 2) {
            vector<V3> at;
            double top = -1e9, low = 1e9, middle = 0;
            for (int v : head.verts) if (ear[size_t(v)] && head.P[size_t(v)].x * side > 0) { at.push_back(head.P[size_t(v)]); top = std::max(top, at.back().z); low = std::min(low, at.back().z); middle += at.back().y; }
            if (at.empty()) continue;
            middle /= double(at.size());
            const Dots dots(at, 0.008);
            for (int v : head.verts) {
                const V3 q = head.P[size_t(v)];
                if (q.x * side <= 0) continue;
                const double far = ear[size_t(v)] ? 0 : dots.nearest(q, 0.016), near = clamp01((0.014 - far) / 0.007);
                const double back = std::max(clamp01((q.y - middle) / 0.004 + 0.5), clamp01((low + 0.018 - q.z) / 0.006) * near);     // (and under the lobe)
                double x, y, r, phi, rho;
                disc.at(q, x, y, r);
                disc.polar(int(std::lround(x)), int(std::lround(y)), phi, rho);
                // Farther from the ear the hair's mesh ends at the ear's middle (see join), and the paint with it; not at the back of the head.
                const double high = ear[size_t(v)] ? 0 : clamp01((q.z - (top - 0.012)) / 0.008), over = clamp01((q.z - (top + low) / 2) / 0.008);
                const double beside = (1 - over) * clamp01((145 - std::fabs(phi * 57.29578)) / 15);
                open[size_t(v)] = float(1 - back * std::max((1 - high) * near, beside));
            }
        }
        for (int part = 0; part < 2; ++part) {
            const int S = size[part];
            const TexelMap& on = part ? *in.back : *in.face;
            vector<float> alpha(size_t(S) * size_t(S), 0), hairish(alpha.size(), 0), lies(alpha.size(), 0);
            vector<unsigned char> got(alpha.size() * 6, 0);         // the hair's colour, and as the frames show it
            Canvas pic{S, S, in.threads};
            auto mixv = [&](size_t at, const vector<V3>& f) { return on.mixed(at, f); };
            auto mixc = [&](size_t at, const vector<char>& f) { const int* c = &head.tpl->tris[3 * size_t(on.tri[at])]; const double a = on.w[2 * at], b = on.w[2 * at + 1]; return f[size_t(c[0])] * a + f[size_t(c[1])] * b + f[size_t(c[2])] * (1 - a - b); };
            auto mixf = [&](size_t at, const vector<float>& f) { const int* c = &head.tpl->tris[3 * size_t(on.tri[at])]; const double a = on.w[2 * at], b = on.w[2 * at + 1]; return f[size_t(c[0])] * a + f[size_t(c[1])] * b + f[size_t(c[2])] * (1 - a - b); };
            pic.rows([&](int r0, int r1) {
                for (size_t at = size_t(r0) * size_t(S); at < size_t(r1) * size_t(S); ++at) {
                    if (on.tri[at] < 0) continue;
                    const V3 p = mixv(at, head.P);
                    if (p.z < lobe - 0.012) continue;
                    const V3 n = unit(mixv(at, normal));
                    const auto h = hair.along(p, n, -0.004, 0.100);     // (standing hair may be far above its roots)
                    if (h.tri < 0) continue;
                    const double off = (1 - mixc(at, ear_core)) * mixf(at, open);
                    lies[at] = float(clamp01((0.006 - std::fabs(h.far)) / 0.003));
                    hairish[at] = float(clamp01((hair.value(mk.score, h) - 0.1) / 0.3) * off);
                    const auto on_piece = drawn.along(p, n, h.far - 0.004, h.far + 0.004);
                    if (on_piece.tri >= 0) {
                        const size_t t = piece.texel(on_piece.tri, on_piece.w);
                        // The strand's share, without what the mesh keeps for itself: painted hair and mesh lie over each other.
                        const Lab c = lab_of(piece.raw[3 * t], piece.raw[3 * t + 1], piece.raw[3 * t + 2]);
                        const double d = hair.value(mk.deep, h), like = mk.kinds.first(c);
                        const double sure = step(0.030, 0.045, d);
                        double a = (std::max({like, double(piece.rgba[4 * t + 3]) / 255, 0.45 * clamp01((hair.value(mk.score, h) - 0.6) / 0.3) * step(0, 0.008, d)}) * (1 - sure) + sure) * step(-0.006, -0.004, d);
                        a *= off;
                        alpha[at] = float(a + (1 - a) * (1 - lies[at]) * clamp01(a / 0.3));
                        for (size_t j = 0; j < 3; ++j) {
                            const double g = light[j].empty() ? 1 : hair.value(light[j], h);
                            got[6 * at + j] = (unsigned char)std::lround(std::min(piece.rgba[4 * t + j] * g, 255.0));
                            got[6 * at + 3 + j] = (unsigned char)std::lround(std::min(piece.raw[3 * t + j] * g, 255.0));
                        }
                        const V3 own = toned({double(got[6 * at]), double(got[6 * at + 1]), double(got[6 * at + 2])});
                        const double o[3] = {own.x, own.y, own.z};
                        for (size_t j = 0; j < 3; ++j) got[6 * at + j] = (unsigned char)std::lround(clamp01(o[j] / 255) * 255);
                    } else lies[at] = 0;
                }
            });
            // Round the hair the skin is lit as hair is as far as its colour is the hair's.
            Mask some(alpha.size());
            for (size_t i = 0; i < alpha.size(); ++i) some[i] = alpha[i] > 0.15f;
            Field wide(alpha.size());
            { Field d; pic.away(some, d); for (size_t i = 0; i < wide.size(); ++i) wide[i] = float(clamp01(1.4 - d[i] / (S / 80.0))); }
            wide = pic.blur(wide, S / 300.0);
            const double sr = (kindsRed(mk.kinds, 1)), hr = (kindsRed(mk.kinds, 0));
            vector<unsigned char>& out = picture[part];
            pic.rows([&](int r0, int r1) {
                for (size_t at = size_t(r0) * size_t(S); at < size_t(r1) * size_t(S); ++at) {
                    if (on.tri[at] < 0) { out[4 * at + 3] = 255; continue; }
                    const double a = alpha[at], off = (1 - mixc(at, ear_core)) * mixf(at, open), above = clamp01((mixv(at, head.P).z - (lobe - 0.010)) / 0.015);
                    const double free = std::max(double(wide[at]), double(hairish[at])) * off * above;
                    // The frames' own picture beside the hair, in the avatar's light: the short hair of the temples and the sideburns, which is darker
                    // than the skin the avatar has there. What is paler lay on the forehead as a strip along the hairline.
                    const auto bright = [](const unsigned char* q) { return 0.3 * q[0] + 0.59 * q[1] + 0.11 * q[2]; };
                    const double own = lies[at] * free * (1 - a) * clamp01(0.5 + (bright(&out[4 * at]) - bright(&got[6 * at + 3])) / 16);
                    double c[3];
                    for (size_t j = 0; j < 3; ++j) c[j] = a * got[6 * at + j] + own * got[6 * at + 3 + j] + (1 - a - own) * out[4 * at + j];
                    const double red = (c[0] - c[2]) / std::max(c[0], 1.0), grey = clamp01((sr - 0.02 - red) / std::max(0.5 * (sr - hr), 0.03));
                    const double scalp = std::max(a, 0.85 * std::max(double(wide[at]), double(hairish[at])) * above * off * grey);
                    for (size_t j = 0; j < 3; ++j) out[4 * at + j] = (unsigned char)std::lround(std::min(std::max(c[j], 0.0), 255.0));
                    out[4 * at + 3] = (unsigned char)std::lround(255 * (1 - clamp01(scalp)));
                }
            });
        }
    }
    static double kindsRed(const Kinds& k, int which) { const V3 c = rgb_of({k.m[which][0], k.m[which][1], k.m[which][2]}); return (c.x - c.z) / std::max(c.x, 1.0); }

    // ---- the cap (tools/join_hair.py)
    const char* refused = "";           // why there is no cap
    struct Cap { vector<V3> P, N; vector<float> uv; vector<int> T; vector<unsigned char> rgba; bool made = false; };

    // plain: the skin's pictures without any hair on them.
    Cap join(Piece& front, const Piece* crown, vector<unsigned char>* picture, const vector<unsigned char>* plain, const int* size) {
        Cap cap;
        const size_t M = cv.size();
        const int SIDE = Disc::SIDE;
        auto px = [&](double mm) { return disc.px(mm); };
        auto flat_of = [&](const Piece& p, int solid) {
            Flat f = blank(true);
            for (int t = 0; t < p.count(); ++t) lay_flat(disc, p.P[3 * size_t(t)], p.P[3 * size_t(t) + 1], p.P[3 * size_t(t) + 2], f, [&](double u, double v, double w, double* c) {
                const double q[3] = {u, v, w};
                const unsigned char* o = &p.rgba[4 * p.texel(t, q)];
                if (o[3] <= solid) return false;
                c[0] = o[0]; c[1] = o[1]; c[2] = o[2];
                return true;
            });
            close_dots(cv, f, true);
            return f;
        };
        const double wall = wall_light(front, flat_of(front, 127));
        clean_edge(front, wall);
        Flat A = flat_of(front, 127), B = crown && !crown->empty() ? flat_of(*crown, 217) : blank(true);
        Mask F = A.have, C = B.have;
        const Mask bare = cv.grown(Canvas::no(F), 2);
        auto both_ = [&](const Mask& a, const Mask& b, bool any) { Mask o(M); for (size_t i = 0; i < M; ++i) o[i] = any ? (a[i] || b[i]) : (a[i] && b[i]); return o; };
        { const Mask q = cv.closed(F, px(4)); F = both_(F, q, true); const Mask q2 = cv.closed(C, px(4)); C = both_(C, q2, true); }
        cv.spread({&A.r, &A.c[0], &A.c[1], &A.c[2]}, A.have, F);
        if (crown) cv.spread({&B.r, &B.c[0], &B.c[1], &B.c[2]}, B.have, C);
        { Field d; cv.away(Canvas::no(C), d); for (size_t i = 0; i < M; ++i) C[i] = C[i] && d[i] > px(7); }
        Field phi(M), rho(M);
        for (int y = 0; y < SIDE; ++y) for (int x = 0; x < SIDE; ++x) { double p, r; disc.polar(x, y, p, r); phi[size_t(y) * size_t(SIDE) + size_t(x)] = float(p * 57.29578); rho[size_t(y) * size_t(SIDE) + size_t(x)] = float(r); }
        auto within = [&](const Field& v, const Mask& m, double sigma) {        // a mean over the mask's pixels alone
            Field a(M), k(M);
            for (size_t i = 0; i < M; ++i) { a[i] = m[i] ? v[i] : 0; k[i] = m[i] ? 1 : 0; }
            a = cv.blur(a, sigma); k = cv.blur(k, sigma);
            for (size_t i = 0; i < M; ++i) a[i] /= std::max(k[i], 1e-3f);
            return a;
        };
        // Where the frames hardly saw a surface it has no strands, only a smear: behind, that is as good as not seen.
        if (!in.long_hair) for (auto [m, f] : {std::pair<Mask*, Flat*>{&F, &A}, {&C, &B}}) {
            Field light(M);
            for (size_t i = 0; i < M; ++i) light[i] = std::log((f->c[0][i] + f->c[1][i] + f->c[2][i]) / 3 + 4);
            Field low = within(light, *m, px(2.5)), d(M);
            for (size_t i = 0; i < M; ++i) d[i] = (light[i] - low[i]) * (light[i] - low[i]);
            d = within(d, *m, px(4));
            // (Measured by the hair's own strands in front: a crop has few anywhere.)
            vector<double> own;
            for (size_t i = 0; i < M; i += 5) if ((*m)[i] && std::fabs(phi[i]) > 105) own.push_back(std::sqrt(std::max(d[i], 0.0f)));
            const double least = own.size() > 200 ? std::min(0.055, 0.45 * middle_of(own)) : 0.055;
            Mask dull(M);
            // (Nearly black it is hair in its own shade, the nape's: no strands show there on the person either.)
            for (size_t i = 0; i < M; ++i) dull[i] = (*m)[i] && std::sqrt(std::max(d[i], 0.0f)) < least && low[i] > std::log(16.0f) && std::fabs(phi[i]) < 105;
            dull = cv.grown(cv.opened(dull, px(3.5)), px(3));
            for (size_t i = 0; i < M; ++i) (*m)[i] = (*m)[i] && !dull[i];
            const Mask o = cv.opened(*m, px(3));
            for (size_t i = 0; i < M; ++i) (*m)[i] = (*m)[i] && o[i];
        }
        Mask hair = both_(F, C, true);
        // How far down the sides' hair comes, seen from the crown.
        vector<double> down[180], sides;
        for (size_t i = 0; i < M; ++i) if (hair[i]) down[std::clamp(int((phi[i] + 180) / 2), 0, 179)].push_back(rho[i]);
        double left = 0, right = 0;
        for (int half = 0; half < 2; ++half) {
            sides.clear();
            for (int k = 0; k < 180; ++k) { const double at = -179 + 2 * k; if ((at > 0) == (half == 0) && std::fabs(at) > 55 && std::fabs(at) < 100 && down[k].size() > 50) sides.push_back(middle_of(down[k], 0.995)); }
            (half ? right : left) = sides.empty() ? 0 : middle_of(sides);
        }
        // Behind the ears the frames show little of it, at times nothing, at times a smear far down the neck. A short haircut ends there
        // between the ear's top and its middle, and the ears are known: what was measured counts as far as it lies between these.
        vector<double> ears;
        for (int v : head.verts) if (ear[size_t(v)]) { double x, y, r; disc.at(head.P[size_t(v)], x, y, r); ears.push_back(std::hypot((x + 0.5) / SIDE * 2 - 1, (y + 0.5) / SIDE * 2 - 1)); }
        if (ears.empty() || std::count(hair.begin(), hair.end(), 1) < 5000) { refused = "too little hair"; return cap; }
        const double ear_top = middle_of(ears, 0.02), ear_middle = middle_of(ears);
        const double reach_down = std::clamp(std::max(left, right), ear_top + 0.6 * (ear_middle - ear_top), ear_middle);
        vector<double> lobes, low_f;
        for (int v : head.verts) { const V3 p = head.P[size_t(v)]; if (std::fabs(p.x) > 0.072 && p.z > -0.085 && p.y < 0.11) lobes.push_back(p.z); }
        for (size_t i = 0; i < front.P.size(); i += 3) low_f.push_back(front.P[i].z);
        const double nape_height = lobes.empty() ? -0.045 : middle_of(lobes, 0.02);
        // (Long hair: what the cap makes lies under what hangs, and only closes the crown and what no frame saw behind; without it, a
        // person who was not filmed from behind had a bald back between two curtains of hair.)
        if (!in.long_hair && middle_of(low_f, 0.02) < nape_height - 0.035) { refused = "long hair"; return cap; }       // hangs lower than a short haircut's back
        Field nape(M), ear_line(M);
        Mask unseen(M, 0);
        cv.rows([&](int a, int b) {
            for (int y = a; y < b; ++y) for (int x = 0; x < SIDE; ++x) {
                const size_t i = size_t(y) * size_t(SIDE) + size_t(x);
                const double d = std::fabs(phi[i]), z = disc.c.z + disc.way(x, y).z * skull[i];
                double n = ramp((z - (nape_height - 0.008)) / 0.040);
                ear_line[i] = float(reach_down * 0.93);
                const double turn = ramp((d - 38) / 52), side = clamp01((ear_line[i] - rho[i]) / 0.05);
                n = n * (1 - turn) + n * side * turn;
                nape[i] = float(n);
                unseen[i] = (d < 100 || rho[i] * 145 < 40) && !hair[i] && n > 0 && rho[i] < 0.97;
            }
        });
        // Between that and the hair that was seen nothing may stay open: whatever lies behind the seen hair of its column.
        for (int x = 0; x < SIDE; ++x) {
            bool behind = false;
            for (int y = 0; y < SIDE; ++y) {
                const size_t i = size_t(y) * size_t(SIDE) + size_t(x);
                if (hair[i]) behind = true;
                else if (behind && std::fabs(phi[i]) < 130 && rho[i] < ear_line[i] && nape[i] > 0) unseen[i] = 1;
            }
        }
        {
            const Mask w = cv.filled(cv.closed(both_(hair, unseen, true), px(3)));
            for (size_t i = 0; i < M; ++i) if (w[i] && !hair[i] && rho[i] * 145 < 75) unseen[i] = 1;
            const Mask w2 = cv.filled(both_(hair, unseen, true));
            for (size_t i = 0; i < M; ++i) { if (w2[i] && !hair[i] && rho[i] * 145 < 100) unseen[i] = 1; if (rho[i] * 145 < 60) nape[i] = 1; }
        }
        // ---- heights over the skull
        Field tf(M), tc(M);
        for (size_t i = 0; i < M; ++i) { tf[i] = A.r[i] - skull[i]; tc[i] = B.r[i] - skull[i]; }
        const Mask both = both_(F, C, false);
        if (std::count(both.begin(), both.end(), 1) > 500) {
            Mask into(M);
            for (size_t i = 0; i < M; ++i) into[i] = C[i] && !both[i];
            Field d(M);
            for (size_t i = 0; i < M; ++i) d[i] = tf[i] - tc[i];
            d = within(d, both, px(8));
            Field g[3];
            for (int k = 0; k < 3; ++k) { const Field a = within(A.c[k], both, px(10)), b = within(B.c[k], both, px(10)); g[k].resize(M); for (size_t i = 0; i < M; ++i) g[k][i] = std::clamp((a[i] + 1) / (b[i] + 1), 0.5f, 2.0f); }
            cv.spread({&d, &g[0], &g[1], &g[2]}, both, into);
            for (size_t i = 0; i < M; ++i) if (C[i]) { tc[i] += std::clamp(d[i], -0.012f, 0.012f); for (int k = 0; k < 3; ++k) B.c[k][i] = std::min(B.c[k][i] * g[k][i], 255.0f); }
            Mask ahead(M), bridge(M);
            for (size_t i = 0; i < M; ++i) ahead[i] = F[i] && std::fabs(phi[i]) > 110;
            Field df, da;
            cv.away(F, df); cv.away(ahead, da);
            for (size_t i = 0; i < M; ++i) bridge[i] = C[i] && !F[i] && (df[i] < px(8) || da[i] < px(38));
            const Field low = within(tc, C, px(9)), lf = within(tf, F, px(5));
            Field base(M);
            Mask firm(M);
            for (size_t i = 0; i < M; ++i) { base[i] = F[i] ? lf[i] : low[i]; firm[i] = (F[i] || C[i]) && !bridge[i]; }
            cv.spread({&base}, firm, bridge);
            for (size_t i = 0; i < M; ++i) if (bridge[i]) tc[i] = base[i] + std::clamp(tc[i] - low[i], -0.0025f, 0.0025f);
        }
        const Mask& known = hair;
        Field t(M), K[3];
        for (size_t i = 0; i < M; ++i) t[i] = F[i] ? tf[i] : C[i] ? tc[i] : 0;
        for (int k = 0; k < 3; ++k) { K[k].resize(M); for (size_t i = 0; i < M; ++i) K[k][i] = F[i] ? A.c[k][i] : B.c[k][i]; }
        // ---- the back: its height runs down to nothing at the nape, its tone is the sides', its strands are drawn
        Mask low_edge(M), firm(M);
        for (size_t i = 0; i < M; ++i) { low_edge[i] = nape[i] < 0.04f && !known[i]; firm[i] = known[i] || low_edge[i]; }
        Field T(M);
        { const Field q = within(t, known, px(4)); for (size_t i = 0; i < M; ++i) T[i] = known[i] ? q[i] : 0.0012f; cv.spread({&T}, firm, unseen); for (size_t i = 0; i < M; ++i) if (known[i]) T[i] = t[i]; }
        Field din, dkn;
        cv.away(Canvas::no(F), din);
        cv.away(known, dkn);
        const int R = 14;
        vector<double> tone[14][3];
        double rung[14];
        for (int k = 0; k < R; ++k) rung[k] = 0.35 + 0.65 * k / (R - 1);
        vector<double> uneven;
        Field mean_[3];
        for (int k = 0; k < 3; ++k) mean_[k] = within(K[k], known, px(5));
        // (Where the frames saw nothing behind the ears, from the hair above and before them.)
        for (const double ahead : {110, 135}) {
            if (uneven.size() > 2500) break;
            uneven.clear();
            for (auto& at : tone) for (auto& list : at) list.clear();
            for (size_t i = 0; i < M; i += 3) if (F[i] && std::fabs(phi[i]) > 60 && std::fabs(phi[i]) < ahead && din[i] > px(4)) {
                const double level = std::min(rho[i] / reach_down, 1.2);
                for (int k = 0; k < R; ++k) if (std::fabs(level - rung[k]) < 0.04) for (int c = 0; c < 3; ++c) tone[k][c].push_back(K[c][i]);
                uneven.push_back(std::log((K[1][i] + 4) / (mean_[1][i] + 4)));
            }
        }
        double tn[14][3];
        vector<int> fine;
        for (int k = 0; k < R; ++k) if (tone[k][0].size() > 70) { fine.push_back(k); for (int c = 0; c < 3; ++c) tn[k][c] = middle_of(tone[k][c]); }
        if (fine.empty()) { refused = "no tone at the sides"; return cap; }
        for (int k = 0; k < R; ++k) if (tone[k][0].size() <= 70) {
            int lo = -1, hi = -1;
            for (int q : fine) { if (q < k) lo = q; if (q > k && hi < 0) hi = q; }
            for (int c = 0; c < 3; ++c) tn[k][c] = lo < 0 ? tn[hi][c] : hi < 0 ? tn[lo][c] : tn[lo][c] + (tn[hi][c] - tn[lo][c]) * double(k - lo) / (hi - lo);
        }
        { double q[14][3]; for (int k = 0; k < R; ++k) for (int c = 0; c < 3; ++c) { double s = 0, w = 0; for (int j = 0; j < R; ++j) { const double g = std::exp(-0.125 * (j - k) * (j - k)); s += g * tn[j][c]; w += g; } q[k][c] = s / w; } std::memcpy(tn, q, sizeof(q)); }
        double nr[61], ns[61];
        for (int k = 0; k < 61; ++k) nr[k] = 0.3;
        for (size_t i = 0; i < M; ++i) if (nape[i] > 0.3f && std::fabs(phi[i]) < 92) { const int k = std::clamp(int(std::lround((phi[i] + 90) / 3)), 0, 60); nr[k] = std::max(nr[k], double(rho[i])); }
        for (int k = 0; k < 61; ++k) { double s = 0, w = 0; for (int j = std::max(0, k - 8); j <= std::min(60, k + 8); ++j) { const double g = std::exp(-0.125 * (j - k) * (j - k)); s += g * nr[j]; w += g; } ns[k] = s / w; }
        Field made[3], off[3];
        for (int c = 0; c < 3; ++c) { made[c].resize(M); off[c].assign(M, 0); }
        for (size_t i = 0; i < M; ++i) {
            const double f = std::min(std::max((phi[i] + 90) / 3.0, 0.0), 60.0);
            const int k = std::min(int(f), 59);
            const double here = std::min(rho[i] / (ns[k] + (ns[k + 1] - ns[k]) * (f - k)), 1.0), g = std::min(std::max((here - 0.35) / 0.65 * (R - 1), 0.0), R - 1.0);
            const int j = std::min(int(g), R - 2);
            for (int c = 0; c < 3; ++c) made[c][i] = float(tn[j][c] + (tn[j + 1][c] - tn[j][c]) * (g - j));
        }
        {
            Field du;
            cv.away(unseen, du);
            Mask ring(M);
            for (size_t i = 0; i < M; ++i) { ring[i] = (known[i] && du[i] < px(12)) || low_edge[i]; if (known[i] && du[i] < px(12)) for (int c = 0; c < 3; ++c) off[c][i] = std::log((mean_[c][i] + 4) / (made[c][i] + 4)); }
            cv.spread({&off[0], &off[1], &off[2]}, ring, unseen);
        }
        // Noise drawn out along the strands, which run from the crown outwards, a little waved.
        std::mt19937 rng(5);
        std::normal_distribution<float> normal;
        Field noise(M), wave(M);
        for (float& v : noise) v = normal(rng);
        for (float& v : wave) v = normal(rng);
        noise = cv.blur(noise, 0.7);
        wave = cv.blur(wave, px(9));
        auto deviation = [&](const Field& f) { double s = 0, s2 = 0; for (float v : f) { s += v; s2 += double(v) * v; } return std::sqrt(std::max(s2 / double(M) - (s / double(M)) * (s / double(M)), 1e-18)); };
        const double ws = deviation(wave);
        Field run(M);
        const int along = int(px(3));
        cv.rows([&](int a, int b) {
            for (int y = a; y < b; ++y) for (int x = 0; x < SIDE; ++x) {
                const size_t i = size_t(y) * size_t(SIDE) + size_t(x);
                const double w = phi[i] / 57.29578 + 0.34 * wave[i] / ws, sx = std::sin(w), sy = std::cos(w);
                float s = 0;
                for (int k = -along; k <= along; ++k) {
                    const double u = std::min(std::max(x + k * sx, 0.0), SIDE - 1.001), v = std::min(std::max(y + k * sy, 0.0), SIDE - 1.001);
                    const int x0 = int(u), y0 = int(v);
                    const float fu = float(u - x0), fv = float(v - y0), *p = &noise[size_t(y0) * size_t(SIDE) + size_t(x0)];
                    s += (p[0] * (1 - fu) + p[1] * fu) * (1 - fv) + (p[SIDE] * (1 - fu) + p[SIDE + 1] * fu) * fv;
                }
                run[i] = s;
            }
        });
        const Field locks = cv.blur(run, px(1.6));
        const double rs = deviation(run), ls = deviation(locks);
        for (size_t i = 0; i < M; ++i) run[i] = float(run[i] / rs * 0.9 + locks[i] / ls * 0.35);
        double um = 0, u2 = 0;
        for (double v : uneven) { um += v; u2 += v * v; }
        um /= double(std::max<size_t>(uneven.size(), 1));
        const double spread_of = std::min(std::max(std::sqrt(std::max(u2 / double(std::max<size_t>(uneven.size(), 1)) - um * um, 0.0)), 0.1), 0.35);
        for (size_t i = 0; i < M; ++i) if (!known[i]) {
            const double fade = std::exp(-dkn[i] / px(30));
            for (int c = 0; c < 3; ++c) K[c][i] = float(std::min(std::max((made[c][i] + 4) * std::exp(std::min(std::max(double(off[c][i]), -0.8), 0.8) * fade + spread_of * run[i]) - 4, 0.0), 255.0));
        }
        // Thick hair stands against the wall, which shines through it: its brightness is drawn towards the hair's own dark.
        vector<double> darks, fronts;
        for (size_t i = 0; i < M; i += 3) if (known[i] && t[i] > 0.008f) darks.push_back((K[0][i] + K[1][i] + K[2][i]) / 3);
        if (darks.size() < 300) { darks.clear(); for (size_t i = 0; i < M; i += 3) if (known[i]) darks.push_back((K[0][i] + K[1][i] + K[2][i]) / 3); }
        const double deep = middle_of(darks, 0.2);
        Field thick(M);
        for (size_t i = 0; i < M; ++i) thick[i] = known[i] || unseen[i] ? T[i] : 0;
        thick = cv.blur(thick, 3);
        for (size_t i = 0; i < M; ++i) { thick[i] = float(clamp01((thick[i] - 0.0035) / 0.005)); if (i % 3 == 0 && F[i] && thick[i] > 0.7f && std::fabs(phi[i]) > 100) fronts.push_back((K[0][i] + K[1][i] + K[2][i]) / 3); }
        const double middle = fronts.size() > 170 ? middle_of(fronts) : deep, haze = wall * clamp01((middle / std::max(deep, 1.0) - 1.15) / 0.45), hint = 0.09 * (0.3 + 0.7 * wall);
        auto darker = [&](double* c, double how, double strand) {
            if (in.long_hair) return;                   // (nor is it one dark: what hangs is paler at its ends, and its strands are seen; so are a crop's from all round)
            const double light = std::max((c[0] + c[1] + c[2]) / 3, 1.0), want = (light > deep ? deep + (light - deep) * (1 - 0.6 * haze * how) : light) * std::exp((hint + 0.09 * haze) * how * strand);
            for (int k = 0; k < 3; ++k) c[k] = std::min(std::max(c[k] * want / light, 0.0), 255.0);
        };
        for (size_t i = 0; i < M; ++i) {
            if (known[i]) { double c[3] = {K[0][i], K[1][i], K[2][i]}; darker(c, thick[i], run[i]); for (int k = 0; k < 3; ++k) K[k][i] = float(c[k]); }
            else T[i] += float(0.0004 * std::min(std::max(locks[i] / ls, -2.0), 2.0) * clamp01(T[i] / 0.004));
            if (unseen[i]) T[i] = std::max(T[i], 0.0008f);
        }
        // ---- the cap itself
        Mask rest(M), cover(M);
        for (size_t i = 0; i < M; ++i) rest[i] = (C[i] || unseen[i]) && !F[i];
        Field dr;
        cv.away(rest, dr);
        const Mask ragged = cv.grown(both_(F, bare, false), 4);
        for (size_t i = 0; i < M; ++i) cover[i] = rest[i] || (F[i] && din[i] < px(14) && dr[i] < px(14)) || (ragged[i] && T[i] > 0.004f && std::fabs(phi[i]) > 100);
        cover = cv.opened(cover, 2);
        for (size_t i = 0; i < M; ++i) {
            const double d = std::fabs(phi[i]);
            T[i] = std::max(T[i] - (F[i] ? float(clamp01(din[i] / px(8)) * 0.0016) : 0.0f), 0.0006f);
            if (d > 45 && d < 118 && !in.long_hair) T[i] = std::min(T[i], most(ear_line[i], rho[i]));
        }
        Field dc, dcf, alpha(M);
        cv.away(Canvas::no(cover), dc);
        cv.away(Canvas::no(both_(cover, F, true)), dcf);
        for (size_t i = 0; i < M; ++i) {
            double a = ramp(dc[i] / px(5));
            if (unseen[i]) a = std::min(a, double(nape[i]));
            if (cover[i] && (!F[i] || bare[i])) a = std::max(a, std::min(ramp(dcf[i] / px(5)), unseen[i] ? double(nape[i]) : 1.0));
            a *= 1 - under_nape(phi[i], nape[i]);
            alpha[i] = a < 0.06 ? 0.0f : float(a);
        }
        T = within(T, cover, 1.2);
        const int G = 4, L = SIDE / G;
        vector<int> number(size_t(L) * size_t(L), -1);
        Mask on(number.size());
        for (int y = 0; y < L; ++y) for (int x = 0; x < L; ++x) on[size_t(y) * size_t(L) + size_t(x)] = alpha[size_t(G * y + 2) * size_t(SIDE) + size_t(G * x + 2)] > 0.01f;
        const Mask was = on;
        for (int y = 1; y < L - 1; ++y) for (int x = 1; x < L - 1; ++x) for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) if (was[size_t(y + dy) * size_t(L) + size_t(x + dx)]) on[size_t(y) * size_t(L) + size_t(x)] = 1;
        for (int y = 0; y < L; ++y) for (int x = 0; x < L; ++x) if (on[size_t(y) * size_t(L) + size_t(x)]) {
            const size_t i = size_t(G * y + 2) * size_t(SIDE) + size_t(G * x + 2);
            number[size_t(y) * size_t(L) + size_t(x)] = int(cap.P.size());
            cap.P.push_back(disc.c + disc.way(G * x + 2, G * y + 2) * double(skull[i] + (cover[i] ? T[i] : T[i])));
            cap.uv.push_back((G * x + 2.5f) / SIDE); cap.uv.push_back((G * y + 2.5f) / SIDE);
        }
        auto add = [&](int a, int b, int c) {
            const V3 A_ = cap.P[size_t(a)], B_ = cap.P[size_t(b)], C_ = cap.P[size_t(c)];
            if (std::max({length(A_ - B_), length(B_ - C_), length(C_ - A_)}) > 0.009) return;
            if (dot(cross(B_ - A_, C_ - A_), A_ - disc.c) < 0) std::swap(b, c);
            cap.T.insert(cap.T.end(), {a, b, c});
        };
        for (int y = 0; y + 1 < L; ++y) for (int x = 0; x + 1 < L; ++x) {
            const int a = number[size_t(y) * size_t(L) + size_t(x)], b = number[size_t(y) * size_t(L) + size_t(x + 1)], c = number[size_t(y + 1) * size_t(L) + size_t(x)], d = number[size_t(y + 1) * size_t(L) + size_t(x + 1)];
            if (a >= 0 && b >= 0 && c >= 0 && d >= 0) { add(a, b, d); add(a, d, c); }
        }
        cap.N.assign(cap.P.size(), V3{});
        for (size_t k = 0; k < cap.T.size(); k += 3) { const V3 n = cross(cap.P[size_t(cap.T[k + 1])] - cap.P[size_t(cap.T[k])], cap.P[size_t(cap.T[k + 2])] - cap.P[size_t(cap.T[k])]); for (size_t j = 0; j < 3; ++j) cap.N[size_t(cap.T[k + j])] = cap.N[size_t(cap.T[k + j])] + n; }
        for (V3& n : cap.N) n = unit(n);
        { const Mask some = both_(known, unseen, true), none(M, 1); cv.spread({&K[0], &K[1], &K[2]}, some, none); }
        cap.rgba.resize(M * 4);
        for (size_t i = 0; i < M; ++i) { for (int k = 0; k < 3; ++k) cap.rgba[4 * i + size_t(k)] = (unsigned char)std::lround(std::min(std::max(K[k][i], 0.0f), 255.0f)); cap.rgba[4 * i + 3] = (unsigned char)std::lround(255 * clamp01(alpha[i])); }
        cap.made = true;

        // ---- the front piece's edge, faded over the cap; a see-through spot well inside thick hair is a hole, not an edge
        side_by_side(front.count(), in.threads, [&](int a, int b) {
            for (int tr = a; tr < b; ++tr) front.texels(tr, [&](size_t at, double w0, double w1, double w2) {
                const V3 p = front.P[3 * size_t(tr)] * clamp01(w0) + front.P[3 * size_t(tr) + 1] * clamp01(w1) + front.P[3 * size_t(tr) + 2] * clamp01(w2);
                double x, y, r;
                disc.at(p, x, y, r);
                const size_t i = size_t(std::clamp(int(std::lround(y)), 0, SIDE - 1)) * size_t(SIDE) + size_t(std::clamp(int(std::lround(x)), 0, SIDE - 1));
                unsigned char* o = &front.rgba[4 * at];
                const double fade = ramp((dr[i] - 1) / px(7)), d = std::fabs(phi[i]);
                double al = o[3] * fade;
                if (fade >= 1) al = std::max(al, 255 * clamp01((din[i] - px(3)) / px(3)) * clamp01((thick[i] - 0.6) / 0.3));
                al *= 1 - under_nape(phi[i], nape[i]);
                if (d > 45 && d < 118 && !in.long_hair) al *= clamp01((most(ear_line[i], rho[i]) + 0.0015 - (r - skull[i])) / 0.0015);
                double c[3] = {double(o[0]), double(o[1]), double(o[2])};
                darker(c, thick[i], run[i]);
                for (int k = 0; k < 3; ++k) o[k] = (unsigned char)std::lround(c[k]);
                o[3] = (unsigned char)std::lround(std::min(al, 255.0));
            });
        });
        // ---- the skin under the hair takes its colour, so that nothing pale shows through: the cap's edge, the front piece's frayed
        // end, small holes. Not near the hair's own outline, where the skin's step has painted what is there.
        Field inside;
        cv.away(Canvas::no(cv.filled(cv.closed(both_(hair, unseen, true), px(4)))), inside);
        for (int part = 0; part < 2; ++part) {
            const int S = size[part];
            const TexelMap& map = part ? *in.back : *in.face;
            side_by_side(S, in.threads, [&](int r0, int r1) {
                for (size_t at = size_t(r0) * size_t(S); at < size_t(r1) * size_t(S); ++at) {
                    if (map.tri[at] < 0) continue;
                    double x, y, r;
                    disc.at(map.mixed(at, head.P), x, y, r);
                    if (x < 0 || y < 0 || x > SIDE - 1 || y > SIDE - 1) continue;
                    const size_t i = size_t(std::lround(y)) * size_t(SIDE) + size_t(std::lround(x));
                    if (r < skull[i] - 0.004) continue;
                    if (in.long_hair && map.mixed(at, head.P).z < nape_height - 0.02) continue;        // the neck and the shoulders under what hangs
                    const double low = under_nape(phi[i], nape[i]);
                    if (low > 0) for (size_t k = 0; k < 4; ++k) picture[part][4 * at + k] = (unsigned char)std::lround(picture[part][4 * at + k] * (1 - low) + plain[part][4 * at + k] * low);
                    const double under = std::max(cover[i] && !F[i] ? double(alpha[i]) : 0.0, ramp((inside[i] - px(5)) / px(6)) * (F[i] ? 1.0 - low : double(nape[i])));
                    if (under <= 0) continue;
                    unsigned char* o = &picture[part][4 * at];
                    for (size_t k = 0; k < 3; ++k) o[k] = (unsigned char)std::lround(o[k] * (1 - under) + cap.rgba[4 * i + k] * under);
                    o[3] = (unsigned char)std::lround(o[3] * (1 - under));
                }
            });
        }
        return cap;
    }
    // Behind the ears, under the line the hair is cut to, the measured surface is a guess, and what the frames show on it a smear of
    // hair, collar and wall: nothing of it is kept. 1: under the line.
    double under_nape(double phi, double nape) const { return in.long_hair ? 0 : (1 - ramp(nape / 0.5)) * clamp01((110 - std::fabs(phi)) / 6); }
    float most(double ear_line, double rho) const { return float(0.0025 + std::max(ear_line + 0.02 - rho, 0.0) * disc.REACH * 0.11 * 0.25); }

    // Whether the wall behind it shines through the hair (1) or not (0). Light that comes through lies over everything: in the thick hair at
    // the front the gaps between the strands are pale too, the darkest twentieth half as bright as the middle; and it has no colour, where hair
    // that shines is brown. Either sign will do. Without them what is pale is the hair's own shine. (Told before by how much brighter hair is than
    // the head's darkest. With the nape filmed as well, nearly black in its own shade, all glossy hair counted as wall and lost its strands.)
    double wall_light(const Piece& p, const Flat& f) const {
        vector<double> thick;
        for (int y = 0; y < Disc::SIDE; ++y) for (int x = 0; x < Disc::SIDE; ++x) {
            const size_t i = size_t(y) * size_t(Disc::SIDE) + size_t(x);
            double turn, down;
            disc.polar(x, y, turn, down);
            if (f.have[i] && f.r[i] - skull[i] > 0.0075f && std::fabs(turn * 57.29578) > 100) thick.push_back((f.c[0][i] + f.c[1][i] + f.c[2][i]) / 3);
        }
        if (thick.size() < 125) return 1;
        vector<Lab> all;
        vector<double> l, c;
        for (int t = 0; t < p.count(); ++t) { const double w[3] = {0.34, 0.33, 0.33}; const unsigned char* o = &p.rgba[4 * p.texel(t, w)]; if (o[3] > 200) { all.push_back(lab_of(o[0], o[1], o[2])); l.push_back(all.back().L); } }
        if (all.size() < 100) return 1;
        const double bright = middle_of(l, 0.8);
        for (const Lab& q : all) if (q.L > bright) c.push_back(std::hypot(q.a - 128, q.b - 128));
        const double gaps = middle_of(thick, 0.05) / std::max(middle_of(thick), 1.0), colour = c.empty() ? 0 : middle_of(c);
        return std::max(clamp01((gaps - 0.15) / 0.25), clamp01((9.0 - colour) / 1.5));
    }

    // The wall taken out of the hair's texture: pale, colourless texels are no hair and no skin. wall: wall_light's; without that light only
    // what is as pale as a wall itself goes, and grey glints stay as they are.
    void clean_edge(Piece& p, double wall) const {
        vector<double> L, a, b;
        for (int t = 0; t < p.count(); t += 2) { const double w[3] = {0.34, 0.33, 0.33}; const unsigned char* o = &p.rgba[4 * p.texel(t, w)]; if (o[3] > 127) { const Lab c = lab_of(o[0], o[1], o[2]); L.push_back(c.L); a.push_back(c.a); b.push_back(c.b); } }
        if (L.size() < 100) return;
        const double half = middle_of(L);
        vector<double> dl, da, db, sa, sb;
        for (size_t i = 0; i < L.size(); ++i) if (L[i] < half) { dl.push_back(L[i]); da.push_back(a[i]); db.push_back(b[i]); }
        const Lab dark = {middle_of(dl), middle_of(da), middle_of(db)};
        for (size_t i = 0; i < L.size(); ++i) if (std::hypot(a[i] - 128, b[i] - 128) > 8 && L[i] < dark.L + 40) { sa.push_back(a[i]); sb.push_back(b[i]); }
        // (The hue of the browner texels, but no stronger than the dark hair's own twice over: on near black it came out as red specks.)
        auto hue = [&](const vector<double>& v, double own) { return sa.size() > 60 ? 128 + std::min(std::max(middle_of(v) - 128, -2 * std::fabs(own - 128) - 1), 2 * std::fabs(own - 128) + 1) : own; };
        const double ha = hue(sa, dark.a), hb = hue(sb, dark.b);
        const V3 plain = rgb_of({dark.L, ha, hb});
        const double from = dark.L + 45 + (1 - wall) * std::max(140 - (dark.L + 45), 0.0);
        side_by_side(p.count(), in.threads, [&](int t0, int t1) {
            for (int t = t0; t < t1; ++t) p.texels(t, [&](size_t at, double, double, double) {
                unsigned char* o = &p.rgba[4 * at];
                if (!o[3]) return;
                Lab c = lab_of(o[0], o[1], o[2]);
                const double chroma = std::hypot(c.a - 128, c.b - 128), pale = clamp01((c.L - from) / 35) * clamp01((16 - chroma) / 6);
                V3 v{double(o[0]), double(o[1]), double(o[2])};
                if (pale > 0) { const double w = clamp01(1.5 * pale); v = v * (1 - w) + plain * w; c = lab_of(v.x, v.y, v.z); o[3] = (unsigned char)(o[3] * (1 - pale)); }
                const double w = clamp01((10 - chroma) / 5) * clamp01((c.L - dark.L - 4) / 14) * wall;
                if (w > 0) { c.a += (ha - c.a) * w * 0.8; c.b += (hb - c.b) * w * 0.8; c.L -= (c.L - dark.L) * w * 0.4; v = rgb_of(c); }
                o[0] = (unsigned char)std::lround(v.x); o[1] = (unsigned char)std::lround(v.y); o[2] = (unsigned char)std::lround(v.z);
            });
        });
    }

    // ---- files, in the renderer's axes; every vertex moves with the drawn skin vertex nearest to it
    vector<int> drawn_of;
    std::unique_ptr<Dots> anchors_;
    vector<int> anchor_at;
    void ready_anchors() {
        drawn_of.assign(size_t(head.N), -1);
        for (size_t i = 0; i < head.tpl->render_src_v.size(); ++i) { const int v = head.tpl->render_src_v[i]; if (drawn_of[size_t(v)] < 0) drawn_of[size_t(v)] = int(i); }
        vector<V3> p;
        for (int v : head.verts) if (drawn_of[size_t(v)] >= 0) { p.push_back(head.P[size_t(v)]); anchor_at.push_back(drawn_of[size_t(v)]); }
        anchors_ = std::make_unique<Dots>(p, 0.008);
    }
    std::string write(const std::string& name, const vector<V3>& P, const vector<V3>& N, const vector<float>& uv, const vector<int>& T, const vector<unsigned char>& rgba, int side) {
        const size_t n = P.size();
        vector<float> f(8 * n);
        vector<int> tie(n, 0);
        for (size_t i = 0; i < n; ++i) {
            f[3 * i] = float(P[i].x); f[3 * i + 1] = float(P[i].z); f[3 * i + 2] = float(-P[i].y);
            f[3 * n + 3 * i] = float(N[i].x); f[3 * n + 3 * i + 1] = float(N[i].z); f[3 * n + 3 * i + 2] = float(-N[i].y);
            f[6 * n + 2 * i] = uv[2 * i]; f[6 * n + 2 * i + 1] = uv[2 * i + 1];
        }
        side_by_side(int(n), in.threads, [&](int a, int b) { for (int i = a; i < b; ++i) { int at = -1; for (double r : {0.012, 0.03, 0.08}) { at = anchors_->which(P[size_t(i)], r); if (at >= 0) break; } tie[size_t(i)] = at >= 0 ? anchor_at[size_t(at)] : anchor_at[0]; } });
        FILE* o = std::fopen((in.out_dir + "/hair_" + name + ".u8").c_str(), "wb");
        if (!o) throw std::runtime_error("the hair cannot be written");
        std::fwrite(f.data(), 4, f.size(), o); std::fwrite(tie.data(), 4, n, o); std::fwrite(T.data(), 4, T.size(), o);
        std::fclose(o);
        o = std::fopen((in.out_dir + "/hair_" + name + ".rgba").c_str(), "wb");
        if (!o) throw std::runtime_error("the hair cannot be written");
        std::fwrite(rgba.data(), 1, rgba.size(), o);
        std::fclose(o);
        return "scan hair_" + name + ".u8 " + std::to_string(n) + " " + std::to_string(T.size()) + " hair_" + name + ".rgba " + std::to_string(side) + " " + std::to_string(side) + "\n";
    }
};

} // namespace

HairOutcome make_hair(const HairInput& in, vector<unsigned char>* picture, int* size) {
    HairOutcome done;
    HairMaker h(in);
    vector<int> frames;
    for (size_t k = 0; k < in.cams->size(); ++k) if (!in.front_surface->depth[k].empty()) frames.push_back(int(k));
    h.even_light(*in.front_surface, frames);
    HairMaker::Marks mk;
    Piece front = h.make_piece(*in.front_surface, frames, mk);
    if (front.empty()) return done;
    const vector<unsigned char> plain[2] = {picture[0], picture[1]};
    h.light_by_place(*in.front_surface, mk, picture[0]);
    h.learn_tone(front);
    h.paint_scalp(*in.front_surface, front, mk, picture, size);
    h.lit(front);
    h.tone(front.rgba);
    h.hold_off(front);
    Piece crown;
    if (in.top_surface && !in.top_surface->P.empty()) {
        frames.clear();
        for (size_t k = 0; k < in.cams->size(); ++k) if (!in.top_surface->depth[k].empty()) frames.push_back(int(k));
        h.even_light(*in.top_surface, frames);
        HairMaker::Marks top;
        crown = h.make_piece(*in.top_surface, frames, top);
        if (!crown.empty()) h.hold_off(crown);
    }
    HairMaker::Cap cap = h.join(front, crown.empty() ? nullptr : &crown, picture, plain, size);
    if (cap.made) h.tone(cap.rgba);
    if (in.all_round && front.gone.size() == size_t(front.count())) h.drop_stretched(front);
    // (Joining fills see-through spots well inside the hair: the crumbs were none.)
    for (size_t t = 0; t < front.gone.size(); ++t) if (front.gone[t]) front.texels(int(t), [&](size_t at, double, double, double) { front.rgba[4 * at + 3] = 0; });
    h.ready_anchors();
    vector<float> uv(front.P.size() * 2);
    vector<int> T(front.P.size());
    for (int t = 0; t < front.count(); ++t) { double c[3][2]; front.corners(t, c); for (size_t j = 0; j < 3; ++j) { uv[6 * size_t(t) + 2 * j] = float((c[j][0] + 0.5) / front.side); uv[6 * size_t(t) + 2 * j + 1] = float((c[j][1] + 0.5) / front.side); } }
    for (size_t i = 0; i < T.size(); ++i) T[i] = int(i);
    done.lines = h.write("scan", front.P, front.N, uv, T, front.rgba, front.side);
    if (cap.made) done.lines += h.write("crown", cap.P, cap.N, cap.uv, cap.T, cap.rgba, Disc::SIDE);
    done.made = true;
    done.cap = cap.made;
    done.triangles = front.count();
    return done;
}

} // namespace avc::head
