// See avatar_core_scan.h.
#include "avatar_core_scan.h"
#include "caught.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <new>
#include <numeric>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#if defined(__ARM_NEON) && defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace {
struct V3 { float x = 0, y = 0, z = 0; };
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline V3 unit(V3 a) { float n = std::sqrt(dot(a, a)); return n > 1e-20f ? a * (1 / n) : V3{0, 0, 1}; }

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// Runs work(0..count-1) on `threads` threads, each taking the next one that is left.
void spread(int count, int threads, const std::function<void(int)>& work) {
    std::atomic<int> next{0};
    auto run = [&] { for (int i; (i = next++) < count;) work(i); };
    std::vector<std::thread> pool;
    for (int k = 1; k < std::min(threads, count); ++k) pool.emplace_back(run);
    run();
    for (auto& t : pool) t.join();
}

struct Pose {                                   // world -> camera
    float R[9], t[3];
    V3 to(V3 p) const { return {R[0] * p.x + R[1] * p.y + R[2] * p.z + t[0], R[3] * p.x + R[4] * p.y + R[5] * p.z + t[1], R[6] * p.x + R[7] * p.y + R[8] * p.z + t[2]}; }
    V3 turn(V3 p) const { return {R[0] * p.x + R[1] * p.y + R[2] * p.z, R[3] * p.x + R[4] * p.y + R[5] * p.z, R[6] * p.x + R[7] * p.y + R[8] * p.z}; }
    V3 back(V3 p) const { return {R[0] * p.x + R[3] * p.y + R[6] * p.z, R[1] * p.x + R[4] * p.y + R[7] * p.z, R[2] * p.x + R[5] * p.y + R[8] * p.z}; }
    V3 centre() const { return back({-t[0], -t[1], -t[2]}); }
};

// A view's grey picture and mask at one size, cut to the head.
struct Level {
    int w = 0, h = 0;
    float fx = 0, fy = 0, cx = 0, cy = 0;
    std::vector<float> grey;
    std::vector<uint8_t> in, covered;           // covered: only at full size
};

struct View {
    Pose pose;
    Level level[3];                             // full, half, quarter of the given size
    std::vector<float> depth, cost;             // of level[0]
    std::vector<V3> normal;                     // in the camera's axes
    std::vector<int> beside;                    // the views it is matched with
    V3 centre;
    float nearest = 0, furthest = 0;
};

Level halved(const Level& a) {
    Level b;
    b.w = a.w / 2; b.h = a.h / 2;
    b.fx = a.fx / 2; b.fy = a.fy / 2; b.cx = (a.cx + 0.5f) / 2 - 0.5f; b.cy = (a.cy + 0.5f) / 2 - 0.5f;
    b.grey.resize(size_t(b.w) * b.h);
    b.in.resize(b.grey.size());
    for (int y = 0; y < b.h; ++y)
        for (int x = 0; x < b.w; ++x) {
            const size_t i = size_t(2 * y) * a.w + 2 * x, o = size_t(y) * b.w + x;
            b.grey[o] = 0.25f * (a.grey[i] + a.grey[i + 1] + a.grey[i + a.w] + a.grey[i + a.w + 1]);
            b.in[o] = (a.in[i] + a.in[i + 1] + a.in[i + a.w] + a.in[i + a.w + 1]) >= 2;
        }
    return b;
}

struct Random {
    uint32_t s;
    explicit Random(uint32_t seed) : s(seed * 2654435761u + 1) {}
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float(s >> 8) / 16777216.0f; }
    float about(float r) { return (2 * next() - 1) * r; }
};

// ---- a depth for every pixel of a view

struct Relative { float R[9], t[3]; };          // from the view's camera to a neighbour's

class Stereo {
public:
    Stereo(const std::vector<View>& views, int which, const avc_scan_options& o) : all(views), me(views[which]), options(o), random(which + 7) {
        for (int k : me.beside) {
            const Pose &a = me.pose, &b = all[k].pose;
            Relative r;
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) r.R[3 * i + j] = b.R[3 * i] * a.R[3 * j] + b.R[3 * i + 1] * a.R[3 * j + 1] + b.R[3 * i + 2] * a.R[3 * j + 2];
            for (int i = 0; i < 3; ++i) r.t[i] = b.t[i] - (r.R[3 * i] * a.t[0] + r.R[3 * i + 1] * a.t[1] + r.R[3 * i + 2] * a.t[2]);
            relative.push_back(r);
        }
        if (relative.size() > 16) relative.resize(16);
        const int r = options.window;
        int s = 0;
        for (int oy = -r; oy <= r; oy += 2) for (int ox = -r; ox <= r; ox += 2) if (s < MOST) near_by[s++] = std::exp(-(ox * ox + oy * oy) / float(2 * r * r));
        for (int k = 0; k < 1024; ++k) alike[k] = std::exp(-(k / 4.0f) / 24.0f);
    }

    void run(std::vector<float>& depth, std::vector<V3>& normal, std::vector<float>& cost) {
        for (int size = 2; size >= 0; --size) {
            at = size;
            start();
            const int rounds = size == 2 ? options.iterations + 2 : size == 1 ? options.iterations : std::max(1, options.iterations - 1);
            // At full size every other pixel is worked out, like a chessboard's black squares; the white ones then take the best of the planes
            // beside them. (The grid's cells are two to four pixels wide: the surface does not show the difference, and it is half the work.)
            for (int i = 0; i < rounds; ++i)
                for (int colour = 0; colour < (size ? 2 : 1); ++colour) pass(colour, i);
            if (size == 0) pass(1, -1);
        }
        depth = std::move(z); normal = std::move(n); cost = std::move(c);
    }

