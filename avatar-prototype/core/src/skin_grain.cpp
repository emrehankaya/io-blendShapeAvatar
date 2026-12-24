// The person's own skin grain where no photo reached: port of tools/skin_detail.py (README, "Boyun ve omuz derisi").
// avatar_core_avatar.h says what it does. Not bit for bit the Python: its own random numbers, the forehead's spectrum
// measured on patches padded to a power of two, and the wide blurs (the brightness around a texel, the blotches) worked
// out on a picture four times smaller. tests/run.py ("skin grain") holds it to the Python's result statistically.
#include "avatar_core_avatar.h"
#include "caught.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using std::vector;

const double GRAIN_MM = 3.0;          // what is finer than this is grain
const double PATCH_MM = 9.0;          // the grain's patches' side
const double MOTTLE_MM = 14.0;        // the blotches: between GRAIN_MM and this
const double MOTTLE_PATCH_MM = 30.0;
const double INSIDE_MM = 8.0;         // how far inside the plain forehead the grain is taken: away from the brows and the hairline
const int GRAIN_TILE = 1024, MOTTLE_TILE = 512;
const float LW[3] = {0.2126f, 0.7152f, 0.0722f};

template <class F>
void parallel_for(int n, F fn) {
    int workers = std::max(1u, std::min(std::thread::hardware_concurrency(), 8u));
    if (n < 64 || workers == 1) {
        fn(0, n);
        return;
    }
    // In small pieces, each thread taking the next one that is left: a phone's cores are not equally fast.
    const int chunk = std::max(1, n / (workers * 6));
    std::atomic<int> next{0};
    auto run = [&] { for (int b; (b = next.fetch_add(chunk)) < n;) fn(b, std::min(n, b + chunk)); };
    vector<std::thread> pool;
    for (int k = 1; k < workers; ++k) pool.emplace_back(run);
    run();
    for (auto& t : pool) t.join();
}

inline int mirror(int i, int size) {            // BORDER_REFLECT_101
    if (size == 1) return 0;
    while (i < 0 || i >= size) i = i < 0 ? -i : 2 * (size - 1) - i;
    return i;
}

// Separable filter with mirrored borders (cv2's default): a Gaussian of `sigma` (8 sigma + 1 taps) or, with box > 0,
// a box of that many taps (cv2.blur).
void blur(vector<float>& img, int w, int h, int channels, double sigma, int box = 0) {
    int n = box > 0 ? box : int(std::lround(sigma * 8 + 1)) | 1, r = n / 2;
    vector<float> k(size_t(n), 1.0f / float(n));
    if (box <= 0) {
        double sum = 0;
        for (int i = 0; i < n; ++i) sum += k[size_t(i)] = float(std::exp(-double((i - r) * (i - r)) / (2 * sigma * sigma)));
        for (float& v : k) v = float(v / sum);
    }
    vector<float> tmp(img.size());
    parallel_for(h, [&](int y0, int y1) {
        vector<int> idx(size_t(w + 2 * r));
        for (int x = -r; x < w + r; ++x) idx[size_t(x + r)] = mirror(x, w) * channels;
        for (int y = y0; y < y1; ++y) {
            const float* row = &img[size_t(y) * w * channels];
            float* out = &tmp[size_t(y) * w * channels];
            for (int x = 0; x < w; ++x)
                for (int c = 0; c < channels; ++c) {
                    float s = 0;
                    for (int i = 0; i < n; ++i) s += k[size_t(i)] * row[idx[size_t(x + i)] + c];
                    out[x * channels + c] = s;
                }
        }
    });
    parallel_for(h, [&](int y0, int y1) {
        vector<float> acc(size_t(w) * channels);
        for (int y = y0; y < y1; ++y) {
            std::fill(acc.begin(), acc.end(), 0.0f);
            for (int i = 0; i < n; ++i) {
                const float* row = &tmp[size_t(mirror(y + i - r, h)) * w * channels];
                float ki = k[size_t(i)];
                for (size_t j = 0; j < acc.size(); ++j) acc[j] += ki * row[j];
            }
            std::memcpy(&img[size_t(y) * w * channels], acc.data(), acc.size() * sizeof(float));
        }
    });
}

// The same random numbers on every platform (splitmix64; the standard library's distributions differ between them).
struct Random {
    uint64_t state;
    explicit Random(uint64_t seed) : state(seed * 0x9E3779B97F4A7C15ULL + 0x2545F4914F6CDD1DULL) {}
    uint64_t next() {
        uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    double uniform() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }        // [0, 1)
    int below(int n) { return n <= 1 ? 0 : int(uniform() * n); }                         // [0, n)
    int between(int lo, int hi) { return lo + below(hi - lo + 1); }                      // [lo, hi]
    double normal() {
        double u = (double(next() >> 11) + 1.0) * (1.0 / 9007199254740993.0), v = uniform();
        return std::sqrt(-2.0 * std::log(u)) * std::cos(6.283185307179586 * v);
    }
    template <class T> void shuffle(vector<T>& v) {
        for (size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[size_t(below(int(i)))]);
    }
};

double median(vector<double> v) {
    if (v.empty()) return 0.0;
    size_t m = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + m, v.end());
    double hi = v[m];
    if (v.size() % 2) return hi;
    return 0.5 * (hi + *std::max_element(v.begin(), v.begin() + m));
}

template <class T>
vector<T> read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error("cannot read " + path);
    std::streamsize n = f.tellg();
    f.seekg(0);
    vector<T> v(size_t(n) / sizeof(T));
    f.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * sizeof(T)));
    return v;
}

void write_file(const std::string& path, const void* data, size_t bytes) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) throw std::runtime_error("cannot write " + path);
    size_t done = std::fwrite(data, 1, bytes, f);
    std::fclose(f);
    if (done != bytes) throw std::runtime_error("cannot write " + path);
}

// ---------------------------------------------------------------- where the texels lie

struct Drawing {
    vector<float> uv, positions;            // per drawn vertex: texture coordinates (rows count down), place (m)
    vector<uint32_t> index;
    struct Part { std::string name; size_t first, count; };
    vector<Part> parts;
    const Part* part(const std::string& name) const {
        for (const Part& p : parts)
            if (p.name == name) return &p;
        return nullptr;
    }
};

