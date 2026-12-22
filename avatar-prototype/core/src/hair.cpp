// Port of avatarproto/hair.py (observe, shell, curtain, bake); tools/compare_hair.py checks it against the Python
// result on the same capture. The reasons for every step are written there; the comments here say what is done.
#include "avatar_core_hair.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "internal.h"
#include "caught.h"

namespace {

using std::vector;

const double EDGE = 0.06;          // the shell reaches down to this (smoothed) amount of hair
const double MOST = 0.06;          // metres: hair on the head stands no further off the scalp than this
const double MOST_LONG = 0.10;     // ...and hair that hangs down beside the neck no further off the neck and the shoulders
const int LONG_LEAST = 25;         // hair seen over this many vertices below the mouth's height is hair that hangs down
const double FACING_LEAST = 0.35;  // how squarely a piece of scalp has to face a camera for that photo to say anything about it
const double LEAST_WEIGHT = 1.5;   // how much the photos have to have seen of a vertex to speak for it
const double NEAR = 0.05;
enum : uint8_t { OTHER = 0, HAIR = 1, BODY_SKIN = 2, FACE_SKIN = 3 };

template <class F>
void parallel_for(int n, F fn) {
    int workers = int(std::max(1u, std::min(std::thread::hardware_concurrency(), 8u)));
    if (n < 64 || workers == 1) {
        fn(0, n);
        return;
    }
    vector<std::thread> pool;
    int chunk = (n + workers - 1) / workers;
    for (int b = 0; b < n; b += chunk) pool.emplace_back(fn, b, std::min(n, b + chunk));
    for (auto& t : pool) t.join();
}

inline double clip(double x, double lo, double hi) { return std::min(std::max(x, lo), hi); }

double median(vector<double> v) {          // numpy's: the mean of the two middle ones for an even count
    if (v.empty()) return 0;
    size_t m = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + m, v.end());
    double hi = v[m];
    if (v.size() % 2) return hi;
    return 0.5 * (hi + *std::max_element(v.begin(), v.begin() + m));
}

double percentile(vector<double> v, double q) {          // numpy's default: linear between ranks
    std::sort(v.begin(), v.end());
    double pos = q / 100.0 * double(v.size() - 1);
    size_t lo = size_t(std::floor(pos)), hi = std::min(lo + 1, v.size() - 1);
    return v[lo] + (v[hi] - v[lo]) * (pos - double(lo));
}

struct Cam {
    int w = 0, h = 0;
    double fx = 1, fy = 1, cx = 0, cy = 0, R[9], t[3];

    explicit Cam(const avc_hair_view& v) : w(v.width), h(v.height), fx(v.fx), fy(v.fy), cx(v.cx), cy(v.cy) {
        std::memcpy(R, v.R, sizeof(R));
        std::memcpy(t, v.t, sizeof(t));
    }
    void point(const double* p, double* c) const {
        for (int r = 0; r < 3; ++r) c[r] = R[3 * r] * p[0] + R[3 * r + 1] * p[1] + R[3 * r + 2] * p[2] + t[r];
    }
    void direction(const double* n, double* c) const {
        for (int r = 0; r < 3; ++r) c[r] = R[3 * r] * n[0] + R[3 * r + 1] * n[1] + R[3 * r + 2] * n[2];
    }
};

// How much of the triangle with corners a, b, c (camera coordinates) each corner has in what shows under the centre
// of pixel (col, row): the weights to mix anything the corners carry. False when the pixel's centre is off the triangle.
bool corner_weights(const Cam& v, const double* a, const double* b, const double* c, int col, int row, double w[3]) {
    const double* p[3] = {a, b, c};
    double x[3], y[3];
    for (int j = 0; j < 3; ++j) {
        x[j] = v.fx * p[j][0] / p[j][2] + v.cx;
        y[j] = v.fy * p[j][1] / p[j][2] + v.cy;
    }
    double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (std::fabs(area) < 1e-12) return false;
    double qx = col + 0.5, qy = row + 0.5;
    double b0 = ((x[1] - qx) * (y[2] - qy) - (x[2] - qx) * (y[1] - qy)) / area;
    double b1 = ((x[2] - qx) * (y[0] - qy) - (x[0] - qx) * (y[2] - qy)) / area;
    double b2 = 1.0 - b0 - b1;
    w[0] = b0 / p[0][2]; w[1] = b1 / p[1][2]; w[2] = b2 / p[2][2];
    double sum = w[0] + w[1] + w[2];
    if (std::fabs(sum) < 1e-300) return false;
    for (int j = 0; j < 3; ++j) w[j] /= sum;
    return true;
}

// The nearest surface along every pixel's ray, and (with `id`) which triangle it is.
struct Picture {
    int w = 0, h = 0;
    vector<float> z;
    vector<int> id;

    Picture(int width, int height, bool ids) : w(width), h(height), z(size_t(width) * height, std::numeric_limits<float>::max()) {
        if (ids) id.assign(size_t(width) * height, -1);
    }

    // corner(k, j): the camera coordinates of corner j of triangle k; name(k): what goes to `id` for it.
    template <class Corner, class Name>
    void draw(const Cam& v, size_t count, Corner corner, Name name) {
        for (size_t k = 0; k < count; ++k) {
            double x[3], y[3], iz[3];
            bool ok = true;
            for (int j = 0; j < 3; ++j) {
                const double* c = corner(k, j);
                if (c[2] <= NEAR) { ok = false; break; }
                x[j] = v.fx * c[0] / c[2] + v.cx;
                y[j] = v.fy * c[1] / c[2] + v.cy;
                iz[j] = 1.0 / c[2];
            }
            if (!ok) continue;
            double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (std::fabs(area) < 1e-12) continue;
            int c0 = std::max(int(std::floor(std::min({x[0], x[1], x[2]}) - 0.5)), 0), c1 = std::min(int(std::ceil(std::max({x[0], x[1], x[2]}) - 0.5)), w - 1);
            int r0 = std::max(int(std::floor(std::min({y[0], y[1], y[2]}) - 0.5)), 0), r1 = std::min(int(std::ceil(std::max({y[0], y[1], y[2]}) - 0.5)), h - 1);
            for (int r = r0; r <= r1; ++r)
                for (int c = c0; c <= c1; ++c) {
                    double qx = c + 0.5, qy = r + 0.5;
                    double b0 = ((x[1] - qx) * (y[2] - qy) - (x[2] - qx) * (y[1] - qy)) / area;
                    double b1 = ((x[2] - qx) * (y[0] - qy) - (x[0] - qx) * (y[2] - qy)) / area;
                    double b2 = 1.0 - b0 - b1;
                    if (b0 < 0 || b1 < 0 || b2 < 0) continue;
                    float depth = float(1.0 / (b0 * iz[0] + b1 * iz[1] + b2 * iz[2]));
                    size_t at = size_t(r) * w + c;
                    if (depth < z[at]) {
                        z[at] = depth;
                        if (!id.empty()) id[at] = name(k);
                    }
                }
        }
    }
};

// scipy.ndimage.gaussian_filter for one-channel float images: the kernel reaches four sigma, the image is mirrored
// at its borders (the border pixel twice).
void gaussian(vector<float>& img, int w, int h, double sigma_x, double sigma_y, bool wrap_x = false, bool repeat_y = false) {
    auto kernel = [](double sigma) {
        int r = int(4.0 * sigma + 0.5);
        vector<float> k(size_t(2 * r + 1));
        double sum = 0;
        for (int i = -r; i <= r; ++i) sum += k[size_t(i + r)] = float(std::exp(-0.5 * i * i / (sigma * sigma)));
        for (float& value : k) value = float(value / sum);
        return k;
    };
    auto mirror = [](int i, int size) {
        while (i < 0 || i >= size) i = i < 0 ? -i - 1 : 2 * size - 1 - i;
        return i;
    };
    const vector<float> kx = kernel(sigma_x), ky = kernel(sigma_y);
    const int rx = int(kx.size() / 2), ry = int(ky.size() / 2);
    vector<float> tmp(img.size());
    parallel_for(h, [&](int y0, int y1) {
        vector<int> idx(size_t(w + 2 * rx));
        for (int x = -rx; x < w + rx; ++x) idx[size_t(x + rx)] = wrap_x ? ((x % w) + w) % w : mirror(x, w);
        for (int y = y0; y < y1; ++y) {
            const float* row = &img[size_t(y) * w];
            float* out = &tmp[size_t(y) * w];
            for (int x = 0; x < w; ++x) {
                float s = 0;
                for (int i = 0; i <= 2 * rx; ++i) s += kx[size_t(i)] * row[idx[size_t(x + i)]];
                out[x] = s;
            }
        }
    });
    parallel_for(h, [&](int y0, int y1) {
        vector<float> acc(size_t(w), 0.0f);
        for (int y = y0; y < y1; ++y) {
            std::fill(acc.begin(), acc.end(), 0.0f);
            for (int i = 0; i <= 2 * ry; ++i) {
                int yy = y + i - ry;
                yy = repeat_y ? std::min(std::max(yy, 0), h - 1) : mirror(yy, h);
                const float* row = &tmp[size_t(yy) * w];
                float k = ky[size_t(i)];
                for (int x = 0; x < w; ++x) acc[size_t(x)] += k * row[x];
            }
            std::memcpy(&img[size_t(y) * w], acc.data(), size_t(w) * sizeof(float));
        }
    });
}

