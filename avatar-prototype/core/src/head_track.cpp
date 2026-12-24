// Cameras of the frames that show no usable face: where the head is bent down to show its top (head_common.h, track_frames).
// Points of detail (Lowe's: SIFT, with Arandjelovic's square roots) are followed from frame to frame of the video; those that two
// placed frames see get a place on the head, a further frame that sees enough of them gets a camera, sees new ones, and so
// on; from time to time all is solved together. Tried on the Mac against Object Capture's cameras (README, "Saç telefonda").
#include <map>
#include <random>
#include <set>

#include "head_common.h"

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#if defined(__APPLE__)
#include <sys/sysctl.h>
#elif defined(__linux__)
#include <sys/auxv.h>
#endif
#define AVC_DOTS 1
#endif

namespace avc::head {
namespace {

struct Picture { int w = 0, h = 0; vector<float> v; float at(int x, int y) const { return v[size_t(y) * size_t(w) + size_t(x)]; } };

void blur(const Picture& in, Picture& out, double sigma) {
    const int r = std::max(1, int(std::ceil(sigma * 3.5)));
    vector<float> k(size_t(2 * r + 1));
    float sum = 0;
    for (int i = -r; i <= r; ++i) sum += k[size_t(i + r)] = float(std::exp(-0.5 * i * i / (sigma * sigma)));
    for (float& v : k) v /= sum;
    const int w = in.w, h = in.h;
    vector<float> mid(in.v.size());
    for (int y = 0; y < h; ++y) {
        const float* p = &in.v[size_t(y) * size_t(w)];
        float* q = &mid[size_t(y) * size_t(w)];
        const int inner = std::max(r, w - r);
        for (int x = 0; x < w; ++x) {
            if (x >= r && x < inner) { x = inner - 1; continue; }
            float s = 0;
            for (int i = -r; i <= r; ++i) s += k[size_t(i + r)] * p[std::clamp(x + i, 0, w - 1)];
            q[x] = s;
        }
        for (int i = -r; i <= r; ++i) { const float g = k[size_t(i + r)]; for (int x = r; x < inner; ++x) q[x] += g * p[x + i]; }
    }
    out.w = w; out.h = h; out.v.assign(in.v.size(), 0);
    for (int y = 0; y < h; ++y) {
        float* q = &out.v[size_t(y) * size_t(w)];
        for (int i = -r; i <= r; ++i) {
            const float* p = &mid[size_t(std::clamp(y + i, 0, h - 1)) * size_t(w)];
            const float g = k[size_t(i + r)];
            for (int x = 0; x < w; ++x) q[x] += g * p[x];
        }
    }
}

const int LAYERS = 3;

void describe(const Picture& g, double x, double y, double sigma, double angle, Spot& out) {
    const double hist = 3 * sigma, ca = std::cos(angle) / hist, sa = std::sin(angle) / hist;
    const int r = std::min(int(std::lround(hist * std::sqrt(2.0) * 5 * 0.5)), std::max(g.w, g.h));
    float cell[6][6][10] = {};
    const int xi = int(std::lround(x)), yi = int(std::lround(y));
    for (int j = -r; j <= r; ++j) for (int i = -r; i <= r; ++i) {
        const int px = xi + i, py = yi + j;
        if (px < 1 || py < 1 || px >= g.w - 1 || py >= g.h - 1) continue;
        const double u = i * ca + j * sa, v = -i * sa + j * ca, bu = u + 1.5, bv = v + 1.5;
        if (bu <= -1 || bv <= -1 || bu >= 4 || bv >= 4) continue;
        const float dx = g.at(px + 1, py) - g.at(px - 1, py), dy = g.at(px, py + 1) - g.at(px, py - 1);
        const double mag = std::sqrt(dx * dx + dy * dy) * std::exp(-(u * u + v * v) / 8);
        double o = (std::atan2(dy, dx) - angle) * 8 / 6.283185307;
        o -= 8 * std::floor(o / 8);
        const int u0 = int(std::floor(bu)), v0 = int(std::floor(bv)), o0 = int(o) & 7;
        const double fu = bu - u0, fv = bv - v0, fo = o - std::floor(o);
        for (int a = 0; a < 2; ++a) for (int b = 0; b < 2; ++b) for (int c = 0; c < 2; ++c)
            cell[v0 + 1 + a][u0 + 1 + b][(o0 + c) & 7] += float(mag * (a ? fv : 1 - fv) * (b ? fu : 1 - fu) * (c ? fo : 1 - fo));
    }
    float d[128], n = 0;
    for (int a = 0; a < 4; ++a) for (int b = 0; b < 4; ++b) for (int c = 0; c < 8; ++c) { const float q = d[(a * 4 + b) * 8 + c] = cell[a + 1][b + 1][c]; n += q * q; }
    n = std::max(std::sqrt(n), 1e-9f);
    float sum = 0;
    for (float& q : d) { q = std::min(q / n, 0.2f); sum += q; }
    for (int k = 0; k < 128; ++k) out.d[size_t(k)] = uint8_t(std::min(std::lround(512 * std::sqrt(d[k] / std::max(sum, 1e-9f))), 255L));
}

} // namespace

vector<Spot> find_spots(const Frame& fr, int W, int H) {
    const int hw = W / 2, hh = H / 2;
    // Where the head is, a little inside its outline.
    vector<unsigned char> in(fr.mask.size(), 0);
    int x0 = hw, y0 = hh, x1 = -1, y1 = -1;
    const int E = 4;
    for (int y = E; y < hh - E; ++y) for (int x = E; x < hw - E; ++x) {
        const size_t at = size_t(y) * size_t(hw) + size_t(x);
        if (fr.mask[at] < 128 || fr.mask[at - E] < 128 || fr.mask[at + E] < 128 || fr.mask[at - size_t(E * hw)] < 128 || fr.mask[at + size_t(E * hw)] < 128) continue;
        in[at] = 1;
        x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
    }
    vector<Spot> out;
    if (x1 - x0 < 20 || y1 - y0 < 20) return out;
    x0 = std::max(2 * x0 - 24, 0); y0 = std::max(2 * y0 - 24, 0); x1 = std::min(2 * x1 + 25, W - 1); y1 = std::min(2 * y1 + 25, H - 1);
    Picture base, first;
    base.w = x1 - x0 + 1; base.h = y1 - y0 + 1;
    base.v.resize(size_t(base.w) * size_t(base.h));
    for (int y = 0; y < base.h; ++y) for (int x = 0; x < base.w; ++x) {
        const unsigned char* p = &fr.rgb[(size_t(y + y0 - fr.y0) * size_t(fr.w) + size_t(x + x0 - fr.x0)) * 3];
        base.v[size_t(y) * size_t(base.w) + size_t(x)] = (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) / 255.0f;
    }
    blur(base, first, std::sqrt(1.6 * 1.6 - 0.25));
    struct Found { float strength; int octave, layer; double x, y, sigma; };
    vector<Found> found;
    vector<vector<Picture>> pyramid;
    for (int oct = 0; oct < 4 && std::min(first.w, first.h) > 32; ++oct) {
        vector<Picture> g(LAYERS + 3);
        g[0] = std::move(first);
        for (int k = 1; k < LAYERS + 3; ++k) { const double s0 = 1.6 * std::pow(2.0, (k - 1.0) / LAYERS), s1 = 1.6 * std::pow(2.0, double(k) / LAYERS); blur(g[size_t(k - 1)], g[size_t(k)], std::sqrt(s1 * s1 - s0 * s0)); }
        const int w = g[0].w, h = g[0].h;
        vector<vector<float>> D(LAYERS + 2, vector<float>(size_t(w) * size_t(h)));
        for (size_t k = 0; k < D.size(); ++k) for (size_t i = 0; i < D[k].size(); ++i) D[k][i] = g[k + 1].v[i] - g[k].v[i];
        for (int l = 1; l <= LAYERS; ++l) for (int y = 5; y < h - 5; ++y) for (int x = 5; x < w - 5; ++x) {
            const size_t at = size_t(y) * size_t(w) + size_t(x);
            const float v = D[size_t(l)][at];
            if (std::fabs(v) < 0.0025f) continue;
            bool top = true;
            for (int dl = -1; dl <= 1 && top; ++dl) for (int dy = -1; dy <= 1 && top; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                if (!dl && !dy && !dx) continue;
                const float q = D[size_t(l + dl)][at + size_t(dy * w + dx)];
                if (v > 0 ? q >= v : q <= v) { top = false; break; }
            }
            if (!top) continue;
            // Its place between the pixels and layers; not on an edge.
            const float *c = &D[size_t(l)][at], *n = &D[size_t(l + 1)][at], *p = &D[size_t(l - 1)][at];
            const double gx = (c[1] - c[-1]) / 2, gy = (c[w] - c[-w]) / 2, gl = (n[0] - p[0]) / 2, xx = c[1] + c[-1] - 2 * v, yy = c[w] + c[-w] - 2 * v, ll = n[0] + p[0] - 2 * v;
            const double xy = (c[w + 1] - c[w - 1] - c[-w + 1] + c[-w - 1]) / 4, xl = (n[1] - n[-1] - p[1] + p[-1]) / 4, yl = (n[w] - n[-w] - p[w] + p[-w]) / 4;
            const double det2 = xx * yy - xy * xy, tr = xx + yy;
            if (det2 <= 0 || tr * tr * 10 >= 121 * det2) continue;
            const double det = xx * (yy * ll - yl * yl) - xy * (xy * ll - yl * xl) + xl * (xy * yl - yy * xl);
            if (std::fabs(det) < 1e-18) continue;
            const double ox = -(gx * (yy * ll - yl * yl) - xy * (gy * ll - yl * gl) + xl * (gy * yl - yy * gl)) / det;
            const double oy = -(xx * (gy * ll - gl * yl) - gx * (xy * ll - yl * xl) + xl * (xy * gl - gy * xl)) / det;
            const double ol = -(xx * (yy * gl - yl * gy) - xy * (xy * gl - gy * xl) + gx * (xy * yl - yy * xl)) / det;
            if (std::fabs(ox) > 1 || std::fabs(oy) > 1 || std::fabs(ol) > 1) continue;
            const double strength = std::fabs(v + 0.5 * (gx * ox + gy * oy + gl * ol));
            if (strength * LAYERS < 0.015) continue;
            const double s = std::pow(2.0, oct), X = (x + ox) * s + x0, Y = (y + oy) * s + y0;
            const int mx = int(X / 2), my = int(Y / 2);
            if (mx < 0 || my < 0 || mx >= hw || my >= hh || !in[size_t(my) * size_t(hw) + size_t(mx)]) continue;
            found.push_back({float(strength), oct, l, x + ox, y + oy, 1.6 * std::pow(2.0, (l + ol) / LAYERS)});
        }
        const Picture& half = g[LAYERS];
        first.w = half.w / 2; first.h = half.h / 2; first.v.resize(size_t(first.w) * size_t(first.h));
        for (int y = 0; y < first.h; ++y) for (int x = 0; x < first.w; ++x) first.v[size_t(y) * size_t(first.w) + size_t(x)] = half.at(2 * x, 2 * y);
        pyramid.push_back(std::move(g));
    }
    std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.strength > b.strength; });
    if (found.size() > 2600) found.resize(2600);
    for (const Found& q : found) {
        const Picture& g = pyramid[size_t(q.octave)][size_t(q.layer)];
        const int r = int(std::lround(4.5 * q.sigma)), xi = int(std::lround(q.x)), yi = int(std::lround(q.y));
        double hist[36] = {}, even[36];
        for (int j = -r; j <= r; ++j) for (int i = -r; i <= r; ++i) {
            const int px = xi + i, py = yi + j;
            if (px < 1 || py < 1 || px >= g.w - 1 || py >= g.h - 1) continue;
            const float dx = g.at(px + 1, py) - g.at(px - 1, py), dy = g.at(px, py + 1) - g.at(px, py - 1);
            const int b = int(std::lround(std::atan2(dy, dx) * 36 / 6.283185307) + 36) % 36;
            hist[b] += std::sqrt(dx * dx + dy * dy) * std::exp(-(i * i + j * j) / (2 * 2.25 * q.sigma * q.sigma));
        }
        for (int b = 0; b < 36; ++b) even[b] = (hist[(b + 34) % 36] + hist[(b + 2) % 36]) / 16 + (hist[(b + 35) % 36] + hist[(b + 1) % 36]) / 4 + hist[b] * 3 / 8;
        const double top = *std::max_element(even, even + 36), s = std::pow(2.0, q.octave);
        for (int b = 0; b < 36; ++b) {
            const double l = even[(b + 35) % 36], c = even[b], n = even[(b + 1) % 36];
            if (c <= l || c <= n || c < 0.8 * top) continue;
            Spot spot;
            spot.x = float(q.x * s + x0); spot.y = float(q.y * s + y0);
            describe(g, q.x, q.y, q.sigma, (b + 0.5 * (l - n) / (l - 2 * c + n)) * 6.283185307 / 36, spot);
            out.push_back(spot);
        }
    }
    return out;
}