// Where each texel of a part's picture lies on the avatar (m), and which texels the part covers (skin_detail.texel_places).
void texel_places(const Drawing& d, const Drawing::Part& part, int S, vector<float>& place, vector<uint8_t>& mask) {
    place.assign(size_t(S) * S * 3, 0.0f);
    mask.assign(size_t(S) * S, 0);
    for (size_t t = part.first; t + 2 < part.first + part.count; t += 3) {
        double x[3], y[3];
        const float* p[3];
        for (int k = 0; k < 3; ++k) {
            uint32_t v = d.index[t + size_t(k)];
            x[k] = d.uv[2 * v] * S;
            y[k] = d.uv[2 * v + 1] * S;
            p[k] = &d.positions[3 * size_t(v)];
        }
        double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        if (std::fabs(area) < 1e-12) continue;
        int c0 = std::max(int(std::floor(std::min({x[0], x[1], x[2]}) - 0.5)), 0), c1 = std::min(int(std::ceil(std::max({x[0], x[1], x[2]}) - 0.5)), S - 1);
        int r0 = std::max(int(std::floor(std::min({y[0], y[1], y[2]}) - 0.5)), 0), r1 = std::min(int(std::ceil(std::max({y[0], y[1], y[2]}) - 0.5)), S - 1);
        for (int r = r0; r <= r1; ++r)
            for (int c = c0; c <= c1; ++c) {
                double qx = c + 0.5, qy = r + 0.5;
                double b0 = ((x[1] - qx) * (y[2] - qy) - (x[2] - qx) * (y[1] - qy)) / area;
                double b1 = ((x[2] - qx) * (y[0] - qy) - (x[0] - qx) * (y[2] - qy)) / area;
                double b2 = 1.0 - b0 - b1;
                if (b0 < 0 || b1 < 0 || b2 < 0) continue;
                size_t i = size_t(r) * S + c;
                mask[i] = 1;
                for (int k = 0; k < 3; ++k) place[3 * i + k] = float(b0 * p[0][k] + b1 * p[1][k] + b2 * p[2][k]);
            }
    }
}

// How much skin a texel covers along the picture's rows (mmx) and columns (mmy), mm, smoothed over 9 texels; where
// unknown, the median (skin_detail.mm_per_texel).
void mm_per_texel(const vector<float>& place, const vector<uint8_t>& mask, int S, vector<float>& mmx, vector<float>& mmy) {
    const size_t px = size_t(S) * S;
    for (int axis = 0; axis < 2; ++axis) {
        vector<float>& out = axis == 0 ? mmx : mmy;
        out.assign(px, std::nanf(""));
        const size_t step = axis == 0 ? 1 : size_t(S);
        vector<double> all;
        for (int r = 0; r < S; ++r)
            for (int c = 0; c < S; ++c) {
                if ((axis == 0 && c == S - 1) || (axis == 1 && r == S - 1)) continue;
                size_t i = size_t(r) * S + c, j = i + step;
                if (!mask[i] || !mask[j]) continue;
                double dx = place[3 * j] - place[3 * i], dy = place[3 * j + 1] - place[3 * i + 1], dz = place[3 * j + 2] - place[3 * i + 2];
                out[i] = float(1000.0 * std::sqrt(dx * dx + dy * dy + dz * dz));
                all.push_back(out[i]);
            }
        if (all.empty()) {
            std::fill(out.begin(), out.end(), 1.0f);
            continue;
        }
        const double seam = 5.0 * median(all);              // seams of the picture
        all.clear();
        vector<float> num(px, 0.0f), den(px, 0.0f);
        for (size_t i = 0; i < px; ++i)
            if (std::isfinite(out[i]) && out[i] <= seam) {
                num[i] = out[i];
                den[i] = 1.0f;
                all.push_back(out[i]);
            }
        const float fallback = float(median(all));
        blur(num, S, S, 1, 0, 9);
        blur(den, S, S, 1, 0, 9);
        for (size_t i = 0; i < px; ++i) out[i] = den[i] > 0.05f ? num[i] / std::max(den[i], 1e-6f) : fallback;
    }
}

// scipy's binary_erosion with its cross, `iterations` times, outside the picture counting as false: what lies more
// than that many steps (city-block) from anything false.
vector<uint8_t> erode(const vector<uint8_t>& in, int w, int h, int iterations) {
    const int far = 1 << 28;
    vector<int> d(in.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            size_t i = size_t(y) * w + x;
            if (!in[i]) { d[i] = 0; continue; }
            int up = y > 0 ? d[i - size_t(w)] : 0, left = x > 0 ? d[i - 1] : 0;
            d[i] = std::min(far, std::min(up, left) + 1);
        }
    for (int y = h - 1; y >= 0; --y)
        for (int x = w - 1; x >= 0; --x) {
            size_t i = size_t(y) * w + x;
            if (!d[i]) continue;
            int down = y < h - 1 ? d[i + size_t(w)] : 0, right = x < w - 1 ? d[i + 1] : 0;
            d[i] = std::min(d[i], std::min(down, right) + 1);
        }
    vector<uint8_t> out(in.size());
    for (size_t i = 0; i < in.size(); ++i) out[i] = d[i] > iterations;
    return out;
}

