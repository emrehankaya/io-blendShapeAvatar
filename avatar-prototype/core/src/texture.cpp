// Port of avatarproto/texture.py (bake_texture, remove_shading, without_eyeballs).
// tools/compare_core.py --texture checks it against the Python result.
#include "avatar_core_texture.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "internal.h"
#include "caught.h"

namespace {

// How far from the hair of the head nothing is taken from a photo, as a share of the face's height in the photo
// (about 9 mm). With 0.07 and 0.09 the last thin strand on one forehead faded further, and the outer half of a
// brow that lay under a fringe went with it.
const double HAIR_REACH = 0.05;

using std::vector;
const int LM = AVC_LANDMARKS;

// The jaw line in MediaPipe's face outline, from one jaw corner over the chin (152) to the other.
const int JAW_LINE[] = {172, 136, 150, 149, 176, 148, 152, 377, 400, 378, 379, 365, 397};

// Runs fn(begin, end) over [0, n) on all cores.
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

// Gives a table's memory back at once: at 2048 x 2048 texels each takes tens of megabytes, and a phone ends an app that takes too many.
template <class T> void done_with(vector<T>& v) { vector<T>().swap(v); }

// cv2.GaussianBlur(img, (0, 0), sigma) for float images: kernel of 8 sigma + 1 taps, mirrored borders.
void gaussian_blur(vector<float>& img, int w, int h, int channels, double sigma) {
    int n = int(std::lround(sigma * 8 + 1)) | 1, r = n / 2;
    vector<float> k(n);
    double sum = 0;
    for (int i = 0; i < n; ++i) sum += k[i] = float(std::exp(-double((i - r) * (i - r)) / (2 * sigma * sigma)));
    for (float& v : k) v = float(v / sum);
    auto mirror = [](int i, int size) {            // BORDER_REFLECT_101
        while (i < 0 || i >= size) i = i < 0 ? -i : 2 * (size - 1) - i;
        return i;
    };
    vector<float> tmp(img.size());
    parallel_for(h, [&](int y0, int y1) {
        vector<int> idx(w + 2 * r);
        for (int x = -r; x < w + r; ++x) idx[x + r] = mirror(x, w) * channels;
        for (int y = y0; y < y1; ++y) {
            const float* row = &img[size_t(y) * w * channels];
            float* out = &tmp[size_t(y) * w * channels];
            for (int x = 0; x < w; ++x)
                for (int c = 0; c < channels; ++c) {
                    float s = 0;
                    for (int i = 0; i < n; ++i) s += k[i] * row[idx[x + i] + c];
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
                float ki = k[i];
                for (size_t j = 0; j < acc.size(); ++j) acc[j] += ki * row[j];
            }
            std::memcpy(&img[size_t(y) * w * channels], acc.data(), acc.size() * sizeof(float));
        }
    });
}

// Spreads valid pixels into invalid ones (normalised blur); valid pixels keep their value.
void fill_invalid(vector<float>& img, const vector<uint8_t>& valid, int size, double sigma) {
    size_t px = size_t(size) * size;
    vector<float> num(px * 3), den(px);
    for (size_t i = 0; i < px; ++i) {
        den[i] = valid[i] ? 1.0f : 0.0f;
        for (int c = 0; c < 3; ++c) num[3 * i + c] = valid[i] ? img[3 * i + c] : 0.0f;
    }
    gaussian_blur(num, size, size, 3, sigma);
    gaussian_blur(den, size, size, 1, sigma);
    for (size_t i = 0; i < px; ++i)
        if (!valid[i])
            for (int c = 0; c < 3; ++c) img[3 * i + c] = num[3 * i + c] / std::max(den[i], 1e-6f);
}

double median_of(vector<double>& v) {
    if (v.empty()) return 0;
    size_t m = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + m, v.end());
    double hi = v[m];
    if (v.size() % 2) return hi;
    return 0.5 * (hi + *std::max_element(v.begin(), v.begin() + m));
}

// Same sampling as texture._sample: pixel centres at +0.5, coordinates clamped to the image.
inline void sample_rgb(const uint8_t* img, int w, int h, double u, double v, float* out) {
    double x = std::min(std::max(u - 0.5, 0.0), w - 1.001), y = std::min(std::max(v - 0.5, 0.0), h - 1.001);
    int x0 = int(x), y0 = int(y);
    float fx = float(x - x0), fy = float(y - y0);
    const uint8_t *p00 = img + (size_t(y0) * w + x0) * 3, *p10 = p00 + size_t(w) * 3;
    for (int c = 0; c < 3; ++c) {
        float top = p00[c] * (1 - fx) + p00[3 + c] * fx, bottom = p10[c] * (1 - fx) + p10[3 + c] * fx;
        out[c] = top * (1 - fy) + bottom * fy;
    }
}

inline float sample_mask(const float* img, int w, int h, double u, double v) {
    double x = std::min(std::max(u - 0.5, 0.0), w - 1.001), y = std::min(std::max(v - 0.5, 0.0), h - 1.001);
    int x0 = int(x), y0 = int(y);
    float fx = float(x - x0), fy = float(y - y0);
    const float *p0 = img + size_t(y0) * w + x0, *p1 = p0 + w;
    return (p0[0] * (1 - fx) + p0[1] * fx) * (1 - fy) + (p1[0] * (1 - fx) + p1[1] * fx) * fy;
}

