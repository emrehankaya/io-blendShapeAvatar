// The skin's normal and roughness map, worked out from its own picture when an avatar is loaded (avatar_renderer.cpp;
// materials/skin.mat). So every avatar has them, those made before too, on the Mac and on the phones, without a new file.
//
// What the picture holds finer than about a millimetre is taken for the skin's relief: a dark spot is a pore or a crease, a
// bright one stands up. The picture is of an ordinary video, in which pores are faint; so small pits are added where people
// have them (nose, cheeks beside it, forehead, chin), a millimetre apart, always the same ones. Hair (beard, brows) is told by its
// contrast: it is rougher than skin, and its relief is held back, or each hair would throw a glint.
//
// How rough: skin is oilier, so smoother, on the nose, the forehead and the lips than on cheeks and neck. The places are the
// template's, whose layout every avatar shares.
//
// A texel: red, green the surface's slope along the picture's two axes (0.5 level, 0..1 = -SLOPE..SLOPE), blue how rough
// beside the avatar's own roughness (0..1 = 0..2 times), alpha 255.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace skinsurface {

constexpr float SLOPE = 1.0f;

// Three passes of a sliding mean: near enough to a Gaussian, and as fast for a wide one as for a narrow one.
inline void blur(std::vector<float>& a, int w, int h, float sigma) {
    const int r = std::max(1, (int) std::lround(std::sqrt(4 * sigma * sigma + 1) / 2 - 0.5));
    std::vector<float> t(a.size());
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < h; y++) {
            const float* in = a.data() + (size_t) y * w;
            float* out = t.data() + (size_t) y * w;
            float sum = in[0] * (float) (r + 1);
            for (int x = 1; x <= r; x++) sum += in[std::min(x, w - 1)];
            for (int x = 0; x < w; x++) {
                out[x] = sum / (float) (2 * r + 1);
                sum += in[std::min(x + r + 1, w - 1)] - in[std::max(x - r, 0)];
            }
        }
        // Down the picture a whole row at a time, so that the memory is read in order.
        std::vector<float> sum((size_t) w);
        for (int x = 0; x < w; x++) sum[x] = t[x] * (float) (r + 1);
        for (int y = 1; y <= r; y++) for (int x = 0; x < w; x++) sum[x] += t[(size_t) std::min(y, h - 1) * w + x];
        for (int y = 0; y < h; y++) {
            const float *in = t.data() + (size_t) std::min(y + r + 1, h - 1) * w, *off = t.data() + (size_t) std::max(y - r, 0) * w;
            float* out = a.data() + (size_t) y * w;
            for (int x = 0; x < w; x++) { out[x] = sum[x] / (float) (2 * r + 1); sum[x] += in[x] - off[x]; }
        }
    }
}

inline float step(float from, float to, float x) { const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f); return t * t * (3 - 2 * t); }
inline float spot(float u, float v, float cu, float cv, float ru, float rv) { const float a = (u - cu) / ru, b = (v - cv) / rv; return std::exp(-(a * a + b * b)); }