// cv2.dilate with a square of side 2 * r + 1.
vector<uint8_t> dilate(const vector<uint8_t>& in, int w, int h, int r) {
    vector<uint8_t> rows(in.size(), 0), out(in.size(), 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (in[size_t(y) * w + x])
                for (int k = std::max(0, x - r); k <= std::min(w - 1, x + r); ++k) rows[size_t(y) * w + k] = 1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (rows[size_t(y) * w + x])
                for (int k = std::max(0, y - r); k <= std::min(h - 1, y + r); ++k) out[size_t(k) * w + x] = 1;
    return out;
}

// ---------------------------------------------------------------- the grain's tiles

using cplx = std::complex<double>;

void fft(cplx* a, int n, bool inverse) {           // in place, n a power of two; the inverse is not divided by n
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (int len = 2; len <= n; len <<= 1) {
        double angle = 2 * 3.141592653589793 / len * (inverse ? 1 : -1);
        cplx wl(std::cos(angle), std::sin(angle));
        for (int i = 0; i < n; i += len) {
            cplx w(1);
            for (int k = 0; k < len / 2; ++k) {
                cplx u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

void fft2(vector<cplx>& a, int n, bool inverse) {
    parallel_for(n, [&](int r0, int r1) {
        for (int r = r0; r < r1; ++r) fft(&a[size_t(r) * n], n, inverse);
    });
    parallel_for(n, [&](int c0, int c1) {
        vector<cplx> col(static_cast<size_t>(n));
        for (int c = c0; c < c1; ++c) {
            for (int r = 0; r < n; ++r) col[size_t(r)] = a[size_t(r) * n + c];
            fft(col.data(), n, inverse);
            for (int r = 0; r < n; ++r) a[size_t(r) * n + c] = col[size_t(r)];
        }
    });
}

inline double fftfreq(int k, int n) { return (k < (n + 1) / 2 ? k : k - n) / double(n); }

// A tile of grain with the patches' statistics and none of their shapes (skin_detail.grain_tile): random phases under
// the patches' mean spectrum, made the same in every direction, then given the patches' distribution of values (pores
// darken more than anything brightens; clipped at 2.2 standard deviations, so no lone dark or bright speck) and their
// colour (each channel's share of the brightness). Patches: p x p x 3. Returns size x size x 3.
vector<float> grain_tile(const vector<vector<float>>& patches, int p, int size, Random& rng) {
    const size_t pp = size_t(p) * p;
    int P = 1;
    while (P < p) P <<= 1;
    vector<double> win(static_cast<size_t>(p));
    for (int i = 0; i < p; ++i) win[size_t(i)] = p > 1 ? 0.5 - 0.5 * std::cos(2 * 3.141592653589793 * i / (p - 1)) : 1.0;
    double win2 = 0;
    for (int y = 0; y < p; ++y)
        for (int x = 0; x < p; ++x) win2 += win[size_t(y)] * win[size_t(y)] * win[size_t(x)] * win[size_t(x)];
    vector<double> power(size_t(P) * P, 0.0);
    vector<cplx> f(size_t(P) * P);
    vector<float> lum(pp);
    for (const vector<float>& g : patches) {
        double mean = 0;
        for (size_t i = 0; i < pp; ++i) mean += lum[i] = LW[0] * g[3 * i] + LW[1] * g[3 * i + 1] + LW[2] * g[3 * i + 2];
        mean /= double(pp);
        std::fill(f.begin(), f.end(), cplx(0));
        for (int y = 0; y < p; ++y)
            for (int x = 0; x < p; ++x) f[size_t(y) * P + x] = (lum[size_t(y) * p + x] - mean) * win[size_t(y)] * win[size_t(x)];
        fft2(f, P, false);
        for (size_t i = 0; i < f.size(); ++i) power[i] += std::norm(f[i]);
    }
    // Padded to P the spectrum is sampled more finely; its mean over the frequencies stays the same (Parseval).
    for (double& v : power) v *= double(pp) / (double(P) * P) / (double(patches.size()) * win2);
    // The same in every direction: the mean by distance from the spectrum's centre, in 59 rings out to 0.75.
    const int B = 60;
    vector<double> sum(B + 1, 0.0), ring(B + 1, 0.0);
    for (int y = 0; y < P; ++y)
        for (int x = 0; x < P; ++x) {
            double r = std::hypot(fftfreq(y, P), fftfreq(x, P));
            int k = std::min(int(std::floor(r / (0.75 / (B - 1)))) + 1, B);      // np.digitize
            sum[size_t(k)] += power[size_t(y) * P + x];
            ring[size_t(k)] += 1;
        }
    vector<double> mean(B);
    for (int k = 1; k <= B; ++k) mean[size_t(k - 1)] = ring[size_t(k)] > 0 ? sum[size_t(k)] / ring[size_t(k)] : 0.0;
    auto amplitude = [&](double r) {                    // np.interp over the rings' edges
        double at = r / (0.75 / (B - 1));
        if (at >= B - 1) return std::sqrt(mean[B - 1]);
        int k = int(at);
        double t = at - k;
        return std::sqrt(mean[size_t(k)] * (1 - t) + mean[size_t(k + 1)] * t);
    };
    const size_t N = size_t(size) * size;
    vector<cplx> noise(N);
    for (cplx& v : noise) v = cplx(rng.normal(), 0.0);
    fft2(noise, size, false);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) noise[size_t(y) * size + x] *= amplitude(std::hypot(fftfreq(y, size), fftfreq(x, size)));
    fft2(noise, size, true);
    // The patches' distribution of values, rank for rank.
    vector<float> values;
    values.reserve(patches.size() * pp);
    double s1 = 0, s2 = 0;
    for (const vector<float>& g : patches) {
        double m = 0;
        for (size_t i = 0; i < pp; ++i) m += LW[0] * g[3 * i] + LW[1] * g[3 * i + 1] + LW[2] * g[3 * i + 2];
        m /= double(pp);
        for (size_t i = 0; i < pp; ++i) {
            float v = float(LW[0] * g[3 * i] + LW[1] * g[3 * i + 1] + LW[2] * g[3 * i + 2] - m);
            values.push_back(v);
            s1 += v;
            s2 += double(v) * v;
        }
    }
    std::sort(values.begin(), values.end());
    const double n = double(values.size()), spread = std::sqrt(std::max(s2 / n - (s1 / n) * (s1 / n), 0.0));
    for (float& v : values) v = float(std::min(std::max(double(v), -2.2 * spread), 2.2 * spread));
    vector<uint32_t> order(N);
    for (size_t i = 0; i < N; ++i) order[i] = uint32_t(i);
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return noise[a].real() < noise[b].real(); });
    vector<float> tile_lum(N);
    for (size_t i = 0; i < N; ++i)
        tile_lum[order[i]] = values[size_t(double(i) * (n - 1) / double(N - 1))];
    // The colour: each channel against the brightness, a straight line through the patches' values.
    double share[3] = {0, 0, 0}, ll = 0;
    for (const vector<float>& g : patches) {
        double m[3] = {0, 0, 0};
        for (size_t i = 0; i < pp; ++i)
            for (int c = 0; c < 3; ++c) m[c] += g[3 * i + size_t(c)] / double(pp);
        for (size_t i = 0; i < pp; ++i) {
            double d[3] = {g[3 * i] - m[0], g[3 * i + 1] - m[1], g[3 * i + 2] - m[2]};
            double l = LW[0] * d[0] + LW[1] * d[1] + LW[2] * d[2];
            for (int c = 0; c < 3; ++c) share[c] += d[c] * l;
            ll += l * l;
        }
    }
    vector<float> tile(N * 3);
    for (size_t i = 0; i < N; ++i)
        for (int c = 0; c < 3; ++c) tile[3 * i + size_t(c)] = float(tile_lum[i] * share[c] / std::max(ll, 1e-12));
    return tile;
}

// ---------------------------------------------------------------- laying the grain

// One axis of cv2.resize: INTER_AREA when it shrinks, INTER_CUBIC when it grows. src: n values, `stride` apart.
void resample(const float* src, int n, size_t stride, float* dst, int m, size_t dstride, int channels) {
    const double scale = double(n) / m;
    for (int j = 0; j < m; ++j) {
        float acc[3] = {0, 0, 0};
        if (scale > 1.0) {
            double a = j * scale, b = a + scale;
            for (int i = int(a); i < n && i < b; ++i) {
                double w = (std::min(b, i + 1.0) - std::max(a, double(i))) / scale;
                if (w <= 0) continue;
                for (int c = 0; c < channels; ++c) acc[c] += float(w) * src[size_t(i) * stride + size_t(c)];
            }
        } else {
            double x = (j + 0.5) * scale - 0.5;
            int i0 = int(std::floor(x));
            double t = x - i0;
            const double A = -0.75;
            double w[4] = {((A * (t + 1) - 5 * A) * (t + 1) + 8 * A) * (t + 1) - 4 * A, ((A + 2) * t - (A + 3)) * t * t + 1,
                           ((A + 2) * (1 - t) - (A + 3)) * (1 - t) * (1 - t) + 1, 0};
            w[3] = 1 - w[0] - w[1] - w[2];
            for (int k = 0; k < 4; ++k) {
                int i = std::min(std::max(i0 - 1 + k, 0), n - 1);
                for (int c = 0; c < channels; ++c) acc[c] += float(w[k]) * src[size_t(i) * stride + size_t(c)];
            }
        }
        for (int c = 0; c < channels; ++c) dst[size_t(j) * dstride + size_t(c)] = acc[c];
    }
}

struct Box { int x0, y0, w, h; };

// Grain over the texels in `target` from p x p crops of the tile (each patch_mm square), as skin_detail.lay_grain:
// patches on a jittered grid whose step follows the texels' size, each scaled to its place's size (mmx across, mmy
// down), flipped at random and weighted by a Hann window; the sum is divided by the root of the windows' squares, so
// that the grain keeps its strength where patches overlap. Adds gain times the result to `laid` (box-sized, 3 channels).
void lay_grain(const vector<uint8_t>& target, const vector<float>& mmx, const vector<float>& mmy, int S, const Box& box,
               const vector<float>& tile, int T, int p, double patch_mm, int crops, double gain, Random& rng, vector<float>& laid) {
    vector<int> ys, xs;
    vector<double> sizes;
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x)
            if (target[size_t(y) * S + x]) {
                ys.push_back(y);
                xs.push_back(x);
                sizes.push_back(std::max(double(mmx[size_t(y) * S + x]), 1e-3));
            }
    if (ys.empty()) return;
    vector<std::pair<int, int>> origins(static_cast<size_t>(crops));
    for (auto& o : origins) o = {rng.below(T - p), rng.below(T - p)};
    const int step = std::max(4, int(0.5 * patch_mm / median(sizes)));
    sizes.clear();
    // Patch centres: the first of every 7th target texel in each cell of the grid ...
    vector<std::pair<int, int>> centres;
    {
        const int cells_x = S / step + 1;
        vector<uint8_t> taken(size_t(cells_x) * cells_x, 0);
        for (size_t i = 0; i < ys.size(); i += 7) {
            size_t cell = size_t(ys[i] / step) * cells_x + size_t(xs[i] / step);
            if (taken[cell]) continue;
            taken[cell] = 1;
            centres.emplace_back(ys[i], xs[i]);
        }
    }
    // ... and a finer grid where the texels are large, so that their patches, smaller in texels, still cover it.
    const size_t first = centres.size();
    for (size_t c = 0; c < first; ++c) {
        int y = centres[c].first, x = centres[c].second;
        double local = 0.5 * patch_mm / std::max(double(std::min(mmx[size_t(y) * S + x], mmy[size_t(y) * S + x])), 1e-3);
        if (local >= step * 0.75) continue;
        int k = int(std::ceil(step / local));
        for (int i = 0; i < k; ++i)
            for (int j = 0; j < k; ++j) {
                int yy = y + int((i - k / 2.0) * local), xx = x + int((j - k / 2.0) * local);
                if (yy >= 0 && yy < S && xx >= 0 && xx < S && target[size_t(yy) * S + xx]) centres.emplace_back(yy, xx);
            }
    }
    // Where each patch goes, how large, from which crop and which way round.
    struct Patch { int y0, x0, pw, ph, crop; bool fx, fy; };
    vector<Patch> placed;
    placed.reserve(centres.size());
    for (auto [y, x] : centres) {
        y = std::min(std::max(y + rng.between(-step / 3, step / 3), 0), S - 1);
        x = std::min(std::max(x + rng.between(-step / 3, step / 3), 0), S - 1);
        Patch q;
        q.pw = std::max(4, int(std::nearbyint(patch_mm / std::max(double(mmx[size_t(y) * S + x]), 1e-3))));
        q.ph = std::max(4, int(std::nearbyint(patch_mm / std::max(double(mmy[size_t(y) * S + x]), 1e-3))));
        q.crop = rng.below(crops);
        q.fx = rng.uniform() < 0.5;
        q.fy = rng.uniform() < 0.5;
        q.y0 = y - q.ph / 2;
        q.x0 = x - q.pw / 2;
        placed.push_back(q);
    }
    auto hann = [](int n) {                             // np.hanning(n + 2)[1:-1]: never zero
        vector<float> w(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) w[size_t(i)] = float(0.5 - 0.5 * std::cos(2 * 3.141592653589793 * (i + 1) / (n + 1)));
        return w;
    };
    // The windows' squares first: what every texel's sum is divided by depends on where the patches lie, not on them.
    const size_t bpx = size_t(box.w) * box.h;
    vector<float> weight2(bpx, 0.0f);
    for (const Patch& q : placed) {
        vector<float> wy = hann(q.ph), wx = hann(q.pw);
        for (int r = std::max(q.y0, box.y0); r < std::min(q.y0 + q.ph, box.y0 + box.h); ++r)
            for (int c = std::max(q.x0, box.x0); c < std::min(q.x0 + q.pw, box.x0 + box.w); ++c) {
                float w = wy[size_t(r - q.y0)] * wx[size_t(c - q.x0)];
                weight2[size_t(r - box.y0) * box.w + size_t(c - box.x0)] += w * w;
            }
    }
    // Where a single patch's edge is all there is, dividing by its small weight would make its edge a line.
    for (float& w : weight2) w = float(gain) / std::sqrt(std::max(w, 0.3f));
    vector<float> across, patch;
    for (const Patch& q : placed) {
        if (q.y0 >= box.y0 + box.h || q.y0 + q.ph <= box.y0 || q.x0 >= box.x0 + box.w || q.x0 + q.pw <= box.x0) continue;
        const float* crop = &tile[(size_t(origins[size_t(q.crop)].first) * T + size_t(origins[size_t(q.crop)].second)) * 3];
        across.assign(size_t(p) * q.pw * 3, 0.0f);
        for (int r = 0; r < p; ++r) resample(crop + size_t(r) * T * 3, p, 3, &across[size_t(r) * q.pw * 3], q.pw, 3, 3);
        patch.assign(size_t(q.ph) * q.pw * 3, 0.0f);
        for (int c = 0; c < q.pw; ++c) resample(&across[size_t(c) * 3], p, size_t(q.pw) * 3, &patch[size_t(c) * 3], q.ph, size_t(q.pw) * 3, 3);
        vector<float> wy = hann(q.ph), wx = hann(q.pw);
        for (int r = std::max(q.y0, box.y0); r < std::min(q.y0 + q.ph, box.y0 + box.h); ++r)
            for (int c = std::max(q.x0, box.x0); c < std::min(q.x0 + q.pw, box.x0 + box.w); ++c) {
                int pr = r - q.y0, pc = c - q.x0;
                int sr = q.fy ? q.ph - 1 - pr : pr, sc = q.fx ? q.pw - 1 - pc : pc;
                size_t at = size_t(r - box.y0) * box.w + size_t(c - box.x0);
                float w = wy[size_t(pr)] * wx[size_t(pc)] * weight2[at];
                const float* v = &patch[(size_t(sr) * q.pw + size_t(sc)) * 3];
                for (int k = 0; k < 3; ++k) laid[3 * at + size_t(k)] += w * v[k];
            }
    }
}

struct Source {
    vector<float> tile, mottle;     // GRAIN_TILE and MOTTLE_TILE square, 3 channels; mottle may be empty
    int p = 0, q = 0;               // the patches' sides in the tiles' texels
};

// The grain over one part's picture (rgba, S x S): where `reached` (may be NULL) is low and the part covers.
int grain_over(const Drawing& d, const std::string& name, int S, unsigned char* rgba, const unsigned char* reached, const Source& src,
               double strength, double mottle_gain, Random& rng) {
    const Drawing::Part* part = d.part(name);
    if (!part) return 0;
    vector<float> place, mmx, mmy;
    vector<uint8_t> mask;
    texel_places(d, *part, S, place, mask);
    mm_per_texel(place, mask, S, mmx, mmy);
    vector<float>().swap(place);
    const size_t px = size_t(S) * S;
    vector<float> share(px);
    for (size_t i = 0; i < px; ++i) share[i] = mask[i] ? 1.0f - (reached ? reached[i] / 255.0f : 0.0f) : 0.0f;
    blur(share, S, S, 1, 2.0);
    vector<uint8_t> target(px);
    int count = 0;
    Box box = {S, S, 0, 0};
    int x1 = -1, y1 = -1;
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x) {
            size_t i = size_t(y) * S + x;
            target[i] = share[i] > 0.01f;
            count += target[i];
        }
    vector<uint8_t> wider = dilate(target, S, S, 2);
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x)
            if (wider[size_t(y) * S + x]) {
                box.x0 = std::min(box.x0, x); box.y0 = std::min(box.y0, y);
                x1 = std::max(x1, x); y1 = std::max(y1, y);
            }
    if (x1 < 0) return 0;
    box.w = x1 - box.x0 + 1;
    box.h = y1 - box.y0 + 1;
    vector<float> laid(size_t(box.w) * box.h * 3, 0.0f);
    lay_grain(wider, mmx, mmy, S, box, src.tile, GRAIN_TILE, src.p, PATCH_MM, 400, 1.0, rng, laid);
    if (!src.mottle.empty())
        lay_grain(wider, mmx, mmy, S, box, src.mottle, MOTTLE_TILE, src.q, MOTTLE_PATCH_MM, 200, mottle_gain, rng, laid);
    parallel_for(box.h, [&](int r0, int r1) {
        for (int r = r0; r < r1; ++r)
            for (int c = 0; c < box.w; ++c) {
                size_t i = size_t(r + box.y0) * S + size_t(c + box.x0), at = size_t(r) * box.w + size_t(c);
                if (share[i] <= 0.0f) continue;
                for (int k = 0; k < 3; ++k) {
                    double v = std::exp(std::log(rgba[4 * i + size_t(k)] + 8.0) + strength * share[i] * laid[3 * at + size_t(k)]) - 8.0;
                    rgba[4 * i + size_t(k)] = (unsigned char)std::nearbyint(std::min(std::max(v, 0.0), 255.0));
                }
            }
    });
    return count;
}