namespace {

// The eigenvector of the smallest eigenvalue of a symmetric n x n matrix (Jacobi).
void least_eigen(double* A, int n, double* v) {
    vector<double> V(size_t(n) * size_t(n), 0);
    for (int i = 0; i < n; ++i) V[size_t(i * n + i)] = 1;
    for (int sweep = 0; sweep < 30; ++sweep) {
        double off = 0, on = 0;
        for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) (i == j ? on : off) += A[i * n + j] * A[i * n + j];
        if (off <= 1e-22 * on) break;
        for (int p = 0; p < n - 1; ++p) for (int q = p + 1; q < n; ++q) {
            const double apq = A[p * n + q];
            if (std::fabs(apq) < 1e-300) continue;
            const double th = (A[q * n + q] - A[p * n + p]) / (2 * apq), t = (th >= 0 ? 1 : -1) / (std::fabs(th) + std::sqrt(th * th + 1)), c = 1 / std::sqrt(t * t + 1), s = t * c;
            for (int k = 0; k < n; ++k) { const double x = A[k * n + p], y = A[k * n + q]; A[k * n + p] = c * x - s * y; A[k * n + q] = s * x + c * y; }
            for (int k = 0; k < n; ++k) { const double x = A[p * n + k], y = A[q * n + k]; A[p * n + k] = c * x - s * y; A[q * n + k] = s * x + c * y; }
            for (int k = 0; k < n; ++k) { const double x = V[size_t(k * n + p)], y = V[size_t(k * n + q)]; V[size_t(k * n + p)] = c * x - s * y; V[size_t(k * n + q)] = s * x + c * y; }
        }
    }
    int best = 0;
    for (int i = 1; i < n; ++i) if (A[i * n + i] < A[best * n + best]) best = i;
    for (int k = 0; k < n; ++k) v[k] = V[size_t(k * n + best)];
}

using Match = std::pair<int, int>;

// Which of a's spots is which of b's: each the other's best, clearly better than the next, and all of them the picture of one
// stiff thing from two sides (epipolar geometry).
// How alike two spots are: the sum of the products of their 128 numbers.
int alike(const uint8_t* p, const uint8_t* q) {
    int s = 0;
    for (int k = 0; k < 128; ++k) s += int(p[k]) * int(q[k]);
    return s;
}

