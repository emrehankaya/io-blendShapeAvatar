// How a garment falls on the body (README, "Beden"): positions, small steps (XPBD). Blender's own cloth went through the body
// and tore at this size of mesh (23 Dec 2026); here every point is put back outside the body at every step.
// Called from garments.py, which runs in Blender.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <dispatch/dispatch.h>
#include <unordered_map>
#include <vector>

struct V { double x, y, z; };
static V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V operator*(V a, double s) { return {a.x * s, a.y * s, a.z * s}; }
static double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static double len(V a) { return std::sqrt(dot(a, a)); }

struct Link { int a, b; double rest, give; bool onlyShort; };

static uint64_t cell(V p, double s) {
    auto k = [&](double v) { return uint64_t(int64_t(std::floor(v / s)) + (1 << 20)) & 0x1fffff; };
    return k(p.x) << 42 | k(p.y) << 21 | k(p.z);
}

// The nearest point of a triangle, as shares of its corners.
static V nearest(V p, V a, V b, V c) {
    V ab = b - a, ac = c - a, ap = p - a;
    double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return {1, 0, 0};
    V bp = p - b; double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return {0, 1, 0};
    double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) { double t = d1 / (d1 - d3); return {1 - t, t, 0}; }
    V cp = p - c; double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return {0, 0, 1};
    double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) { double t = d2 / (d2 - d6); return {1 - t, 0, t}; }
    double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { double t = (d4 - d3) / (d4 - d3 + d5 - d6); return {0, 1 - t, t}; }
    double n = 1 / (va + vb + vc);
    return {1 - vb * n - vc * n, vb * n, vc * n};
}