// Close to a Gaussian blur of this sigma, at a cost that does not grow with it: three means over boxes, one after
// the other. Outside the image there is nothing (zero). For the wide blurs that fill in what no photo saw, where the
// blurred picture is always divided by the blurred "is there anything", so that neither the border nor the small
// difference from a true Gaussian shows.
void wide_blur(vector<float>& img, int w, int h, int channels, double sigma) {
    const int n = 3;
    double ideal = std::sqrt(12.0 * sigma * sigma / n + 1.0);
    int lower = int(std::floor(ideal));
    if (lower % 2 == 0) --lower;
    int upper = lower + 2;
    int with_lower = int(std::lround((12.0 * sigma * sigma - n * lower * lower - 4.0 * n * lower - 3.0 * n) / (-4.0 * lower - 4.0)));
    vector<float> tmp(img.size());
    for (int pass = 0; pass < n; ++pass) {
        const int r = ((pass < with_lower ? lower : upper) - 1) / 2;
        const float scale = 1.0f / float(2 * r + 1);
        parallel_for(h, [&](int y0, int y1) {                // along the rows
            vector<float> run((size_t(channels)));
            for (int y = y0; y < y1; ++y) {
                const float* row = &img[size_t(y) * w * channels];
                float* out = &tmp[size_t(y) * w * channels];
                std::fill(run.begin(), run.end(), 0.0f);
                for (int x = 0; x <= std::min(r, w - 1); ++x)
                    for (int c = 0; c < channels; ++c) run[size_t(c)] += row[x * channels + c];
                for (int x = 0; x < w; ++x) {
                    for (int c = 0; c < channels; ++c) out[x * channels + c] = run[size_t(c)] * scale;
                    int in = x + r + 1, gone = x - r;
                    for (int c = 0; c < channels; ++c) {
                        if (in < w) run[size_t(c)] += row[in * channels + c];
                        if (gone >= 0) run[size_t(c)] -= row[gone * channels + c];
                    }
                }
            }
        });
        const int stride = w * channels;
        parallel_for(stride, [&](int i0, int i1) {           // down the columns
            vector<float> run(size_t(i1 - i0), 0.0f);
            for (int y = 0; y <= std::min(r, h - 1); ++y)
                for (int i = i0; i < i1; ++i) run[size_t(i - i0)] += tmp[size_t(y) * stride + i];
            for (int y = 0; y < h; ++y) {
                float* out = &img[size_t(y) * stride];
                for (int i = i0; i < i1; ++i) out[i] = run[size_t(i - i0)] * scale;
                int in = y + r + 1, gone = y - r;
                if (in < h)
                    for (int i = i0; i < i1; ++i) run[size_t(i - i0)] += tmp[size_t(in) * stride + i];
                if (gone >= 0)
                    for (int i = i0; i < i1; ++i) run[size_t(i - i0)] -= tmp[size_t(gone) * stride + i];
            }
        });
    }
}

// For the pixels of the rows that hold a `wanted` pixel: the nearest pixel where `set` is (its index in the picture,
// -1 when there is none) and how far it is, in pixels.
void nearest_set(const vector<uint8_t>& set, const vector<uint8_t>& wanted, int w, int h, vector<int>& nearest, vector<float>& far) {
    nearest.assign(size_t(w) * h, -1);
    far.assign(size_t(w) * h, 0.0f);
    // In every column: the row of the nearest set pixel of that column.
    vector<int> in_column(size_t(w) * h, -1);
    parallel_for(w, [&](int x0, int x1) {
        for (int x = x0; x < x1; ++x) {
            int last = -1;
            for (int y = 0; y < h; ++y) {
                if (set[size_t(y) * w + x]) last = y;
                in_column[size_t(y) * w + x] = last;
            }
            last = -1;
            for (int y = h - 1; y >= 0; --y) {
                if (set[size_t(y) * w + x]) last = y;
                int& best = in_column[size_t(y) * w + x];
                if (last >= 0 && (best < 0 || last - y < y - best)) best = last;
            }
        }
    });
    // Along every row: the lowest of the parabolas that stand on those distances (Felzenszwalb and Huttenlocher).
    parallel_for(h, [&](int y0, int y1) {
        vector<int> v(size_t(w) + 1);
        vector<double> z(size_t(w) + 2), f(size_t(w), 0.0);
        for (int y = y0; y < y1; ++y) {
            bool any = false;
            for (int x = 0; x < w && !any; ++x) any = wanted[size_t(y) * w + x] != 0;
            if (!any) continue;
            int k = -1;
            for (int q = 0; q < w; ++q) {
                int row = in_column[size_t(y) * w + q];
                if (row < 0) continue;
                f[size_t(q)] = double(y - row) * double(y - row);
                if (k < 0) {
                    k = 0; v[0] = q; z[0] = -1e300; z[1] = 1e300;
                    continue;
                }
                double s;
                for (;;) {
                    int p = v[size_t(k)];
                    s = ((f[size_t(q)] + double(q) * q) - (f[size_t(p)] + double(p) * p)) / (2.0 * q - 2.0 * p);
                    if (s <= z[size_t(k)] && k > 0) --k;
                    else break;
                }
                ++k;
                v[size_t(k)] = q; z[size_t(k)] = s; z[size_t(k) + 1] = 1e300;
            }
            if (k < 0) continue;
            int at = 0;
            for (int x = 0; x < w; ++x) {
                while (z[size_t(at) + 1] < x) ++at;
                int q = v[size_t(at)];
                nearest[size_t(y) * w + x] = in_column[size_t(y) * w + q] * w + q;
                far[size_t(y) * w + x] = float(std::sqrt(double(x - q) * (x - q) + f[size_t(q)]));
            }
        }
    });
}

// Which class every pixel of a photo is (the masks stretched over it, the nearest value).
vector<uint8_t> classes(const avc_hair_view& v) {
    const int w = v.width, h = v.height;
    vector<uint8_t> out(size_t(w) * h, OTHER);
    parallel_for(h, [&](int r0, int r1) {
        for (int r = r0; r < r1; ++r)
            for (int c = 0; c < w; ++c) {
                auto at = [&](const float* m, int mw, int mh) {
                    if (!m || mw < 1 || mh < 1) return 0.0f;
                    int x = std::min(int(c * (double(mw) / w)), mw - 1), y = std::min(int(r * (double(mh) / h)), mh - 1);
                    return m[size_t(y) * mw + x];
                };
                uint8_t k = OTHER;
                if (at(v.hair_mask, v.hw, v.hh) > 0.5f) k = HAIR;
                if (at(v.body_mask, v.bw, v.bh) > 0.5f) k = BODY_SKIN;
                if (at(v.face_mask, v.fw, v.fh) > 0.5f) k = FACE_SKIN;
                out[size_t(r) * w + c] = k;
            }
    });
    return out;
}

// ---------------------------------------------------------------- the head

struct Head {
    const avc_template* tpl = nullptr;
    int N = 0;
    vector<double> P, vn;            // the fitted points and their normals (from every triangle of the template)
    vector<int> tri_index;           // the head's triangles (the skin's and the back of the head's), as indices into the template's
    vector<uint8_t> is_head_tri;     // per triangle of the template
    vector<uint8_t> on_head;         // per vertex
    vector<int> degree, adj_start, adj;   // the head's vertices that share an edge with each vertex

    Head(const avc_template* t, const float* points) : tpl(t), N(t->N), P(points, points + size_t(t->N) * 3), vn(size_t(t->N) * 3, 0.0) {
        for (size_t k = 0; k < tpl->tris.size(); k += 3) {
            const double *a = &P[3 * size_t(tpl->tris[k])], *b = &P[3 * size_t(tpl->tris[k + 1])], *c = &P[3 * size_t(tpl->tris[k + 2])];
            double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            double fn[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
            for (int j = 0; j < 3; ++j)
                for (int d = 0; d < 3; ++d) vn[3 * size_t(tpl->tris[k + j]) + d] += fn[d];
        }
        for (int i = 0; i < N; ++i) {
            double* n = &vn[3 * size_t(i)];
            double len = std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-12);
            n[0] /= len; n[1] /= len; n[2] /= len;
        }
        tri_index = tpl->skin_tris;
        tri_index.insert(tri_index.end(), tpl->skin_extra_tris.begin(), tpl->skin_extra_tris.end());
        is_head_tri.assign(tpl->tris.size() / 3, 0);
        on_head.assign(size_t(N), 0);
        vector<std::pair<int, int>> edges;
        for (int k : tri_index) {
            is_head_tri[size_t(k)] = 1;
            const int* tri = &tpl->tris[3 * size_t(k)];
            for (int j = 0; j < 3; ++j) {
                on_head[size_t(tri[j])] = 1;
                edges.emplace_back(tri[j], tri[(j + 1) % 3]);
                edges.emplace_back(tri[(j + 1) % 3], tri[j]);
            }
        }
        std::sort(edges.begin(), edges.end());
        edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
        degree.assign(size_t(N), 0);
        for (auto& e : edges) ++degree[size_t(e.first)];
        adj_start.assign(size_t(N) + 1, 0);
        for (int i = 0; i < N; ++i) adj_start[size_t(i) + 1] = adj_start[size_t(i)] + degree[size_t(i)];
        adj.resize(edges.size());
        for (size_t e = 0; e < edges.size(); ++e) adj[e] = edges[e].second;       // sorted by the first, so already in place
    }

    const int* tri(int k) const { return &tpl->tris[3 * size_t(k)]; }

    // One smoothing step over the head's surface, `times` over: every vertex half way towards the mean of its neighbours.
    void smooth(vector<double>& x, int times) const {
        vector<double> next(x.size());
        for (int pass = 0; pass < times; ++pass) {
            for (int i = 0; i < N; ++i) {
                double lap = degree[size_t(i)] * x[size_t(i)];
                for (int e = adj_start[size_t(i)]; e < adj_start[size_t(i) + 1]; ++e) lap -= x[size_t(adj[size_t(e)])];
                next[size_t(i)] = x[size_t(i)] - 0.5 * lap / std::max(degree[size_t(i)], 1);
            }
            x.swap(next);
        }
    }