#ifdef AVC_DOTS
// The same with the instruction made for it, which nearly every phone since 2018 has: four spots of b at once.
__attribute__((target("dotprod"))) void alike4(const uint8_t* p, const Spot* q, int* out) {
    uint32x4_t s[4] = {vdupq_n_u32(0), vdupq_n_u32(0), vdupq_n_u32(0), vdupq_n_u32(0)};
    for (int k = 0; k < 128; k += 16) {
        const uint8x16_t a = vld1q_u8(p + k);
        for (int i = 0; i < 4; ++i) s[i] = vdotq_u32(s[i], a, vld1q_u8(q[i].d.data() + k));
    }
    for (int i = 0; i < 4; ++i) out[i] = int(vaddvq_u32(s[i]));
}
bool has_dots() {
#if defined(__APPLE__)
    int on = 0;
    size_t size = sizeof(on);
    return sysctlbyname("hw.optional.arm.FEAT_DotProd", &on, &size, nullptr, 0) == 0 && on;
#elif defined(__linux__)
    return getauxval(AT_HWCAP) & (1ul << 20);           // HWCAP_ASIMDDP
#else
    return false;
#endif
}
#endif

// Spots of a and b that are each other's most alike, and clearly more so than the next one.
vector<Match> couples(const vector<Spot>& a, const vector<Spot>& b) {
    const size_t A = a.size(), B = b.size();
    vector<Match> m;
    if (A < 20 || B < 20) return m;
    vector<int> best_b(B, -1), top_b(B, -1), to(A), top(A), next(A), like(B);
    for (size_t i = 0; i < A; ++i) {
        int t0 = -1, t1 = -1, at = -1;
        const uint8_t* p = a[i].d.data();
        size_t done = 0;
#ifdef AVC_DOTS
        static const bool dots = has_dots();
        if (dots) for (; done + 4 <= B; done += 4) alike4(p, &b[done], &like[done]);
#endif
        for (; done < B; ++done) like[done] = alike(p, b[done].d.data());
        for (size_t j = 0; j < B; ++j) {
            const int s = like[j];
            if (s > t0) { t1 = t0; t0 = s; at = int(j); } else if (s > t1) t1 = s;
            if (s > top_b[j]) { top_b[j] = s; best_b[j] = int(i); }
        }
        to[i] = at; top[i] = t0; next[i] = t1;
    }
    for (size_t i = 0; i < A; ++i) {
        if (best_b[size_t(to[i])] != int(i)) continue;
        const double c0 = std::acos(std::min(top[i] / 262144.0, 1.0)), c1 = std::acos(std::min(next[i] / 262144.0, 1.0));
        if (c0 < 0.85 * c1) m.push_back({int(i), to[i]});
    }
    return m;
}

vector<Match> match(const vector<Spot>& a, const vector<Spot>& b, double f, double cx, double cy, unsigned seed) {
    const vector<Match> m = couples(a, b);
    if (m.size() < 12) return {};
    std::mt19937 rng(seed);
    const size_t n = m.size();
    vector<std::array<double, 4>> u(n);
    for (size_t k = 0; k < n; ++k) { const Spot &p = a[size_t(m[k].first)], &q = b[size_t(m[k].second)]; u[k] = {(p.x - cx) / f, (p.y - cy) / f, (q.x - cx) / f, (q.y - cy) / f}; }
    const double limit = (2.0 / f) * (2.0 / f);
    vector<char> keep, now(n);
    size_t most = 0;
    int rounds = 400;
    for (int r = 0; r < rounds; ++r) {
        double M[81] = {}, E[9];
        std::set<size_t> chosen;
        while (chosen.size() < 8) chosen.insert(rng() % n);
        for (size_t k : chosen) {
            const auto& q = u[k];
            const double row[9] = {q[2] * q[0], q[2] * q[1], q[2], q[3] * q[0], q[3] * q[1], q[3], q[0], q[1], 1};
            for (int i = 0; i < 9; ++i) for (int j = 0; j < 9; ++j) M[9 * i + j] += row[i] * row[j];
        }
        least_eigen(M, 9, E);
        size_t good = 0;
        for (size_t k = 0; k < n; ++k) {
            const auto& q = u[k];
            const double l0 = E[0] * q[0] + E[1] * q[1] + E[2], l1 = E[3] * q[0] + E[4] * q[1] + E[5], l2 = E[6] * q[0] + E[7] * q[1] + E[8], r0 = E[0] * q[2] + E[3] * q[3] + E[6], r1 = E[1] * q[2] + E[4] * q[3] + E[7];
            const double e = q[2] * l0 + q[3] * l1 + l2;
            now[k] = e * e / std::max(l0 * l0 + l1 * l1 + r0 * r0 + r1 * r1, 1e-18) < limit;
            good += size_t(now[k]);
        }
        if (good > most) {
            most = good; keep = now;
            const double share = double(good) / double(n);
            rounds = std::min(rounds, int(std::ceil(std::log(0.001) / std::log(std::max(1 - std::pow(share, 8), 1e-9)))) + r / 2 + 20);
        }
    }
    // (Up to 15 spots of two pictures that share nothing lie by chance as those of one thing would; such matches tied right tracks to wrong ones.)
    if (most < 18) return {};
    vector<Match> out;
    for (size_t k = 0; k < n; ++k) if (keep[k]) out.push_back(m[k]);
    return out;
}

void turn_by(Camera& c, const double* d) {              // a small turn and shift, in the camera's own axes
    const double a = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    double Q[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (a > 1e-12) {
        const double x = d[0] / a, y = d[1] / a, z = d[2] / a, s = std::sin(a), k = 1 - std::cos(a), e = std::cos(a);
        const double q[9] = {e + x * x * k, x * y * k - z * s, x * z * k + y * s, y * x * k + z * s, e + y * y * k, y * z * k - x * s, z * x * k - y * s, z * y * k + x * s, e + z * z * k};
        std::copy(q, q + 9, Q);
    }
    double R[9];
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) { R[3 * i + j] = 0; for (int k = 0; k < 3; ++k) R[3 * i + j] += Q[3 * i + k] * c.R[3 * k + j]; }
    std::copy(R, R + 9, c.R);                           // (the shift is not turned: the turn is about the camera's place of the head's origin)
    for (int i = 0; i < 3; ++i) c.t[i] += d[3 + i];
}

bool solve_dense(vector<double>& A, vector<double>& b, int n) {     // Cholesky, in place
    for (int j = 0; j < n; ++j) {
        double d = A[size_t(j) * size_t(n) + size_t(j)];
        for (int k = 0; k < j; ++k) d -= A[size_t(j) * size_t(n) + size_t(k)] * A[size_t(j) * size_t(n) + size_t(k)];
        if (!(d > 1e-18)) return false;
        d = std::sqrt(d);
        A[size_t(j) * size_t(n) + size_t(j)] = d;
        for (int i = j + 1; i < n; ++i) {
            double s = A[size_t(i) * size_t(n) + size_t(j)];
            const double *p = &A[size_t(i) * size_t(n)], *q = &A[size_t(j) * size_t(n)];
            for (int k = 0; k < j; ++k) s -= p[k] * q[k];
            A[size_t(i) * size_t(n) + size_t(j)] = s / d;
        }
    }
    for (int i = 0; i < n; ++i) { double s = b[size_t(i)]; for (int k = 0; k < i; ++k) s -= A[size_t(i) * size_t(n) + size_t(k)] * b[size_t(k)]; b[size_t(i)] = s / A[size_t(i) * size_t(n) + size_t(i)]; }
    for (int i = n - 1; i >= 0; --i) { double s = b[size_t(i)]; for (int k = i + 1; k < n; ++k) s -= A[size_t(k) * size_t(n) + size_t(i)] * b[size_t(k)]; b[size_t(i)] = s / A[size_t(i) * size_t(n) + size_t(i)]; }
    return true;
}

struct Seen { int track, frame; double u, v; };          // on the plane one in front of the camera