extern "C" void fall(int n, double* X, const double* pattern, int quads, const int* Q, const double* held,
                     int keys, const double* pins, int bodyPoints, const double* body, int triangles, const int* T,
                     int moving, int frames, const double* set) {
    // set: stretch, shear, bend (compliance), gap to the body, thickness, friction, damping (1/s), steps a frame, rounds a step
    const double STRETCH = set[0], SHEAR = set[1], BEND = set[2], GAP = set[3], THICK = set[4], RUB = set[5], DAMP = set[6];
    const int STEPS = int(set[7]), ROUNDS = int(set[8]);
    const double dt = 1.0 / 30 / STEPS;
    V* x = reinterpret_cast<V*>(X);
    const V* rest = reinterpret_cast<const V*>(pattern);
    std::vector<Link> links;
    std::vector<std::vector<int>> mates(n);
    auto link = [&](int a, int b, double give, bool s) { links.push_back({a, b, len(rest[a] - rest[b]), give, s}); };
    std::unordered_map<uint64_t, int> seen;
    auto key = [&](int a, int b) { return uint64_t(std::min(a, b)) << 32 | uint32_t(std::max(a, b)); };
    for (int f = 0; f < quads; f++)
        for (int i = 0; i < 4; i++) {
            int a = Q[4 * f + i], b = Q[4 * f + (i + 1) % 4];
            if (a != b && !seen[key(a, b)]++) { link(a, b, STRETCH, false); mates[a].push_back(b); mates[b].push_back(a); }
        }
    for (int f = 0; f < quads; f++) { link(Q[4 * f], Q[4 * f + 2], SHEAR, false); link(Q[4 * f + 1], Q[4 * f + 3], SHEAR, false); }
    // Bending: a point's two opposite neighbours are kept as far apart as in the pattern.
    for (int v = 0; v < n; v++)
        for (size_t i = 0; i < mates[v].size(); i++)
            for (size_t j = i + 1; j < mates[v].size(); j++) {
                V a = rest[mates[v][i]] - rest[v], b = rest[mates[v][j]] - rest[v];
                if (dot(a, b) < -0.8 * len(a) * len(b)) link(mates[v][i], mates[v][j], BEND, true);
            }
    std::vector<V> v(n, V{0, 0, 0}), was(n), at(bodyPoints), before(bodyPoints), normal(bodyPoints);
    std::vector<std::vector<int>> close(n), other(n);
    std::vector<double> give(n);
    for (int i = 0; i < n; i++) give[i] = 1 - held[i];
    const V* B = reinterpret_cast<const V*>(body);
    const V* P = reinterpret_cast<const V*>(pins);
    auto bodyAt = [&](double t, std::vector<V>& out) {
        int k = std::min(int(t), keys - 1), m = std::min(k + 1, keys - 1);
        double u = std::min(t - k, 1.0);
        for (int i = 0; i < bodyPoints; i++) out[i] = B[size_t(k) * bodyPoints + i] * (1 - u) + B[size_t(m) * bodyPoints + i] * u;
    };
    bodyAt(0, at);
    dispatch_queue_t q = dispatch_get_global_queue(QOS_CLASS_UTILITY, 0);
    const int PARTS = 24;
    const double REACH = 0.022;
    double now = 0, pace = double(keys - 1) / moving / STEPS;
    for (int frame = 0; frame < frames; frame++) {
        // What each point may meet in this frame.
        {
            std::unordered_map<uint64_t, std::vector<int>> grid;
            for (int t = 0; t < triangles; t++) {
                V a = at[T[3 * t]], b = at[T[3 * t + 1]], c = at[T[3 * t + 2]];
                V lo{std::min({a.x, b.x, c.x}) - REACH, std::min({a.y, b.y, c.y}) - REACH, std::min({a.z, b.z, c.z}) - REACH};
                V hi{std::max({a.x, b.x, c.x}) + REACH, std::max({a.y, b.y, c.y}) + REACH, std::max({a.z, b.z, c.z}) + REACH};
                for (double i = std::floor(lo.x / REACH); i <= std::floor(hi.x / REACH); i++)
                    for (double j = std::floor(lo.y / REACH); j <= std::floor(hi.y / REACH); j++)
                        for (double k = std::floor(lo.z / REACH); k <= std::floor(hi.z / REACH); k++)
                            grid[cell(V{(i + 0.5) * REACH, (j + 0.5) * REACH, (k + 0.5) * REACH}, REACH)].push_back(t);
            }
            for (int i = 0; i < n; i++) {
                auto g = grid.find(cell(x[i], REACH));
                close[i].clear();
                if (g != grid.end()) close[i] = g->second;
            }
            std::unordered_map<uint64_t, std::vector<int>> own;
            double s = 2.5 * THICK;
            for (int i = 0; i < n; i++) own[cell(x[i], s)].push_back(i);
            for (int i = 0; i < n; i++) {
                other[i].clear();
                for (int a = -1; a < 2; a++) for (int b = -1; b < 2; b++) for (int c = -1; c < 2; c++) {
                    auto g = own.find(cell(x[i] + V{a * s, b * s, c * s}, s));
                    if (g == own.end()) continue;
                    for (int j : g->second)
                        if (j > i && len(x[i] - x[j]) < s && len(rest[i] - rest[j]) > 1.6 * THICK) other[i].push_back(j);
                }
            }
        }
        for (int step = 0; step < STEPS; step++) {
            before = at;
            now = std::min(now + pace, double(keys - 1));
            if (now < keys - 1 || frame <= moving) bodyAt(now, at);
            std::fill(normal.begin(), normal.end(), V{0, 0, 0});
            for (int t = 0; t < triangles; t++) {
                V m = cross(at[T[3 * t + 1]] - at[T[3 * t]], at[T[3 * t + 2]] - at[T[3 * t]]);
                for (int c = 0; c < 3; c++) normal[T[3 * t + c]] = normal[T[3 * t + c]] + m;
            }
            int k = std::min(int(now), keys - 1), m = std::min(k + 1, keys - 1);
            double u = now - k;
            for (int i = 0; i < n; i++) {
                was[i] = x[i];
                v[i] = (v[i] + V{0, 0, -9.81 * dt}) * std::max(0.0, 1 - DAMP * dt);
                double fast = len(v[i]);
                if (fast > 3) v[i] = v[i] * (3 / fast);
                x[i] = x[i] + v[i] * dt;
                if (held[i] > 0) {
                    V p = P[size_t(k) * n + i] * (1 - u) + P[size_t(m) * n + i] * u;
                    x[i] = x[i] + (p - x[i]) * held[i];
                }
            }
            auto solve = [&](const Link& l) {
                V d = x[l.b] - x[l.a];
                double r = len(d), w = give[l.a] + give[l.b];
                if (w <= 0 || r < 1e-9 || (l.onlyShort && r > l.rest)) return;
                double move = (r - l.rest) / (w + l.give / (dt * dt)) / r;
                x[l.a] = x[l.a] + d * (move * give[l.a]);
                x[l.b] = x[l.b] - d * (move * give[l.b]);
            };
            for (int round = 0; round < ROUNDS; round++) {
                if ((step + round) & 1) for (size_t i = 0; i < links.size(); i++) solve(links[i]);
                else for (size_t i = links.size(); i-- > 0;) solve(links[i]);
            }
            for (int i = 0; i < n; i++)
                for (int j : other[i]) {
                    V d = x[j] - x[i];
                    double r = len(d), w = give[i] + give[j];
                    if (r >= THICK || r < 1e-9 || w <= 0) continue;
                    double move = 0.5 * (r - THICK) / w / r;
                    x[i] = x[i] + d * (move * give[i]);
                    x[j] = x[j] - d * (move * give[j]);
                }
            V* px = x; V* pw = was.data();
            const std::vector<V>*A = &at, *A0 = &before, *N = &normal;
            const std::vector<std::vector<int>>* C = &close;
            dispatch_apply(PARTS, q, ^(size_t part) {
                for (int i = int(part * n / PARTS); i < int((part + 1) * n / PARTS); i++) {
                    double best = 1e9; int hit = -1; V share{0, 0, 0}, point{0, 0, 0};
                    for (int t : (*C)[i]) {
                        V a = (*A)[T[3 * t]], b = (*A)[T[3 * t + 1]], c = (*A)[T[3 * t + 2]];
                        V s = nearest(px[i], a, b, c);
                        V p = a * s.x + b * s.y + c * s.z;
                        double r = dot(px[i] - p, px[i] - p);
                        if (r < best) { best = r; hit = t; share = s; point = p; }
                    }
                    if (hit < 0) continue;
                    int a = T[3 * hit], b = T[3 * hit + 1], c = T[3 * hit + 2];
                    V m = (*N)[a] * share.x + (*N)[b] * share.y + (*N)[c] * share.z;
                    m = m * (1 / std::max(len(m), 1e-12));
                    double off = dot(px[i] - point, m);
                    if (off >= GAP) continue;
                    double push = GAP - off;
                    px[i] = px[i] + m * push;
                    V carried = point - ((*A0)[a] * share.x + (*A0)[b] * share.y + (*A0)[c] * share.z);
                    V slide = px[i] - pw[i] - carried;
                    slide = slide - m * dot(slide, m);
                    double r = len(slide);
                    if (r > 1e-9) px[i] = px[i] - slide * std::min(1.0, RUB * push / r);
                }
            });
            for (int i = 0; i < n; i++) v[i] = (x[i] - was[i]) * (1 / dt);
        }
    }
}