private:
    static constexpr float BAD = 2.0f;
    const std::vector<View>& all;
    const View& me;
    const avc_scan_options& options;
    Random random;
    std::vector<Relative> relative;
    int at = 0;
    int zw = 0, zh = 0;
    std::vector<float> z, c;
    std::vector<V3> n;
    std::vector<uint16_t> with;                 // which of the views beside fit each pixel's plane best, one bit each
    // The patch round the pixel being worked on: offsets, the reference's grey values and how much each counts (all together 1),
    // filled up to whole fours with samples that count nothing.
    static constexpr int MOST = 64;
    int samples = 0;
    float dx[MOST], dy[MOST], ref[MOST], weight[MOST], heavy[MOST];     // heavy: weight x ref
    float meanR = 0, varR = 0;
    float near_by[MOST] = {}, alike[1024] = {};     // how much a sample counts by where it lies, and by how far its grey is from the middle's

    V3 ray(const Level& l, float x, float y) const { return {(x - l.cx) / l.fx, (y - l.cy) / l.fy, 1.0f}; }

    V3 facing(V3 d) {
        V3 r = {random.about(1), random.about(1), random.about(1)};
        r = unit(unit(r) - unit(d) * 0.9f);
        return dot(r, d) > 0 ? r * -1.0f : r;
    }

    // The planes to begin with: chance at the smallest size, the smaller size's result after it.
    void start() {
        const Level& l = me.level[at];
        std::vector<float> z2(size_t(l.w) * l.h, 0.0f), c2(z2.size(), BAD);
        std::vector<V3> n2(z2.size());
        std::vector<uint16_t> with2(z2.size(), 0);
        for (int y = 0; y < l.h; ++y)
            for (int x = 0; x < l.w; ++x) {
                const size_t i = size_t(y) * l.w + x;
                if (!l.in[i]) continue;
                const V3 d = ray(l, float(x), float(y));
                float depth = 0;
                V3 m;
                if (zw > 0) {
                    const size_t j = size_t(std::min(y / 2, zh - 1)) * zw + std::min(x / 2, zw - 1);
                    depth = z[j]; m = n[j];
                }
                if (depth <= 0) { depth = me.nearest + (me.furthest - me.nearest) * random.next(); m = facing(d); }
                z2[i] = depth; n2[i] = m;
            }
        z = std::move(z2); n = std::move(n2); c = std::move(c2); with = std::move(with2);
        zw = l.w; zh = l.h;
        for (int y = 0; y < l.h; ++y)
            for (int x = 0; x < l.w; ++x) {
                const size_t i = size_t(y) * l.w + x;
                if (l.in[i] && (at || !((x + y) & 1)) && patch(x, y)) c[i] = price(x, y, z[i], n[i], with[i]);
            }
    }

    bool patch(int x, int y) {
        const Level& l = me.level[at];
        const float here = l.grey[size_t(y) * l.w + x];
        samples = 0;
        float sum = 0;
        const int r = options.window;
        int s = 0;
        for (int oy = -r; oy <= r; oy += 2)
            for (int ox = -r; ox <= r; ox += 2, ++s) {
                const int px = x + ox, py = y + oy;
                if (px < 0 || py < 0 || px >= l.w || py >= l.h || s >= MOST) continue;
                const size_t i = size_t(py) * l.w + px;
                if (!l.in[i]) continue;
                const float g = l.grey[i], w = alike[int(std::fabs(g - here) * 4 + 0.5f)] * near_by[s];
                dx[samples] = float(ox); dy[samples] = float(oy); ref[samples] = g; weight[samples] = w;
                sum += w;
                ++samples;
            }
        if (samples < 9) return false;
        const float one = 1 / sum;
        float square = 0;
        meanR = 0;
        for (int i = 0; i < samples; ++i) { weight[i] *= one; heavy[i] = weight[i] * ref[i]; meanR += heavy[i]; square += heavy[i] * ref[i]; }
        varR = square - meanR * meanR;
        for (; samples & 3; ++samples) { dx[samples] = dx[samples - 1]; dy[samples] = dy[samples - 1]; weight[samples] = heavy[samples] = 0; }
        return true;
    }

    // How unlike the patch is to what one of the views beside shows where the plane (normal . X = D) puts it: 1 minus their likeness.
    // Nearly all of a phone's time went into this function: it takes four samples at once.
    float unlike(int k, V3 d, V3 normal, float D) const {
#pragma clang fp reassociate(on) contract(fast)
        const Level &l = me.level[at], &s = all[me.beside[k]].level[at];
        const Relative& r = relative[k];
        // X_s ~ (R + t normal^T / D) ray: straight in the pixel's place, so three values and their steps in x and y.
        const float iD = 1 / D;
        float M[9];
        for (int i = 0; i < 3; ++i) {
            M[3 * i] = r.R[3 * i] + r.t[i] * normal.x * iD;
            M[3 * i + 1] = r.R[3 * i + 1] + r.t[i] * normal.y * iD;
            M[3 * i + 2] = r.R[3 * i + 2] + r.t[i] * normal.z * iD;
        }
        float base[3], sx[3], sy[3];
        for (int i = 0; i < 3; ++i) {
            base[i] = M[3 * i] * d.x + M[3 * i + 1] * d.y + M[3 * i + 2];
            sx[i] = M[3 * i] / l.fx; sy[i] = M[3 * i + 1] / l.fy;
        }
        const float ax = s.fx * base[0] + s.cx * base[2], ay = s.fy * base[1] + s.cy * base[2], az = base[2];
        const float axx = s.fx * sx[0] + s.cx * sx[2], axy = s.fx * sy[0] + s.cx * sy[2];
        const float ayx = s.fy * sx[1] + s.cy * sx[2], ayy = s.fy * sy[1] + s.cy * sy[2];
        const float right = s.w - 1.001f, low = s.h - 1.001f;
        if (az <= 1e-6f) return BAD;
        const float* grey = s.grey.data();
        const int across = s.w;
        float mean, square, both;
#if defined(__ARM_NEON) && defined(__aarch64__)
        float32x4_t us[MOST / 4], vs[MOST / 4];
        float32x4_t least = vdupq_n_f32(0), mostU = least, mostV = least;
        const int fours = samples / 4;
        for (int i = 0; i < fours; ++i) {
            const float32x4_t X = vld1q_f32(dx + 4 * i), Y = vld1q_f32(dy + 4 * i);
            const float32x4_t w = vdivq_f32(vdupq_n_f32(1), vfmaq_n_f32(vfmaq_n_f32(vdupq_n_f32(az), X, sx[2]), Y, sy[2]));
            us[i] = vmulq_f32(vfmaq_n_f32(vfmaq_n_f32(vdupq_n_f32(ax), X, axx), Y, axy), w);
            vs[i] = vmulq_f32(vfmaq_n_f32(vfmaq_n_f32(vdupq_n_f32(ay), X, ayx), Y, ayy), w);
            least = vminq_f32(least, vminq_f32(us[i], vs[i]));
            mostU = vmaxq_f32(mostU, us[i]); mostV = vmaxq_f32(mostV, vs[i]);
        }
        // (a value that is no number stays one through these, and then none of the three holds)
        if (!(vminvq_f32(least) >= 0 && vmaxvq_f32(mostU) < right && vmaxvq_f32(mostV) < low)) return BAD;
        float32x4_t sum1 = vdupq_n_f32(0), sum2 = sum1, sum3 = sum1;
        for (int i = 0; i < fours; ++i) {
            const int32x4_t iu = vcvtq_s32_f32(us[i]), iv = vcvtq_s32_f32(vs[i]);
            const float32x4_t fu = vsubq_f32(us[i], vcvtq_f32_s32(iu)), fv = vsubq_f32(vs[i], vcvtq_f32_s32(iv));
            int32_t o[4];
            vst1q_s32(o, vmlaq_n_s32(iu, iv, across));
            const float *a = grey + o[0], *b = grey + o[1], *c = grey + o[2], *e = grey + o[3];
            const float32x4_t t1 = vcombine_f32(vld1_f32(a), vld1_f32(b)), t2 = vcombine_f32(vld1_f32(c), vld1_f32(e));
            const float32x4_t u1 = vcombine_f32(vld1_f32(a + across), vld1_f32(b + across)), u2 = vcombine_f32(vld1_f32(c + across), vld1_f32(e + across));
            const float32x4_t p = vuzp1q_f32(t1, t2), q = vuzp1q_f32(u1, u2);
            const float32x4_t top = vfmaq_f32(p, fu, vsubq_f32(vuzp2q_f32(t1, t2), p)), under = vfmaq_f32(q, fu, vsubq_f32(vuzp2q_f32(u1, u2), q));
            const float32x4_t g = vfmaq_f32(top, fv, vsubq_f32(under, top)), wg = vmulq_f32(vld1q_f32(weight + 4 * i), g);
            sum1 = vaddq_f32(sum1, wg); sum2 = vfmaq_f32(sum2, wg, g); sum3 = vfmaq_f32(sum3, vld1q_f32(heavy + 4 * i), g);
        }
        mean = vaddvq_f32(sum1); square = vaddvq_f32(sum2); both = vaddvq_f32(sum3);
#else
        float us[MOST], vs[MOST], gs[MOST];
        int off = 0;
        for (int i = 0; i < samples; ++i) {
            const float w = 1 / (az + sx[2] * dx[i] + sy[2] * dy[i]);
            us[i] = (ax + axx * dx[i] + axy * dy[i]) * w; vs[i] = (ay + ayx * dx[i] + ayy * dy[i]) * w;
        }
        for (int i = 0; i < samples; ++i) off |= int(!(us[i] >= 0)) | int(!(vs[i] >= 0)) | int(!(us[i] < right)) | int(!(vs[i] < low));
        if (off) return BAD;
        for (int i = 0; i < samples; ++i) {
            const int iu = int(us[i]), iv = int(vs[i]);
            const float fu = us[i] - iu, fv = vs[i] - iv;
            const float* q = grey + size_t(iv) * across + iu;
            const float top = q[0] + fu * (q[1] - q[0]), under = q[across] + fu * (q[across + 1] - q[across]);
            gs[i] = top + fv * (under - top);
        }
        mean = square = both = 0;
        for (int i = 0; i < samples; ++i) { const float g = gs[i], q = weight[i] * g; mean += q; square += q * g; both += heavy[i] * g; }
#endif
        const float var = square - mean * mean, co = both - mean * meanR;
        // (+1.5: a patch without anything to see is not alike to everything, nor unlike)
        const float likeness = co / std::sqrt((varR + 1.5f) * (var + 1.5f));
        return std::max(std::min(1 - likeness, BAD), 0.0f);
    }

    // How badly the plane through this pixel fits the views beside: the mean of the best few of them.
    // trusted: the views that fitted this plane best where it comes from, looked at first; those that fit best here afterwards.
    // most: more than this need not be known exactly (the answer is then BAD). As soon as the trusted views alone add up to more, the plane
    // is given up. The others might have fitted it better, but hardly ever do, and most planes that are tried are no good: two views in
    // five are looked at instead of all.
    float price(int x, int y, float depth, V3 normal, uint16_t& trusted, float most = 1e9f) const {
        const V3 d = ray(me.level[at], float(x), float(y));
        const float nd = dot(normal, d);
        if (depth < me.nearest || depth > me.furthest || nd > -0.05f) return BAD;
        const float D = depth * nd;                                         // the plane: normal . X = D
        const int views = int(relative.size()), best = std::min(views, std::max(2, (views + 1) / 2));
        if (!best) return BAD;
        float costs[16], sum = 0;
        for (int k = 0; k < views; ++k) if (trusted >> k & 1) {
            sum += costs[k] = unlike(k, d, normal, D);
            if (sum > most * best) return BAD;
        }
        for (int k = 0; k < views; ++k) if (!(trusted >> k & 1)) costs[k] = unlike(k, d, normal, D);
        trusted = 0; sum = 0;
        for (int i = 0; i < best; ++i) {
            int least = -1;
            for (int k = 0; k < views; ++k) if (!(trusted >> k & 1) && (least < 0 || costs[k] < costs[least])) least = k;
            trusted |= uint16_t(1 << least); sum += costs[least];
        }
        return sum / best;
    }

    // round -1: the pixels left out at full size, from the planes beside them alone.
    void pass(int colour, int round) {
        const Level& l = me.level[at];
        // (While half of the pixels are left out, only the others have anything to give.)
        static const int beside[2][8][2] = {{{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-5, 0}, {5, 0}, {0, -5}, {0, 5}}, {{-1, -1}, {1, 1}, {1, -1}, {-1, 1}, {-6, 0}, {6, 0}, {0, -6}, {0, 6}}};
        const auto& near = beside[at == 0 && round >= 0];
        const float range = me.furthest - me.nearest;
        for (int y = 0; y < l.h; ++y)
            for (int x = (y + colour) & 1; x < l.w; x += 2) {
                const size_t i = size_t(y) * l.w + x;
                if (!l.in[i] || !patch(x, y)) continue;
                const V3 d = ray(l, float(x), float(y));
                float bestZ = z[i], bestC = c[i];
                V3 bestN = n[i];
                uint16_t bestW = with[i];
                auto attempt = [&](float depth, V3 normal, uint16_t trusted) {
                    const float p = price(x, y, depth, normal, trusted, bestC);
                    if (p < bestC) { bestC = p; bestZ = depth; bestN = normal; bestW = trusted; }
                };
                for (int o = 0; o < (round < 0 ? 4 : 8); ++o) {
                    const int px = x + near[o][0], py = y + near[o][1];
                    if (px < 0 || py < 0 || px >= l.w || py >= l.h) continue;
                    const size_t j = size_t(py) * l.w + px;
                    if (!l.in[j] || c[j] >= BAD) continue;
                    // The neighbour's plane where this pixel's ray meets it.
                    const V3 m = n[j], e = ray(l, float(px), float(py));
                    const float nd = dot(m, d);
                    if (nd > -0.05f) continue;
                    attempt(z[j] * dot(m, e) / nd, m, with[j]);
                }
                // Smaller and smaller changes to the best so far.
                if (round >= 0) {
                    float dz = range * (at == 2 ? 0.08f : at == 1 ? 0.012f : 0.004f) / float(1 << std::min(round, 3)), dn = (at == 2 ? 0.6f : 0.25f) / float(1 << std::min(round, 3));
                    for (int k = 0; k < 2; ++k) {
                        const V3 turned = unit({bestN.x + random.about(dn), bestN.y + random.about(dn), bestN.z + random.about(dn)});
                        attempt(bestZ + random.about(dz), bestN, bestW);
                        attempt(bestZ + random.about(dz), turned, bestW);
                        dz *= 0.35f; dn *= 0.5f;
                    }
                }
                z[i] = bestZ; c[i] = bestC; n[i] = bestN; with[i] = bestW;
            }
    }
};