    // Values on the head's vertices that are not `known`, as smooth as the surface allows between the known ones (and
    // pulled, a little, towards `towards`): conjugate gradients on the surface's Laplacian.
    void carry(const vector<uint8_t>& known, vector<double>& values, double pull = 0.0, double towards = 0.0) const {
        vector<int> slot(size_t(N), -1), free;
        for (int i = 0; i < N; ++i)
            if (on_head[size_t(i)] && !known[size_t(i)]) {
                slot[size_t(i)] = int(free.size());
                free.push_back(i);
            }
        const size_t F = free.size();
        if (F == 0) return;
        vector<double> b(F, pull * towards), diagonal(F), x(F, 0.0), r(F), z(F), p(F), Ap(F);
        double norm = 0;
        for (size_t i = 0; i < F; ++i) {
            int g = free[i];
            diagonal[i] = degree[size_t(g)] + pull;
            for (int e = adj_start[size_t(g)]; e < adj_start[size_t(g) + 1]; ++e)
                if (known[size_t(adj[size_t(e)])]) b[i] += values[size_t(adj[size_t(e)])];
            norm += b[i] * b[i];
        }
        if (norm > 0) {
            auto times = [&](const vector<double>& in, vector<double>& out) {
                for (size_t i = 0; i < F; ++i) {
                    int g = free[i];
                    double s = diagonal[i] * in[i];
                    for (int e = adj_start[size_t(g)]; e < adj_start[size_t(g) + 1]; ++e) {
                        int j = slot[size_t(adj[size_t(e)])];
                        if (j >= 0) s -= in[size_t(j)];
                    }
                    out[i] = s;
                }
            };
            r = b;
            double rz = 0;
            for (size_t i = 0; i < F; ++i) { z[i] = r[i] / diagonal[i]; rz += r[i] * z[i]; }
            p = z;
            for (int it = 0; it < 20000; ++it) {
                times(p, Ap);
                double pAp = 0;
                for (size_t i = 0; i < F; ++i) pAp += p[i] * Ap[i];
                if (!(pAp > 0)) break;
                double alpha = rz / pAp, left = 0, next = 0;
                for (size_t i = 0; i < F; ++i) {
                    x[i] += alpha * p[i];
                    r[i] -= alpha * Ap[i];
                    left += r[i] * r[i];
                }
                if (left <= 1e-22 * norm) break;
                for (size_t i = 0; i < F; ++i) { z[i] = r[i] / diagonal[i]; next += r[i] * z[i]; }
                double beta = next / rz;
                rz = next;
                for (size_t i = 0; i < F; ++i) p[i] = z[i] + beta * p[i];
            }
        }
        for (size_t i = 0; i < F; ++i) values[size_t(free[i])] = x[i];
    }
};

// The ears: the head's thin parts at its sides (a vertex whose own back lies a few millimetres behind it, well off
// the head's middle), with the two rings of vertices round those.
vector<uint8_t> ear_vertices(const Head& head) {
    const int N = head.N;
    const double reach = 0.012;
    auto key = [&](const double* p) {
        long long ix = (long long)std::floor(p[0] / reach), iy = (long long)std::floor(p[1] / reach), iz = (long long)std::floor(p[2] / reach);
        return (ix * 73856093LL) ^ (iy * 19349663LL) ^ (iz * 83492791LL);
    };
    std::unordered_map<long long, vector<int>> grid;
    vector<int> verts;
    vector<double> xs;
    for (int i = 0; i < N; ++i)
        if (head.on_head[size_t(i)]) {
            verts.push_back(i);
            xs.push_back(head.P[3 * size_t(i)]);
            grid[key(&head.P[3 * size_t(i)])].push_back(i);
        }
    const double middle = median(xs);
    vector<uint8_t> ear(size_t(N), 0);
    parallel_for(int(verts.size()), [&](int i0, int i1) {
        for (int i = i0; i < i1; ++i) {
            int a = verts[size_t(i)];
            const double *pa = &head.P[3 * size_t(a)], *na = &head.vn[3 * size_t(a)];
            if (!(std::fabs(pa[0] - middle) > 0.055)) continue;
            bool thin = false;
            for (int dx = -1; dx <= 1 && !thin; ++dx)
                for (int dy = -1; dy <= 1 && !thin; ++dy)
                    for (int dz = -1; dz <= 1 && !thin; ++dz) {
                        double q[3] = {pa[0] + dx * reach, pa[1] + dy * reach, pa[2] + dz * reach};
                        auto it = grid.find(key(q));
                        if (it == grid.end()) continue;
                        for (int j : it->second) {
                            const double *pj = &head.P[3 * size_t(j)], *nj = &head.vn[3 * size_t(j)];
                            double d[3] = {pj[0] - pa[0], pj[1] - pa[1], pj[2] - pa[2]};
                            if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > reach * reach) continue;
                            double behind = -(d[0] * na[0] + d[1] * na[1] + d[2] * na[2]);
                            double s[3] = {d[0] + behind * na[0], d[1] + behind * na[1], d[2] + behind * na[2]};
                            double beside = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
                            if (behind > 0.001 && behind < 0.009 && beside < 0.004 && nj[0] * na[0] + nj[1] * na[1] + nj[2] * na[2] < -0.2) {
                                thin = true;
                                break;
                            }
                        }
                    }
            ear[size_t(a)] = thin ? 1 : 0;
        }
    });
    for (int round = 0; round < 2; ++round) {
        vector<uint8_t> ring(size_t(N), 0);
        for (int k : head.tri_index) {
            const int* tri = head.tri(k);
            if (ear[size_t(tri[0])] || ear[size_t(tri[1])] || ear[size_t(tri[2])])
                for (int j = 0; j < 3; ++j) ring[size_t(tri[j])] = 1;
        }
        for (int i = 0; i < N; ++i)
            if (ring[size_t(i)] && std::fabs(head.P[3 * size_t(i)] - middle) > 0.055) ear[size_t(i)] = 1;
    }
    return ear;
}

// ---------------------------------------------------------------- what the photos say

struct Beyond {            // one pixel of hair that shows past the head's outline
    int tri;               // the head's triangle at the nearest pixel of the outline
    float reach, height;   // how far past it the hair shows (metres), and how high on the head that is
};

struct Seen {
    vector<double> hair, skin, thick, thick_weight;       // sums per vertex
    vector<Beyond> beyond;
    vector<uint8_t> ears;
    vector<double> hair_points;                           // where the depth sensor measured hair, in the head's own axes
    bool has_floor = false, has_brows = false;
    double floor = 0, brows = 0;                          // the heights of the mouth and of the brows on the head
    bool depth_seen = false;

    // The furthest the hair shows beyond the skull's outline next to every vertex. above: only what shows above that height.
    vector<double> outline(const Head& head, bool limited, double above) const {
        vector<double> out(size_t(head.N), 0.0);
        for (const Beyond& b : beyond) {
            if (limited && !(b.height > above)) continue;
            const int* tri = head.tri(b.tri);
            for (int j = 0; j < 3; ++j) out[size_t(tri[j])] = std::max(out[size_t(tri[j])], double(b.reach));
        }
        return out;
    }
};