// The grain and the blotches of the forehead's plain skin, as tiles (the first half of skin_detail.main).
bool grain_source(const Drawing& d, const avc_texture* texture, Random& rng, Source& out, avc_skin_grain_report& report) {
    const int S = texture->size;
    const size_t px = size_t(S) * S;
    const unsigned char* rgb = texture->rgb;
    vector<float> place, mmx, mmy;
    vector<uint8_t> mask;
    texel_places(d, *d.part("M_Face"), S, place, mask);
    mm_per_texel(place, mask, S, mmx, mmy);
    vector<double> values;
    for (size_t i = 0; i < px; ++i)
        if (mask[i]) values.push_back(mmx[i]);
    if (values.empty()) return false;
    const int per_mm = std::max(1, int(std::nearbyint(1.0 / median(values))));
    auto lum_at = [&](size_t i) { return LW[0] * rgb[3 * i] + LW[1] * rgb[3 * i + 1] + LW[2] * rgb[3 * i + 2]; };

    // Plain skin the photos reached in full with nothing on it (skin_detail.plain_skin): as bright as the skin around
    // (no beard, brow, lash, nostril), not red (no lip); well inside such skin. (The phones keep the hair of the head
    // out of the skin's picture.) The brightness around is worked out on a picture four times smaller.
    double tone[3] = {0, 0, 0};
    for (int c = 0; c < 3; ++c) {
        values.clear();
        for (size_t i = 0; i < px; ++i)
            if (mask[i] && texture->reached[i] > 0.98 * 255) values.push_back(rgb[3 * i + size_t(c)]);
        if (values.empty()) return false;
        tone[c] = median(values);
    }
    const double tone_lum = LW[0] * tone[0] + LW[1] * tone[1] + LW[2] * tone[2];
    const int s4 = S / 4;
    vector<float> around(size_t(s4) * s4, 0.0f);
    for (int y = 0; y < s4 * 4; ++y)
        for (int x = 0; x < s4 * 4; ++x) around[size_t(y / 4) * s4 + size_t(x / 4)] += lum_at(size_t(y) * S + x) / 16.0f;
    blur(around, s4, s4, 1, 6.0 * per_mm / 4.0);
    auto around_at = [&](int y, int x) {                // back to full size, as cv2.resize(INTER_LINEAR)
        double fy = std::min(std::max((y + 0.5) / 4 - 0.5, 0.0), double(s4 - 1)), fx = std::min(std::max((x + 0.5) / 4 - 0.5, 0.0), double(s4 - 1));
        int ya = int(fy), xa = int(fx), yb = std::min(ya + 1, s4 - 1), xb = std::min(xa + 1, s4 - 1);
        double ty = fy - ya, tx = fx - xa;
        return (around[size_t(ya) * s4 + xa] * (1 - tx) + around[size_t(ya) * s4 + xb] * tx) * (1 - ty) +
               (around[size_t(yb) * s4 + xa] * (1 - tx) + around[size_t(yb) * s4 + xb] * tx) * ty;
    };
    vector<uint8_t> plain(px, 0);
    const double red = 1.25 * tone[0] / std::max(tone[1], 1.0);
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x) {
            size_t i = size_t(y) * S + x;
            if (!mask[i] || texture->reached[i] <= 0.99 * 255) continue;
            double l = lum_at(i);
            bool redder = rgb[3 * i] / std::max(double(rgb[3 * i + 1]), 1.0) > red;
            plain[i] = l > 0.88 * around_at(y, x) && !redder && l > 0.75 * tone_lum;
        }
    plain = erode(plain, S, S, std::max(2, per_mm / 2));
    // Only the forehead, from 15 mm over the eyes up: the cheeks and the lip's top carry the beard's shadow even where
    // shaven, and their grain on a neck reads as stubble. (Y is up in the drawing's coordinates.)
    double eyes = 0;
    int eye_parts = 0;
    for (const Drawing::Part& part : d.parts) {
        if (part.name.size() < 7 || part.name.compare(part.name.size() - 7, 7, ":sclera") != 0) continue;
        vector<uint32_t> ids(d.index.begin() + long(part.first), d.index.begin() + long(part.first + part.count));
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        double y = 0;
        for (uint32_t v : ids) y += d.positions[3 * size_t(v) + 1];
        eyes += y / double(ids.size());
        ++eye_parts;
    }
    if (!eye_parts) return false;
    eyes /= eye_parts;
    size_t in_plain = 0;
    values.clear();
    for (size_t i = 0; i < px; ++i) {
        plain[i] = plain[i] && place[3 * i + 1] > eyes + 0.015;
        if (plain[i]) { ++in_plain; values.push_back(std::sqrt(double(mmx[i]) * mmy[i])); }
    }
    vector<float>().swap(place);
    if (in_plain == 0) return false;
    const vector<uint8_t> forehead = plain;         // the blotches, coarser than a hair, come from all of it
    // Only its middle: at its edges lie the brows' and the hairline's hairs, which on a neck read as stubble.
    const double texel_mm = median(values);
    vector<uint8_t> inner;
    auto well_inside = [&](double margin) {
        inner = erode(forehead, S, S, int(std::nearbyint(margin / texel_mm)));
        size_t in_inner = 0;
        for (uint8_t v : inner) in_inner += v;
        if (in_inner > 0.1 * double(std::count(forehead.begin(), forehead.end(), uint8_t(1)))) { plain = inner; in_plain = in_inner; }
        else { plain = forehead; in_plain = size_t(std::count(forehead.begin(), forehead.end(), uint8_t(1))); }
    };
    well_inside(INSIDE_MM);
    values.clear();
    for (size_t i = 0; i < px; ++i)
        if (plain[i]) values.push_back(std::sqrt(double(mmx[i]) * mmy[i]));
    const double src_mm = median(values);
    report.source_mm = src_mm;

    // The grain: the colour, in log, less its blur; worked out round the forehead only.
    const double sigma = GRAIN_MM / src_mm;
    int fx0 = S, fy0 = S, fx1 = -1, fy1 = -1;
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x)
            if (forehead[size_t(y) * S + x]) { fx0 = std::min(fx0, x); fy0 = std::min(fy0, y); fx1 = std::max(fx1, x); fy1 = std::max(fy1, y); }
    const int margin = int(std::ceil(4 * sigma)) + 2;
    const Box g = {std::max(fx0 - margin, 0), std::max(fy0 - margin, 0), 0, 0};
    const int gw = std::min(fx1 + margin, S - 1) - g.x0 + 1, gh = std::min(fy1 + margin, S - 1) - g.y0 + 1;
    vector<float> log_c(size_t(gw) * gh * 3), grain;
    for (int y = 0; y < gh; ++y)
        for (int x = 0; x < gw; ++x)
            for (int c = 0; c < 3; ++c)
                log_c[(size_t(y) * gw + x) * 3 + size_t(c)] = std::log(rgb[(size_t(y + g.y0) * S + size_t(x + g.x0)) * 3 + size_t(c)] + 8.0f);
    grain = log_c;
    blur(grain, gw, gh, 3, sigma);
    for (size_t i = 0; i < grain.size(); ++i) grain[i] = log_c[i] - grain[i];
    vector<float>().swap(log_c);
    auto grain_at = [&](int y, int x) { return &grain[(size_t(y - g.y0) * gw + size_t(x - g.x0)) * 3]; };
    auto glum = [&](int y, int x) { const float* v = grain_at(y, x); return LW[0] * v[0] + LW[1] * v[1] + LW[2] * v[2]; };
    auto all_in = [&](const vector<int>& t, int w, int y, int x, int n) {
        return t[size_t(y + n) * (w + 1) + size_t(x + n)] - t[size_t(y) * (w + 1) + size_t(x + n)] - t[size_t(y + n) * (w + 1) + size_t(x)] + t[size_t(y) * (w + 1) + size_t(x)];
    };
    // A low or a lined forehead may hold too few such patches: then nearer to its edges and smaller ones, before giving up (one
    // of five people's neck and shoulders had stayed as smooth as plastic).
    vector<vector<float>> samples;
    vector<double> calmness;
    int p = 0;
    for (const auto& [margin, patch_mm] : {std::pair<double, double>{INSIDE_MM, PATCH_MM}, {5.0, PATCH_MM}, {5.0, 6.0}, {3.0, 4.5}}) {
    if (margin != INSIDE_MM) well_inside(margin);
    double s1 = 0, s2 = 0;
    vector<int> spots;
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x)
            if (plain[size_t(y) * S + x]) {
                double v = glum(y, x);
                s1 += v; s2 += v * v;
                spots.push_back(y * S + x);
            }
    const double spread = std::sqrt(std::max(s2 / double(in_plain) - (s1 / double(in_plain)) * (s1 / double(in_plain)), 1e-12));
    p = std::max(4, int(std::nearbyint(patch_mm / src_mm)));
    // Plain-skin patches: summed table of `plain`, for "all of the patch is plain".
    vector<int> table(size_t(S + 1) * (S + 1), 0);
    for (int y = 0; y < S; ++y)
        for (int x = 0; x < S; ++x)
            table[size_t(y + 1) * (S + 1) + size_t(x + 1)] = plain[size_t(y) * S + x] + table[size_t(y) * (S + 1) + size_t(x + 1)] +
                                                              table[size_t(y + 1) * (S + 1) + size_t(x)] - table[size_t(y) * (S + 1) + size_t(x)];
    rng.shuffle(spots);
    samples.clear();
    calmness.clear();
    int odd = 0;
    vector<float> g_lum(size_t(p) * p);
    for (int at : spots) {
        int y = at / S - p / 2, x = at % S - p / 2;
        if (y < 0 || x < 0 || y + p > S || x + p > S || all_in(table, S, y, x, p) != p * p) continue;
        // Patches with a highlight's spot (bright), a stray hair or a scar's line (a long dark stroke) carry something a
        // neck has not: left out. Pores are dark too, but small and many.
        double m = 0, v2 = 0, top = -1e9;
        int dark = 0;
        for (int r = 0; r < p; ++r)
            for (int c = 0; c < p; ++c) {
                double v = g_lum[size_t(r) * p + c] = float(glum(y + r, x + c));
                m += v; v2 += v * v; top = std::max(top, v);
                dark += v < -2.5 * spread;
            }
        m /= double(p) * p;
        double sd = std::sqrt(std::max(v2 / (double(p) * p) - m * m, 0.0));
        if (top > 3.5 * spread || dark > 0.04 * p * p || sd > 1.4 * spread) { ++odd; continue; }
        vector<float> s(size_t(p) * p * 3);
        double cm = 0, c2 = 0;
        for (int r = 0; r < p; ++r)
            for (int c = 0; c < p; ++c) {
                const float* v = grain_at(y + r, x + c);
                float* o = &s[(size_t(r) * p + c) * 3];
                for (int k = 0; k < 3; ++k) o[k] = float(std::min(std::max(double(v[k]), -3.0 * spread), 2.0 * spread));
                double l = LW[0] * o[0] + LW[1] * o[1] + LW[2] * o[2];
                cm += l; c2 += l * l;
            }
        cm /= double(p) * p;
        calmness.push_back(std::sqrt(std::max(c2 / (double(p) * p) - cm * cm, 0.0)));
        samples.push_back(std::move(s));
        if (samples.size() >= 400) break;
    }
    report.left_out = odd;
    if (samples.size() >= 20) break;
    }
    report.plain_texels = int(in_plain);
    if (samples.size() < 20) {
        report.patches = int(samples.size());
        return false;
    }
    // Of those, the calmer 60 %: a patch with a stray hair, a scar or a wrinkle varies more than one of pores alone.
    vector<size_t> order(samples.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return calmness[a] < calmness[b]; });
    vector<vector<float>> calm;
    for (size_t i = 0; i < std::max<size_t>(20, size_t(0.6 * samples.size())); ++i) calm.push_back(std::move(samples[order[i]]));
    double strength = 0;
    for (const vector<float>& s : calm) {
        double m = 0, v2 = 0;
        for (float v : s) { m += v; v2 += double(v) * v; }
        m /= double(s.size());
        strength += std::sqrt(std::max(v2 / double(s.size()) - m * m, 0.0)) / double(calm.size());
    }
    // (Under a fringe the forehead carries the locks' shadows, twice as strong as any plain skin's grain: tools/skin_detail.py, MOST_GRAIN.)
    const double MOST_GRAIN = 0.020;
    if (strength > MOST_GRAIN) {
        for (vector<float>& s : calm) for (float& v : s) v = float(v * MOST_GRAIN / strength);
        strength = MOST_GRAIN;
    }
    report.patches = int(calm.size());
    report.grain_log = strength;
    out.p = p;
    out.tile = grain_tile(calm, p, GRAIN_TILE, rng);
    vector<float>().swap(grain);

    // The blotches: the same, a band coarser (GRAIN_MM to MOTTLE_MM), on a picture four times smaller.
    const double big = MOTTLE_MM / src_mm;
    const int m4 = (int(std::ceil(4 * big)) + 8) / 4 * 4;
    const int bx0 = std::max(fx0 - m4, 0) / 4 * 4, by0 = std::max(fy0 - m4, 0) / 4 * 4;
    const int bw = (std::min(fx1 + m4, S - 1) - bx0 + 1) / 4, bh = (std::min(fy1 + m4, S - 1) - by0 + 1) / 4;
    const int q = int(std::nearbyint(MOTTLE_PATCH_MM / (4 * src_mm)));
    vector<vector<float>> blotches;
    if (bw > q && bh > q && q >= 4) {
        vector<float> small(size_t(bw) * bh * 3, 0.0f), fine, coarse;
        for (int y = 0; y < bh * 4; ++y)
            for (int x = 0; x < bw * 4; ++x)
                for (int c = 0; c < 3; ++c)
                    small[(size_t(y / 4) * bw + size_t(x / 4)) * 3 + size_t(c)] += std::log(rgb[(size_t(y + by0) * S + size_t(x + bx0)) * 3 + size_t(c)] + 8.0f) / 16.0f;
        fine = small;
        coarse = small;
        blur(fine, bw, bh, 3, sigma / 4);
        blur(coarse, bw, bh, 3, big / 4);
        for (size_t i = 0; i < small.size(); ++i) small[i] = fine[i] - coarse[i];
        vector<int> ftable(size_t(bw + 1) * (bh + 1), 0);
        vector<int> fspots;
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x) {
                int v = forehead[size_t(by0 + 4 * y) * S + size_t(bx0 + 4 * x)];       // cv2.resize(INTER_NEAREST)
                ftable[size_t(y + 1) * (bw + 1) + size_t(x + 1)] = v + ftable[size_t(y) * (bw + 1) + size_t(x + 1)] +
                                                                   ftable[size_t(y + 1) * (bw + 1) + size_t(x)] - ftable[size_t(y) * (bw + 1) + size_t(x)];
                if (v) fspots.push_back(y * bw + x);
            }
        rng.shuffle(fspots);
        for (int at : fspots) {
            int y = at / bw - q / 2, x = at % bw - q / 2;
            if (y >= 0 && x >= 0 && y + q <= bh && x + q <= bw && all_in(ftable, bw, y, x, q) > 0.9 * q * q) {
                vector<float> s(size_t(q) * q * 3);
                for (int r = 0; r < q; ++r)
                    std::memcpy(&s[size_t(r) * q * 3], &small[(size_t(y + r) * bw + size_t(x)) * 3], size_t(q) * 3 * sizeof(float));
                blotches.push_back(std::move(s));
            }
            if (blotches.size() >= 200) break;
        }
    }
    report.blotches = int(blotches.size());
    if (blotches.size() >= 10) {
        out.q = q;
        out.mottle = grain_tile(blotches, q, MOTTLE_TILE, rng);
    }
    return true;
}