struct Web {
    const double f;
    vector<Seen> seen;
    vector<vector<int>> of_track, of_frame;
    vector<V3> at;
    vector<char> known;
    vector<Camera>& cams;
    vector<char>& placed;

    // One sighting's error and its slopes against the camera's turn and shift, and the point.
    bool slope(const Camera& c, V3 p, const Seen& s, double* e, double (*C)[6], double (*X)[3]) const {
        const V3 r = {c.R[0] * p.x + c.R[1] * p.y + c.R[2] * p.z, c.R[3] * p.x + c.R[4] * p.y + c.R[5] * p.z, c.R[6] * p.x + c.R[7] * p.y + c.R[8] * p.z};
        const double x = r.x + c.t[0], y = r.y + c.t[1], z = r.z + c.t[2];
        if (z < 0.02) return false;
        e[0] = f * (x / z - s.u); e[1] = f * (y / z - s.v);
        const double J[2][3] = {{f / z, 0, -f * x / (z * z)}, {0, f / z, -f * y / (z * z)}};
        if (C) for (int i = 0; i < 2; ++i) {
            C[i][0] = J[i][2] * r.y - J[i][1] * r.z; C[i][1] = J[i][0] * r.z - J[i][2] * r.x; C[i][2] = J[i][1] * r.x - J[i][0] * r.y;
            for (int j = 0; j < 3; ++j) C[i][3 + j] = J[i][j];
        }
        if (X) for (int i = 0; i < 2; ++i) for (int j = 0; j < 3; ++j) X[i][j] = J[i][0] * c.R[j] + J[i][1] * c.R[3 + j] + J[i][2] * c.R[6 + j];
        return true;
    }

    void triangulate(int t) {
        double A[16] = {}, v[4];
        vector<int> who;
        for (int k : of_track[size_t(t)]) if (placed[size_t(seen[size_t(k)].frame)]) who.push_back(k);
        if (who.size() < 2) return;
        for (int k : who) {
            const Seen& s = seen[size_t(k)];
            const Camera& c = cams[size_t(s.frame)];
            for (int r = 0; r < 2; ++r) {
                const double q = r ? s.v : s.u, row[4] = {q * c.R[6] - c.R[3 * r], q * c.R[7] - c.R[3 * r + 1], q * c.R[8] - c.R[3 * r + 2], q * c.t[2] - c.t[r]};
                for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) A[4 * i + j] += row[i] * row[j];
            }
        }
        least_eigen(A, 4, v);
        if (std::fabs(v[3]) < 1e-12) return;
        const V3 p = {v[0] / v[3], v[1] / v[3], v[2] / v[3]};
        double apart = 1;
        for (size_t i = 0; i < who.size(); ++i) for (size_t j = 0; j < i; ++j)
            apart = std::min(apart, dot(unit(p - cams[size_t(seen[size_t(who[i])].frame)].eye()), unit(p - cams[size_t(seen[size_t(who[j])].frame)].eye())));
        if (apart > std::cos(2.0 / 57.29578)) return;
        vector<double> e;
        for (int k : who) { double q[2]; e.push_back(slope(cams[size_t(seen[size_t(k)].frame)], p, seen[size_t(k)], q, nullptr, nullptr) ? std::hypot(q[0], q[1]) : 99); }
        if (middle_of(e) < 3) { at[size_t(t)] = p; known[size_t(t)] = 1; }
    }

    // A camera for a frame from the known points it sees, begun from another frame's.
    bool resect(int a, Camera begin, std::mt19937& rng) {
        vector<int> ks;
        for (int k : of_frame[size_t(a)]) if (known[size_t(seen[size_t(k)].track)]) ks.push_back(k);
        if (ks.size() < 14) return false;
        auto improve = [&](Camera& c, const vector<int>& use, int rounds, double soft) {
            for (int r = 0; r < rounds; ++r) {
                vector<double> A(36, 0), b(6, 0);
                for (int k : use) {
                    double e[2], C[2][6];
                    if (!slope(c, at[size_t(seen[size_t(k)].track)], seen[size_t(k)], e, C, nullptr)) continue;
                    const double w = 1 / (1 + (e[0] * e[0] + e[1] * e[1]) / (soft * soft));
                    for (int i = 0; i < 2; ++i) for (int x = 0; x < 6; ++x) { b[size_t(x)] -= w * C[i][x] * e[i]; for (int y = 0; y < 6; ++y) A[size_t(6 * x + y)] += w * C[i][x] * C[i][y]; }
                }
                for (int x = 0; x < 6; ++x) A[size_t(7 * x)] = A[size_t(7 * x)] * 1.001 + 1e-9;
                if (!solve_dense(A, b, 6)) return false;
                const double turn = std::sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
                if (turn > 0.4) for (double& q : b) q *= 0.4 / turn;
                turn_by(c, b.data());
                if (turn < 1e-7) break;
            }
            return true;
        };
        auto near = [&](const Camera& c, double limit) {
            vector<int> in;
            for (int k : ks) { double e[2]; if (slope(c, at[size_t(seen[size_t(k)].track)], seen[size_t(k)], e, nullptr, nullptr) && std::hypot(e[0], e[1]) < limit) in.push_back(k); }
            return in;
        };
        Camera best = begin;
        size_t most = 0;
        for (int r = 0; r < 160; ++r) {
            vector<int> five;
            for (int i = 0; i < 5; ++i) five.push_back(ks[rng() % ks.size()]);
            Camera c = begin;
            if (!improve(c, five, 9, 1e6)) continue;
            const size_t good = near(c, 4).size();
            if (good > most) { most = good; best = c; }
            if (most > 0.8 * double(ks.size()) && r > 20) break;
        }
        if (most < 14 || double(most) < 0.35 * double(ks.size())) return false;
        if (!improve(best, near(best, 5), 12, 1.5)) return false;
        if (near(best, 4).size() < 14) return false;
        cams[size_t(a)] = best;
        placed[size_t(a)] = 1;
        return true;
    }

    // Cameras in `free` and all the points together (Gauss-Newton, the points taken out first). Returns the median error, pixels.
    double settle(const vector<int>& free, int rounds, int threads) {
        const int n = 6 * int(free.size());
        vector<int> slot(cams.size(), -1);
        for (size_t i = 0; i < free.size(); ++i) slot[size_t(free[i])] = int(i);
        vector<int> tracks;
        for (size_t t = 0; t < at.size(); ++t) if (known[t]) tracks.push_back(int(t));
        auto cost = [&](const vector<Camera>& cs, const vector<V3>& ps, vector<double>* errors) {
            double sum = 0;
            for (int t : tracks) for (int k : of_track[size_t(t)]) {
                const Seen& s = seen[size_t(k)];
                if (!placed[size_t(s.frame)]) continue;
                double e[2];
                const double q = slope(cs[size_t(s.frame)], ps[size_t(t)], s, e, nullptr, nullptr) ? e[0] * e[0] + e[1] * e[1] : 1e4;
                sum += std::log1p(q / 2.25);
                if (errors) errors->push_back(std::sqrt(q));
            }
            return sum;
        };
        double damp = 1e-3, last = cost(cams, at, nullptr);
        for (int round = 0; round < rounds; ++round) {
            const int lanes = std::max(1, std::min(threads, 8));
            vector<vector<double>> As(size_t(lanes), vector<double>(size_t(n) * size_t(n), 0.0)), bs(size_t(lanes), vector<double>(size_t(n), 0.0));
            struct Back { double Hi[9], g[3]; vector<std::pair<int, std::array<double, 18>>> W; };
            vector<Back> back(tracks.size());
            vector<std::thread> pool;
            for (int lane = 0; lane < lanes; ++lane) pool.emplace_back([&, lane] {
                auto &A = As[size_t(lane)], &b = bs[size_t(lane)];
                for (size_t q = size_t(lane); q < tracks.size(); q += size_t(lanes)) {
                    Back& o = back[q];
                    double H[9] = {};
                    std::fill(o.g, o.g + 3, 0.0);
                    for (int k : of_track[size_t(tracks[q])]) {
                        const Seen& s = seen[size_t(k)];
                        if (!placed[size_t(s.frame)]) continue;
                        double e[2], C[2][6], X[2][3];
                        if (!slope(cams[size_t(s.frame)], at[size_t(tracks[q])], s, e, C, X)) continue;
                        const double w = 1 / (1 + (e[0] * e[0] + e[1] * e[1]) / 2.25);
                        for (int i = 0; i < 2; ++i) for (int x = 0; x < 3; ++x) { o.g[x] -= w * X[i][x] * e[i]; for (int y = 0; y < 3; ++y) H[3 * x + y] += w * X[i][x] * X[i][y]; }
                        const int a = slot[size_t(s.frame)];
                        if (a < 0) continue;
                        std::array<double, 18> W = {};
                        for (int i = 0; i < 2; ++i) for (int x = 0; x < 6; ++x) {
                            b[size_t(6 * a + x)] -= w * C[i][x] * e[i];
                            for (int y = 0; y < 6; ++y) A[size_t(6 * a + x) * size_t(n) + size_t(6 * a + y)] += w * C[i][x] * C[i][y];
                            for (int y = 0; y < 3; ++y) W[size_t(3 * x + y)] += w * C[i][x] * X[i][y];
                        }
                        o.W.push_back({a, W});
                    }
                    const double lift = damp * (H[0] + H[4] + H[8]) / 3 + 1e-6;
                    for (int x = 0; x < 3; ++x) H[4 * x] += lift;
                    const double det = H[0] * (H[4] * H[8] - H[5] * H[7]) - H[1] * (H[3] * H[8] - H[5] * H[6]) + H[2] * (H[3] * H[7] - H[4] * H[6]);
                    double* v = o.Hi;
                    v[0] = (H[4] * H[8] - H[5] * H[7]) / det; v[1] = (H[2] * H[7] - H[1] * H[8]) / det; v[2] = (H[1] * H[5] - H[2] * H[4]) / det;
                    v[3] = v[1]; v[4] = (H[0] * H[8] - H[2] * H[6]) / det; v[5] = (H[2] * H[3] - H[0] * H[5]) / det;
                    v[6] = v[2]; v[7] = v[5]; v[8] = (H[0] * H[4] - H[1] * H[3]) / det;
                    for (auto& [a, W] : o.W) for (int x = 0; x < 6; ++x) {
                        double y3[3];
                        for (int y = 0; y < 3; ++y) y3[y] = W[size_t(3 * x)] * v[y] + W[size_t(3 * x + 1)] * v[3 + y] + W[size_t(3 * x + 2)] * v[6 + y];
                        b[size_t(6 * a + x)] -= y3[0] * o.g[0] + y3[1] * o.g[1] + y3[2] * o.g[2];
                        for (auto& [c, U] : o.W) for (int z = 0; z < 6; ++z) A[size_t(6 * a + x) * size_t(n) + size_t(6 * c + z)] -= y3[0] * U[size_t(3 * z)] + y3[1] * U[size_t(3 * z + 1)] + y3[2] * U[size_t(3 * z + 2)];
                    }
                }
            });
            for (auto& t : pool) t.join();
            for (int lane = 1; lane < lanes; ++lane) { for (size_t i = 0; i < As[0].size(); ++i) As[0][i] += As[size_t(lane)][i]; for (size_t i = 0; i < bs[0].size(); ++i) bs[0][i] += bs[size_t(lane)][i]; }
            auto &A = As[0], &b = bs[0];
            for (int i = 0; i < n; ++i) A[size_t(i) * size_t(n) + size_t(i)] += damp * std::fabs(A[size_t(i) * size_t(n) + size_t(i)]) + 1e-6;
            if (!solve_dense(A, b, n)) { damp *= 10; if (damp > 1e3) break; continue; }
            vector<Camera> cs = cams;
            vector<V3> ps = at;
            for (size_t i = 0; i < free.size(); ++i) turn_by(cs[size_t(free[i])], &b[6 * i]);
            for (size_t q = 0; q < tracks.size(); ++q) {
                const Back& o = back[q];
                double g[3] = {o.g[0], o.g[1], o.g[2]};
                for (auto& [a, W] : o.W) for (int y = 0; y < 3; ++y) for (int x = 0; x < 6; ++x) g[y] -= W[size_t(3 * x + y)] * b[size_t(6 * a + x)];
                ps[size_t(tracks[q])] = ps[size_t(tracks[q])] + V3{o.Hi[0] * g[0] + o.Hi[1] * g[1] + o.Hi[2] * g[2], o.Hi[3] * g[0] + o.Hi[4] * g[1] + o.Hi[5] * g[2], o.Hi[6] * g[0] + o.Hi[7] * g[1] + o.Hi[8] * g[2]};
            }
            const double now_ = cost(cs, ps, nullptr);
            if (now_ < last) {
                const bool done = last - now_ < 1e-4 * last;
                cams = cs; at = ps; last = now_; damp = std::max(damp * 0.3, 1e-7);
                if (done) break;
            } else { damp *= 8; if (damp > 1e3) break; }
        }
        vector<double> errors;
        cost(cams, at, &errors);
        for (int t : tracks) for (int k : of_track[size_t(t)]) {
            const Seen& s = seen[size_t(k)];
            double e[2];
            if (placed[size_t(s.frame)] && slope(cams[size_t(s.frame)], at[size_t(t)], s, e, nullptr, nullptr) && std::hypot(e[0], e[1]) > 6) known[size_t(t)] = 0;
        }
        return middle_of(errors);
    }
};