Seen observe(const Head& head, const avc_hair_view* views, int view_count, const vector<vector<uint8_t>>& cls, bool use_depth) {
    const avc_template* tpl = head.tpl;
    const int N = head.N;
    Seen out;
    out.hair.assign(size_t(N), 0.0);
    out.skin.assign(size_t(N), 0.0);
    out.thick.assign(size_t(N), 0.0);
    out.thick_weight.assign(size_t(N), 0.0);
    out.ears = ear_vertices(head);
    vector<uint8_t> ear_tri(tpl->tris.size() / 3, 0);
    for (size_t k = 0; k < ear_tri.size(); ++k)
        ear_tri[k] = out.ears[size_t(tpl->tris[3 * k])] || out.ears[size_t(tpl->tris[3 * k + 1])] || out.ears[size_t(tpl->tris[3 * k + 2])];

    for (int k = 0; k < view_count; ++k) {
        const avc_hair_view& v = views[k];
        const Cam cam(v);
        const int w = v.width, h = v.height;
        const size_t px = size_t(w) * h;
        const vector<uint8_t>& c = cls[size_t(k)];
        vector<double> pc(size_t(N) * 3);
        for (int i = 0; i < N; ++i) cam.point(&head.P[3 * size_t(i)], &pc[3 * size_t(i)]);
        Picture drawn(w, h, true);
        drawn.draw(cam, tpl->draw_tris.size(),
                   [&](size_t t, int j) { return &pc[3 * size_t(tpl->tris[3 * size_t(tpl->draw_tris[t]) + j])]; },
                   [&](size_t t) { return tpl->draw_tris[t]; });

        // The head's surface under a pixel: its height on the head and how squarely it faces the camera.
        auto surface = [&](int row, int col, double& height, double& facing) {
            const int* tri = head.tri(drawn.id[size_t(row) * w + col]);
            double wt[3];
            if (!corner_weights(cam, &pc[3 * size_t(tri[0])], &pc[3 * size_t(tri[1])], &pc[3 * size_t(tri[2])], col, row, wt)) wt[0] = wt[1] = wt[2] = 1.0 / 3;
            double p[3] = {0, 0, 0}, n[3] = {0, 0, 0}, pcam[3], ncam[3];
            for (int j = 0; j < 3; ++j)
                for (int d = 0; d < 3; ++d) {
                    p[d] += wt[j] * head.P[3 * size_t(tri[j]) + d];
                    n[d] += wt[j] * head.vn[3 * size_t(tri[j]) + d];
                }
            double len = std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-12);
            cam.point(p, pcam);
            cam.direction(n, ncam);
            double distance = std::max(std::sqrt(pcam[0] * pcam[0] + pcam[1] * pcam[1] + pcam[2] * pcam[2]), 1e-9);
            facing = -(ncam[0] * pcam[0] + ncam[1] * pcam[1] + ncam[2] * pcam[2]) / (len * distance);
            height = p[2];
        };
        vector<float> facing(px, -2.0f);              // -2: not the head's skin
        parallel_for(h, [&](int r0, int r1) {
            for (int r = r0; r < r1; ++r)
                for (int col = 0; col < w; ++col) {
                    int id = drawn.id[size_t(r) * w + col];
                    if (id < 0 || !head.is_head_tri[size_t(id)]) continue;
                    double height, f;
                    surface(r, col, height, f);
                    facing[size_t(r) * w + col] = float(f);
                }
        });

        // The depth sensor's own offset in this photo: what the scalp's depth less the measured one is over bare
        // skin, squarely seen.
        const bool depth = use_depth && v.depth && v.dw > 0 && v.dh > 0;
        auto measured = [&](int r, int col) {
            int x = std::min(int(col * (double(v.dw) / w)), v.dw - 1), y = std::min(int(r * (double(v.dh) / h)), v.dh - 1);
            float d = v.depth[size_t(y) * v.dw + x];
            return std::isfinite(d) && d > 0.05f ? d : 0.0f;
        };
        double offset = 0;
        if (depth) {
            vector<double> off;
            for (int r = 0; r < h; ++r)
                for (int col = 0; col < w; ++col) {
                    size_t at = size_t(r) * w + col;
                    if (!(facing[at] > 0.7f) || c[at] != FACE_SKIN) continue;
                    float d = measured(r, col);
                    if (d > 0) off.push_back(double(drawn.z[at]) - d);
                }
            if (off.size() > 500) offset = median(off);
            out.depth_seen = true;
        }

        // What every pixel of the head says of the vertices under it.
        size_t taken = 0;
        for (int r = 0; r < h; ++r)
            for (int col = 0; col < w; ++col) {
                size_t at = size_t(r) * w + col;
                float d = depth ? measured(r, col) : 0.0f;
                if (depth && c[at] == HAIR && d > 0 && taken++ % 3 == 0) {          // every third: a point of the hair's surface
                    double z = d + offset;
                    double q[3] = {(col - cam.cx) / cam.fx * z - cam.t[0], (r - cam.cy) / cam.fy * z - cam.t[1], z - cam.t[2]};
                    for (int j = 0; j < 3; ++j) out.hair_points.push_back(cam.R[j] * q[0] + cam.R[3 + j] * q[1] + cam.R[6 + j] * q[2]);
                }
                const float f = facing[at];
                if (!(f > FACING_LEAST)) continue;
                const bool is_hair = c[at] == HAIR, is_skin = c[at] == FACE_SKIN || c[at] == BODY_SKIN;
                if (!is_hair && !is_skin) continue;
                const int* tri = head.tri(drawn.id[at]);
                const double weight = double(f) * f;
                vector<double>& sum = is_hair ? out.hair : out.skin;
                for (int j = 0; j < 3; ++j) sum[size_t(tri[j])] += weight / 3;
                if (is_hair && d > 0) {
                    double off = double(drawn.z[at]) - d - offset;
                    if (off < MOST_LONG * 1.5) {
                        double thick = clip(off * f, 0.0, MOST_LONG);
                        for (int j = 0; j < 3; ++j) {
                            out.thick[size_t(tri[j])] += weight * thick / 3;
                            out.thick_weight[size_t(tri[j])] += weight / 3;
                        }
                    }
                }
            }

        // Where the hair shows beyond the skull's outline: every such pixel belongs to the nearest pixel of what is
        // drawn of the head (shoulders too), and tells the scalp there how far the hair reaches past it. Not what
        // shows past an ear.
        vector<uint8_t> set(px), beyond(px);
        size_t any = 0;
        for (size_t at = 0; at < px; ++at) {
            set[at] = drawn.id[at] >= 0;
            beyond[at] = c[at] == HAIR && !set[at];
            any += beyond[at];
        }
        if (any) {
            vector<int> nearest;
            vector<float> far;
            nearest_set(set, beyond, w, h, nearest, far);
            for (size_t at = 0; at < px; ++at) {
                if (!beyond[at] || nearest[at] < 0) continue;
                size_t j = size_t(nearest[at]);
                int id = drawn.id[j];
                if (!head.is_head_tri[size_t(id)] || ear_tri[size_t(id)]) continue;
                double reach = double(far[at]) * drawn.z[j] / cam.fx;
                if (!(reach < MOST_LONG)) continue;
                double height, f;
                surface(int(j / size_t(w)), int(j % size_t(w)), height, f);
                out.beyond.push_back({id, float(reach), float(height)});
            }
        }

        // The mouth's height on the head (nothing below it is hair on a head with short hair) and the brows', from
        // the first photo whose landmarks fall on the head.
        if (!out.has_floor && v.landmarks) {
            auto height_at = [&](int landmark, double& height) {
                int col = int(std::nearbyint(v.landmarks[2 * landmark])), r = int(std::nearbyint(v.landmarks[2 * landmark + 1]));
                if (r < 0 || r >= h || col < 0 || col >= w || drawn.id[size_t(r) * w + col] < 0) return false;
                const int* tri = head.tri(drawn.id[size_t(r) * w + col]);
                double wt[3];
                if (!corner_weights(cam, &pc[3 * size_t(tri[0])], &pc[3 * size_t(tri[1])], &pc[3 * size_t(tri[2])], col, r, wt)) wt[0] = wt[1] = wt[2] = 1.0 / 3;
                height = wt[0] * head.P[3 * size_t(tri[0]) + 2] + wt[1] * head.P[3 * size_t(tri[1]) + 2] + wt[2] * head.P[3 * size_t(tri[2]) + 2];
                return true;
            };
            double height;
            if (height_at(13, height)) {
                out.floor = height;
                out.has_floor = true;
            }
            double sum = 0;
            int count = 0;
            for (int landmark : {105, 334})
                if (height_at(landmark, height)) { sum += height; ++count; }
            if (count) {
                out.brows = sum / count;
                out.has_brows = true;
            }
        }
    }
    return out;
}

// ---------------------------------------------------------------- the shell

struct Shell {
    vector<int> vertices;            // the head's vertices that carry hair
    vector<double> positions, normals;   // per shell vertex
    vector<int> tris;                // (T,3) into `vertices`
    vector<int> tri_index;           // the template's triangle of each
    vector<double> cover;            // per shell vertex, 0..1
    vector<double> thickness;        // per vertex of the head, metres
    bool hangs = false;
    int hair_vertices = 0, measured_vertices = 0, head_vertices = 0;
    double typical = 0, most = 0;
};