// ---- reading the surface from the grid (surface nets: one vertex in every cell the surface passes through)

struct Mesh { std::vector<V3> p; std::vector<int> t; };

Mesh surface(const std::vector<float>& f, int nx, int ny, int nz) {
    Mesh m;
    std::vector<int> index(size_t(nx) * ny * nz, -1);
    auto id = [&](int x, int y, int z) { return (size_t(z) * ny + y) * nx + x; };
    for (int z = 0; z + 1 < nz; ++z)
        for (int y = 0; y + 1 < ny; ++y)
            for (int x = 0; x + 1 < nx; ++x) {
                float v[8];
                int inside = 0;
                for (int k = 0; k < 8; ++k) { v[k] = f[id(x + (k & 1), y + (k >> 1 & 1), z + (k >> 2))]; inside += v[k] < 0; }
                if (inside == 0 || inside == 8) continue;
                V3 sum;
                int edges = 0;
                for (int a = 0; a < 8; ++a)
                    for (int axis = 0; axis < 3; ++axis) {
                        const int b = a | (1 << axis);
                        if (b == a || (v[a] < 0) == (v[b] < 0)) continue;
                        const float s = v[a] / (v[a] - v[b]);
                        V3 p = {float(a & 1), float(a >> 1 & 1), float(a >> 2)};
                        (axis == 0 ? p.x : axis == 1 ? p.y : p.z) += s;
                        sum = sum + p;
                        ++edges;
                    }
                index[id(x, y, z)] = int(m.p.size());
                m.p.push_back(sum * (1.0f / edges) + V3{float(x), float(y), float(z)});
            }
    auto quad = [&](int a, int b, int c, int d, bool turn) {
        if (a < 0 || b < 0 || c < 0 || d < 0) return;
        if (turn) std::swap(b, d);
        for (int v : {a, b, c, a, c, d}) m.t.push_back(v);
    };
    for (int z = 1; z + 1 < nz; ++z)
        for (int y = 1; y + 1 < ny; ++y)
            for (int x = 1; x + 1 < nx; ++x) {
                const bool in = f[id(x, y, z)] < 0;
                if (in != (f[id(x + 1, y, z)] < 0)) quad(index[id(x, y - 1, z - 1)], index[id(x, y, z - 1)], index[id(x, y, z)], index[id(x, y - 1, z)], !in);
                if (in != (f[id(x, y + 1, z)] < 0)) quad(index[id(x - 1, y, z - 1)], index[id(x - 1, y, z)], index[id(x, y, z)], index[id(x, y, z - 1)], !in);
                if (in != (f[id(x, y, z + 1)] < 0)) quad(index[id(x - 1, y - 1, z)], index[id(x, y - 1, z)], index[id(x, y, z)], index[id(x - 1, y, z)], !in);
            }
    return m;
}