// How far a photo can be trusted beside the hair of the head: 0 on the hair and within rx, ry mask pixels of it,
// 1 away from it. `hair` is the segmentation model's hair class, which marks the hair of the head and neither a
// beard nor the brows. The facial-skin mask alone let hair into the skin: it is soft and a little wide where hair
// lies over the face, and a strand's small weight still wins where no photo has a larger one. (Drawing the skin
// mask itself in removed the hair, and the edge of every beard with it.) The greatest value in that box, then 1
// where that is at most 0.1 and 0 from 0.5. Same as texture.clear_of_hair.
vector<float> clear_of_hair(const float* hair, int w, int h, int rx, int ry) {
    vector<float> rows(size_t(w) * h), out(size_t(w) * h);
    parallel_for(h, [&](int r0, int r1) {
        for (int r = r0; r < r1; ++r)
            for (int c = 0; c < w; ++c) {
                float most = hair[size_t(r) * w + c];
                for (int k = std::max(c - rx, 0); k <= std::min(c + rx, w - 1); ++k) most = std::max(most, hair[size_t(r) * w + k]);
                rows[size_t(r) * w + c] = most;
            }
    });
    parallel_for(h, [&](int r0, int r1) {
        for (int r = r0; r < r1; ++r)
            for (int c = 0; c < w; ++c) {
                float most = rows[size_t(r) * w + c];
                for (int k = std::max(r - ry, 0); k <= std::min(r + ry, h - 1); ++k) most = std::max(most, rows[size_t(k) * w + c]);
                float t = std::min(std::max((most - 0.1f) / 0.4f, 0.0f), 1.0f);
                out[size_t(r) * w + c] = 1 - t * t * (3 - 2 * t);
            }
    });
    return out;
}

// ---------------------------------------------------------------- eye openings

// MediaPipe landmark rings around each eye opening.
const int EYE_RINGS[2][16] = {{263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466},
                              {33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246}};

// The two eye openings, grown a little (more vertically: lids move that way).
// How far a photo can be trusted next to something that hides the surface behind it (texture.occlusion_falloff):
// 1 where no pixel within `radius` has a surface at least `step` metres nearer, falling to 0 where half the
// surroundings do. zbuf: nearest surface per pixel, a very large number where there is none.
vector<float> occlusion_falloff(const vector<float>& zbuf, int w, int h, int radius, float step = 0.008f) {
    // Nearest surface within the square around each pixel: rows, then columns.
    vector<float> rows(zbuf.size()), nearest(zbuf.size());
    parallel_for(h, [&](int r0, int r1) {
        for (int r = r0; r < r1; ++r)
            for (int c = 0; c < w; ++c) {
                float best = zbuf[size_t(r) * w + c];
                for (int x = std::max(c - radius, 0); x <= std::min(c + radius, w - 1); ++x) best = std::min(best, zbuf[size_t(r) * w + x]);
                rows[size_t(r) * w + c] = best;
            }
    });
    parallel_for(h, [&](int r0, int r1) {
        for (int r = r0; r < r1; ++r)
            for (int c = 0; c < w; ++c) {
                float best = rows[size_t(r) * w + c];
                for (int y = std::max(r - radius, 0); y <= std::min(r + radius, h - 1); ++y) best = std::min(best, rows[size_t(y) * w + c]);
                nearest[size_t(r) * w + c] = best;
            }
    });
    // Marked pixels, summed so that the count in any rectangle is four look-ups.
    vector<uint32_t> total(size_t(w + 1) * (h + 1), 0);
    for (int r = 0; r < h; ++r) {
        uint32_t run = 0;
        for (int c = 0; c < w; ++c) {
            run += (zbuf[size_t(r) * w + c] - nearest[size_t(r) * w + c]) > step ? 1u : 0u;
            total[size_t(r + 1) * (w + 1) + c + 1] = total[size_t(r) * (w + 1) + c + 1] + run;
        }
    }
    vector<float> out(zbuf.size());
    for (int r = 0; r < h; ++r) {
        int y0 = std::max(r - radius, 0), y1 = std::min(r + radius + 1, h);
        for (int c = 0; c < w; ++c) {
            int x0 = std::max(c - radius, 0), x1 = std::min(c + radius + 1, w);
            double marked = double(total[size_t(y1) * (w + 1) + x1]) - total[size_t(y0) * (w + 1) + x1] - total[size_t(y1) * (w + 1) + x0] + total[size_t(y0) * (w + 1) + x0];
            double share = marked / (double(y1 - y0) * double(x1 - x0));
            out[size_t(r) * w + c] = float(std::min(std::max(1.0 - 2.0 * share, 0.0), 1.0));
        }
    }
    return out;
}

vector<uint8_t> eye_opening_mask(const float* lm, int w, int h) {
    vector<uint8_t> mask(size_t(w) * h, 0);
    for (const auto& ring : EYE_RINGS) {
        double cx = 0, cy = 0;
        for (int i : ring) { cx += lm[2 * i] / 16.0; cy += lm[2 * i + 1] / 16.0; }
        vector<std::pair<long, long>> pts;
        for (int i : ring) pts.emplace_back(long(cx + (lm[2 * i] - cx) * 1.15), long(cy + (lm[2 * i + 1] - cy) * 1.6));
        std::sort(pts.begin(), pts.end());
        pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
        if (pts.size() < 3) continue;
        auto cross = [](const std::pair<long, long>& o, const std::pair<long, long>& a, const std::pair<long, long>& b) {
            return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first);
        };
        vector<std::pair<long, long>> hull(2 * pts.size());       // Andrew's monotone chain
        size_t k = 0;
        for (size_t i = 0; i < pts.size(); ++i) {
            while (k >= 2 && cross(hull[k - 2], hull[k - 1], pts[i]) <= 0) --k;
            hull[k++] = pts[i];
        }
        for (size_t i = pts.size() - 1, t = k + 1; i > 0; --i) {
            while (k >= t && cross(hull[k - 2], hull[k - 1], pts[i - 1]) <= 0) --k;
            hull[k++] = pts[i - 1];
        }
        hull.resize(k - 1);
        long x0 = hull[0].first, x1 = x0, y0 = hull[0].second, y1 = y0;
        for (auto& p : hull) {
            x0 = std::min(x0, p.first); x1 = std::max(x1, p.first);
            y0 = std::min(y0, p.second); y1 = std::max(y1, p.second);
        }
        x0 = std::max(x0, 0L); y0 = std::max(y0, 0L);
        x1 = std::min(x1, long(w - 1)); y1 = std::min(y1, long(h - 1));
        for (long y = y0; y <= y1; ++y)
            for (long x = x0; x <= x1; ++x) {
                bool pos = true, neg = true;               // inside = on the same side of every edge
                for (size_t i = 0; i < hull.size(); ++i) {
                    const auto &a = hull[i], &b = hull[(i + 1) % hull.size()];
                    long c = (b.first - a.first) * (y - a.second) - (b.second - a.second) * (x - a.first);
                    pos &= c >= 0;
                    neg &= c <= 0;
                }
                if (pos || neg) mask[size_t(y) * w + x] = 1;
            }
    }
    return mask;
}