Shell make_shell(const Head& head, const Seen& seen, const vector<double>& outline, bool carry_hanging) {
    const int N = head.N;
    const vector<double>& P = head.P;
    auto x = [&](int i) { return P[3 * size_t(i)]; };
    auto y = [&](int i) { return P[3 * size_t(i) + 1]; };
    auto z = [&](int i) { return P[3 * size_t(i) + 2]; };
    const vector<uint8_t>& on = head.on_head;
    const double floor = seen.has_floor ? seen.floor : -std::numeric_limits<double>::infinity();

    // Is there hair over a vertex? Where the photos looked: by what they saw more of.
    vector<uint8_t> looked((size_t(N))), said_hair((size_t(N))), said_skin((size_t(N)));
    for (int i = 0; i < N; ++i) {
        double h = seen.hair[size_t(i)], s = seen.skin[size_t(i)];
        looked[size_t(i)] = h + s > LEAST_WEIGHT;
        said_hair[size_t(i)] = (looked[size_t(i)] && h > 0.6 * (h + s)) || (on[size_t(i)] && outline[size_t(i)] > 0.004);
        said_skin[size_t(i)] = looked[size_t(i)] && !said_hair[size_t(i)];
    }
    // No hair on the face itself: below the brows and within 55 degrees of straight ahead.
    if (seen.has_brows) {
        double ax = 0, ay = 0;
        int count = 0;
        for (int i = 0; i < N; ++i)
            if (on[size_t(i)] && z(i) > floor) { ax += x(i); ay += y(i); ++count; }
        ax /= std::max(count, 1);
        ay /= std::max(count, 1);
        for (int i = 0; i < N; ++i) {
            if (!on[size_t(i)] || !(z(i) < seen.brows)) continue;
            if (std::fabs(std::atan2(x(i) - ax, -(y(i) - ay)) * 180.0 / M_PI) < 55) {
                said_hair[size_t(i)] = 0;
                said_skin[size_t(i)] = 1;
            }
        }
    }
    // An ear the photos saw bare is bare all over, its back too; an ear they saw under hair is under it all over.
    vector<double> xs;
    for (int i = 0; i < N; ++i)
        if (on[size_t(i)]) xs.push_back(x(i));
    const double middle = median(xs);
    vector<uint8_t> ears((size_t(N)));
    for (int i = 0; i < N; ++i) ears[size_t(i)] = seen.ears[size_t(i)] && on[size_t(i)];
    for (int side = 0; side < 2; ++side) {
        auto mine = [&](int i) { return ears[size_t(i)] && (side == 0 ? x(i) < middle : x(i) >= middle); };
        double h = 0, s = 0;
        for (int i = 0; i < N; ++i)
            if (mine(i)) { h += seen.hair[size_t(i)]; s += seen.skin[size_t(i)]; }
        bool covered = h > 0.6 * (h + s) && h > LEAST_WEIGHT;
        for (int i = 0; i < N; ++i)
            if (mine(i) && !looked[size_t(i)]) {
                said_hair[size_t(i)] = covered;
                said_skin[size_t(i)] = !covered;
            }
    }
    // What faces the ground and no photo looked at (under the chin and the jaw) is bare.
    for (int i = 0; i < N; ++i)
        if (on[size_t(i)] && !looked[size_t(i)] && !said_hair[size_t(i)] && head.vn[3 * size_t(i) + 2] < -0.3 && head.vn[3 * size_t(i) + 1] < 0.1)
            said_skin[size_t(i)] = 1;
    // Below the mouth's height there is no hair on a head with short hair. Hair that hangs down shows itself.
    Shell out;
    vector<uint8_t> below((size_t(N))), low(size_t(N), 0);
    int hanging = 0;
    for (int i = 0; i < N; ++i) {
        below[size_t(i)] = on[size_t(i)] && z(i) < floor;
        hanging += said_hair[size_t(i)] && below[size_t(i)] && !ears[size_t(i)];
    }
    out.hangs = hanging >= LONG_LEAST;
    const bool carried = out.hangs && carry_hanging;
    if (!carried) low = below;
    const double most = carried ? MOST_LONG : MOST;
    for (int i = 0; i < N; ++i)
        if (low[size_t(i)]) said_hair[size_t(i)] = 0;
    if (carried) {
        // Hair that hangs down beside the neck hangs down behind it too: what faces backwards and no photo looked at
        // is under hair, down to as far as the hair was seen to reach.
        vector<double> heights;
        for (int i = 0; i < N; ++i)
            if (said_hair[size_t(i)] && on[size_t(i)] && !ears[size_t(i)]) heights.push_back(z(i));
        if (!heights.empty()) {
            double reach = percentile(heights, 5);
            for (int i = 0; i < N; ++i)
                if (on[size_t(i)] && !looked[size_t(i)] && !said_skin[size_t(i)] && head.vn[3 * size_t(i) + 1] > 0.2 && z(i) > reach) said_hair[size_t(i)] = 1;
        }
    }
    vector<uint8_t> known((size_t(N)));
    vector<double> amount(size_t(N), 0.0);
    for (int i = 0; i < N; ++i) {
        known[size_t(i)] = on[size_t(i)] && (said_hair[size_t(i)] || said_skin[size_t(i)] || low[size_t(i)]);
        amount[size_t(i)] = said_hair[size_t(i)] && !low[size_t(i)] ? 1.0 : 0.0;
    }
    head.carry(known, amount);
    vector<uint8_t> hairy((size_t(N)));
    for (int i = 0; i < N; ++i) {
        amount[size_t(i)] = clip(amount[size_t(i)], 0.0, 1.0);
        hairy[size_t(i)] = on[size_t(i)] && amount[size_t(i)] > 0.5;
    }
    // Spread over a few rings of vertices the amount becomes a slope the shell can end on.
    vector<double> soft = amount;
    head.smooth(soft, 6);
    for (int i = 0; i < N; ++i) soft[size_t(i)] = low[size_t(i)] ? 0.0 : clip(soft[size_t(i)], 0.0, 1.0);

    // How far does it stand off? Where the depth sensor measured it: that; where the outline shows it: at least that.
    vector<uint8_t> measured((size_t(N))), fixed((size_t(N)));
    vector<double> thick(size_t(N), 0.0), values;
    for (int i = 0; i < N; ++i) {
        measured[size_t(i)] = hairy[size_t(i)] && seen.thick_weight[size_t(i)] > LEAST_WEIGHT;
        if (measured[size_t(i)]) thick[size_t(i)] = seen.thick[size_t(i)] / std::max(seen.thick_weight[size_t(i)], 1e-9);
        if (hairy[size_t(i)] && outline[size_t(i)] > 0) {
            thick[size_t(i)] = std::max(thick[size_t(i)], outline[size_t(i)]);
            measured[size_t(i)] = 1;
        }
        if (measured[size_t(i)]) values.push_back(thick[size_t(i)]);
    }
    out.typical = values.empty() ? 0.0 : median(values);
    for (int i = 0; i < N; ++i) fixed[size_t(i)] = (on[size_t(i)] && !hairy[size_t(i)]) || measured[size_t(i)];
    head.carry(fixed, thick, 0.02, out.typical);
    head.smooth(thick, 12);
    // The shell reaches a little past the hair's edge, lying on the skin there: where exactly the hair ends inside
    // those triangles is the texture's matter.
    vector<uint8_t> covered((size_t(N)));
    vector<int> index(size_t(N), -1);
    for (int i = 0; i < N; ++i) {
        double rise = clip((soft[size_t(i)] - 0.3) / 0.4, 0.0, 1.0);
        thick[size_t(i)] = clip(thick[size_t(i)], 0.0, most) * rise;
        covered[size_t(i)] = on[size_t(i)] && soft[size_t(i)] > EDGE;
        thick[size_t(i)] = covered[size_t(i)] ? std::max(thick[size_t(i)], 0.0004 + 0.0012 * rise) : 0.0;       // clear of the scalp
        if (covered[size_t(i)]) {
            index[size_t(i)] = int(out.vertices.size());
            out.vertices.push_back(i);
            out.cover.push_back(soft[size_t(i)]);
            for (int d = 0; d < 3; ++d) out.positions.push_back(P[3 * size_t(i) + d] + thick[size_t(i)] * head.vn[3 * size_t(i) + d]);
        }
        out.head_vertices += on[size_t(i)];
        out.hair_vertices += hairy[size_t(i)];
        out.measured_vertices += measured[size_t(i)];
        out.most = std::max(out.most, thick[size_t(i)]);
    }
    if (out.hair_vertices == 0) out.most = 0;
    for (int k : head.tri_index) {
        const int* tri = head.tri(k);
        if (!covered[size_t(tri[0])] || !covered[size_t(tri[1])] || !covered[size_t(tri[2])]) continue;
        for (int j = 0; j < 3; ++j) out.tris.push_back(index[size_t(tri[j])]);
        out.tri_index.push_back(k);
    }
    out.normals.assign(out.positions.size(), 0.0);
    for (size_t k = 0; k < out.tris.size(); k += 3) {
        const double *a = &out.positions[3 * size_t(out.tris[k])], *b = &out.positions[3 * size_t(out.tris[k + 1])], *c = &out.positions[3 * size_t(out.tris[k + 2])];
        double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        double fn[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        for (int j = 0; j < 3; ++j)
            for (int d = 0; d < 3; ++d) out.normals[3 * size_t(out.tris[k + j]) + d] += fn[d];
    }
    for (size_t i = 0; i < out.normals.size(); i += 3) {
        double* n = &out.normals[i];
        double len = std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-12);
        n[0] /= len; n[1] /= len; n[2] /= len;
    }
    out.thickness = thick;
    return out;
}

// ---------------------------------------------------------------- hair that hangs down

struct Curtain {
    int rows = 0, around = 0;
    vector<double> positions, normals;   // one vertex a cell, row by row from the top
    vector<double> cover;
    vector<int> tris;
};