// Only the largest connected piece.
void largest(Mesh& m) {
    std::vector<int> up(m.p.size());
    std::iota(up.begin(), up.end(), 0);
    std::function<int(int)> top = [&](int a) { while (up[a] != a) a = up[a] = up[up[a]]; return a; };
    for (size_t i = 0; i < m.t.size(); i += 3) { up[top(m.t[i])] = top(m.t[i + 1]); up[top(m.t[i + 1])] = top(m.t[i + 2]); }
    std::vector<int> size(m.p.size(), 0);
    for (size_t i = 0; i < m.p.size(); ++i) ++size[top(int(i))];
    const int keep = int(std::max_element(size.begin(), size.end()) - size.begin());
    std::vector<int> to(m.p.size(), -1);
    Mesh k;
    for (size_t i = 0; i < m.p.size(); ++i) if (top(int(i)) == keep) { to[i] = int(k.p.size()); k.p.push_back(m.p[i]); }
    for (size_t i = 0; i < m.t.size(); i += 3) if (to[m.t[i]] >= 0) for (int j = 0; j < 3; ++j) k.t.push_back(to[m.t[i + j]]);
    m = std::move(k);
}

// One view's depths, normals and costs, of the pixels in its mask only, in six bytes each instead of twenty.
struct Remembered {
    struct Pixel { uint16_t z; int8_t n[3]; uint8_t cost; };
    int w = 0, h = 0;
    float nearest = 0, furthest = 0;
    std::vector<Pixel> pixels;