// Paints the hole pixels of an RGB image from the pixels around it: grows inward one ring at a
// time, then smooths the filled area (texture.fill_from_surroundings).
void fill_from_surroundings(vector<uint8_t>& image, int w, int h, const vector<uint8_t>& hole, int smooth_passes = 12) {
    int ymin = h, ymax = -1, xmin = w, xmax = -1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (hole[size_t(y) * w + x]) {
                ymin = std::min(ymin, y); ymax = std::max(ymax, y);
                xmin = std::min(xmin, x); xmax = std::max(xmax, x);
            }
    if (ymax < 0) return;
    int y0 = std::max(ymin - 2, 0), y1 = std::min(ymax + 3, h), x0 = std::max(xmin - 2, 0), x1 = std::min(xmax + 3, w);
    int cw = x1 - x0, ch = y1 - y0;
    vector<float> img(size_t(cw) * ch * 3), next;
    vector<uint8_t> todo(size_t(cw) * ch), known(size_t(cw) * ch);
    for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x) {
            size_t i = size_t(y) * cw + x, src = size_t(y + y0) * w + (x + x0);
            for (int c = 0; c < 3; ++c) img[3 * i + c] = image[3 * src + c];
            todo[i] = hole[src];
            known[i] = !hole[src];
        }
    for (bool progress = true; progress;) {
        progress = false;
        vector<uint8_t> ring(known.size(), 0);
        next = img;
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < cw; ++x) {
                size_t i = size_t(y) * cw + x;
                if (known[i]) continue;
                float total[3] = {0, 0, 0}, count = 0;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        int yy = y + dy, xx = x + dx;
                        if ((dy == 0 && dx == 0) || yy < 0 || yy >= ch || xx < 0 || xx >= cw) continue;
                        size_t j = size_t(yy) * cw + xx;
                        if (!known[j]) continue;
                        count += 1;
                        for (int c = 0; c < 3; ++c) total[c] += img[3 * j + c];
                    }
                if (count > 0) {
                    for (int c = 0; c < 3; ++c) next[3 * i + c] = total[c] / count;
                    ring[i] = 1;
                    progress = true;
                }
            }
        img.swap(next);
        for (size_t i = 0; i < known.size(); ++i) known[i] |= ring[i];
    }
    for (int pass = 0; pass < smooth_passes; ++pass) {
        next = img;
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < cw; ++x) {
                size_t i = size_t(y) * cw + x;
                if (!todo[i]) continue;
                float total[3] = {0, 0, 0}, count = 0;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        int yy = y + dy, xx = x + dx;
                        if (yy < 0 || yy >= ch || xx < 0 || xx >= cw) continue;
                        size_t j = size_t(yy) * cw + xx;
                        count += 1;
                        for (int c = 0; c < 3; ++c) total[c] += img[3 * j + c];
                    }
                for (int c = 0; c < 3; ++c) next[3 * i + c] = total[c] / count;
            }
        img.swap(next);
    }
    for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x) {
            size_t i = size_t(y) * cw + x;
            if (!todo[i]) continue;
            for (int c = 0; c < 3; ++c)
                image[3 * (size_t(y + y0) * w + (x + x0)) + c] = uint8_t(std::min(std::max(std::nearbyint(img[3 * i + c]), 0.0f), 255.0f));
        }
}

// ---------------------------------------------------------------- lighting removal

inline void sh_basis(const float* n, double* Y) {
    double x = n[0], y = n[1], z = n[2];
    Y[0] = 1; Y[1] = x; Y[2] = y; Y[3] = z; Y[4] = x * y; Y[5] = y * z; Y[6] = 3 * z * z - 1; Y[7] = x * z; Y[8] = x * x - y * y;
}

bool solve9(double A[81], double b[9]) {            // Gaussian elimination with partial pivoting
    for (int i = 0; i < 9; ++i) {
        int p = i;
        for (int r = i + 1; r < 9; ++r)
            if (std::fabs(A[r * 9 + i]) > std::fabs(A[p * 9 + i])) p = r;
        if (std::fabs(A[p * 9 + i]) < 1e-14) return false;
        if (p != i) {
            for (int c = 0; c < 9; ++c) std::swap(A[i * 9 + c], A[p * 9 + c]);
            std::swap(b[i], b[p]);
        }
        for (int r = i + 1; r < 9; ++r) {
            double f = A[r * 9 + i] / A[i * 9 + i];
            for (int c = i; c < 9; ++c) A[r * 9 + c] -= f * A[i * 9 + c];
            b[r] -= f * b[i];
        }
    }
    for (int i = 8; i >= 0; --i) {
        for (int c = i + 1; c < 9; ++c) b[i] -= A[i * 9 + c] * b[c];
        b[i] /= A[i * 9 + i];
    }
    return true;
}