// rgba: the skin's picture, first row on top. mm: how much skin a texel covers. face: the picture is the face's, laid out as the
// template has it.
inline std::vector<uint8_t> make(const uint8_t* rgba, int w, int h, float mm, bool face) {
    const size_t n = (size_t) w * h;
    std::vector<float> fine(n), wide(n);
    for (size_t i = 0; i < n; i++) {
        const uint8_t* p = rgba + 4 * i;
        const float l = (0.3f * p[0] + 0.6f * p[1] + 0.1f * p[2]) / 255.0f;
        fine[i] = std::log2(l * l + 0.01f);
    }
    wide = fine;
    blur(wide, w, h, std::max(1.0f / mm, 1.5f));
    for (size_t i = 0; i < n; i++) fine[i] -= wide[i];
    // How strong the detail is on plain skin: the calmer part of what is skin for certain.
    std::vector<float> some;
    for (size_t i = 0; i < n; i += 37) if (rgba[4 * i + 3] > 250) some.push_back(std::fabs(fine[i]));
    if (some.size() < 100) some.assign(100, 0.02f);
    std::nth_element(some.begin(), some.begin() + (long) some.size() / 3, some.end());
    const float usual = std::max(some[some.size() / 3], 0.004f) * 2.2f;           // about the calm skin's standard deviation
    std::vector<float> hair(n);
    for (size_t i = 0; i < n; i++) hair[i] = std::min(std::fabs(fine[i]), usual * 12);
    blur(hair, w, h, 1.6f / mm);
    std::vector<float> high(n);                                                   // the relief, in millimetres
    std::vector<uint8_t> out(n * 4, 255);
    for (int y = 0; y < h; y++) {
        const float v = ((float) y + 0.5f) / (float) h;
        for (int x = 0; x < w; x++) {
            const size_t i = (size_t) y * w + x;
            const float u = ((float) x + 0.5f) / (float) w, skin = (float) rgba[4 * i + 3] / 255.0f;
            const float hairy = std::max(step(1.8f, 4.0f, hair[i] / usual), 1 - skin);
            high[i] = 0.040f * std::tanh(fine[i] / (3 * usual)) * (1 - 0.65f * hairy) * skin;
            float rough = 1.05f;
            if (face) {
                rough -= 0.26f * spot(u, v, 0.5f, 0.39f, 0.09f, 0.10f);                               // nose
                rough -= 0.18f * spot(u, v, 0.5f, 0.15f, 0.22f, 0.06f);                               // forehead
                rough -= 0.10f * spot(u, v, 0.5f, 0.66f, 0.08f, 0.03f);                               // chin
                rough -= 0.10f * (spot(u, v, 0.29f, 0.36f, 0.07f, 0.05f) + spot(u, v, 0.71f, 0.36f, 0.07f, 0.05f));   // cheekbones
                const float a = std::fabs(u - 0.5f) / 0.13f, b = (v - 0.565f) / 0.075f, ring = std::pow(a, 1.5f) + b * b;   // to a point at the corners
                rough -= 0.30f * step(1.1f, 0.85f, ring) * (1 - hairy);                              // lips
            }
            rough += 0.30f * hairy;
            hair[i] = hairy;
            wide[i] = rough;
        }
    }
    // Pores.
    const float cell = 1.0f / mm;
    const int reach = std::max(1, (int) std::ceil(0.5f / mm));
    uint32_t seed = 9;
    auto chance = [&] { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 16777216.0f; };
    for (float cy = 0; cy < (float) h; cy += cell)
        for (float cx = 0; cx < (float) w; cx += cell) {
            const float px = cx + chance() * cell, py = cy + chance() * cell, deep = 0.35f + 0.65f * chance(), size = (0.13f + 0.09f * chance()) / mm;
            const int ix = (int) px, iy = (int) py;
            if (ix >= w || iy >= h) continue;
            const float u = px / (float) w, v = py / (float) h;
            float many = 0.25f;
            if (face) many += 0.75f * spot(u, v, 0.5f, 0.40f, 0.10f, 0.07f) + 0.6f * (spot(u, v, 0.36f, 0.43f, 0.07f, 0.06f) + spot(u, v, 0.64f, 0.43f, 0.07f, 0.06f))
                              + 0.35f * spot(u, v, 0.5f, 0.15f, 0.22f, 0.07f) + 0.4f * spot(u, v, 0.5f, 0.68f, 0.08f, 0.04f);
            many *= (1 - hair[(size_t) iy * w + ix]) * std::min((size > 0.8f ? 1.0f : size / 0.8f), 1.0f);
            const float down = 0.054f * deep * std::min(many, 1.0f);
            if (down < 0.0036f) continue;
            for (int y = std::max(iy - reach, 0); y <= std::min(iy + reach, h - 1); y++)
                for (int x = std::max(ix - reach, 0); x <= std::min(ix + reach, w - 1); x++) {
                    const float dx = ((float) x - px) / size, dy = ((float) y - py) / size, in = std::exp(-0.5f * (dx * dx + dy * dy));
                    high[(size_t) y * w + x] -= down * in;
                    wide[(size_t) y * w + x] += 0.12f * in * many;                // the oil does not reach its bottom
                }
        }
    auto packed = [](float v) { return (uint8_t) std::clamp(v * 255.0f + 0.5f, 0.0f, 255.0f); };
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const size_t i = (size_t) y * w + x;
            const float dx = (high[(size_t) y * w + std::min(x + 1, w - 1)] - high[(size_t) y * w + std::max(x - 1, 0)]) / (2 * mm);
            const float dy = (high[(size_t) std::min(y + 1, h - 1) * w + x] - high[(size_t) std::max(y - 1, 0) * w + x]) / (2 * mm);
            out[4 * i] = packed(0.5f + 0.5f * dx / SLOPE);
            out[4 * i + 1] = packed(0.5f + 0.5f * dy / SLOPE);
            out[4 * i + 2] = packed(wide[i] / 2);
        }
    return out;
}

}  // namespace skinsurface
