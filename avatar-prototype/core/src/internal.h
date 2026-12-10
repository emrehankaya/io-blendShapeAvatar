// Shared between the parts of the core; not part of the public interface.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "avatar_core.h"

namespace avc_detail {

using std::vector;
const int LM = AVC_LANDMARKS;

// Vertex normals for a subset of the vertices, from the triangles that touch them.
struct LocalNormals {
    vector<int> tris; // (t,3) vertex ids
    vector<int> slot; // (t,3) index into the subset, or -1
    int count = 0;

    void build(const vector<int>& all_tris, const vector<int>& verts, int n_points) {
        vector<int> lookup(n_points, -1);
        for (size_t i = 0; i < verts.size(); ++i) lookup[verts[i]] = int(i);
        count = int(verts.size());
        tris.clear();
        slot.clear();
        for (size_t t = 0; t < all_tris.size(); t += 3) {
            int s0 = lookup[all_tris[t]], s1 = lookup[all_tris[t + 1]], s2 = lookup[all_tris[t + 2]];
            if (s0 < 0 && s1 < 0 && s2 < 0) continue;
            tris.insert(tris.end(), {all_tris[t], all_tris[t + 1], all_tris[t + 2]});
            slot.insert(slot.end(), {s0, s1, s2});
        }
    }

    void compute(const double* pts, vector<double>& out) const {
        out.assign(size_t(count) * 3, 0.0);
        for (size_t t = 0; t < tris.size(); t += 3) {
            const double *a = pts + 3 * tris[t], *b = pts + 3 * tris[t + 1], *c = pts + 3 * tris[t + 2];
            double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            double fn[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
            for (int k = 0; k < 3; ++k) {
                int s = slot[t + k];
                if (s < 0) continue;
                out[3 * s] += fn[0]; out[3 * s + 1] += fn[1]; out[3 * s + 2] += fn[2];
            }
        }
        for (int s = 0; s < count; ++s) {
            double* n = &out[3 * s];
            double len = std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-12);
            n[0] /= len; n[1] /= len; n[2] /= len;
        }
    }
};

} // namespace avc_detail

struct avc_template {
    template <class T> using vector = std::vector<T>;
    using LocalNormals = avc_detail::LocalNormals;
    static constexpr int LM = AVC_LANDMARKS;
    int N = 0, K = 0;
    vector<double> P;      // (N,3)
    vector<int> tris;      // (T,3)
    vector<float> basis;   // (K,N,3)
    vector<int> skin;
    vector<int> btri;      // (LM)
    vector<double> bary;   // (LM,3)
    vector<uint8_t> valid; // (LM)
    int valid_count = 0;
    vector<uint8_t> measurable; // (N)
    vector<float> trust;        // (N)

    // For texture baking (absent in packs written before it existed).
    vector<float> uv;           // (U,2)
    vector<int> tri_corners;    // (T,3) index into uv
    vector<int> skin_tris;      // triangles of the skin
    vector<int> draw_tris;      // triangles that are drawn (hide what is behind them)
    vector<int> skin_extra_tris; // the rest of the head's skin (the back of the head); absent in packs written before the hair existed
    float skin_tone[3] = {204.0f, 158.0f, 133.0f};

    // For writing a drawable avatar.
    vector<int> render_src_v;   // template vertex of every drawn vertex
    vector<int> eye_vertices[2];

    // Derived once.
    vector<double> P0, N0;  // landmark positions and normals on the average face, (LM,3)
    vector<double> Lb;      // (LM,3,K): how each landmark moves per identity coefficient
    vector<int> samples;    // skin vertices the normal and depth terms are evaluated on
    LocalNormals sample_normals;
    vector<int> sample_ring; // every vertex of the triangles around the samples
    vector<double> Bs;       // (S,3,K): the basis at the samples

    void landmark_positions(const double* pts, vector<double>& out) const {
        out.assign(size_t(LM) * 3, 0.0);
        for (int l = 0; l < LM; ++l)
            for (int k = 0; k < 3; ++k) {
                const double* p = pts + 3 * tris[3 * btri[l] + k];
                for (int d = 0; d < 3; ++d) out[3 * l + d] += bary[3 * l + k] * p[d];
            }
    }

    void prepare(int normal_samples) {
        landmark_positions(P.data(), P0);
        // Landmark normals: barycentric blend of the template's vertex normals.
        vector<double> vn(size_t(N) * 3, 0.0);
        for (size_t t = 0; t < tris.size(); t += 3) {
            const double *a = &P[3 * tris[t]], *b = &P[3 * tris[t + 1]], *c = &P[3 * tris[t + 2]];
            double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            double fn[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
            for (int k = 0; k < 3; ++k)
                for (int d = 0; d < 3; ++d) vn[3 * tris[t + k] + d] += fn[d];
        }
        for (int i = 0; i < N; ++i) {
            double* n = &vn[3 * i];
            double len = std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-12);
            n[0] /= len; n[1] /= len; n[2] /= len;
        }
        N0.assign(size_t(LM) * 3, 0.0);
        for (int l = 0; l < LM; ++l) {
            double* n = &N0[3 * l];
            for (int k = 0; k < 3; ++k)
                for (int d = 0; d < 3; ++d) n[d] += bary[3 * l + k] * vn[3 * tris[3 * btri[l] + k] + d];
            double len = std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-12);
            n[0] /= len; n[1] /= len; n[2] /= len;
        }
        Lb.assign(size_t(LM) * 3 * K, 0.0);
        for (int m = 0; m < K; ++m) {
            const float* B = &basis[size_t(m) * N * 3];
            for (int l = 0; l < LM; ++l)
                for (int k = 0; k < 3; ++k) {
                    const float* b = B + 3 * tris[3 * btri[l] + k];
                    for (int d = 0; d < 3; ++d) Lb[(size_t(l) * 3 + d) * K + m] += bary[3 * l + k] * b[d];
                }
        }
        // Skin near the landmarks that a camera can measure, thinned to about normal_samples vertices.
        vector<int> near;
        for (int v : skin) {
            if (!measurable[v]) continue;
            double best = std::numeric_limits<double>::max();
            for (int l = 0; l < LM; ++l) {
                if (!valid[l]) continue;
                double dx = P[3 * v] - P0[3 * l], dy = P[3 * v + 1] - P0[3 * l + 1], dz = P[3 * v + 2] - P0[3 * l + 2];
                best = std::min(best, dx * dx + dy * dy + dz * dz);
            }
            if (best < 0.02 * 0.02) near.push_back(v);
        }
        int step = std::max(int(near.size()) / normal_samples, 1);
        samples.clear();
        for (size_t i = 0; i < near.size(); i += step) samples.push_back(near[i]);
        sample_normals.build(tris, samples, N);
        vector<uint8_t> used(N, 0);
        for (int v : sample_normals.tris) used[v] = 1;
        sample_ring.clear();
        for (int v = 0; v < N; ++v)
            if (used[v]) sample_ring.push_back(v);
        int S = int(samples.size());
        Bs.assign(size_t(S) * 3 * K, 0.0);
        for (int m = 0; m < K; ++m)
            for (int s = 0; s < S; ++s)
                for (int d = 0; d < 3; ++d) Bs[(size_t(s) * 3 + d) * K + m] = basis[(size_t(m) * N + samples[s]) * 3 + d];
    }
};
