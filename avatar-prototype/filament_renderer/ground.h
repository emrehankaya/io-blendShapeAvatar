// Where he can stand in a place: the floor without what stands on it, for when he is led about with the keys (README,
// "Klavye"). Read off the place's own triangles as it is loaded, so there is nothing to keep in step with them.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace avatar {

struct Ground {
    static constexpr float REACH = 2.9f, CELL = 0.05f, SEES = 0.8f;      // metres from the middle; one cell; as far as `free` counts
    static constexpr int N = 2 * (int) (REACH / CELL + 0.5f) + 1;
    std::vector<float> free;                                             // from the middle of each cell to the nearest thing, metres

    Ground() { std::vector<uint8_t> open((size_t) N * N, 1); measure(open); }     // nothing but its edge

    // triangles: three corners each, x y z, the floor at y 0. Floor: what he stands on; things: everything else.
    template <typename Floor, typename Thing> Ground(size_t floorCorners, Floor&& floor, size_t thingCorners, Thing&& thing) {
        std::vector<uint8_t> open((size_t) N * N, 0);
        float p[3][3];
        for (size_t i = 0; i + 2 < floorCorners; i += 3) {
            for (size_t k = 0; k < 3; k++) floor(i + k, p[k]);
            sample(p, [&](float x, float y, float z) { if (std::fabs(y) < 0.06f) mark(open, x, z, 1); });
        }
        for (size_t i = 0; i + 2 < thingCorners; i += 3) {
            for (size_t k = 0; k < 3; k++) thing(i + k, p[k]);
            sample(p, [&](float x, float y, float z) { if (y > 0.05f && y < 1.95f) mark(open, x, z, 0); });
        }
        measure(open);
    }

    // How far the nearest thing is from a place, metres (0 outside).
    float at(float x, float z) const {
        const float a = (x + REACH) / CELL, b = (z + REACH) / CELL;
        if (a < 0 || b < 0 || a >= (float) (N - 1) || b >= (float) (N - 1)) return 0;
        const int i = (int) a, k = (int) b;
        const float s = a - (float) i, t = b - (float) k;
        const float* f = free.data() + (size_t) k * N + i;
        return (f[0] * (1 - s) + f[1] * s) * (1 - t) + (f[N] * (1 - s) + f[N + 1] * s) * t;
    }
    // The way from the nearest thing.
    void away(float x, float z, float& dx, float& dz) const {
        dx = at(x + CELL, z) - at(x - CELL, z);
        dz = at(x, z + CELL) - at(x, z - CELL);
        const float l = std::hypot(dx, dz);
        if (l > 1e-5f) { dx /= l; dz /= l; } else dx = dz = 0;
    }

    // Whether he can go straight from one place to another, needing `wide` to each side.
    bool clear(float x, float z, float gx, float gz, float wide) const {
        const float far = std::hypot(gx - x, gz - z);
        const int n = std::max(1, (int) std::ceil(far / CELL));
        for (int i = 0; i <= n; i++) if (at(x + (gx - x) * (float) i / (float) n, z + (gz - z) * (float) i / (float) n) < wide) return false;
        return true;
    }
    // Where to head for, to get to (gx, gz) round what stands between: the farthest point of the shortest way that he can go
    // straight to. False: no way there.
    bool round(float x, float z, float& gx, float& gz, float wide) const {
        auto cell = [](float v) { return std::min(std::max((int) std::floor((v + REACH) / CELL + 0.5f), 0), N - 1); };
        const int start = cell(z) * N + cell(x), end = cell(gz) * N + cell(gx);
        std::vector<int> next((size_t) N * N, -1), line{end};            // breadth first, from the end back to him
        next[(size_t) end] = end;
        for (size_t head = 0; head < line.size() && next[(size_t) start] < 0; head++) {
            const int c = line[head], i = c % N, k = c / N;
            static constexpr int STEPS[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
            for (const auto& s : STEPS) {
                const int a = i + s[0], b = k + s[1], to = b * N + a;
                if (a < 0 || b < 0 || a >= N || b >= N || next[(size_t) to] >= 0 || (free[(size_t) to] < wide && to != start)) continue;
                next[(size_t) to] = c;
                line.push_back(to);
            }
        }
        if (next[(size_t) start] < 0) return false;
        const float narrow = std::min(wide - 0.02f, at(x, z) - 0.005f);  // (he may stand a little closer to a thing than he would go)
        float hx = x, hz = z;
        int count = 0;
        for (int c = next[(size_t) start]; ; c = next[(size_t) c], count++) {
            const float cx = (float) (c % N) * CELL - REACH, cz = (float) (c / N) * CELL - REACH;
            if (count > 2 && !clear(x, z, cx, cz, narrow)) break;
            hx = cx; hz = cz;
            if (c == end) { hx = gx; hz = gz; break; }
        }
        gx = hx; gz = hz;
        return true;
    }

private:
    static void mark(std::vector<uint8_t>& open, float x, float z, uint8_t as) {
        const int i = (int) std::floor((x + REACH) / CELL + 0.5f), k = (int) std::floor((z + REACH) / CELL + 0.5f);
        if (i >= 0 && k >= 0 && i < N && k < N) open[(size_t) k * N + (size_t) i] = as;
    }
    // Points all over a triangle, closer than a cell to each other; only where the triangle is near him.
    template <typename F> static void sample(const float (&p)[3][3], F&& to) {
        for (int c : {0, 2}) {
            const float lo = std::min({p[0][c], p[1][c], p[2][c]}), hi = std::max({p[0][c], p[1][c], p[2][c]});
            if (hi < -REACH - CELL || lo > REACH + CELL) return;
        }
        float longest = 0;
        for (int k = 0; k < 3; k++) {
            const float* a = p[k]; const float* b = p[(k + 1) % 3];
            longest = std::max(longest, std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])));
        }
        const int n = std::max(1, (int) std::ceil(longest / (0.6f * CELL)));
        for (int i = 0; i <= n; i++) for (int k = 0; k <= n - i; k++) {
            const float a = (float) i / (float) n, b = (float) k / (float) n, c = 1 - a - b;
            to(a * p[0][0] + b * p[1][0] + c * p[2][0], a * p[0][1] + b * p[1][1] + c * p[2][1], a * p[0][2] + b * p[1][2] + c * p[2][2]);
        }
    }
    void measure(std::vector<uint8_t>& open) {
        for (int i = 0; i < N; i++) for (size_t at : {(size_t) i, (size_t) (N - 1) * N + (size_t) i, (size_t) i * N, (size_t) i * N + N - 1}) open[at] = 0;
        free.assign((size_t) N * N, SEES);
        const int r = (int) (SEES / CELL);
        for (int k = 0; k < N; k++) for (int i = 0; i < N; i++) {
            if (open[(size_t) k * N + (size_t) i]) continue;
            // (inside a thing only its rim is a neighbour of anything free)
            free[(size_t) k * N + (size_t) i] = 0;
            bool rim = false;
            for (int q = -1; q <= 1; q++) for (int s = -1; s <= 1; s++) {
                const int a = i + s, b = k + q;
                if (a >= 0 && b >= 0 && a < N && b < N && open[(size_t) b * N + (size_t) a]) rim = true;
            }
            if (!rim) continue;
            for (int b = std::max(0, k - r); b <= std::min(N - 1, k + r); b++) for (int a = std::max(0, i - r); a <= std::min(N - 1, i + r); a++) {
                float& f = free[(size_t) b * N + (size_t) a];
                f = std::min(f, CELL * std::sqrt((float) ((a - i) * (a - i) + (b - k) * (b - k))));
            }
        }
    }
};

} // namespace avatar