    void keep(const View& v) {
        const Level& l = v.level[0];
        w = l.w; h = l.h; nearest = v.nearest; furthest = v.furthest;
        pixels.reserve(size_t(std::count(l.in.begin(), l.in.end(), 1)));
        for (size_t i = 0; i < l.in.size(); ++i) if (l.in[i]) {
            const float s = (v.depth[i] - nearest) / (furthest - nearest);
            const V3 n = v.normal[i] * 127.0f;
            pixels.push_back({uint16_t(std::lround(std::clamp(s, 0.0f, 1.0f) * 65535)), {int8_t(std::lround(n.x)), int8_t(std::lround(n.y)), int8_t(std::lround(n.z))}, uint8_t(std::lround(std::min(v.cost[i], 2.0f) * 127))});
        }
    }
    bool give(View& v, float scale) const {
        const Level& l = v.level[0];
        if (l.w != w || l.h != h || size_t(std::count(l.in.begin(), l.in.end(), 1)) != pixels.size()) return false;
        v.depth.assign(l.in.size(), 0); v.normal.assign(l.in.size(), {}); v.cost.assign(l.in.size(), 2.0f);
        size_t k = 0;
        for (size_t i = 0; i < l.in.size(); ++i) if (l.in[i]) {
            const Pixel& p = pixels[k++];
            v.depth[i] = scale * (nearest + (furthest - nearest) * p.z / 65535.0f);
            v.normal[i] = unit({float(p.n[0]), float(p.n[1]), float(p.n[2])});
            v.cost[i] = p.cost / 127.0f;
        }
        return true;
    }
};
} // namespace

struct avc_scan_memory {
    std::map<int, Remembered> views;
    float scale = 1;
};
extern "C" avc_scan_memory* avc_scan_memory_create(void) { return new (std::nothrow) avc_scan_memory; }
extern "C" void avc_scan_memory_scale(avc_scan_memory* m, double scale) { if (m) m->scale *= float(scale); }
extern "C" int avc_scan_memory_has(const avc_scan_memory* m, int picture) { return m && m->views.count(picture); }
extern "C" void avc_scan_memory_free(avc_scan_memory* m) { delete m; }

extern "C" avc_scan_options avc_scan_default_options(void) { return {5, 3, 5, 2, 256, 0, 0, nullptr}; }

extern "C" void avc_scan_mesh_free(avc_scan_mesh* m) {
    if (!m) return;
    std::free(m->positions); std::free(m->normals); std::free(m->colors); std::free(m->triangles);
    *m = {};
}