// Takes the smooth lighting out of one photo's skin samples: brightness is fitted as a
// second-order spherical-harmonic function of the surface normal and divided out.
void remove_shading(vector<float>& color, const vector<float>& normals, const vector<float>& weight, double strength = 0.75) {
    size_t n = weight.size();
    vector<size_t> sel;
    for (size_t i = 0; i < n; ++i)
        if (weight[i] > 0.15f) sel.push_back(i);
    if (sel.size() < 2000) return;
    vector<double> lum(sel.size()), w(sel.size()), resid(sel.size());
    for (size_t k = 0; k < sel.size(); ++k) {
        size_t i = sel[k];
        lum[k] = (double(color[3 * i]) + color[3 * i + 1] + color[3 * i + 2]) / 3.0;
        w[k] = weight[i];
    }
    double coeff[9] = {0};
    for (int it = 0; it < 4; ++it) {
        double A[81] = {0}, b[9] = {0}, Y[9];
        for (size_t k = 0; k < sel.size(); ++k) {
            sh_basis(&normals[3 * sel[k]], Y);
            for (int r = 0; r < 9; ++r) {
                b[r] += w[k] * Y[r] * lum[k];
                for (int c = 0; c < 9; ++c) A[r * 9 + c] += w[k] * Y[r] * Y[c];
            }
        }
        if (!solve9(A, b)) return;
        std::memcpy(coeff, b, sizeof(coeff));
        for (size_t k = 0; k < sel.size(); ++k) {
            sh_basis(&normals[3 * sel[k]], Y);
            double fit = 0;
            for (int r = 0; r < 9; ++r) fit += Y[r] * coeff[r];
            resid[k] = lum[k] - fit;
        }
        vector<double> mag(sel.size());
        for (size_t k = 0; k < sel.size(); ++k) mag[k] = std::fabs(resid[k]);
        double scale = 1.4826 * median_of(mag) + 1e-6;
        for (size_t k = 0; k < sel.size(); ++k) w[k] = weight[sel[k]] / (1.0 + (resid[k] / (2.0 * scale)) * (resid[k] / (2.0 * scale)));
    }
    vector<double> shade(n), typical(sel.size());
    for (size_t i = 0; i < n; ++i) {
        double Y[9], s = 0;
        sh_basis(&normals[3 * i], Y);
        for (int r = 0; r < 9; ++r) s += Y[r] * coeff[r];
        shade[i] = s;
    }
    for (size_t k = 0; k < sel.size(); ++k) typical[k] = shade[sel[k]];
    double middle = median_of(typical);
    for (size_t i = 0; i < n; ++i) {
        // Partial and bounded: surfaces that are dark because they are tucked away (under the
        // nose, under the lip) are not just badly lit, and brightening them fully makes them glow.
        double s = std::min(std::max(1.0 + strength * (shade[i] / middle - 1.0), 0.72), 1.45);
        for (int c = 0; c < 3; ++c) color[3 * i + c] = float(color[3 * i + c] / s);
    }
}

void set_error(char* error, size_t size, const std::string& message) {
    if (error && size > 0) {
        std::strncpy(error, message.c_str(), size - 1);
        error[size - 1] = '\0';
    }
}

} // namespace

avc_texture_options avc_default_texture_options(void) {
    avc_texture_options o;
    o.size = 2048;
    o.delight = 1;
    o.reach = 0.024;
    o.below_chin = -1.0;
    o.below_fade = 0.01;
    o.plain_tone = 0;
    o.detail_sigma = 0.0;
    o.detail_power = 8.0;
    return o;
}