bool make_curtain(const Head& head, const Seen& seen, Curtain& out, int around = 96, double step = 0.005) {
    const size_t points = seen.hair_points.size() / 3;
    if (points < 500 || !seen.has_floor) return false;
    const double floor = seen.floor;
    vector<int> body;
    double lowest = 1e300, ax = 0, ay = 0;
    int above = 0;
    for (int i = 0; i < head.N; ++i)
        if (head.on_head[size_t(i)]) {
            body.push_back(i);
            const double* p = &head.P[3 * size_t(i)];
            lowest = std::min(lowest, p[2]);
            if (p[2] > floor) { ax += p[0]; ay += p[1]; ++above; }
        }
    if (!above) return false;
    ax /= above;
    ay /= above;                         // the head's upright axis: through the middle of the skull
    // From the middle of the ears down: there long hair leaves the head.
    const double top = floor + 0.035;
    vector<double> heights(points);
    for (size_t i = 0; i < points; ++i) heights[i] = seen.hair_points[3 * i + 2];
    const double bottom = std::max(lowest + 0.01, percentile(heights, 1));
    const int rows = int((top - bottom) / step);
    if (rows < 6) return false;
    const size_t cells = size_t(rows) * around;
    auto cell = [&](const double* p, int& row, int& col, double& radius) {
        double dx = p[0] - ax, dy = p[1] - ay;
        double angle = std::fmod(std::atan2(dx, -dy) + 2 * M_PI, 2 * M_PI);        // 0 at the front, growing round the head
        col = std::min(int(angle / (2 * M_PI) * around), around - 1);
        row = int((top - p[2]) / step);
        radius = std::sqrt(dx * dx + dy * dy);
        return (top - p[2]) / step > -1.0 && row >= 0 && row < rows;
    };
    vector<double> far(cells, 0.0), inside(cells, 0.0);
    vector<int> count(cells, 0);
    for (size_t i = 0; i < points; ++i) {
        int row, col;
        double radius;
        if (!cell(&seen.hair_points[3 * i], row, col, radius)) continue;
        far[size_t(row) * around + col] += radius;
        ++count[size_t(row) * around + col];
    }
    vector<uint8_t> measured(cells);
    int total = 0;
    for (size_t i = 0; i < cells; ++i) {
        measured[i] = count[i] >= 4;
        far[i] = measured[i] ? far[i] / count[i] : 0.0;
        total += measured[i];
    }
    if (total < 30) return false;
    // The body's own outer face in the same cells: the curtain hangs outside it. A cell no vertex falls in takes its neighbours'.
    for (int i : body) {
        int row, col;
        double radius;
        if (!cell(&head.P[3 * size_t(i)], row, col, radius)) continue;
        inside[size_t(row) * around + col] = std::max(inside[size_t(row) * around + col], radius);
    }
    for (int pass = 0; pass < 3; ++pass) {
        vector<double> beside(cells), next(cells);
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < around; ++c)
                beside[size_t(r) * around + c] = std::max({inside[size_t(r) * around + (c + around - 1) % around], inside[size_t(r) * around + (c + 1) % around], inside[size_t(r) * around + c]});
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < around; ++c) {
                size_t at = size_t(r) * around + c;
                double up_down = std::max(beside[size_t(std::max(r - 1, 0)) * around + c], beside[size_t(std::min(r + 1, rows - 1)) * around + c]);
                next[at] = inside[at] > 0 ? inside[at] : std::max(beside[at], up_down);
            }
        inside.swap(next);
    }
    // No curtain in front of the face: above the chin's height, hair measured within 65 degrees of straight ahead is
    // the head's hair or nothing.
    vector<double> angle((size_t(around))), height((size_t(rows)));
    for (int c = 0; c < around; ++c) angle[size_t(c)] = (c + 0.5) / around * 360;
    for (int r = 0; r < rows; ++r) height[size_t(r)] = top - (r + 0.5) * step;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < around; ++c)
            if (height[size_t(r)] > floor - 0.03 && std::min(angle[size_t(c)], 360 - angle[size_t(c)]) < 65) measured[size_t(r) * around + c] = 0;
    // Behind the head no photo looks: the hair is there, down to as far as it was seen to reach at the sides.
    vector<double> side_rows;
    for (int r = 0; r < rows; ++r) {
        bool any = false;
        for (int c = 0; c < around && !any; ++c) {
            double a = angle[size_t(c)];
            any = ((a > 60 && a < 120) || (a > 240 && a < 300)) && measured[size_t(r) * around + c];
        }
        if (any) side_rows.push_back(r);
    }
    const int reach = side_rows.empty() ? 0 : int(percentile(side_rows, 90));
    vector<uint8_t> present = measured;
    for (int r = 0; r <= reach && r < rows; ++r)
        for (int c = 0; c < around; ++c)
            if (angle[size_t(c)] > 100 && angle[size_t(c)] < 260) present[size_t(r) * around + c] = 1;
    // How far out, where it was not measured: carried round from the measured cells of the same height, and from the
    // row above where a height has none.
    for (int r = 0; r < rows; ++r) {
        vector<int> known;
        for (int c = 0; c < around; ++c)
            if (measured[size_t(r) * around + c]) known.push_back(c);
        for (int c = 0; c < around; ++c) {
            size_t at = size_t(r) * around + c;
            if (!present[at] || measured[at]) continue;
            if (known.size() >= 2) {
                // Between the measured cell before this one and the one after it, round the head.
                auto after = std::upper_bound(known.begin(), known.end(), c);
                int b = after == known.end() ? known.front() + around : *after;
                int a = after == known.begin() ? known.back() - around : *(after - 1);
                double fa = far[size_t(r) * around + size_t((a + around) % around)], fb = far[size_t(r) * around + size_t(b % around)];
                far[at] = fa + (fb - fa) * double(c - a) / double(b - a);
            } else if (r > 0) {
                far[at] = far[at - size_t(around)];
            }
        }
    }
    for (size_t i = 0; i < cells; ++i) far[i] = present[i] ? std::max(far[i], inside[i] + 0.008) : 0.0;
    // Smoothing over the cells that hold hair (round the head, the two ends of a row are neighbours).
    auto wide = [&](const vector<double>& a) {
        vector<float> img(a.begin(), a.end());
        gaussian(img, around, rows, 1.5, 1.2, true, true);
        return vector<double>(img.begin(), img.end());
    };
    vector<double> weight(cells), product(cells);
    for (size_t i = 0; i < cells; ++i) {
        weight[i] = present[i];
        product[i] = far[i] * weight[i];
    }
    const vector<double> blurred_weight = wide(weight);
    vector<double> blurred = wide(product), cover(cells);
    for (size_t i = 0; i < cells; ++i) {
        far[i] = present[i] ? blurred[i] / std::max(blurred_weight[i], 1e-6) : 0.0;
        cover[i] = clip(blurred_weight[i], 0.0, 1.0);
        product[i] = far[i] * weight[i];
    }
    blurred = wide(product);
    for (size_t i = 0; i < cells; ++i) {
        far[i] = cover[i] > 0.02 ? (present[i] ? far[i] : blurred[i] / std::max(blurred_weight[i], 1e-6)) : 0.0;
        far[i] = std::max(far[i], cover[i] > 0.02 ? inside[i] + 0.008 : 0.0);
    }

    out.rows = rows;
    out.around = around;
    out.cover = cover;
    out.positions.resize(cells * 3);
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < around; ++c) {
            size_t at = size_t(r) * around + c;
            double turn = angle[size_t(c)] * M_PI / 180;
            out.positions[3 * at] = ax + far[at] * std::sin(turn);
            out.positions[3 * at + 1] = ay - far[at] * std::cos(turn);
            out.positions[3 * at + 2] = height[size_t(r)];
        }
    for (int r = 0; r + 1 < rows; ++r)
        for (int c = 0; c + 1 < around; ++c) {
            int a = r * around + c, b = a + 1, lower = a + around, d = lower + 1;
            if (!(cover[size_t(a)] > 0.02 && cover[size_t(b)] > 0.02 && cover[size_t(lower)] > 0.02 && cover[size_t(d)] > 0.02)) continue;
            out.tris.insert(out.tris.end(), {a, lower, b, b, lower, d});
        }
    if (out.tris.empty()) return false;
    out.normals.assign(cells * 3, 0.0);
    for (size_t k = 0; k < out.tris.size(); k += 3) {
        const double *a = &out.positions[3 * size_t(out.tris[k])], *b = &out.positions[3 * size_t(out.tris[k + 1])], *c = &out.positions[3 * size_t(out.tris[k + 2])];
        double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        double fn[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        for (int j = 0; j < 3; ++j)
            for (int d = 0; d < 3; ++d) out.normals[3 * size_t(out.tris[k + j]) + d] += fn[d];
    }
    for (size_t i = 0; i < cells; ++i) {           // pointing away from the neck
        double* n = &out.normals[3 * i];
        double outward = n[0] * (out.positions[3 * i] - ax) + n[1] * (out.positions[3 * i + 1] - ay);
        double sign = outward + 1e-12 < 0 ? -1.0 : 1.0;
        double len = std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-12);
        for (int d = 0; d < 3; ++d) n[d] = sign * n[d] / len;
    }
    return true;
}

// ---------------------------------------------------------------- the textures

// A hair surface and its picture.
struct Surface {
    vector<double> positions, normals, cover;    // per vertex
    vector<int> tris;                            // (T,3)
    vector<float> uv;                            // (T,3,2) a corner at a time: across the picture, and down it
    int W = 0, H = 0;
    vector<uint8_t> rgba;
    float from_photos = 0;
    // The picture's texels that lie on the surface: where each is, the point of the surface it shows, the amount of hair there.
    vector<int> texel_px;
    vector<float> pos, nrm, carried;
    vector<double> total, weight, looked, saw_hair;
};

// The two colour axes of CIELAB as OpenCV gives them for 8-bit pictures (128 in the middle), lightness left out.
struct LabTable {
    float linear[256];
    LabTable() {
        for (int i = 0; i < 256; ++i) {
            double c = i / 255.0;
            linear[i] = float(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
        }
    }
};

inline void colour_axes(const unsigned char* p, float ab[2]) {
    static const LabTable table;
    double r = table.linear[p[0]], g = table.linear[p[1]], b = table.linear[p[2]];
    double X = (0.412453 * r + 0.357580 * g + 0.180423 * b) / 0.950456, Y = 0.212671 * r + 0.715160 * g + 0.072169 * b,
           Z = (0.019334 * r + 0.119193 * g + 0.950227 * b) / 1.088754;
    auto f = [](double t) { return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116.0; };
    double fx = f(X), fy = f(Y), fz = f(Z);
    ab[0] = float(clip(std::nearbyint(500.0 * (fx - fy) + 128.0), 0.0, 255.0));
    ab[1] = float(clip(std::nearbyint(200.0 * (fy - fz) + 128.0), 0.0, 255.0));
}

// The median of whole numbers 0..255 from how often each occurs (numpy's: the mean of the two middle ones).
double median_of_counts(const vector<std::pair<double, size_t>>& sorted, size_t total) {
    if (!total) return 0;
    size_t lower = (total - 1) / 2, upper = total / 2, seen = 0;
    double a = 0, b = 0;
    bool got_a = false;
    for (const auto& [value, count] : sorted) {
        if (!count) continue;
        if (!got_a && lower < seen + count) { a = value; got_a = true; }
        if (upper < seen + count) { b = value; break; }
        seen += count;
    }
    return 0.5 * (a + b);
}

// Which point of the surface every texel of its picture shows.
void lay_out(Surface& s) {
    const int W = s.W, H = s.H;
    vector<int> texel_of(size_t(W) * H, -1);
    for (size_t k = 0; k < s.tris.size(); k += 3) {
        double x[3], y[3];
        for (int j = 0; j < 3; ++j) {
            x[j] = s.uv[2 * (k + size_t(j))] * W;
            y[j] = s.uv[2 * (k + size_t(j)) + 1] * H;
        }
        double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        if (std::fabs(area) < 1e-12) continue;
        int c0 = std::max(int(std::floor(std::min({x[0], x[1], x[2]}) - 0.5)), 0), c1 = std::min(int(std::ceil(std::max({x[0], x[1], x[2]}) - 0.5)), W - 1);
        int r0 = std::max(int(std::floor(std::min({y[0], y[1], y[2]}) - 0.5)), 0), r1 = std::min(int(std::ceil(std::max({y[0], y[1], y[2]}) - 0.5)), H - 1);
        const int* tri = &s.tris[k];
        for (int r = r0; r <= r1; ++r)
            for (int c = c0; c <= c1; ++c) {
                double qx = c + 0.5, qy = r + 0.5;
                double b[3];
                b[0] = ((x[1] - qx) * (y[2] - qy) - (x[2] - qx) * (y[1] - qy)) / area;
                b[1] = ((x[2] - qx) * (y[0] - qy) - (x[0] - qx) * (y[2] - qy)) / area;
                b[2] = 1.0 - b[0] - b[1];
                if (b[0] < 0 || b[1] < 0 || b[2] < 0) continue;
                double p[3] = {0, 0, 0}, n[3] = {0, 0, 0}, amount = 0;
                for (int j = 0; j < 3; ++j) {
                    for (int d = 0; d < 3; ++d) {
                        p[d] += b[j] * s.positions[3 * size_t(tri[j]) + d];
                        n[d] += b[j] * s.normals[3 * size_t(tri[j]) + d];
                    }
                    amount += b[j] * s.cover[size_t(tri[j])];
                }
                double len = std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-12);
                int& id = texel_of[size_t(r) * W + c];
                if (id < 0) {
                    id = int(s.texel_px.size());
                    s.texel_px.push_back(r * W + c);
                    s.pos.resize(s.pos.size() + 3);
                    s.nrm.resize(s.nrm.size() + 3);
                    s.carried.push_back(0);
                }
                for (int d = 0; d < 3; ++d) {
                    s.pos[3 * size_t(id) + d] = float(p[d]);
                    s.nrm[3 * size_t(id) + d] = float(n[d] / len);
                }
                s.carried[size_t(id)] = float(amount);
            }
    }
    const size_t M = s.texel_px.size();
    s.total.assign(M * 3, 0.0);
    s.weight.assign(M, 0.0);
    s.looked.assign(M, 0.0);
    s.saw_hair.assign(M, 0.0);
}