extern "C" int avc_scan_head(const avc_scan_view* in, int count, const avc_scan_options* given, avc_scan_mesh* out,
                             const char* debug, char* error, size_t errorSize) {
    try {
        if (count < 3) throw std::runtime_error("too few views");
        avc_scan_options options = given ? *given : avc_scan_default_options();
        const int threads = options.threads > 0 ? options.threads : std::max(1u, std::thread::hardware_concurrency());
        *out = {};
        std::vector<View> views(count);
        double began = now();
        // The head's middle: the point nearest to the lines from the cameras through their masks' middles.
        double A[9] = {}, b[3] = {};
        std::vector<V3> middles(count);
        std::vector<float> spans(count);
        for (int k = 0; k < count; ++k) {
            const avc_scan_view& v = in[k];
            View& o = views[k];
            for (int i = 0; i < 9; ++i) o.pose.R[i] = float(v.R[i]);
            for (int i = 0; i < 3; ++i) o.pose.t[i] = float(v.t[i]);
            o.centre = o.pose.centre();
            Level& l = o.level[0];
            l.w = v.width; l.h = v.height; l.fx = float(v.fx); l.fy = float(v.fy); l.cx = float(v.cx); l.cy = float(v.cy);
            l.grey.resize(size_t(l.w) * l.h); l.in.resize(l.grey.size());
            double sx = 0, sy = 0, n = 0;
            for (size_t i = 0; i < l.grey.size(); ++i) {
                l.grey[i] = 0.299f * v.rgb[3 * i] + 0.587f * v.rgb[3 * i + 1] + 0.114f * v.rgb[3 * i + 2];
                l.in[i] = v.mask[i] > 127;
                if (options.covered && v.mask[i] == AVC_SCAN_COVERED) { if (l.covered.empty()) l.covered.assign(l.grey.size(), 0); l.covered[i] = 1; }
                if (l.in[i]) { sx += i % l.w; sy += double(i / l.w); ++n; }
            }
            if (n < 100) throw std::runtime_error("a view without a head in its mask");
            o.level[1] = halved(l);
            o.level[2] = halved(o.level[1]);
            const V3 d = unit(o.pose.back({float((sx / n - v.cx) / v.fx), float((sy / n - v.cy) / v.fy), 1.0f}));
            middles[k] = d;
            spans[k] = float(std::sqrt(n / 3.14159) / v.fx);                // the head's half width, seen from one unit away
            const double dd[3] = {d.x, d.y, d.z}, c[3] = {o.centre.x, o.centre.y, o.centre.z};
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) { const double e = (i == j) - dd[i] * dd[j]; A[3 * i + j] += e; b[i] += e * c[j]; }
        }
        const double det = A[0] * (A[4] * A[8] - A[5] * A[7]) - A[1] * (A[3] * A[8] - A[5] * A[6]) + A[2] * (A[3] * A[7] - A[4] * A[6]);
        auto solve = [&](int col) {
            double M[9]; std::copy(A, A + 9, M);
            for (int i = 0; i < 3; ++i) M[3 * i + col] = b[i];
            return float((M[0] * (M[4] * M[8] - M[5] * M[7]) - M[1] * (M[3] * M[8] - M[5] * M[6]) + M[2] * (M[3] * M[7] - M[4] * M[6])) / det);
        };
        const V3 middle = {solve(0), solve(1), solve(2)};
        std::vector<float> radii(count);
        for (int k = 0; k < count; ++k) radii[k] = spans[k] * std::sqrt(dot(middle - views[k].centre, middle - views[k].centre));
        std::nth_element(radii.begin(), radii.begin() + count / 2, radii.end());
        const float radius = radii[count / 2] * 1.9f;                       // (the head's half width; it is taller than wide, and has a neck)
        for (int k = 0; k < count; ++k) {
            const float z = views[k].pose.to(middle).z;
            views[k].nearest = std::max(z - radius, z * 0.2f); views[k].furthest = z + radius;
            // The neighbours: seen from another direction, but not too different a one (best round 12 degrees).
            std::vector<std::pair<float, int>> order;
            const V3 a = unit(views[k].centre - middle);
            for (int j = 0; j < count; ++j) {
                if (j == k) continue;
                const float angle = std::acos(std::clamp(dot(a, unit(views[j].centre - middle)), -1.0f, 1.0f)) * 57.29578f;
                if (angle < 3 || angle > 40) continue;
                const float off = angle < 12 ? (12 - angle) * 1.6f : angle - 12;
                order.push_back({off, j});
            }
            std::sort(order.begin(), order.end());
            // (spread out: not five that stand in the same place)
            for (auto& [off, j] : order) {
                bool alike = false;
                for (int q : views[k].beside) alike |= dot(unit(views[q].centre - middle), unit(views[j].centre - middle)) > 0.9976f;     // 4 degrees
                if (!alike && int(views[k].beside.size()) < options.neighbours) views[k].beside.push_back(j);
            }
        }

        // 1. a depth for every pixel
        std::vector<char> alone(count, 0);
        std::vector<Remembered> fresh(count);
        spread(count, threads, [&](int k) {
            const int picture = options.memory ? in[k].picture : 0;
            if (picture) {
                const auto was = options.memory->views.find(picture);           // (nothing is added while others look: below)
                if (was != options.memory->views.end() && was->second.give(views[k], options.memory->scale)) return;
            }
            if (views[k].beside.size() < 2) { alone[k] = 1; return; }
            std::vector<float> depth, cost;
            std::vector<V3> normal;
            Stereo(views, k, options).run(depth, normal, cost);
            views[k].depth = std::move(depth); views[k].normal = std::move(normal); views[k].cost = std::move(cost);
            if (picture) fresh[k].keep(views[k]);
        });
        if (options.memory) for (int k = 0; k < count; ++k) if (fresh[k].w) {
            for (float* z : {&fresh[k].nearest, &fresh[k].furthest}) *z /= options.memory->scale;
            options.memory->views.insert_or_assign(in[k].picture, std::move(fresh[k]));
        }
        for (int k = 0; k < count; ++k) if (alone[k]) { views[k].depth.assign(views[k].level[0].grey.size(), 0.0f); views[k].normal.resize(views[k].depth.size()); views[k].cost.assign(views[k].depth.size(), 2.0f); }
        out->seconds_depth = now() - began;
        began = now();

        // 2. only what other views agree with: their depth at the same place, seen back in this view within a pixel and a half
        std::vector<std::vector<float>> kept(count);
        std::atomic<long> asked{0}, passed{0};
        spread(count, threads, [&](int k) {
            const View& v = views[k];
            const Level& l = v.level[0];
            kept[k].assign(v.depth.size(), 0.0f);
            std::vector<int> others = v.beside;
            for (int j = 0; j < count; ++j) if (j != k && std::find(others.begin(), others.end(), j) == others.end() &&
                dot(unit(views[j].centre - middle), unit(v.centre - middle)) > 0.85f && others.size() < 14) others.push_back(j);
            long a = 0, p = 0;
            for (int y = 0; y < l.h; ++y)
                for (int x = 0; x < l.w; ++x) {
                    const size_t i = size_t(y) * l.w + x;
                    if (!l.in[i]) continue;
                    ++a;
                    const float z = v.depth[i];
                    if (z <= 0 || v.cost[i] > 0.75f) continue;
                    const V3 c = {(x - l.cx) / l.fx * z, (y - l.cy) / l.fy * z, z};
                    const V3 world = v.pose.back({c.x - v.pose.t[0], c.y - v.pose.t[1], c.z - v.pose.t[2]});
                    int agree = 0;
                    float sum = z;
                    for (int j : others) {
                        const View& o = views[j];
                        const Level& s = o.level[0];
                        const V3 q = o.pose.to(world);
                        if (q.z <= 0) continue;
                        const int u = int(std::lround(s.fx * q.x / q.z + s.cx)), w = int(std::lround(s.fy * q.y / q.z + s.cy));
                        if (u < 0 || w < 0 || u >= s.w || w >= s.h) continue;
                        const float z2 = o.depth[size_t(w) * s.w + u];
                        if (z2 <= 0 || std::fabs(z2 - q.z) > 0.012f * q.z) continue;
                        const V3 e = {(u - s.cx) / s.fx * z2, (w - s.cy) / s.fy * z2, z2};
                        const V3 back = v.pose.to(o.pose.back({e.x - o.pose.t[0], e.y - o.pose.t[1], e.z - o.pose.t[2]}));
                        const float bx = l.fx * back.x / back.z + l.cx - x, by = l.fy * back.y / back.z + l.cy - y;
                        if (bx * bx + by * by > 2.25f) continue;
                        ++agree;
                        sum += back.z;
                    }
                    if (agree >= options.agree) { kept[k][i] = sum / (agree + 1); ++p; }
                }
            asked += a; passed += p;
        });
        out->kept = asked ? double(passed) / asked : 0;
        out->seconds_check = now() - began;
        if (debug) for (int k = 0; k < count; ++k) {
            char name[64];
            std::snprintf(name, sizeof(name), "/depth_%03d.f32", k);
            std::ofstream f(std::string(debug) + name, std::ios::binary);
            f.write(reinterpret_cast<const char*>(kept[k].data()), std::streamsize(kept[k].size() * 4));
            std::snprintf(name, sizeof(name), "/raw_%03d.f32", k);
            std::ofstream g(std::string(debug) + name, std::ios::binary);
            g.write(reinterpret_cast<const char*>(views[k].depth.data()), std::streamsize(views[k].depth.size() * 4));
        }
        began = now();

        // 3. one grid of distances. Its box: where the kept depths are, without the few that lie far off. (One in 5000 at each end:
        // with one in 500 it cut off the hair behind the ears, which only the most turned views see, and those at a slant.)
        std::vector<float> axis[3];
        for (int k = 0; k < count; ++k) {
            const View& v = views[k];
            const Level& l = v.level[0];
            for (size_t i = 0; i < kept[k].size(); i += 37) {
                const float z = kept[k][i];
                if (z <= 0) continue;
                const V3 p = v.pose.back({(float(i % l.w) - l.cx) / l.fx * z - v.pose.t[0], (float(i / l.w) - l.cy) / l.fy * z - v.pose.t[1], z - v.pose.t[2]});
                axis[0].push_back(p.x); axis[1].push_back(p.y); axis[2].push_back(p.z);
            }
        }
        if (axis[0].size() < 1000) throw std::runtime_error("the views do not agree on a surface");
        float low[3], high[3], longest = 0;
        for (int a = 0; a < 3; ++a) {
            std::sort(axis[a].begin(), axis[a].end());
            low[a] = axis[a][axis[a].size() / 5000]; high[a] = axis[a][axis[a].size() - 1 - axis[a].size() / 5000];
            const float pad = 0.06f * (high[a] - low[a]);
            low[a] -= pad; high[a] += pad;
            longest = std::max(longest, high[a] - low[a]);
        }
        const float cell = longest / options.grid;
        const int nx = int((high[0] - low[0]) / cell) + 2, ny = int((high[1] - low[1]) / cell) + 2, nz = int((high[2] - low[2]) / cell) + 2;
        const size_t cells = size_t(nx) * ny * nz;
        std::vector<float> field(cells, 0.0f), sure(cells, 0.0f);
        const float reach = 4 * cell;
        spread(nz, threads, [&](int z) {
            for (int y = 0; y < ny; ++y)
                for (int x = 0; x < nx; ++x) {
                    const V3 p = {low[0] + x * cell, low[1] + y * cell, low[2] + z * cell};
                    float sum = 0, W = 0;
                    int empty = 0, seen = 0, hidden = 0;
                    for (int k = 0; k < count; ++k) {
                        const View& v = views[k];
                        const Level& l = v.level[0];
                        const V3 q = v.pose.to(p);
                        const float u = l.fx * q.x / q.z + l.cx, w = l.fy * q.y / q.z + l.cy;
                        if (q.z <= 0 || u < 0 || w < 0 || u > l.w - 1 || w > l.h - 1) continue;
                        const size_t i = size_t(std::lround(w)) * l.w + size_t(std::lround(u));
                        if (!l.covered.empty() && l.covered[i]) continue;
                        ++seen;
                        if (!l.in[i]) { ++empty; continue; }
                        const float d = kept[k][i];
                        if (d <= 0) continue;
                        const float s = d - q.z;                    // in front of the surface: positive
                        if (s < -reach) { ++hidden; continue; }
                        const V3 ray = unit({q.x, q.y, q.z});
                        const float face = std::max(0.1f, -dot(v.normal[i], ray));
                        const float weight = face * (1.05f - std::min(v.cost[i], 1.0f)) * (s > reach ? 0.35f : 1.0f);
                        sum += weight * std::min(s / reach, 1.0f); W += weight;
                    }
                    const size_t i = (size_t(z) * ny + y) * nx + x;
                    // Background in more than a few of the views that see the place: outside the head whatever the depths say.
                    const bool outside = seen == 0 || empty > std::max(2, seen / 8);
                    if (outside) { field[i] = 1; sure[i] = 3; }
                    else if (W > 0) { field[i] = sum / W; sure[i] = std::min(W, 6.0f); }
                    else { field[i] = -1; sure[i] = hidden ? 0.5f : 0.02f; }
                }
        });
        // What no view measured is filled from around it, and what was measured is smoothed a little, less the surer it is.
        for (int round = 0; round < 24; ++round) {
            std::vector<float> next(cells);
            const float pull = round < 20 ? 0.6f : 1.4f;
            spread(nz, threads, [&](int z) {
                for (int y = 0; y < ny; ++y)
                    for (int x = 0; x < nx; ++x) {
                        const size_t i = (size_t(z) * ny + y) * nx + x;
                        if (x == 0 || y == 0 || z == 0 || x == nx - 1 || y == ny - 1 || z == nz - 1) { next[i] = 1; continue; }
                        const float round6 = (field[i - 1] + field[i + 1] + field[i - nx] + field[i + nx] + field[i - size_t(nx) * ny] + field[i + size_t(nx) * ny]) / 6;
                        const float w = sure[i] * 4;
                        next[i] = (w * field[i] + pull * round6) / (w + pull);
                    }
            });
            field.swap(next);
        }
        out->seconds_fuse = now() - began;
        began = now();
        Mesh mesh = surface(field, nx, ny, nz);
        largest(mesh);
        if (mesh.p.empty()) throw std::runtime_error("no surface in the grid");
        std::vector<V3> normals(mesh.p.size());
        for (V3& p : mesh.p) p = {low[0] + p.x * cell, low[1] + p.y * cell, low[2] + p.z * cell};
        for (size_t i = 0; i < mesh.t.size(); i += 3) {
            const V3 a = mesh.p[mesh.t[i]], g = cross(mesh.p[mesh.t[i + 1]] - a, mesh.p[mesh.t[i + 2]] - a);
            for (int j = 0; j < 3; ++j) normals[mesh.t[i + j]] = normals[mesh.t[i + j]] + g;
        }
        out->vertex_count = int(mesh.p.size());
        out->triangle_count = int(mesh.t.size() / 3);
        out->positions = static_cast<float*>(std::malloc(mesh.p.size() * 12));
        out->normals = static_cast<float*>(std::malloc(mesh.p.size() * 12));
        out->colors = static_cast<unsigned char*>(std::malloc(mesh.p.size() * 3));
        out->triangles = static_cast<int*>(std::malloc(mesh.t.size() * 4));
        std::memcpy(out->triangles, mesh.t.data(), mesh.t.size() * 4);
        // Colour: from the views that see the vertex most squarely, among those whose own depth says it is not hidden.
        spread(int((mesh.p.size() + 4095) / 4096), threads, [&](int block) {
            for (size_t i = size_t(block) * 4096; i < std::min(mesh.p.size(), size_t(block + 1) * 4096); ++i) {
                const V3 p = mesh.p[i], n = unit(normals[i]);
                std::array<std::pair<float, int>, 3> best;
                best.fill({0.05f, -1});
                float colour[3] = {}, W = 0;
                for (int k = 0; k < count; ++k) {
                    const Level& l = views[k].level[0];
                    const V3 q = views[k].pose.to(p);
                    const float u = l.fx * q.x / q.z + l.cx, w = l.fy * q.y / q.z + l.cy;
                    if (q.z <= 0 || u < 0 || w < 0 || u > l.w - 1 || w > l.h - 1) continue;
                    const size_t at = size_t(std::lround(w)) * l.w + size_t(std::lround(u));
                    if (!l.in[at]) continue;
                    const float d = kept[k][at];
                    if (d > 0 && std::fabs(d - q.z) > 5 * cell) continue;
                    float face = dot(n, unit(views[k].centre - p));
                    if (d <= 0) face *= 0.4f;
                    if (face > best[2].first) { best[2] = {face, k}; std::sort(best.begin(), best.end(), [](auto& a, auto& b) { return a.first > b.first; }); }
                }
                for (auto& [face, k] : best) {
                    if (k < 0) continue;
                    const Level& l = views[k].level[0];
                    const V3 q = views[k].pose.to(p);
                    const size_t at = size_t(std::lround(l.fy * q.y / q.z + l.cy)) * l.w + size_t(std::lround(l.fx * q.x / q.z + l.cx));
                    const float w = std::pow(face, 6.0f);
                    for (int c = 0; c < 3; ++c) colour[c] += w * in[k].rgb[3 * at + c];
                    W += w;
                }
                for (int c = 0; c < 3; ++c) out->colors[3 * i + c] = W > 0 ? (unsigned char)(colour[c] / W + 0.5f) : 128;
                out->positions[3 * i] = p.x; out->positions[3 * i + 1] = p.y; out->positions[3 * i + 2] = p.z;
                out->normals[3 * i] = n.x; out->normals[3 * i + 1] = n.y; out->normals[3 * i + 2] = n.z;
            }
        });
        out->cell = cell;
        out->seconds_mesh = now() - began;
        return 0;
    } catch (...) {
        const avc::Caught e;
        if (error && errorSize) std::snprintf(error, errorSize, "%s", e.what());
        avc_scan_mesh_free(out);
        return 1;
    }
}