int avc_bake_texture(const avc_template* tpl, const float* points, const avc_texture_view* views, int view_count,
                     const avc_texture_options* options, avc_texture* out, char* error, size_t error_size) {
    if (!tpl || !points || !views || !out || view_count < 1) {
        set_error(error, error_size, "nothing to bake a texture from");
        return 1;
    }
    if (tpl->uv.empty() || tpl->skin_tris.empty() || tpl->draw_tris.empty()) {
        set_error(error, error_size, "the template pack has no texture layout (re-export it)");
        return 1;
    }
    try {
        auto started = std::chrono::steady_clock::now();
        avc_texture_options opt = options ? *options : avc_default_texture_options();
        const int S = opt.size, N = tpl->N;
        const double face_radius = opt.reach > 0 ? opt.reach : 0.024, sharpness = 3.0, near = 0.05;
        const size_t px = size_t(S) * S;

        // Vertex normals of the fitted head.
        vector<double> P(points, points + size_t(N) * 3), vn(size_t(N) * 3, 0.0);
        for (size_t t = 0; t < tpl->tris.size(); t += 3) {
            const double *a = &P[3 * tpl->tris[t]], *b = &P[3 * tpl->tris[t + 1]], *c = &P[3 * tpl->tris[t + 2]];
            double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            double fn[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
            for (int k = 0; k < 3; ++k)
                for (int d = 0; d < 3; ++d) vn[3 * tpl->tris[t + k] + d] += fn[d];
        }
        for (int i = 0; i < N; ++i) {
            double* n = &vn[3 * i];
            double len = std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-12);
            n[0] /= len; n[1] /= len; n[2] /= len;
        }

        // 1. Which point of the head each texel of the skin shows.
        vector<int> texel_of(px, -1);      // texture pixel -> index into the lists below
        vector<int> texel_px;
        vector<float> pos, nrm;
        texel_px.reserve(px); pos.reserve(px * 3); nrm.reserve(px * 3);         // so that they need not be copied as they grow; what is not used takes no memory
        for (int t : tpl->skin_tris) {
            double x[3], y[3];
            for (int k = 0; k < 3; ++k) {
                const float* uv = &tpl->uv[2 * tpl->tri_corners[3 * t + k]];
                x[k] = uv[0] * S;
                y[k] = (1.0 - uv[1]) * S;
            }
            double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (std::fabs(area) < 1e-12) continue;
            int c0 = std::max(int(std::floor(std::min({x[0], x[1], x[2]}) - 0.5)), 0), c1 = std::min(int(std::ceil(std::max({x[0], x[1], x[2]}) - 0.5)), S - 1);
            int r0 = std::max(int(std::floor(std::min({y[0], y[1], y[2]}) - 0.5)), 0), r1 = std::min(int(std::ceil(std::max({y[0], y[1], y[2]}) - 0.5)), S - 1);
            const int* tri = &tpl->tris[3 * t];
            for (int r = r0; r <= r1; ++r)
                for (int c = c0; c <= c1; ++c) {
                    double qx = c + 0.5, qy = r + 0.5;
                    double b0 = ((x[1] - qx) * (y[2] - qy) - (x[2] - qx) * (y[1] - qy)) / area;
                    double b1 = ((x[2] - qx) * (y[0] - qy) - (x[0] - qx) * (y[2] - qy)) / area;
                    double b2 = 1.0 - b0 - b1;
                    if (b0 < 0 || b1 < 0 || b2 < 0) continue;
                    double p[3], n[3];
                    for (int d = 0; d < 3; ++d) {
                        p[d] = b0 * P[3 * tri[0] + d] + b1 * P[3 * tri[1] + d] + b2 * P[3 * tri[2] + d];
                        n[d] = b0 * vn[3 * tri[0] + d] + b1 * vn[3 * tri[1] + d] + b2 * vn[3 * tri[2] + d];
                    }
                    double len = std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-12);
                    int& id = texel_of[size_t(r) * S + c];
                    if (id < 0) {
                        id = int(texel_px.size());
                        texel_px.push_back(r * S + c);
                        pos.resize(pos.size() + 3);
                        nrm.resize(nrm.size() + 3);
                    }
                    for (int d = 0; d < 3; ++d) {
                        pos[3 * size_t(id) + d] = float(p[d]);
                        nrm[3 * size_t(id) + d] = float(n[d] / len);
                    }
                }
        }
        done_with(texel_of);
        const size_t M = texel_px.size();
        if (M == 0) throw std::runtime_error("the skin has no texels");

        // 2. Only the face itself is taken from the photos: within face_radius of a fitted
        //    landmark, fading out over the last centimetre.
        vector<double> lm;
        tpl->landmark_positions(P.data(), lm);
        const double cell = face_radius + 0.012;
        auto key = [&](double x, double y, double z) {
            long long ix = (long long)std::floor(x / cell), iy = (long long)std::floor(y / cell), iz = (long long)std::floor(z / cell);
            return (ix * 73856093LL) ^ (iy * 19349663LL) ^ (iz * 83492791LL);
        };
        std::unordered_map<long long, vector<int>> grid;
        for (int l = 0; l < LM; ++l)
            if (tpl->valid[l]) grid[key(lm[3 * l], lm[3 * l + 1], lm[3 * l + 2])].push_back(l);
        // With below_chin: the height under which nothing is taken, across the head (x; up is +Z). It follows the
        // jaw line and is held level outside the jaw corners. A level limit at the chin's height left a strip under
        // each jaw corner, which lies some 3 cm higher than the chin: a far side photo taken from a little below the
        // head sees that strip at a slant, and it came as stretched beard that ends where the photo stops seeing it.
        vector<std::pair<double, double>> jaw;
        for (int l : JAW_LINE) jaw.emplace_back(lm[3 * l], lm[3 * l + 2]);
        std::sort(jaw.begin(), jaw.end());
        auto jaw_height = [&](double x) {
            if (x <= jaw.front().first) return jaw.front().second;
            for (size_t j = 1; j < jaw.size(); ++j)
                if (x <= jaw[j].first) {
                    double f = (x - jaw[j - 1].first) / std::max(jaw[j].first - jaw[j - 1].first, 1e-12);
                    return jaw[j - 1].second + f * (jaw[j].second - jaw[j - 1].second);
                }
            return jaw.back().second;
        };
        vector<float> region(M, 0.0f);
        vector<int> active;                 // texels a photo may contribute to
        for (size_t i = 0; i < M; ++i) {
            const float* p = &pos[3 * i];
            double best = std::numeric_limits<double>::max();
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dz = -1; dz <= 1; ++dz) {
                        auto it = grid.find(key(p[0] + dx * cell, p[1] + dy * cell, p[2] + dz * cell));
                        if (it == grid.end()) continue;
                        for (int l : it->second) {
                            double ex = p[0] - lm[3 * l], ey = p[1] - lm[3 * l + 1], ez = p[2] - lm[3 * l + 2];
                            best = std::min(best, ex * ex + ey * ey + ez * ez);
                        }
                    }
            region[i] = float(std::min(std::max((face_radius - std::sqrt(best)) / 0.01, 0.0), 1.0));
            if (opt.below_chin >= 0)        // nothing from lower than a little under the jaw line
                region[i] *= float(std::min(std::max((p[2] - (jaw_height(p[0]) - opt.below_chin)) / (opt.below_fade > 0 ? opt.below_fade : 0.01), 0.0), 1.0));
            if (region[i] > 0) active.push_back(int(i));
        }
        const size_t A = active.size();
        vector<float> anrm(A * 3);
        for (size_t a = 0; a < A; ++a)
            for (int d = 0; d < 3; ++d) anrm[3 * a + d] = nrm[3 * size_t(active[a]) + d];
        done_with(nrm);

        // 3. What every photo shows at those texels, and how much to trust it.
        // Kept of each photo only where it counts: it sees some third of the texels.
        struct Shown { vector<int> at; vector<float> color, weight; };      // at: which of the active texels, ascending
        vector<Shown> shown(static_cast<size_t>(view_count));
        vector<float> hidden(A, 0.0f);      // per texel: the weight the photos would have had there but for the hair
        vector<double> frontal(size_t(view_count), 0.0);
        for (int k = 0; k < view_count; ++k) {
            const avc_texture_view& v = views[k];
            const int w = v.width, h = v.height;
            vector<uint8_t> image(size_t(w) * h * 3);
            for (size_t i = 0; i < size_t(w) * h; ++i)
                for (int c = 0; c < 3; ++c) image[3 * i + c] = v.pixels[i * v.channels + c];
            // The avatar has its own eyeballs: paint the photo's eye openings over with skin.
            if (v.landmarks) fill_from_surroundings(image, w, h, eye_opening_mask(v.landmarks, w, h));

            // What hides what from this camera: nearest surface along every pixel ray.
            vector<float> zbuf(size_t(w) * h, std::numeric_limits<float>::max());
            vector<double> cam(size_t(N) * 3);
            for (int i = 0; i < N; ++i) {
                const double* p = &P[3 * i];
                for (int r = 0; r < 3; ++r) cam[3 * i + r] = v.R[3 * r] * p[0] + v.R[3 * r + 1] * p[1] + v.R[3 * r + 2] * p[2] + v.t[r];
            }
            for (int t : tpl->draw_tris) {
                const int* tri = &tpl->tris[3 * t];
                double x[3], y[3], iz[3];
                bool ok = true;
                for (int j = 0; j < 3; ++j) {
                    const double* c = &cam[3 * tri[j]];
                    if (c[2] <= near) { ok = false; break; }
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
                        float z = float(1.0 / (b0 * iz[0] + b1 * iz[1] + b2 * iz[2]));
                        float& best = zbuf[size_t(r) * w + c];
                        if (z < best) best = z;
                    }
            }
            // Beside the outline of something nearer the photo is trusted less (see occlusion_falloff):
            // over 1.5 % of the face's height in the photo, or of the photo's height when the face is not given.
            double extent = 0.4 * h;
            if (v.landmarks) {
                float lo = v.landmarks[1], hi = v.landmarks[1];
                for (int l = 1; l < AVC_LANDMARKS; ++l) {
                    lo = std::min(lo, v.landmarks[2 * l + 1]);
                    hi = std::max(hi, v.landmarks[2 * l + 1]);
                }
                extent = double(hi) - double(lo);
            }
            const vector<float> trust = occlusion_falloff(zbuf, w, h, std::max(2, int(std::nearbyint(0.015 * extent))));
            // Nothing from the hair of the head or from within HAIR_REACH of it (see clear_of_hair).
            vector<float> clear;
            if (v.hair_mask)
                clear = clear_of_hair(v.hair_mask, v.hw, v.hh, std::max(1, int(std::nearbyint(HAIR_REACH * extent * v.hw / w))),
                                      std::max(1, int(std::nearbyint(HAIR_REACH * extent * v.hh / h))));
            double eye[3];
            for (int d = 0; d < 3; ++d) eye[d] = -(v.R[d] * v.t[0] + v.R[3 + d] * v.t[1] + v.R[6 + d] * v.t[2]);

            // How squarely this camera faces the face as a whole (for choosing the colour reference below).
            for (size_t a = 0; a < A; ++a) {
                const float *p = &pos[3 * size_t(active[a])], *n = &anrm[3 * a];
                double d[3] = {eye[0] - p[0], eye[1] - p[1], eye[2] - p[2]};
                frontal[size_t(k)] += region[size_t(active[a])] * (n[0] * d[0] + n[1] * d[1] + n[2] * d[2]) / std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            }

            vector<float> col(A * 3, 0.0f), wgt(A, 0.0f);
            parallel_for(int(A), [&](int a0, int a1) {
                for (int a = a0; a < a1; ++a) {
                    const float *p = &pos[3 * size_t(active[a])], *n = &anrm[3 * size_t(a)];
                    double c[3];
                    for (int r = 0; r < 3; ++r) c[r] = v.R[3 * r] * p[0] + v.R[3 * r + 1] * p[1] + v.R[3 * r + 2] * p[2] + v.t[r];
                    double pu = v.fx * c[0] / c[2] + v.cx, pv = v.fy * c[1] / c[2] + v.cy;
                    sample_rgb(image.data(), w, h, pu, pv, &col[3 * size_t(a)]);
                    bool inside = pu > 1 && pu < w - 2 && pv > 1 && pv < h - 2;
                    if (!inside || c[2] <= near) continue;
                    double sx = std::min(std::max(pu - 0.5, 0.0), w - 1.001), sy = std::min(std::max(pv - 0.5, 0.0), h - 1.001);
                    size_t pixel = size_t(std::nearbyint(sy)) * w + size_t(std::nearbyint(sx));
                    float seen = zbuf[pixel];
                    if (!(c[2] < seen + 0.004)) continue;
                    double d[3] = {eye[0] - p[0], eye[1] - p[1], eye[2] - p[2]};
                    double len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                    double facing = std::min(std::max((n[0] * d[0] + n[1] * d[1] + n[2] * d[2]) / len, 0.0), 1.0);
                    double weight = std::pow(facing, sharpness) * region[size_t(active[a])] * trust[pixel];
                    if (v.hair_mask) {
                        float free = sample_mask(clear.data(), v.hw, v.hh, pu * v.hw / w, pv * v.hh / h);
                        hidden[size_t(a)] += float(weight * (1 - free));
                        weight *= free;
                    }
                    if (v.skin_mask) weight *= sample_mask(v.skin_mask, v.mw, v.mh, pu * v.mw / w, pv * v.mh / h);
                    wgt[size_t(a)] = float(weight);
                }
            });
            if (opt.delight) remove_shading(col, anrm, wgt);
            size_t count = 0;
            for (float w1 : wgt) count += w1 > 0;
            Shown& s1 = shown[size_t(k)];
            s1.at.reserve(count); s1.color.reserve(count * 3); s1.weight.reserve(count);
            for (size_t a = 0; a < A; ++a)
                if (wgt[a] > 0) {
                    s1.at.push_back(int(a));
                    s1.weight.push_back(wgt[a]);
                    for (int c = 0; c < 3; ++c) s1.color.push_back(col[3 * a + c]);
                }
        }
        done_with(pos); done_with(anrm); done_with(region);

        // 4. Match every photo's brightness to the front photo's where they overlap: one gain for the three
        // channels. The colour is left as each photo has it. Matched channel by channel, a side photo took
        // the colour the front photo has on that side of the face, and a room lit warm from one side and by
        // a window from the other went on to the whole head: in one capture the photos of one side had their
        // blue raised 1.57 times and those of the other lowered to 0.71. Over 11 captures the two cheeks'
        // colours in the texture are 4.9 apart with one gain (median, CIELAB a*b*) against 17.8, nearer in
        // every one. The front photo is the reference because it overlaps both sides.
        int ref = 0;
        for (int k = 1; k < view_count; ++k)
            if (frontal[size_t(k)] > frontal[size_t(ref)]) ref = k;
        for (int k = 0; k < view_count; ++k) {
            if (k == ref) continue;
            double mine = 0, theirs = 0;
            size_t both = 0;
            Shown &one = shown[size_t(k)], &other = shown[size_t(ref)];
            for (size_t i = 0, j = 0; i < one.at.size(); ++i) {
                while (j < other.at.size() && other.at[j] < one.at[i]) ++j;
                if (j == other.at.size()) break;
                if (other.at[j] == one.at[i] && one.weight[i] > 0.15f && other.weight[j] > 0.15f) {
                    ++both;
                    for (int c = 0; c < 3; ++c) { mine += one.color[3 * i + c]; theirs += other.color[3 * j + c]; }
                }
            }
            if (both <= 500) continue;
            float gain = float(std::min(std::max((theirs / (3.0 * both)) / std::max(mine / (3.0 * both), 1.0), 0.6), 1.6));
            for (float& value : one.color) value *= gain;
        }

        // 5. Blend the photos, then the result with the person's skin tone where no photo reaches.
        vector<float> photo(px * 3, 0.0f), cover(px, 0.0f);
        vector<uint8_t> is_texel(px, 0);
        for (size_t i = 0; i < M; ++i) is_texel[size_t(texel_px[i])] = 1;
        {
            const bool two_bands = opt.detail_sigma > 0 && view_count > 1;
            vector<double> wsum(A, 0.0), blend(A * 3, 0.0);
            for (const Shown& one : shown)
                for (size_t i = 0; i < one.at.size(); ++i) wsum[size_t(one.at[i])] += one.weight[i];
            for (size_t a = 0; a < A; ++a) cover[size_t(texel_px[size_t(active[a])])] = float(std::min(std::max(wsum[a] / 0.25, 0.0), 1.0));
            if (!two_bands) {
                for (const Shown& one : shown)
                    for (size_t i = 0; i < one.at.size(); ++i)
                        for (int c = 0; c < 3; ++c) blend[3 * size_t(one.at[i]) + c] += double(one.color[3 * i + c]) * one.weight[i];
                for (size_t a = 0; a < A; ++a)
                    for (int c = 0; c < 3; ++c) blend[3 * a + c] /= std::max(wsum[a], 1e-6);
            } else {
                // In two bands. Each photo is split, in the texture, into what a blur leaves of it and the detail above
                // that. The blurred parts are blended with the weights as above: colour and light pass smoothly from one
                // photo to the next. The detail comes with the weights to a high power, so nearly all from the photo that
                // sees the texel best: hairs and pores are one photo's, not several laid over each other a little apart.
                vector<double> ssum(A, 0.0);
                for (const Shown& one : shown)
                    for (size_t i = 0; i < one.at.size(); ++i) ssum[size_t(one.at[i])] += std::pow(double(one.weight[i]), opt.detail_power);
                vector<float> low(px), seen(px);                            // one channel at a time
                for (const Shown& one : shown) {
                    auto place = [&](size_t i) { return size_t(texel_px[size_t(active[size_t(one.at[i])])]); };
                    std::fill(seen.begin(), seen.end(), 0.0f);
                    for (size_t i = 0; i < one.at.size(); ++i) seen[place(i)] = 1.0f;
                    gaussian_blur(seen, S, S, 1, opt.detail_sigma);
                    for (int c = 0; c < 3; ++c) {
                        std::fill(low.begin(), low.end(), 0.0f);
                        for (size_t i = 0; i < one.at.size(); ++i) low[place(i)] = one.color[3 * i + c];
                        gaussian_blur(low, S, S, 1, opt.detail_sigma);
                        for (size_t i = 0; i < one.at.size(); ++i) {
                            const size_t at = place(i), a = size_t(one.at[i]);
                            double share = std::max(double(seen[at]), 1e-4);
                            double coarse = one.weight[i] / std::max(wsum[a], 1e-6);
                            double fine = std::pow(double(one.weight[i]), opt.detail_power) / std::max(ssum[a], 1e-30);
                            double smooth = low[at] / share;
                            blend[3 * a + c] += smooth * coarse + (one.color[3 * i + c] - smooth) * fine;
                        }
                    }
                }
            }
            for (size_t a = 0; a < A; ++a) {
                size_t at = size_t(texel_px[size_t(active[a])]);
                for (int c = 0; c < 3; ++c) photo[3 * at + c] = float(blend[3 * a + c]);
            }
        }
        done_with(shown);
        // Median, not mean: a beard or brows must not darken the tone used outside the face.
        double tone[3] = {tpl->skin_tone[0], tpl->skin_tone[1], tpl->skin_tone[2]};
        vector<double> channel;
        size_t good = 0;
        for (size_t i = 0; i < px; ++i) good += cover[i] > 0.8f;
        if (good > 1000)
            for (int c = 0; c < 3; ++c) {
                channel.clear();
                for (size_t i = 0; i < px; ++i)
                    if (cover[i] > 0.8f) channel.push_back(photo[3 * i + c]);
                tone[c] = median_of(channel);
            }
        // Where hair hid the face, the skin takes the colour of the covered skin nearest to it instead of the
        // person's tone: a forehead or a temple is lit differently from the median of the face, and a patch of
        // the tone in the place of a strand would show as much as the strand did. `beyond` is what is added to
        // the tone: the covered skin's mean colour around a place less the tone, full where hair hid the face
        // and gone about 1.5 cm from there (so the jaw, the neck and the ears are as they were: the tone).
        // Worked out on a texture an eighth of the size.
        vector<float> beyond, by_hair;              // by_hair: 1 where hair hid the face, 0 away from there; both empty: nowhere
        const int F = 8, s = S / F;
        bool hair_given = false;
        for (int k = 0; k < view_count; ++k) hair_given = hair_given || views[k].hair_mask;
        if (S % F == 0 && good > 1000 && hair_given && !opt.plain_tone) {
            beyond.assign(px * 3, 0.0f); by_hair.assign(px, 0.0f);
            vector<float> under(size_t(s) * s, 0.0f);       // how much of each small texel hair hid
            for (size_t a = 0; a < A; ++a) {
                int at = texel_px[size_t(active[a])];
                under[size_t(at / S / F) * s + at % S / F] += std::min(std::max(hidden[a] / 0.25f, 0.0f), 1.0f) / (F * F);
            }
            gaussian_blur(under, s, s, 1, 8.0);
            vector<float> sum(size_t(s) * s * 3, 0.0f), share(size_t(s) * s, 0.0f);
            for (int r = 0; r < S; ++r)
                for (int c = 0; c < S; ++c) {
                    size_t i = size_t(r) * S + c, j = size_t(r / F) * s + c / F;
                    if (cover[i] <= 0.8f) continue;
                    share[j] += 1.0f / (F * F);
                    for (int ch = 0; ch < 3; ++ch) sum[3 * j + ch] += photo[3 * i + ch] / (F * F);
                }
            gaussian_blur(sum, s, s, 3, 20.0);
            gaussian_blur(share, s, s, 1, 20.0);
            for (size_t j = 0; j < size_t(s) * s; ++j) {
                float m = std::min(std::max(share[j] / 0.5f, 0.0f), 1.0f);
                float g = std::min(std::max(under[j] / 0.25f, 0.0f), 1.0f);
                under[j] = g * g * (3 - 2 * g);
                m = m * m * (3 - 2 * m) * under[j];
                for (int ch = 0; ch < 3; ++ch) sum[3 * j + ch] = m * (sum[3 * j + ch] / std::max(share[j], 1e-4f) - float(tone[ch]));
            }
            parallel_for(S, [&](int r0, int r1) {           // back to full size, as cv2.resize(INTER_LINEAR) does
                for (int r = r0; r < r1; ++r) {
                    double y = std::min(std::max((r + 0.5) / F - 0.5, 0.0), double(s - 1));
                    int ya = int(y), yb = std::min(ya + 1, s - 1);
                    float fy = float(y - ya);
                    for (int c = 0; c < S; ++c) {
                        double x = std::min(std::max((c + 0.5) / F - 0.5, 0.0), double(s - 1));
                        int xa = int(x), xb = std::min(xa + 1, s - 1);
                        float fx = float(x - xa);
                        for (int ch = 0; ch < 3; ++ch)
                            beyond[3 * (size_t(r) * S + c) + ch] =
                                (sum[3 * (size_t(ya) * s + xa) + ch] * (1 - fx) + sum[3 * (size_t(ya) * s + xb) + ch] * fx) * (1 - fy) +
                                (sum[3 * (size_t(yb) * s + xa) + ch] * (1 - fx) + sum[3 * (size_t(yb) * s + xb) + ch] * fx) * fy;
                        by_hair[size_t(r) * S + c] =
                            (under[size_t(ya) * s + xa] * (1 - fx) + under[size_t(ya) * s + xb] * fx) * (1 - fy) +
                            (under[size_t(yb) * s + xa] * (1 - fx) + under[size_t(yb) * s + xb] * fx) * fy;
                    }
                }
            });
        }
        vector<uint8_t> has(px);
        for (size_t i = 0; i < px; ++i) has[i] = cover[i] > 0.05f;
        fill_invalid(photo, has, S, 6.0);
        vector<float> alpha(px);
        for (size_t i = 0; i < px; ++i) alpha[i] = std::min(std::max((cover[i] - 0.1f) / 0.6f, 0.0f), 1.0f);
        gaussian_blur(alpha, S, S, 1, 28.0);                     // wide, soft edge
        vector<uint8_t> share(px);                               // the photos' share of every texel (avc_texture.reached)
        for (size_t i = 0; i < px; ++i) {
            float covered = std::min(std::max(cover[i] / 0.05f, 0.0f), 1.0f);
            float a = std::min(alpha[i], covered);
            // Where hair hid the face the soft edge lies inside what the photos cover: the blurred cover is one
            // half at the border and the photo fades in from there, so the skin right beside the hair, the least
            // sure of all, counts least. (Elsewhere the edge is as it was: half photo, half tone at the border.)
            float in = std::min(std::max((alpha[i] - 0.5f) / 0.45f, 0.0f), 1.0f);
            if (!by_hair.empty()) a += (std::min(in * in * (3 - 2 * in), covered) - a) * by_hair[i];
            share[i] = (uint8_t)std::nearbyint(255.0f * std::min(std::max(a, 0.0f), 1.0f));
            for (int c = 0; c < 3; ++c) photo[3 * i + c] = a * photo[3 * i + c] + (1 - a) * (float(tone[c]) + (beyond.empty() ? 0.0f : beyond[3 * i + c]));
        }
        done_with(beyond); done_with(by_hair); done_with(alpha);
        fill_invalid(photo, is_texel, S, 3.0);                   // bleed over UV seams

        std::memset(out, 0, sizeof(*out));
        out->size = S;
        out->rgb = static_cast<unsigned char*>(std::malloc(px * 3));
        for (size_t i = 0; i < px * 3; ++i) out->rgb[i] = (unsigned char)std::min(std::max(photo[i], 0.0f), 255.0f);
        out->reached = static_cast<unsigned char*>(std::malloc(px));
        std::memcpy(out->reached, share.data(), px);
        size_t taken = 0;
        for (size_t i = 0; i < M; ++i) taken += cover[size_t(texel_px[i])] > 0.5f;
        out->coverage = float(double(taken) / double(M));
        for (int c = 0; c < 3; ++c) out->skin_tone[c] = float(tone[c]);
        out->seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        return 0;
    } catch (...) {
        const avc::Caught e;
        set_error(error, error_size, e.what());
        return 2;
    }
}

void avc_texture_free(avc_texture* texture) {
    if (!texture) return;
    std::free(texture->rgb);
    std::free(texture->reached);
    std::memset(texture, 0, sizeof(*texture));
}