// A small rigid turn about the middle of the head, and a shift: x -> turn(x - middle) + middle + shift.
struct Bend {
    V3 w, shift;                                        // axis times angle; metres
    static V3 middle() { return {0, 0.04, 0.05}; }
    Bend part(double s) const { return {w * s, shift * s}; }
    Camera after(const Camera& c) const {               // the camera that sees at x what c saw at the bent place
        const double a = length(w), x = a > 1e-12 ? w.x / a : 0, y = a > 1e-12 ? w.y / a : 0, z = a > 1e-12 ? w.z / a : 1, s = std::sin(a), k = 1 - std::cos(a), e = std::cos(a);
        const double Q[9] = {e + x * x * k, x * y * k - z * s, x * z * k + y * s, y * x * k + z * s, e + y * y * k, y * z * k - x * s, z * x * k - y * s, z * y * k + x * s, e + z * z * k};
        Camera o;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) { o.R[3 * i + j] = 0; for (int q = 0; q < 3; ++q) o.R[3 * i + j] += c.R[3 * i + q] * Q[3 * q + j]; }
        const V3 m = middle(), to = c.to(m + shift);
        for (int i = 0; i < 3; ++i) o.t[i] = (i == 0 ? to.x : i == 1 ? to.y : to.z) - (o.R[3 * i] * m.x + o.R[3 * i + 1] * m.y + o.R[3 * i + 2] * m.z);
        return o;
    }
};