void set_error(char* error, size_t size, const std::string& message) {
    if (!error || size == 0) return;
    std::strncpy(error, message.c_str(), size - 1);
    error[size - 1] = '\0';
}

} // namespace

avc_skin_grain_options avc_default_skin_grain_options(void) {
    avc_skin_grain_options o = {};
    o.strength = 1.5;
    o.mottle_gain = 0.15;
    o.back_size = 1024;
    o.seed = 0;
    return o;
}

int avc_add_skin_grain(const avc_texture* texture, const avc_skin_grain_options* options, const char* static_dir,
                       const char* out_dir, avc_skin_grain_report* report, char* error, size_t error_size) {
    avc_skin_grain_report r = {};
    try {
        auto started = std::chrono::steady_clock::now();
        if (!texture || !texture->rgb || !static_dir || !out_dir) throw std::runtime_error("nothing to lay the grain on");
        if (!texture->reached) throw std::runtime_error("the texture says nothing of where the photos reached");
        const avc_skin_grain_options opt = options ? *options : avc_default_skin_grain_options();
        const std::string shared = static_dir, out = out_dir;
        Drawing d;
        d.uv = read_file<float>(shared + "/uvs.f32");
        d.index = read_file<uint32_t>(shared + "/indices.u32");
        d.positions = read_file<float>(out + "/positions.f32");
        if (d.positions.size() / 3 != d.uv.size() / 2) throw std::runtime_error("the avatar's positions do not match the drawing data");
        for (uint32_t v : d.index)
            if (size_t(v) >= d.uv.size() / 2) throw std::runtime_error("the drawing data's triangles do not match its vertices");
        std::ifstream parts(shared + "/parts.txt");
        if (!parts) throw std::runtime_error("drawing data not found in " + shared);
        for (std::string line; std::getline(parts, line);) {
            std::istringstream in(line);
            Drawing::Part p;
            std::string material;
            if (in >> p.name >> material >> p.first >> p.count && p.first + p.count <= d.index.size()) d.parts.push_back(p);
        }
        if (!d.part("M_Face")) throw std::runtime_error("the drawing data has no face part");

        Random rng(opt.seed);
        Source src;
        const bool grain = grain_source(d, texture, rng, src, r);
        if (!grain && !opt.back_base) {             // with a picture for the back of the head, that is still to be written
            r.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            if (report) *report = r;
            return 0;
        }
        const int S = texture->size;
        vector<unsigned char> rgba(size_t(S) * S * 4);
        for (size_t i = 0; i < size_t(S) * S; ++i) {
            for (int c = 0; c < 3; ++c) rgba[4 * i + size_t(c)] = texture->rgb[3 * i + size_t(c)];
            rgba[4 * i + 3] = 255;
        }
        if (grain) r.face_texels = grain_over(d, "M_Face", S, rgba.data(), texture->reached, src, opt.strength, opt.mottle_gain, rng);
        write_file(out + "/M_Face.rgba", rgba.data(), rgba.size());

        // The back of the head is drawn in the tone; it gets a picture of the tone with the grain.
        const int B = opt.back_size > 0 ? opt.back_size : 1024;
        std::string back_line;
        if (d.part("M_BackHead")) {
            rgba.assign(size_t(B) * B * 4, 255);
            for (size_t i = 0; i < size_t(B) * B; ++i)
                for (int c = 0; c < 3; ++c)
                    rgba[4 * i + size_t(c)] = (unsigned char)std::nearbyint(std::min(std::max(double(texture->skin_tone[c]), 0.0), 255.0));
            if (opt.back_base && opt.back_base_size > 1) {
                const int from = opt.back_base_size;
                for (int y = 0; y < B; ++y) for (int x = 0; x < B; ++x) {
                    const double u = std::min(std::max((x + 0.5) * from / B - 0.5, 0.0), from - 1.001), v = std::min(std::max((y + 0.5) * from / B - 0.5, 0.0), from - 1.001);
                    const int x0 = int(u), y0 = int(v);
                    const double fu = u - x0, fv = v - y0;
                    const unsigned char* p = opt.back_base + (size_t(y0) * size_t(from) + size_t(x0)) * 3;
                    const size_t down = size_t(from) * 3;
                    for (size_t c = 0; c < 3; ++c)
                        rgba[(size_t(y) * size_t(B) + size_t(x)) * 4 + c] = (unsigned char)std::nearbyint((p[c] * (1 - fu) + p[c + 3] * fu) * (1 - fv) + (p[c + down] * (1 - fu) + p[c + down + 3] * fu) * fv);
                }
            }
            if (grain) r.back_texels = grain_over(d, "M_BackHead", B, rgba.data(), nullptr, src, opt.strength, opt.mottle_gain, rng);
            write_file(out + "/M_BackHead.rgba", rgba.data(), rgba.size());
            // Its line in the avatar's job points at the picture.
            std::ifstream in(out + "/avatar.job");
            if (!in) throw std::runtime_error("cannot read " + out + "/avatar.job");
            std::ostringstream job;
            for (std::string line; std::getline(in, line);) {
                std::istringstream words(line);
                vector<std::string> f;
                for (std::string w; words >> w;) f.push_back(w);
                if (f.size() >= 12 && f[0] == "part" && f[1] == "M_BackHead") {
                    f[9] = out + "/M_BackHead.rgba";
                    f[10] = f[11] = std::to_string(B);
                    line.clear();
                    for (size_t i = 0; i < f.size(); ++i) line += (i ? " " : "") + f[i];
                }
                job << line << "\n";
            }
            in.close();
            std::string text = job.str();
            write_file(out + "/avatar.job", text.data(), text.size());
        }
        r.laid = grain;
        r.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        if (report) *report = r;
        return 0;
    } catch (...) {
        const avc::Caught e;
        set_error(error, error_size, e.what());
        if (report) *report = r;
        return 1;
    }
}