// The surfaces' textures from the photos. Every piece of a surface takes its colour from the photos that see it as
// hair, the one that faces it most squarely counting most. Whether there is hair on a piece is the photos' to say
// where they see it (so the hairline is the photos' own), and the surface's own amount where none does. What no photo
// sees is coloured from what lies next to it.
void bake(const Head& head, const avc_hair_view* views, int view_count, const vector<vector<uint8_t>>& cls, vector<Surface*>& surfaces,
          double sharpness = 3.0) {
    const avc_template* tpl = head.tpl;
    for (Surface* s : surfaces) lay_out(*s);
    for (int k = 0; k < view_count; ++k) {
        const avc_hair_view& v = views[k];
        const Cam cam(v);
        const int w = v.width, h = v.height;
        const size_t px = size_t(w) * h;
        const vector<uint8_t>& c = cls[size_t(k)];
        // The head with its hair, for what hides what from this camera.
        Picture drawn(w, h, false);
        {
            vector<double> pc(size_t(head.N) * 3);
            for (int i = 0; i < head.N; ++i) cam.point(&head.P[3 * size_t(i)], &pc[3 * size_t(i)]);
            drawn.draw(cam, tpl->draw_tris.size(),
                       [&](size_t t, int j) { return &pc[3 * size_t(tpl->tris[3 * size_t(tpl->draw_tris[t]) + j])]; }, [](size_t) { return 0; });
        }
        for (Surface* s : surfaces) {
            vector<double> pc(s->positions.size());
            for (size_t i = 0; i < pc.size(); i += 3) cam.point(&s->positions[i], &pc[i]);
            drawn.draw(cam, s->tris.size() / 3, [&](size_t t, int j) { return &pc[3 * size_t(s->tris[3 * t + size_t(j)])]; }, [](size_t) { return 0; });
        }
        vector<float> is_hair(px);
        for (size_t i = 0; i < px; ++i) is_hair[i] = c[i] == HAIR ? 1.0f : 0.0f;
        gaussian(is_hair, w, h, 2.0, 2.0);
        // This photo's hair colour, in the two colour axes: its middle and its spread. A pixel the segmenter calls
        // hair but whose colour is far from that (the jumper under hair that hangs over it) gives no colour.
        bool coloured = false;
        double middle[2] = {0, 0}, spread[2] = {4, 4};
        {
            vector<size_t> histogram[2] = {vector<size_t>(256, 0), vector<size_t>(256, 0)};
            size_t own = 0;
            for (size_t i = 0; i < px; ++i) {
                if (c[i] != HAIR) continue;
                float ab[2];
                colour_axes(v.pixels + i * size_t(v.channels), ab);
                ++histogram[0][size_t(ab[0])];
                ++histogram[1][size_t(ab[1])];
                ++own;
            }
            if (own > 200) {
                coloured = true;
                for (int axis = 0; axis < 2; ++axis) {
                    vector<std::pair<double, size_t>> counts;
                    for (int value = 0; value < 256; ++value) counts.emplace_back(double(value), histogram[axis][size_t(value)]);
                    middle[axis] = median_of_counts(counts, own);
                    for (auto& entry : counts) entry.first = std::fabs(entry.first - middle[axis]);
                    std::sort(counts.begin(), counts.end());
                    spread[axis] = std::max(1.4826 * median_of_counts(counts, own), 4.0);
                }
            }
        }
        for (Surface* s : surfaces) {
            parallel_for(int(s->texel_px.size()), [&](int i0, int i1) {
                for (int i = i0; i < i1; ++i) {
                    const float *p = &s->pos[3 * size_t(i)], *n = &s->nrm[3 * size_t(i)];
                    double q[3] = {p[0], p[1], p[2]}, m[3] = {n[0], n[1], n[2]}, pcam[3], ncam[3];
                    cam.point(q, pcam);
                    if (!(pcam[2] > NEAR)) continue;
                    double u = cam.fx * pcam[0] / pcam[2] + cam.cx, r = cam.fy * pcam[1] / pcam[2] + cam.cy;
                    if (!(u > 1 && u < w - 2 && r > 1 && r < h - 2)) continue;
                    size_t at = size_t(clip(std::nearbyint(r), 0, h - 1)) * w + size_t(clip(std::nearbyint(u), 0, w - 1));
                    if (!(drawn.z[at] < std::numeric_limits<float>::max()) || !(pcam[2] < double(drawn.z[at]) + 0.004)) continue;
                    cam.direction(m, ncam);
                    double distance = std::sqrt(pcam[0] * pcam[0] + pcam[1] * pcam[1] + pcam[2] * pcam[2]);
                    double facing = clip(-(ncam[0] * pcam[0] + ncam[1] * pcam[1] + ncam[2] * pcam[2]) / distance, 0.0, 1.0);
                    // A piece seen nearly edge-on is not seen.
                    if (!(facing > FACING_LEAST)) continue;
                    double sees = std::pow(facing, sharpness);
                    s->looked[size_t(i)] += sees;
                    s->saw_hair[size_t(i)] += sees * is_hair[at];
                    // The colour only from well inside the hair.
                    double inner = sees * clip((is_hair[at] - 0.75) / 0.2, 0.0, 1.0);
                    const unsigned char* pixel = v.pixels + at * size_t(v.channels);
                    if (coloured && inner > 0) {
                        float ab[2];
                        colour_axes(pixel, ab);
                        double away = std::max(std::fabs(ab[0] - middle[0]) / spread[0], std::fabs(ab[1] - middle[1]) / spread[1]);
                        inner *= clip(1 - (away - 2.5) / 1.5, 0.0, 1.0);
                    }
                    for (int ch = 0; ch < 3; ++ch) s->total[3 * size_t(i) + ch] += inner * pixel[ch];
                    s->weight[size_t(i)] += inner;
                }
            });
        }
    }

    for (Surface* s : surfaces) {
        const int W = s->W, H = s->H;
        const size_t px = size_t(W) * H, M = s->texel_px.size();
        vector<float> colour(px * 3, 0.0f), have(px, 0.0f), alpha(px, 0.0f);
        vector<uint8_t> texel(px, 0);
        size_t hairy = 0, from_photos = 0;
        for (size_t i = 0; i < M; ++i) {
            const size_t at = size_t(s->texel_px[i]);
            const bool got = s->weight[i] > 0.02, seen = s->looked[i] > 0.02;
            const double carried = s->carried[i];
            double there = seen ? s->saw_hair[i] / std::max(s->looked[i], 1e-9) : clip((carried - 0.5) / 0.1 + 0.5, 0.0, 1.0);
            // The photos' word counts only on the surface's slope: at its very edge nothing is hair, well inside it everything is.
            there *= clip((carried - EDGE) / 0.1, 0.0, 1.0);
            there = std::max(there, clip((carried - 0.9) / 0.08, 0.0, 1.0));
            texel[at] = 1;
            alpha[at] = float(there);
            have[at] = got ? 1.0f : 0.0f;
            if (got)
                for (int ch = 0; ch < 3; ++ch) colour[3 * at + ch] = float(s->total[3 * i + ch] / std::max(s->weight[i], 1e-9));
            if (there > 0.5) {
                ++hairy;
                from_photos += got;
            }
        }
        s->from_photos = hairy ? float(double(from_photos) / double(hairy)) : 0.0f;
        // What no photo saw: the colour of what lies next to it, wider and wider.
        vector<float> filled = colour;
        vector<uint8_t> known(px);
        for (size_t i = 0; i < px; ++i) known[i] = have[i] > 0.5f;
        for (double sigma : {3.0, 8.0, 20.0, 50.0, 120.0}) {
            vector<float> both(px * 4);             // the colour where there is one, and whether there is one
            for (size_t i = 0; i < px; ++i) {
                for (int ch = 0; ch < 3; ++ch) both[4 * i + ch] = colour[3 * i + ch] * have[i];
                both[4 * i + 3] = have[i];
            }
            wide_blur(both, W, H, 4, sigma);
            for (size_t i = 0; i < px; ++i) {
                if (known[i] || !(both[4 * i + 3] > 1e-3f)) continue;
                for (int ch = 0; ch < 3; ++ch) filled[3 * i + ch] = both[4 * i + ch] / both[4 * i + 3];
                known[i] = 1;
            }
        }
        // ...with the grain of the hair that was seen laid over it, so that it is not a smooth cap.
        vector<double> channel[3];
        for (size_t i = 0; i < px; ++i)
            if (have[i] > 0.5f)
                for (int ch = 0; ch < 3; ++ch) channel[ch].push_back(colour[3 * i + ch]);
        if (!channel[0].empty()) {
            vector<float> both(px * 4);
            for (size_t i = 0; i < px; ++i) {
                for (int ch = 0; ch < 3; ++ch) both[4 * i + ch] = colour[3 * i + ch] * have[i];
                both[4 * i + 3] = have[i];
            }
            wide_blur(both, W, H, 4, 4.0);
            vector<float> grain;
            for (size_t i = 0; i < px; ++i)
                if (have[i] > 0.5f)
                    for (int ch = 0; ch < 3; ++ch) grain.push_back(colour[3 * i + ch] - both[4 * i + ch] / std::max(both[4 * i + 3], 1e-3f));
            const size_t pieces = grain.size() / 3;
            uint64_t state = 7;
            double tone[3] = {median(channel[0]), median(channel[1]), median(channel[2])};
            for (size_t i = 0; i < px; ++i) {
                if (texel[i] && have[i] < 0.5f) {
                    state = state * 6364136223846793005ULL + 1442695040888963407ULL;
                    size_t pick = size_t((state >> 33) % pieces);
                    for (int ch = 0; ch < 3; ++ch) filled[3 * i + ch] += grain[3 * pick + ch] * 0.8f;
                }
                if (!known[i])
                    for (int ch = 0; ch < 3; ++ch) filled[3 * i + ch] = float(tone[ch]);
            }
        }
        gaussian(alpha, W, H, 0.7, 0.7);
        s->rgba.resize(px * 4);
        for (size_t i = 0; i < px; ++i) {
            for (int ch = 0; ch < 3; ++ch) s->rgba[4 * i + ch] = (unsigned char)clip(filled[3 * i + ch], 0.0, 255.0);
            s->rgba[4 * i + 3] = (unsigned char)(255.0 * clip(alpha[i], 0.0, 1.0));
        }
    }
}