// Going round the back of the head every step adds its error. On dark, smooth hair they all lean one way: what is followed there is partly the
// lamps' gleam, which goes along with the camera, and one round came out forty degrees short: the last frames, which see the
// other cheek, lay behind the ear. So the end is held against the frames that saw that side with the face in them, at the video's
// beginning; when a good number of points agree on a turn that brings them together, it is shared out over the whole round.
// Returns that turn in degrees, 0 when nothing was done.
double close_round(const avc_maker& m, const vector<int>& order, const vector<vector<Spot>>& spots, double f, double cx, double cy, vector<Camera>& cams, const vector<char>& placed, int threads, vector<int>& round) {
    const V3 middle = Bend::middle();
    const auto azimuth = [&](int k) { const V3 e = cams[size_t(k)].eye() - middle; return std::atan2(e.x, -e.y); };
    size_t from = order.size();
    while (from > 0 && !(m.frames[size_t(order[from - 1])].face && placed[size_t(order[from - 1])])) --from;
    if (from == 0) return 0;
    round.clear();
    vector<double> gone;
    double angle = azimuth(order[from - 1]), sum = 0;
    for (size_t i = from; i < order.size(); ++i) if (placed[size_t(order[i])]) {
        const double a = azimuth(order[i]);
        sum += std::remainder(a - angle, 6.283185307);
        angle = a;
        round.push_back(order[i]); gone.push_back(std::fabs(sum));
    }
    if (round.size() < 20 || std::fabs(sum) < 100 / 57.29578) return 0;
    vector<int> ends, sides;
    for (size_t i = 0; i < round.size(); ++i) if (gone[i] > gone.back() - 20 / 57.29578 && gone[i] > 0.8 * gone.back()) ends.push_back(round[i]);
    for (size_t i = 0; i < from; ++i) if (m.frames[size_t(order[i])].face && placed[size_t(order[i])] && std::fabs(azimuth(order[i])) > 35 / 57.29578 && azimuth(order[i]) * sum < 0) sides.push_back(order[i]);
    const auto few = [](vector<int>& of, size_t most) { if (of.size() <= most) return; vector<int> o; for (size_t i = 0; i < most; ++i) o.push_back(of[i * (of.size() - 1) / (most - 1)]); of = o; };
    few(ends, 6); few(sides, 8);
    vector<std::pair<int, int>> pairs;
    for (int a : sides) for (int b : ends) pairs.push_back({a, b});
    vector<vector<Match>> found(pairs.size());
    side_by_side(int(pairs.size()), threads, [&](int a, int b) { for (int i = a; i < b; ++i) found[size_t(i)] = match(spots[size_t(pairs[size_t(i)].first)], spots[size_t(pairs[size_t(i)].second)], f, cx, cy, unsigned(i) * 104729u + 5u); });
    struct Both { int a, b; V3 p, q; };
    vector<Both> both;
    for (size_t k = 0; k < pairs.size(); ++k) for (auto& [i, j] : found[k]) {
        const Spot &p = spots[size_t(pairs[k].first)][size_t(i)], &q = spots[size_t(pairs[k].second)][size_t(j)];
        both.push_back({pairs[k].first, pairs[k].second, {(p.x - cx) / f, (p.y - cy) / f, 1}, {(q.x - cx) / f, (q.y - cy) / f, 1}});
    }
    if (both.size() < 40) return 0;
    // How far, in pixels, each pair of spots is from being one place on the head.
    const auto off = [&](const Bend& bend, const Both& o, const std::map<int, Camera>& turned) {
        (void)bend;
        const Camera &A = cams[size_t(o.a)], &B = turned.at(o.b);
        const auto ray = [](const Camera& c, V3 d) { return unit(V3{c.R[0] * d.x + c.R[3] * d.y + c.R[6] * d.z, c.R[1] * d.x + c.R[4] * d.y + c.R[7] * d.z, c.R[2] * d.x + c.R[5] * d.y + c.R[8] * d.z}); };
        const V3 ea = A.eye(), eb = B.eye(), da = ray(A, o.p), db = ray(B, o.q), g = eb - ea;
        const double c = dot(da, db), den = std::max(1 - c * c, 1e-6), ta = (dot(g, da) - c * dot(g, db)) / den, tb = (c * dot(g, da) - dot(g, db)) / den;
        const V3 pa = ea + da * ta, pb = eb + db * tb;
        if (ta < 0.1 || tb < 0.1 || length((pa + pb) * 0.5 - middle) > 0.22) return 40.0;
        return length(pa - pb) / (0.5 * (ta + tb)) * f * 0.5;
    };
    const auto cost = [&](const Bend& bend, int* good) {
        std::map<int, Camera> turned;
        for (int b : ends) turned[b] = bend.after(cams[size_t(b)]);
        double s = 0;
        int n = 0;
        for (const Both& o : both) { const double d = off(bend, o, turned); s += std::log1p(d * d / 9); n += d < 4; }
        if (good) *good = n;
        return s;
    };
    int before = 0, after = 0;
    Bend best{{0, 0, 0}, {0, 0, 0}};
    double least = cost(best, &before);
    // From many turns: seen from one side a turn and a shift look much alike, and a search from the best turn alone stuck halfway.
    vector<std::pair<double, Bend>> tries(33);
    side_by_side(int(tries.size()), threads, [&](int from_, int to_) {
        for (int n = from_; n < to_; ++n) {
            Bend b{{0, 0, (4 * n - 64) / 57.29578}, {0, 0, 0}};
            double c = cost(b, nullptr), step = 2 / 57.29578, move = 0.008;
            for (int go = 0; go < 120 && step > 0.001; ++go) {
                bool better = false;
                for (int k = 0; k < 12; ++k) {
                    Bend q = b;
                    double* at[6] = {&q.w.x, &q.w.y, &q.w.z, &q.shift.x, &q.shift.y, &q.shift.z};
                    *at[k / 2] += (k % 2 ? 1 : -1) * (k < 6 ? step : move);
                    const double now_ = cost(q, nullptr);
                    if (now_ < c) { c = now_; b = q; better = true; }
                }
                if (!better) { step /= 2; move /= 2; }
            }
            // (Of alike fits the one that moves the cameras least.)
            tries[size_t(n)] = {c * (1 + 0.5 * length(b.w) + 1.5 * length(b.shift)), b};
        }
    });
    int slight = before;                                // what is reached without moving much: when that does as well there is nothing to mend
    for (auto& [c, b] : tries) {
        if (c < least) { least = c; best = b; }
        if (length(b.w) * 57.29578 < 8 && length(b.shift) < 0.04) { int n = 0; cost(b, &n); slight = std::max(slight, n); }
    }
    cost(best, &after);
    const double turned = best.w.z * 57.29578;
    if (after < 40 || after < 1.4 * slight || std::fabs(turned) < 6 || length(best.w - V3{0, 0, best.w.z}) * 57.29578 > 20 || length(best.shift) > 0.10) return 0;
    for (size_t i = 0; i < round.size(); ++i) cams[size_t(round[i])] = best.part(std::min(gone[i] / gone.back(), 1.0)).after(cams[size_t(round[i])]);
    return turned;
}

// The middle of the head's outline, in pixels across the whole picture, from the rows of its upper part that hold its whole width; -1: too few.
double outline_middle(const avc_maker& m, int k) {
    const vector<unsigned char>& mask = m.frames[size_t(k)].mask;
    if (mask.empty()) return -1;                        // (of the frames in between only the points of detail are kept)
    const int w = m.hw, h = m.hh;
    int top = -1, wide = 0, rows = 0;
    double x = 0;
    for (int v = 0; v < h && (top < 0 || v < top + 0.8 * wide); ++v) {
        int left = -1, right = -1;
        for (int u = 0; u < w; ++u) if (mask[size_t(v) * size_t(w) + size_t(u)] >= 128) { if (left < 0) left = u; right = u; }
        if (right - left < w / 20) continue;
        if (top < 0) top = v;
        wide = std::max(wide, right - left);
        if (left < 3 || right > w - 4 || v < top + 0.2 * wide) continue;
        x += (left + right) / 2.0; ++rows;
    }
    return rows < h / 16 ? -1 : 2 * (x / rows) + 0.5;
}

// The upright line whose picture stays in the middle of the head's outline in all these frames.
V3 upright(const avc_maker& m, double f, double cx, const vector<Camera>& cams, const vector<int>& frames) {
    const V3 middle = Bend::middle();
    vector<double> A(9, 0), at(3, 0);
    int lines = 0;
    for (int k : frames) {
        const double x = outline_middle(m, k);
        if (x < 0) continue;
        const Camera& c = cams[size_t(k)];
        const double d = (x - cx) / f, g[3] = {c.R[0] - d * c.R[6], c.R[1] - d * c.R[7], c.R[2] - d * c.R[8]}, to = d * c.t[2] - c.t[0];
        for (size_t q = 0; q < 3; ++q) { for (size_t r = 0; r < 3; ++r) A[3 * q + r] += g[q] * g[r]; at[q] += g[q] * to; }
        ++lines;
    }
    if (lines < 6) return middle;
    const double held[3] = {0.05, 0.05, 1000}, there[3] = {middle.x, middle.y, middle.z};
    for (size_t q = 0; q < 3; ++q) { A[4 * q] += held[q]; at[q] += held[q] * there[q]; }
    if (!solve_dense(A, at, 3) || length(V3{at[0], at[1], at[2]} - middle) > 0.08) return middle;
    return {at[0], at[1], at[2]};
}

// A round that was mended by turning its frames is right in where they look from, not to the millimetre in where the head is in them: shared out
// evenly the shift left the frames between its ends beside the head. A head is about as wide to the left of its middle as to the right from
// wherever it is seen: every frame is moved sideways until the line the face's frames have there stands in the middle of its outline.
void centre_round(const avc_maker& m, double f, double cx, vector<Camera>& cams, const vector<char>& placed, const vector<int>& round) {
    vector<int> faces;
    for (size_t k = 0; k < cams.size(); ++k) if (m.frames[k].face && placed[k]) { const V3 e = cams[k].eye() - Bend::middle(); if (e.z < 0.45 * length(e) && e.z > -0.35 * length(e)) faces.push_back(int(k)); }
    const V3 axis = upright(m, f, cx, cams, faces);
    vector<std::pair<double, double>> off;              // when, and by how much, metres
    for (int k : round) {
        const double x = outline_middle(m, k);
        if (x < 0) continue;
        const V3 q = cams[size_t(k)].to(axis);
        off.push_back({m.frames[size_t(k)].seconds, (x - cx) / f * q.z - q.x});
    }
    if (off.size() < 6) return;
    for (int k : round) {
        double sum = 0, weight = 1e-9;
        for (auto& [t, d] : off) { const double a = (t - m.frames[size_t(k)].seconds) / 0.7, g = std::exp(-0.5 * a * a) + 1e-6; sum += g * d; weight += g; }
        cams[size_t(k)].t[0] += std::clamp(sum / weight, -0.03, 0.03);
    }
}

// The same lean hidden in the round's middle. Both ends of the round are held by frames that show the face, and what the steps fall short of
// has to come up somewhere: where the chain is thinnest, at a moment the frames beside each other share next to nothing, the camera leapt
// by thirty degrees in a fifth of a second, and all behind it lay beside its place (the hair torn behind the ear). A hand walks round a head
// evenly: a step several times as quick as those before and after it is cut to their pace, and what it had too much given back
// to all the others by their length. Returns the degrees taken out, 0 when there was no such step.
double mend_leap(const avc_maker& m, const vector<int>& order, double f, double cx, vector<Camera>& cams, const vector<char>& placed) {
    const V3 middle = Bend::middle();
    const double DEGREE = 57.29578;
    const auto azimuth = [&](int k) { const V3 e = cams[size_t(k)].eye() - middle; return std::atan2(e.x, -e.y) * DEGREE; };
    vector<int> run, round;
    double widest = 100;                                // (less is no walk round the head)
    const auto end = [&] {
        double sum = 0;
        for (size_t i = 1; i < run.size(); ++i) sum += std::remainder(azimuth(run[i]) - azimuth(run[i - 1]), 360.0);
        if (run.size() >= 20 && std::fabs(sum) > widest) { widest = std::fabs(sum); round = run; }
        run.clear();
    };
    for (int k : order) {
        if (!placed[size_t(k)]) continue;
        if (m.frames[size_t(k)].face) { end(); continue; }
        if (!run.empty() && m.frames[size_t(k)].seconds - m.frames[size_t(run.back())].seconds > 2) end();
        run.push_back(k);
    }
    end();
    if (round.empty()) return 0;
    const size_t n = round.size();
    vector<double> step(n, 0), time(n, 0), way(n, 0);   // from the frame before
    double sum = 0;
    for (size_t i = 1; i < n; ++i) { step[i] = std::remainder(azimuth(round[i]) - azimuth(round[i - 1]), 360.0); time[i] = std::max(m.frames[size_t(round[i])].seconds - m.frames[size_t(round[i - 1])].seconds, 0.02); sum += step[i]; }
    const double sense = sum < 0 ? -1 : 1;
    size_t at = 0;
    double extra = 0;
    for (size_t i = 4; i + 4 < n; ++i) {
        const auto pace = [&](size_t from, size_t to) { double s = 0, t = 0; for (size_t j = from; j < to; ++j) { s += step[j] * sense; t += time[j]; } return s / t; };
        size_t a = i, b = i + 1;                        // the second and a half before it and after it
        for (double t = 0; a > 1 && t < 1.5; --a) t += time[a - 1];
        for (double t = 0; b < n && t < 1.5; ++b) t += time[b];
        const double usual = std::max({pace(a, i), pace(i + 1, b), 5.0}), over = step[i] * sense - usual * time[i];
        if (step[i] * sense > 3 * usual * time[i] && over > extra) { extra = over; at = i; }
    }
    if (extra < 10 || extra > 0.35 * (std::fabs(sum) - extra)) return 0;
    double all = 0;
    for (size_t i = 1; i < n; ++i) { if (i != at) all += std::max(step[i] * sense, 0.0); way[i] = all; }
    const V3 axis = upright(m, f, cx, cams, round);      // they turn about the head as they show it
    for (size_t i = 0; i < n; ++i) {
        const double a = -sense * (extra * way[i] / all - (i >= at ? extra : 0)) / DEGREE, s = std::sin(a), e = std::cos(a);
        Camera& c = cams[size_t(round[i])];
        const V3 to = c.to(axis);
        for (int r = 0; r < 3; ++r) { const double x = c.R[3 * r], y = c.R[3 * r + 1]; c.R[3 * r] = x * e + y * s; c.R[3 * r + 1] = -x * s + y * e; }
        const V3 now = {c.R[0] * axis.x + c.R[1] * axis.y + c.R[2] * axis.z, c.R[3] * axis.x + c.R[4] * axis.y + c.R[5] * axis.z, c.R[6] * axis.x + c.R[7] * axis.y + c.R[8] * axis.z};
        c.t[0] = to.x - now.x; c.t[1] = to.y - now.y; c.t[2] = to.z - now.z;
    }
    return extra;
}

} // namespace