// ---------------------------------------------------------------- writing

void write_file(const std::string& path, const void* data, size_t bytes) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) throw std::runtime_error("cannot write " + path);
    size_t done = std::fwrite(data, 1, bytes, f);
    std::fclose(f);
    if (done != bytes) throw std::runtime_error("short write: " + path);
}

struct Mesh {
    vector<float> positions, normals, uvs;
    vector<int32_t> anchors;
    vector<uint32_t> indices;

    // Template axes (X right, Y back, Z up) -> renderer axes (X right, Y up, Z towards the viewer).
    void add(const double* p, const double* n, float u, float v, int anchor) {
        positions.insert(positions.end(), {float(p[0]), float(p[2]), float(-p[1])});
        normals.insert(normals.end(), {float(n[0]), float(n[2]), float(-n[1])});
        uvs.insert(uvs.end(), {u, v});
        anchors.push_back(anchor);
    }
    void write(const std::string& path) const {
        vector<uint8_t> bytes;
        auto append = [&](const void* data, size_t size) {
            const uint8_t* b = static_cast<const uint8_t*>(data);
            bytes.insert(bytes.end(), b, b + size);
        };
        append(positions.data(), positions.size() * 4);
        append(normals.data(), normals.size() * 4);
        append(uvs.data(), uvs.size() * 4);
        append(anchors.data(), anchors.size() * 4);
        append(indices.data(), indices.size() * 4);
        write_file(path, bytes.data(), bytes.size());
    }
};

void set_error(char* error, size_t size, const std::string& message) {
    if (error && size > 0) {
        std::strncpy(error, message.c_str(), size - 1);
        error[size - 1] = '\0';
    }
}

} // namespace

avc_hair_options avc_default_hair_options(void) {
    avc_hair_options o;
    o.texture_size = 1024;
    o.use_depth = 1;
    o.carried = 0;
    return o;
}

int avc_add_hair(const avc_template* tpl, const float* points, const avc_hair_view* views, int view_count,
                 const avc_hair_options* options, const char* out_dir, avc_hair_report* report, char* error, size_t error_size) {
    try {
        auto started = std::chrono::steady_clock::now();
        if (!tpl || !points || !views || view_count < 1 || !out_dir) throw std::runtime_error("nothing to make hair from");
        if (tpl->uv.empty() || tpl->skin_tris.empty() || tpl->draw_tris.empty() || tpl->skin_extra_tris.empty() || tpl->render_src_v.empty())
            throw std::runtime_error("the template pack has no data for the hair (re-export it)");
        for (int k = 0; k < view_count; ++k)
            if (!views[k].pixels || !views[k].hair_mask || !views[k].face_mask || !views[k].R || !views[k].t) throw std::runtime_error("a photo lacks its picture or its masks");
        const avc_hair_options opt = options ? *options : avc_default_hair_options();
        const std::string out = out_dir;
        avc_hair_report made = {};

        const Head head(tpl, points);
        vector<vector<uint8_t>> cls((size_t(view_count)));
        for (int k = 0; k < view_count; ++k) cls[size_t(k)] = classes(views[k]);
        const Seen seen = observe(head, views, view_count, cls, opt.use_depth != 0);
        Shell shell = make_shell(head, seen, seen.outline(head, false, 0), true);
        Curtain curtain;
        bool with_curtain = false;
        if (shell.hangs && !opt.carried && opt.use_depth && seen.depth_seen && make_curtain(head, seen, curtain)) {
            // Hair that hangs down: a curtain of its own carries it, and the head's hair stays on the head. What shows
            // beyond the outline lower than a little above the mouth is then the curtain's, not the scalp's.
            with_curtain = true;
            shell = make_shell(head, seen, seen.outline(head, true, seen.floor + 0.02), false);
        }
        made.hangs_down = shell.hangs;
        made.head_vertices = shell.head_vertices;
        made.hair_vertices = shell.hair_vertices;
        made.measured_vertices = shell.measured_vertices;
        made.typical_mm = shell.typical * 1000;
        made.most_mm = shell.most * 1000;

        // The job's lines without any hair an earlier call left there.
        std::string job;
        {
            std::ifstream in(out + "/avatar.job");
            if (!in) throw std::runtime_error("no avatar.job in " + out + " (the avatar is written first)");
            for (std::string line; std::getline(in, line);)
                if (line.compare(0, 5, "hair ") != 0) job += line + "\n";
        }
        if (shell.hair_vertices >= 30 && shell.tris.size() >= 90) {
            const int size = opt.texture_size > 0 ? opt.texture_size : 1024;
            // The shell's texture coordinates are the head's own, a triangle for a triangle: the face's map in the left
            // half of the shell's texture and the back of the head's, which the template keeps one map further along,
            // in the right half.
            Surface on_head;
            on_head.positions = shell.positions;
            on_head.normals = shell.normals;
            on_head.cover = shell.cover;
            on_head.tris = shell.tris;
            on_head.W = 2 * size;
            on_head.H = size;
            for (size_t k = 0; k < shell.tri_index.size(); ++k)
                for (int j = 0; j < 3; ++j) {
                    const float* uv = &tpl->uv[2 * size_t(tpl->tri_corners[3 * size_t(shell.tri_index[k]) + j])];
                    on_head.uv.push_back(float(clip(uv[0], 0.0, 2.0) / 2));
                    on_head.uv.push_back(1.0f - uv[1]);
                }
            Surface hanging;
            if (with_curtain) {
                hanging.positions = curtain.positions;
                hanging.normals = curtain.normals;
                hanging.cover = curtain.cover;
                hanging.tris = curtain.tris;
                hanging.W = size;
                hanging.H = size / 2;
                for (int index : curtain.tris) {
                    hanging.uv.push_back(float((index % curtain.around + 0.5) / curtain.around));
                    hanging.uv.push_back(float((index / curtain.around + 0.5) / curtain.rows));
                }
            }
            vector<Surface*> surfaces{&on_head};
            if (with_curtain) surfaces.push_back(&hanging);
            bake(head, views, view_count, cls, surfaces);

            // The shell as the renderer draws it: a vertex for every texture coordinate a vertex of the head has in
            // it, each tied to the drawn vertex of the avatar that the same point of the head is (it moves with it).
            vector<int> drawn_of(size_t(head.N), -1);
            for (size_t i = 0; i < tpl->render_src_v.size(); ++i)
                if (drawn_of[size_t(tpl->render_src_v[i])] < 0) drawn_of[size_t(tpl->render_src_v[i])] = int(i);
            Mesh mesh;
            std::unordered_map<long long, uint32_t> made_vertices;
            for (size_t k = 0; k < shell.tri_index.size(); ++k)
                for (int j = 0; j < 3; ++j) {
                    int local = shell.tris[3 * k + size_t(j)], corner = tpl->tri_corners[3 * size_t(shell.tri_index[k]) + j];
                    long long key = (long long)local * (long long)(tpl->uv.size() / 2 + 1) + corner;
                    auto found = made_vertices.find(key);
                    if (found == made_vertices.end()) {
                        found = made_vertices.emplace(key, uint32_t(mesh.anchors.size())).first;
                        mesh.add(&shell.positions[3 * size_t(local)], &shell.normals[3 * size_t(local)], on_head.uv[2 * (3 * k + size_t(j))],
                                 on_head.uv[2 * (3 * k + size_t(j)) + 1], drawn_of[size_t(shell.vertices[size_t(local)])]);
                    }
                    mesh.indices.push_back(found->second);
                }
            mesh.write(out + "/hair_shell.u8");
            write_file(out + "/hair_shell.rgba", on_head.rgba.data(), on_head.rgba.size());
            std::ostringstream lines;
            lines << "hair hair_shell.u8 " << mesh.anchors.size() << " " << mesh.indices.size() << " hair_shell.rgba " << on_head.W << " " << on_head.H << "\n";
            made.made = 1;
            made.shell_vertices = int(mesh.anchors.size());
            made.shell_triangles = int(mesh.indices.size() / 3);
            made.shell_from_photos = on_head.from_photos;
            if (with_curtain) {
                Mesh free;
                for (size_t i = 0; i < curtain.cover.size(); ++i)
                    free.add(&curtain.positions[3 * i], &curtain.normals[3 * i], float((i % size_t(curtain.around) + 0.5) / curtain.around),
                             float((i / size_t(curtain.around) + 0.5) / curtain.rows), -1);
                free.indices.assign(curtain.tris.begin(), curtain.tris.end());
                free.write(out + "/hair_curtain.u8");
                write_file(out + "/hair_curtain.rgba", hanging.rgba.data(), hanging.rgba.size());
                lines << "hair hair_curtain.u8 " << free.anchors.size() << " " << free.indices.size() << " hair_curtain.rgba " << hanging.W << " " << hanging.H << "\n";
                made.curtain = 1;
                made.curtain_vertices = int(free.anchors.size());
                made.curtain_triangles = int(free.indices.size() / 3);
                made.curtain_from_photos = hanging.from_photos;
            }
            job += lines.str();
        }
        write_file(out + "/avatar.job", job.data(), job.size());
        made.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        if (report) *report = made;
        return 0;
    } catch (...) {
        const avc::Caught e;
        set_error(error, error_size, e.what());
        return 1;
    }
}