int track_frames(const avc_maker& m, double f, double cx, double cy, vector<Camera>& cams, vector<char>& placed, int threads, double& error) {
    const int n = int(m.frames.size());
    error = 0;
    vector<int> order(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) order[size_t(i)] = i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return m.frames[size_t(a)].seconds < m.frames[size_t(b)].seconds; });
    vector<vector<Spot>> spots(static_cast<size_t>(n));
    side_by_side(n, threads, [&](int a, int b) { for (int i = a; i < b; ++i) spots[size_t(i)] = m.frames[size_t(i)].link ? m.frames[size_t(i)].spots : find_spots(m.frames[size_t(i)], m.width, m.height); });
    vector<std::pair<int, int>> pairs;
    {
        // Frames near each other in the video; the links among them only to their next ones.
        std::set<std::pair<int, int>> found;
        vector<int> kept;
        for (int k : order) if (!m.frames[size_t(k)].link) kept.push_back(k);
        const auto add = [&](const vector<int>& of, std::initializer_list<int> steps, bool links) {
            for (size_t i = 0; i < of.size(); ++i) for (int step : steps) if (i + size_t(step) < of.size()) {
                const int a = of[i], b = of[i + size_t(step)];
                if ((!links || m.frames[size_t(a)].link || m.frames[size_t(b)].link) && found.insert({a, b}).second) pairs.push_back({a, b});
            }
        };
        add(kept, {1, 2, 3, 5, 8, 12}, false);
        if (kept.size() < order.size()) add(order, {1, 2, 3, 4}, true);
        // The side of the head is seen more than once: when it is turned, and when the camera goes round it. Its frames are held against
        // each other over the whole video, so that a chain broken by a quick movement is taken up again, and one that comes round closes.
        vector<int> aside;
        for (int k : kept) {
            if (!m.frames[size_t(k)].face) { aside.push_back(k); continue; }
            const V3 e = cams[size_t(k)].eye();
            if (placed[size_t(k)] && std::fabs(std::atan2(e.x, -e.y)) > 40 / 57.29578) aside.push_back(k);
        }
        for (size_t i = 0; i < aside.size(); ++i) for (size_t j = i + 1; j < aside.size(); ++j) {
            const Frame &a = m.frames[size_t(aside[i])], &b = m.frames[size_t(aside[j])];
            if ((a.face && b.face) || b.seconds - a.seconds < 4) continue;
            if (found.insert({aside[i], aside[j]}).second) pairs.push_back({aside[i], aside[j]});
        }
    }
    vector<vector<Match>> matches(pairs.size());
    side_by_side(int(pairs.size()), threads, [&](int a, int b) { for (int i = a; i < b; ++i) matches[size_t(i)] = match(spots[size_t(pairs[size_t(i)].first)], spots[size_t(pairs[size_t(i)].second)], f, cx, cy, unsigned(i) * 7919u + 17u); });

    // The same spot through all the frames it was followed in.
    vector<int> first(size_t(n) + 1, 0);
    for (int i = 0; i < n; ++i) first[size_t(i) + 1] = first[size_t(i)] + int(spots[size_t(i)].size());
    vector<int> root(size_t(first.back()));
    for (size_t i = 0; i < root.size(); ++i) root[i] = int(i);
    auto top = [&](int i) { while (root[size_t(i)] != i) { root[size_t(i)] = root[size_t(root[size_t(i)])]; i = root[size_t(i)]; } return i; };
    for (size_t k = 0; k < pairs.size(); ++k) for (auto& [i, j] : matches[k]) root[size_t(top(first[size_t(pairs[k].first)] + i))] = top(first[size_t(pairs[k].second)] + j);
    std::unordered_map<int, vector<std::pair<int, int>>> groups;
    for (int i = 0; i < n; ++i) for (size_t j = 0; j < spots[size_t(i)].size(); ++j) groups[top(first[size_t(i)] + int(j))].push_back({i, int(j)});
    vector<int> roots;
    for (auto& [r, g] : groups) if (g.size() > 1) roots.push_back(r);
    std::sort(roots.begin(), roots.end());
    Web web{f, {}, {}, vector<vector<int>>(size_t(n)), {}, {}, cams, placed};
    for (int r : roots) {
        const auto& g = groups[r];
        bool once = true;                               // twice in one frame: two spots were taken for one
        for (size_t i = 1; i < g.size(); ++i) once = once && g[i].first != g[i - 1].first;
        if (!once) continue;
        const int t = int(web.of_track.size());
        web.of_track.push_back({});
        for (auto& [a, j] : g) {
            const Spot& s = spots[size_t(a)][size_t(j)];
            web.of_track.back().push_back(int(web.seen.size()));
            web.of_frame[size_t(a)].push_back(int(web.seen.size()));
            web.seen.push_back({t, a, (s.x - cx) / f, (s.y - cy) / f});
        }
    }
    web.at.resize(web.of_track.size());
    web.known.assign(web.of_track.size(), 0);
    side_by_side(int(web.of_track.size()), threads, [&](int a, int b) { for (int t = a; t < b; ++t) web.triangulate(t); });

    vector<int> place(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) place[size_t(order[size_t(i)])] = i;
    std::mt19937 rng(5);
    vector<int> fresh;
    std::set<int> left;
    std::map<int, int> refused;                         // a frame that got no camera, and how many known points it saw then
    // Those that show a face and got no camera from its skin stand often just where the head begins to bend: a bridge to what follows. They
    // are taken only when nothing goes on without them: in a video that did not need them they pulled the others astray.
    vector<int> bridges;
    for (int i = 0; i < n; ++i) if (!placed[size_t(i)]) { if (m.frames[size_t(i)].face) bridges.push_back(i); else left.insert(i); }
    size_t settled = 0;
    while (!left.empty()) {
        int best = -1, most = 17;
        for (int a : left) {
            int c = 0;
            for (int k : web.of_frame[size_t(a)]) c += web.known[size_t(web.seen[size_t(k)].track)];
            const auto was = refused.find(a);
            if (was != refused.end() && c < was->second * 5 / 4 + 4) continue;      // again only when it sees clearly more
            if (c > most) { most = c; best = a; }
        }
        if (best < 0) {
            // Nothing goes on. Errors add up along the chain: the last ones are solved together, and the refused are tried once more.
            if (refused.empty() || settled == fresh.size()) {
                if (bridges.empty() || std::none_of(left.begin(), left.end(), [&](int a) { return !m.frames[size_t(a)].link; })) break;
                left.insert(bridges.begin(), bridges.end());
                bridges.clear();
                refused.clear();
                continue;
            }
            web.settle(fresh, 10, threads);
            side_by_side(int(web.of_track.size()), threads, [&](int a, int b) { for (int t = a; t < b; ++t) if (!web.known[size_t(t)]) web.triangulate(t); });
            settled = fresh.size();
            refused.clear();
            continue;
        }
        // Begun from the camera that sees most of the same points; of those alike the nearest in time.
        vector<int> shared(static_cast<size_t>(n), 0);
        for (int k : web.of_frame[size_t(best)]) if (web.known[size_t(web.seen[size_t(k)].track)]) for (int q : web.of_track[size_t(web.seen[size_t(k)].track)]) ++shared[size_t(web.seen[size_t(q)].frame)];
        int near = -1;
        for (int j = 0; j < n; ++j) {
            if (!placed[size_t(j)]) continue;
            const auto apart = [&](int q) { return std::abs(place[size_t(q)] - place[size_t(best)]); };
            if (near < 0 || shared[size_t(j)] > shared[size_t(near)] || (shared[size_t(j)] == shared[size_t(near)] && apart(j) < apart(near))) near = j;
        }
        if (near < 0 || !web.resect(best, cams[size_t(near)], rng)) { refused[best] = most; continue; }
        left.erase(best);
        refused.erase(best);
        fresh.push_back(best);
        for (int k : web.of_frame[size_t(best)]) if (!web.known[size_t(web.seen[size_t(k)].track)]) web.triangulate(web.seen[size_t(k)].track);
        if (fresh.size() % 12 == 0) web.settle(fresh, 6, threads);
    }
    if (!fresh.empty()) error = web.settle(fresh, 15, threads);
    vector<int> round;
    const bool mended = close_round(m, order, spots, f, cx, cy, cams, placed, threads, round) != 0;
    if (mended) {
        // (Not solved together again: the gleam would have its way once more.)
        web.known.assign(web.known.size(), 0);
        side_by_side(int(web.of_track.size()), threads, [&](int a, int b) { for (int t = a; t < b; ++t) web.triangulate(t); });
    }
    if (mended) centre_round(m, f, cx, cams, placed, round);
    else mend_leap(m, order, f, cx, cams, placed);
    return int(fresh.size());
}

} // namespace avc::head
