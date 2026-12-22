// Port of avatarproto/fit.py (fit_identity and refine_surface_with_depth) with no dependencies.
// Kept close to the Python so the two can be compared line by line; see tools/compare_core.py.
#include "avatar_core.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "internal.h"
#include "pack.h"
#include "caught.h"

namespace {

using std::vector;
using avc_detail::LM;
using avc_detail::LocalNormals;

// ---------------------------------------------------------------- small linear algebra

inline void mat_vec(const double* R, const double* x, double* y) {
    y[0] = R[0] * x[0] + R[1] * x[1] + R[2] * x[2];
    y[1] = R[3] * x[0] + R[4] * x[1] + R[5] * x[2];
    y[2] = R[6] * x[0] + R[7] * x[1] + R[8] * x[2];
}

inline void mat_mul(const double* A, const double* B, double* C) {
    double out[9];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) out[i * 3 + j] = A[i * 3] * B[j] + A[i * 3 + 1] * B[3 + j] + A[i * 3 + 2] * B[6 + j];
    std::memcpy(C, out, sizeof(out));
}

void rodrigues(const double* w, double* R) {
    double th = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
    double a = th < 1e-12 ? 1.0 : std::sin(th) / th;
    double b = th < 1e-12 ? 0.5 : (1.0 - std::cos(th)) / (th * th);
    double x = w[0], y = w[1], z = w[2];
    R[0] = 1 - b * (y * y + z * z); R[1] = -a * z + b * x * y;      R[2] = a * y + b * x * z;
    R[3] = a * z + b * x * y;       R[4] = 1 - b * (x * x + z * z); R[5] = -a * x + b * y * z;
    R[6] = -a * y + b * x * z;      R[7] = a * x + b * y * z;       R[8] = 1 - b * (x * x + y * y);
}

// Solves the symmetric positive definite system A x = b in place (A is n x n, row-major).
bool cholesky_solve(vector<double>& A, vector<double>& b, int n) {
    for (int j = 0; j < n; ++j) {
        double d = A[j * n + j];
        for (int k = 0; k < j; ++k) d -= A[j * n + k] * A[j * n + k];
        if (d <= 0) return false;
        d = std::sqrt(d);
        A[j * n + j] = d;
        for (int i = j + 1; i < n; ++i) {
            double s = A[i * n + j];
            for (int k = 0; k < j; ++k) s -= A[i * n + k] * A[j * n + k];
            A[i * n + j] = s / d;
        }
    }
    for (int i = 0; i < n; ++i) {
        double s = b[i];
        for (int k = 0; k < i; ++k) s -= A[i * n + k] * b[k];
        b[i] = s / A[i * n + i];
    }
    for (int i = n - 1; i >= 0; --i) {
        double s = b[i];
        for (int k = i + 1; k < n; ++k) s -= A[k * n + i] * b[k];
        b[i] = s / A[i * n + i];
    }
    return true;
}

// lhs (upper triangle) += w * j j^T, rhs += w * j * r, for one row j of length n.
inline void add_row(double* lhs, double* rhs, const double* j, double w, double r, int n) {
    for (int m = 0; m < n; ++m) {
        double wm = w * j[m];
        if (wm == 0) continue;
        rhs[m] += wm * r;
        double* row = lhs + m * n;
        for (int k = m; k < n; ++k) row[k] += wm * j[k];
    }
}

// Sparse symmetric matrix in CSR form with a conjugate-gradient solver.
struct Sparse {
    int n = 0;
    vector<int> start, col;
    vector<double> val;

    void multiply(const double* x, double* y) const {
        for (int i = 0; i < n; ++i) {
            double s = 0;
            for (int k = start[i]; k < start[i + 1]; ++k) s += val[k] * x[col[k]];
            y[i] = s;
        }
    }

    // Solves (this + diag(extra)) x = b.
    void solve(const vector<double>& extra, const vector<double>& b, vector<double>& x) const {
        x.assign(n, 0.0);
        vector<double> r = b, p = b, Ap(n);
        double rr = 0, bb = 0;
        for (int i = 0; i < n; ++i) { rr += r[i] * r[i]; bb += b[i] * b[i]; }
        if (bb == 0) return;
        for (int it = 0; it < 4 * n && rr > 1e-22 * bb; ++it) {
            multiply(p.data(), Ap.data());
            double pAp = 0;
            for (int i = 0; i < n; ++i) { Ap[i] += extra[i] * p[i]; pAp += p[i] * Ap[i]; }
            double alpha = rr / pAp, next = 0;
            for (int i = 0; i < n; ++i) { x[i] += alpha * p[i]; r[i] -= alpha * Ap[i]; next += r[i] * r[i]; }
            double beta = next / rr;
            for (int i = 0; i < n; ++i) p[i] = r[i] + beta * p[i];
            rr = next;
        }
    }
};

// ---------------------------------------------------------------- mesh helpers

// Same sampling as fit._bilinear: pixel centres at +0.5, coordinates clamped to the image.
inline void bilinear(const float* img, int w, int h, int channels, double u, double v, double* out) {
    double x = std::min(std::max(u - 0.5, 0.0), w - 1.001), y = std::min(std::max(v - 0.5, 0.0), h - 1.001);
    int x0 = int(x), y0 = int(y);
    double fx = x - x0, fy = y - y0;
    const float *p00 = img + (size_t(y0) * w + x0) * channels, *p01 = p00 + channels;
    const float *p10 = p00 + size_t(w) * channels, *p11 = p10 + channels;
    for (int c = 0; c < channels; ++c)
        out[c] = (p00[c] * (1 - fx) + p01[c] * fx) * (1 - fy) + (p10[c] * (1 - fx) + p11[c] * fx) * fy;
}

} // namespace

namespace {

struct ViewState {
    const avc_view* v = nullptr;
    double R[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    double t[3] = {0, 0, 0};
    bool has_pose = false;
    vector<double> w; // (LM) how well each landmark is seen
};

// ---------------------------------------------------------------- camera pose from landmarks

double reprojection_cost(const vector<double>& X, const vector<double>& uv, const avc_view& v, const double* R, const double* t) {
    double cost = 0;
    for (size_t i = 0; i < uv.size() / 2; ++i) {
        double c[3];
        mat_vec(R, &X[3 * i], c);
        c[0] += t[0]; c[1] += t[1]; c[2] += t[2];
        if (c[2] <= 1e-6) return std::numeric_limits<double>::max();
        double du = v.fx * c[0] / c[2] + v.cx - uv[2 * i], dv = v.fy * c[1] / c[2] + v.cy - uv[2 * i + 1];
        cost += du * du + dv * dv;
    }
    return cost;
}

// Levenberg-Marquardt on the pixel reprojection error (what cv2.solvePnP's iterative mode minimises).
double refine_pnp(const vector<double>& X, const vector<double>& uv, const avc_view& v, double* R, double* t, int iterations) {
    double cost = reprojection_cost(X, uv, v, R, t), lambda = 1e-3;
    for (int it = 0; it < iterations; ++it) {
        vector<double> lhs(36, 0.0), rhs(6, 0.0);
        for (size_t i = 0; i < uv.size() / 2; ++i) {
            double c[3];
            mat_vec(R, &X[3 * i], c);
            c[0] += t[0]; c[1] += t[1]; c[2] += t[2];
            double iz = 1.0 / c[2];
            double ru = uv[2 * i] - (v.fx * c[0] * iz + v.cx), rv = uv[2 * i + 1] - (v.fy * c[1] * iz + v.cy);
            // d(camera point)/d(rotation, translation) = [-[P]x, I]
            double M[3][6] = {{0, c[2], -c[1], 1, 0, 0}, {-c[2], 0, c[0], 0, 1, 0}, {c[1], -c[0], 0, 0, 0, 1}};
            double Ju[6], Jv[6];
            for (int k = 0; k < 6; ++k) {
                Ju[k] = v.fx * (M[0][k] - c[0] * iz * M[2][k]) * iz;
                Jv[k] = v.fy * (M[1][k] - c[1] * iz * M[2][k]) * iz;
            }
            add_row(lhs.data(), rhs.data(), Ju, 1.0, ru, 6);
            add_row(lhs.data(), rhs.data(), Jv, 1.0, rv, 6);
        }
        for (int a = 0; a < 6; ++a)
            for (int b = 0; b < a; ++b) lhs[a * 6 + b] = lhs[b * 6 + a];
        bool improved = false;
        for (int attempt = 0; attempt < 8 && !improved; ++attempt) {
            vector<double> A = lhs, step = rhs;
            for (int a = 0; a < 6; ++a) A[a * 6 + a] *= 1.0 + lambda;
            if (!cholesky_solve(A, step, 6)) { lambda *= 10; continue; }
            double dR[9], Rn[9], tn[3];
            rodrigues(step.data(), dR);
            mat_mul(dR, R, Rn);
            mat_vec(dR, t, tn);
            tn[0] += step[3]; tn[1] += step[4]; tn[2] += step[5];
            double next = reprojection_cost(X, uv, v, Rn, tn);
            if (next < cost) {
                improved = true;
                double gain = cost - next;
                std::memcpy(R, Rn, sizeof(Rn));
                std::memcpy(t, tn, sizeof(tn));
                cost = next;
                lambda = std::max(lambda / 3, 1e-9);
                if (gain < 1e-10 * (cost + 1e-12)) return cost;
            } else {
                lambda *= 5;
            }
        }
        if (!improved) break;
    }
    return cost;
}

// Pose of the template (Z up, facing -Y) in the camera (x right, y down, z forward).
void solve_pose(const vector<double>& X, const vector<double>& uv, ViewState& vs) {
    const avc_view& v = *vs.v;
    if (vs.has_pose) {
        refine_pnp(X, uv, v, vs.R, vs.t, 30);
        return;
    }
    // No estimate yet: start from the head facing the camera and from a quarter turn to
    // either side, and keep the best.
    size_t n = uv.size() / 2;
    double best = std::numeric_limits<double>::max();
    for (double yaw : {0.0, 35.0, -35.0}) {
        double a = yaw * M_PI / 180.0, c = std::cos(a), s = std::sin(a);
        double base[9] = {1, 0, 0, 0, 0, -1, 0, 1, 0}, turn[9] = {c, -s, 0, s, c, 0, 0, 0, 1}, R[9];
        mat_mul(base, turn, R);
        double mean3[3] = {0, 0, 0}, mean2[2] = {0, 0};
        vector<double> cam(n * 3);
        for (size_t i = 0; i < n; ++i) {
            mat_vec(R, &X[3 * i], &cam[3 * i]);
            for (int d = 0; d < 3; ++d) mean3[d] += cam[3 * i + d] / n;
            mean2[0] += uv[2 * i] / n;
            mean2[1] += uv[2 * i + 1] / n;
        }
        double spread3 = 0, spread2 = 0;
        for (size_t i = 0; i < n; ++i) {
            double dx = cam[3 * i] - mean3[0], dy = cam[3 * i + 1] - mean3[1];
            double du = uv[2 * i] - mean2[0], dv = uv[2 * i + 1] - mean2[1];
            spread3 += dx * dx + dy * dy;
            spread2 += du * du + dv * dv;
        }
        double z = v.fx * std::sqrt(spread3 / std::max(spread2, 1e-12));
        double t[3] = {(mean2[0] - v.cx) / v.fx * z - mean3[0], (mean2[1] - v.cy) / v.fy * z - mean3[1], z - mean3[2]};
        double cost = refine_pnp(X, uv, v, R, t, 50);
        if (cost < best) {
            best = cost;
            std::memcpy(vs.R, R, sizeof(R));
            std::memcpy(vs.t, t, sizeof(t));
        }
    }
    vs.has_pose = true;
}

// ---------------------------------------------------------------- depth

// Point-to-plane distance (mm) between model points and what the sensor measured along the
// same pixel rays. pc, nc: (n,3) points and normals in camera axes.
void depth_residuals(const avc_view& v, const vector<double>& pc, const vector<double>& nc, bool absolute,
                     vector<double>& r, vector<double>& w) {
    size_t n = pc.size() / 3;
    r.assign(n, 0.0);
    w.assign(n, 0.0);
    vector<double> d(n, 0.0), gap;
    vector<uint8_t> ok(n, 0);
    for (size_t i = 0; i < n; ++i) {
        const double* p = &pc[3 * i];
        double z = p[2];
        double u = p[0] / z * v.dfx + v.dcx, vv = p[1] / z * v.dfy + v.dcy;
        bool inside = u >= 0 && u < v.dw - 1 && vv >= 0 && vv < v.dh - 1;
        int ui = std::min(std::max(int(std::nearbyint(u - 0.5)), 0), v.dw - 1);
        int vi = std::min(std::max(int(std::nearbyint(vv - 0.5)), 0), v.dh - 1);
        double depth = v.depth[size_t(vi) * v.dw + ui];
        double len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        double look = -(nc[3 * i] * p[0] + nc[3 * i + 1] * p[1] + nc[3 * i + 2] * p[2]) / len;
        d[i] = depth;
        ok[i] = inside && std::isfinite(depth) && depth > 0.05 && look > 0.3;
        if (ok[i]) gap.push_back(depth - z);
    }
    double bias = 0.0;
    if (!absolute && gap.size() > 50) {
        // Only the relief is used: a constant offset is as likely head size or camera distance as shape.
        std::sort(gap.begin(), gap.end());
        size_t m = gap.size() / 2;
        bias = gap.size() % 2 ? gap[m] : 0.5 * (gap[m - 1] + gap[m]);
    }
    for (size_t i = 0; i < n; ++i) {
        if (!ok[i]) continue;
        const double* p = &pc[3 * i];
        double scale = (d[i] - bias) / p[2] - 1.0;
        r[i] = (nc[3 * i] * p[0] + nc[3 * i + 1] * p[1] + nc[3 * i + 2] * p[2]) * scale * 1000.0;
        if (std::fabs(r[i]) < 20.0) w[i] = 1.0 / (1.0 + (r[i] / 4.0) * (r[i] / 4.0));
    }
}

inline void motion(const double* p, double M[3][6]) {
    double m[3][6] = {{0, p[2], -p[1], 1, 0, 0}, {-p[2], 0, p[0], 0, 1, 0}, {p[1], -p[0], 0, 0, 0, 1}};
    std::memcpy(M, m, sizeof(m));
}

// Small rigid correction of one camera so the model agrees with landmarks AND measured depth.
// X: (LM,3) landmark positions; pts, nrm: (n,3) surface samples in template axes.
void refine_pose(ViewState& vs, const vector<double>& X, const vector<double>& pts, const vector<double>& nrm,
                 bool absolute, double depth_share, int steps) {
    const avc_view& v = *vs.v;
    double f = v.fx;
    size_t n = pts.size() / 3;
    double wsum = 0;
    for (double w : vs.w) wsum += w;
    vector<double> pc(n * 3), nc(n * 3), r, wd;
    for (int step = 0; step < steps; ++step) {
        vector<double> lhs(36, 0.0), rhs(6, 0.0);
        for (int a = 0; a < 6; ++a) lhs[a * 6 + a] = 1e-3;
        for (int l = 0; l < LM; ++l) {
            if (vs.w[l] == 0) continue;
            double c[3], M[3][6];
            mat_vec(vs.R, &X[3 * l], c);
            c[0] += vs.t[0]; c[1] += vs.t[1]; c[2] += vs.t[2];
            double z = c[2];
            double res_u = (v.landmarks[2 * l] - (c[0] / z * f + v.cx)) * (z / f) * 1000.0;
            double res_v = (v.landmarks[2 * l + 1] - (c[1] / z * f + v.cy)) * (z / f) * 1000.0;
            motion(c, M);
            double Ju[6], Jv[6];
            for (int k = 0; k < 6; ++k) {
                Ju[k] = (M[0][k] - c[0] / z * M[2][k]) * 1000.0;
                Jv[k] = (M[1][k] - c[1] / z * M[2][k]) * 1000.0;
            }
            add_row(lhs.data(), rhs.data(), Ju, vs.w[l], res_u, 6);
            add_row(lhs.data(), rhs.data(), Jv, vs.w[l], res_v, 6);
        }
        for (size_t i = 0; i < n; ++i) {
            mat_vec(vs.R, &pts[3 * i], &pc[3 * i]);
            pc[3 * i] += vs.t[0]; pc[3 * i + 1] += vs.t[1]; pc[3 * i + 2] += vs.t[2];
            mat_vec(vs.R, &nrm[3 * i], &nc[3 * i]);
        }
        depth_residuals(v, pc, nc, absolute, r, wd);
        double share = depth_share * (wsum * 2.0 / std::max<double>(double(n), 1.0));
        for (size_t i = 0; i < n; ++i) {
            if (wd[i] == 0) continue;
            double M[3][6], Jd[6];
            motion(&pc[3 * i], M);
            for (int k = 0; k < 6; ++k) Jd[k] = (nc[3 * i] * M[0][k] + nc[3 * i + 1] * M[1][k] + nc[3 * i + 2] * M[2][k]) * 1000.0;
            add_row(lhs.data(), rhs.data(), Jd, share * wd[i], r[i], 6);
        }
        for (int a = 0; a < 6; ++a)
            for (int b = 0; b < a; ++b) lhs[a * 6 + b] = lhs[b * 6 + a];
        if (!cholesky_solve(lhs, rhs, 6)) return;
        double dR[9], tn[3];
        rodrigues(rhs.data(), dR);
        mat_mul(dR, vs.R, vs.R);
        mat_vec(dR, vs.t, tn);
        vs.t[0] = tn[0] + rhs[3]; vs.t[1] = tn[1] + rhs[4]; vs.t[2] = tn[2] + rhs[5];
    }
}

// ---------------------------------------------------------------- the identity fit

void add_basis(const avc_template& tpl, const vector<double>& a, vector<double>& out) {
    out = tpl.P;
    for (int m = 0; m < tpl.K; ++m) {
        if (a[m] == 0) continue;
        const float* B = &tpl.basis[size_t(m) * tpl.N * 3];
        double am = a[m];
        for (size_t i = 0; i < out.size(); ++i) out[i] += am * B[i];
    }
}

void fit_identity(const avc_template& tpl, vector<ViewState>& views, const avc_options& opt, vector<double>& a, vector<double>& points) {
    const int K = tpl.K, S = int(tpl.samples.size());
    bool use_normals = false, use_depth = false;
    for (auto& vs : views) {
        use_normals |= opt.normal_weight > 0 && vs.v->normals != nullptr;
        use_depth |= opt.depth_weight > 0 && vs.v->depth != nullptr;
        vs.w.assign(LM, 0.0);
        for (int l = 0; l < LM; ++l) vs.w[l] = tpl.valid[l] ? 1.0 : 0.0;
    }
    // A normal error of 10 degrees weighs about as much as 1 mm of landmark error; one
    // millimetre of depth error as much as one millimetre of landmark error.
    double per_sample = opt.normal_weight * (1.0 / 0.17) * (1.0 / 0.17) * (tpl.valid_count * 2.0 / S);
    double per_depth = opt.depth_weight * (tpl.valid_count * 2.0 / S);

    a.assign(K, 0.0);
    vector<double> X(size_t(LM) * 3), full, n_model, work, n_step, dn(size_t(S) * 3 * K);
    vector<double> row(K), row2(K), sel_X, sel_uv, sp(size_t(S) * 3), sn(size_t(S) * 3), pc(size_t(S) * 3), nc(size_t(S) * 3), r, wd;
    for (int it = 0; it < opt.iterations; ++it) {
        for (int l = 0; l < LM; ++l)
            for (int d = 0; d < 3; ++d) {
                double x = tpl.P0[3 * l + d];
                const double* Lr = &tpl.Lb[(size_t(l) * 3 + d) * K];
                for (int m = 0; m < K; ++m) x += a[m] * Lr[m];
                X[3 * l + d] = x;
            }
        vector<double> lhs(size_t(K) * K, 0.0), rhs(K, 0.0);
        for (int m = 0; m < K; ++m) {
            lhs[size_t(m) * K + m] = opt.prior_weight;
            rhs[m] = -opt.prior_weight * a[m];
        }
        if (use_normals || use_depth) {
            add_basis(tpl, a, full);
            tpl.sample_normals.compute(full.data(), n_model);
            for (int s = 0; s < S; ++s)
                for (int d = 0; d < 3; ++d) sp[3 * s + d] = full[3 * tpl.samples[s] + d];
        }
        if (use_normals) {
            // How each sample's normal turns per unit of each identity coefficient (finite differences).
            const double eps = 0.5;
            work = full;
            for (int m = 0; m < K; ++m) {
                const float* B = &tpl.basis[size_t(m) * tpl.N * 3];
                for (int v : tpl.sample_ring)
                    for (int d = 0; d < 3; ++d) work[3 * v + d] = full[3 * v + d] + eps * B[3 * v + d];
                tpl.sample_normals.compute(work.data(), n_step);
                for (int i = 0; i < S * 3; ++i) dn[size_t(i) * K + m] = (n_step[i] - n_model[i]) / eps;
                for (int v : tpl.sample_ring)
                    for (int d = 0; d < 3; ++d) work[3 * v + d] = full[3 * v + d];
            }
        }
        for (auto& vs : views) {
            const avc_view& v = *vs.v;
            sel_X.clear();
            sel_uv.clear();
            for (int l = 0; l < LM; ++l) {
                if (vs.w[l] <= 0.25) continue;
                sel_X.insert(sel_X.end(), {X[3 * l], X[3 * l + 1], X[3 * l + 2]});
                sel_uv.insert(sel_uv.end(), {double(v.landmarks[2 * l]), double(v.landmarks[2 * l + 1])});
            }
            solve_pose(sel_X, sel_uv, vs);
            // Landmarks count by how squarely this camera sees them.
            for (int l = 0; l < LM; ++l) {
                double c[3], n[3];
                mat_vec(vs.R, &X[3 * l], c);
                c[0] += vs.t[0]; c[1] += vs.t[1]; c[2] += vs.t[2];
                mat_vec(vs.R, &tpl.N0[3 * l], n);
                double len = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
                double facing = std::min(std::max(-(n[0] * c[0] + n[1] * c[1] + n[2] * c[2]) / len, 0.0), 1.0);
                vs.w[l] = tpl.valid[l] ? facing * facing : 0.0;
            }
            bool depth_here = use_depth && v.depth != nullptr;
            if (depth_here) refine_pose(vs, X, sp, n_model, false, std::min(opt.depth_weight, 0.5), 3);

            const double f = v.fx;
            const double* R = vs.R;
            for (int l = 0; l < LM; ++l) {
                if (vs.w[l] == 0) continue;
                double c[3];
                mat_vec(R, &X[3 * l], c);
                c[0] += vs.t[0]; c[1] += vs.t[1]; c[2] += vs.t[2];
                double z = c[2];
                // Residual and Jacobian in millimetres at the landmark's depth (pixel error * z / f).
                double res_u = (v.landmarks[2 * l] - (c[0] / z * f + v.cx)) * (z / f) * 1000.0;
                double res_v = (v.landmarks[2 * l + 1] - (c[1] / z * f + v.cy)) * (z / f) * 1000.0;
                const double *L0 = &tpl.Lb[(size_t(l) * 3) * K], *L1 = L0 + K, *L2 = L1 + K;
                for (int m = 0; m < K; ++m) {
                    double d0 = R[0] * L0[m] + R[1] * L1[m] + R[2] * L2[m];
                    double d1 = R[3] * L0[m] + R[4] * L1[m] + R[5] * L2[m];
                    double d2 = R[6] * L0[m] + R[7] * L1[m] + R[8] * L2[m];
                    row[m] = (d0 - d2 * c[0] / z) * 1000.0;
                    row2[m] = (d1 - d2 * c[1] / z) * 1000.0;
                }
                add_row(lhs.data(), rhs.data(), row.data(), vs.w[l], res_u, K);
                add_row(lhs.data(), rhs.data(), row2.data(), vs.w[l], res_v, K);
            }
            if (use_normals || depth_here)
                for (int s = 0; s < S; ++s) {
                    mat_vec(R, &sp[3 * s], &pc[3 * s]);
                    pc[3 * s] += vs.t[0]; pc[3 * s + 1] += vs.t[1]; pc[3 * s + 2] += vs.t[2];
                    mat_vec(R, &n_model[3 * s], &nc[3 * s]);
                }
            if (use_normals && v.normals != nullptr) {
                for (int s = 0; s < S; ++s) {
                    const double *p = &pc[3 * s], *n = &nc[3 * s];
                    double len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
                    double look = -(n[0] * p[0] + n[1] * p[1] + n[2] * p[2]) / len;
                    double u = (p[0] / p[2] * f + v.cx - v.n_origin_x) * v.n_scale;
                    double w_ = (p[1] / p[2] * f + v.cy - v.n_origin_y) * v.n_scale;
                    bool inside = u > 1 && u < v.nw - 2 && w_ > 1 && w_ < v.nh - 2;
                    if (!inside || look <= 0.35) continue;
                    double obs[3], trust = 1.0;
                    bilinear(v.normals, v.nw, v.nh, 3, u, w_, obs);
                    double on = std::max(std::sqrt(obs[0] * obs[0] + obs[1] * obs[1] + obs[2] * obs[2]), 1e-9);
                    if (v.normal_mask != nullptr) bilinear(v.normal_mask, v.nw, v.nh, 1, u, w_, &trust);
                    double res[3] = {obs[0] / on - n[0], obs[1] / on - n[1], obs[2] / on - n[2]};
                    double err = std::sqrt(res[0] * res[0] + res[1] * res[1] + res[2] * res[2]);
                    double wn = std::min(std::max(look, 0.0), 1.0) * trust / (1.0 + (err / 0.5) * (err / 0.5));
                    if (wn <= 0) continue;
                    const double *D0 = &dn[(size_t(s) * 3) * K], *D1 = D0 + K, *D2 = D1 + K;
                    for (int c = 0; c < 3; ++c) {
                        for (int m = 0; m < K; ++m) row[m] = R[3 * c] * D0[m] + R[3 * c + 1] * D1[m] + R[3 * c + 2] * D2[m];
                        add_row(lhs.data(), rhs.data(), row.data(), per_sample * wn, res[c], K);
                    }
                }
            }
            if (depth_here) {
                depth_residuals(v, pc, nc, false, r, wd);
                for (int s = 0; s < S; ++s) {
                    if (wd[s] == 0) continue;
                    // How the point-to-plane distance changes with each identity coefficient.
                    double g[3] = {nc[3 * s] * R[0] + nc[3 * s + 1] * R[3] + nc[3 * s + 2] * R[6],
                                   nc[3 * s] * R[1] + nc[3 * s + 1] * R[4] + nc[3 * s + 2] * R[7],
                                   nc[3 * s] * R[2] + nc[3 * s + 1] * R[5] + nc[3 * s + 2] * R[8]};
                    const double *B0 = &tpl.Bs[(size_t(s) * 3) * K], *B1 = B0 + K, *B2 = B1 + K;
                    for (int m = 0; m < K; ++m) row[m] = (g[0] * B0[m] + g[1] * B1[m] + g[2] * B2[m]) * 1000.0;
                    add_row(lhs.data(), rhs.data(), row.data(), per_depth * wd[s], r[s], K);
                }
            }
        }
        for (int m = 0; m < K; ++m)
            for (int k = 0; k < m; ++k) lhs[size_t(m) * K + k] = lhs[size_t(k) * K + m];
        if (!cholesky_solve(lhs, rhs, K)) break;
        for (int m = 0; m < K; ++m) a[m] += rhs[m];
    }
    add_basis(tpl, a, points);
}

// Re-estimates every camera from the landmarks against the fitted mesh (as the reference does
// after each stage; these are the cameras the texture is later projected with).
void final_cameras(const avc_template& tpl, vector<ViewState>& views, const vector<double>& points) {
    vector<double> X, sel_X, sel_uv;
    tpl.landmark_positions(points.data(), X);
    for (auto& vs : views) {
        sel_X.clear();
        sel_uv.clear();
        for (int l = 0; l < LM; ++l) {
            if (vs.w[l] <= 0.25) continue;
            sel_X.insert(sel_X.end(), {X[3 * l], X[3 * l + 1], X[3 * l + 2]});
            sel_uv.insert(sel_uv.end(), {double(vs.v->landmarks[2 * l]), double(vs.v->landmarks[2 * l + 1])});
        }
        solve_pose(sel_X, sel_uv, vs);
    }
}

// ---------------------------------------------------------------- free surface step

// Moves the fitted skin along its normals towards the measured depth, smoothly.
// Takes the sideways turn out of each fitted eyeball (fit.straighten_eyes): the identity basis turns the
// eyeballs along with the face, mostly each towards the nose, and the head looks cross-eyed. Each eyeball's
// change from the template is split into a turn and a stretch; the stretch and the place are kept, and of
// the turn only the part that looks up or down. The template looks along -y, with +z up.
void straighten_eyes(const avc_template& tpl, vector<double>& points) {
    for (const vector<int>& verts : tpl.eye_vertices) {
        if (verts.size() < 4) continue;
        double rc[3] = {0, 0, 0}, fc[3] = {0, 0, 0};
        for (int v : verts)
            for (int d = 0; d < 3; ++d) {
                rc[d] += tpl.P[3 * size_t(v) + d] / double(verts.size());
                fc[d] += points[3 * size_t(v) + d] / double(verts.size());
            }
        // change = (sum b a^T) (sum a a^T)^-1, with a the template's and b the fitted offsets from the centres.
        double aa[3][3] = {{0}}, ba[3][3] = {{0}};
        for (int v : verts) {
            double a[3], b[3];
            for (int d = 0; d < 3; ++d) {
                a[d] = tpl.P[3 * size_t(v) + d] - rc[d];
                b[d] = points[3 * size_t(v) + d] - fc[d];
            }
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) {
                    aa[i][j] += a[i] * a[j];
                    ba[i][j] += b[i] * a[j];
                }
        }
        double det = aa[0][0] * (aa[1][1] * aa[2][2] - aa[1][2] * aa[2][1]) - aa[0][1] * (aa[1][0] * aa[2][2] - aa[1][2] * aa[2][0]) +
                     aa[0][2] * (aa[1][0] * aa[2][1] - aa[1][1] * aa[2][0]);
        if (std::fabs(det) < 1e-30) continue;
        double inv[3][3];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
                inv[j][i] = (aa[i1][j1] * aa[i2][j2] - aa[i1][j2] * aa[i2][j1]) / det;
            }
        double change[3][3] = {{0}};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                for (int k = 0; k < 3; ++k) change[i][j] += ba[i][k] * inv[k][j];
        // stretch = sqrt(change^T change), from the eigenvectors of that symmetric matrix (Jacobi rotations).
        double m[3][3] = {{0}}, e[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                for (int k = 0; k < 3; ++k) m[i][j] += change[k][i] * change[k][j];
        for (int sweep = 0; sweep < 30; ++sweep)
            for (int p = 0; p < 2; ++p)
                for (int q = p + 1; q < 3; ++q) {
                    if (std::fabs(m[p][q]) < 1e-300) continue;
                    double theta = 0.5 * std::atan2(2 * m[p][q], m[q][q] - m[p][p]), c = std::cos(theta), s = std::sin(theta);
                    for (int k = 0; k < 3; ++k) {       // columns p and q of m and of e
                        double mp = m[k][p], mq = m[k][q], ep = e[k][p], eq = e[k][q];
                        m[k][p] = c * mp - s * mq; m[k][q] = s * mp + c * mq;
                        e[k][p] = c * ep - s * eq; e[k][q] = s * ep + c * eq;
                    }
                    for (int k = 0; k < 3; ++k) {       // rows p and q of m
                        double mp = m[p][k], mq = m[q][k];
                        m[p][k] = c * mp - s * mq; m[q][k] = s * mp + c * mq;
                    }
                }
        double stretch[3][3] = {{0}}, unstretch[3][3] = {{0}};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                for (int k = 0; k < 3; ++k) {
                    double root = std::sqrt(std::max(m[k][k], 1e-30));
                    stretch[i][j] += e[i][k] * root * e[j][k];
                    unstretch[i][j] += e[i][k] / root * e[j][k];
                }
        // turn = change stretch^-1; where it sends "straight ahead" says how far the eye looks up or down.
        double gaze[3] = {0, 0, 0};
        for (int i = 0; i < 3; ++i)
            for (int k = 0; k < 3; ++k) gaze[i] += change[i][k] * -unstretch[k][1];
        double pitch = std::atan2(gaze[2], std::hypot(gaze[0], gaze[1])), c = std::cos(pitch), s = std::sin(pitch);
        const double kept[3][3] = {{1, 0, 0}, {0, c, s}, {0, -s, c}};      // about x: -y towards +z
        double place[3][3] = {{0}};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                for (int k = 0; k < 3; ++k) place[i][j] += kept[i][k] * stretch[k][j];
        for (int v : verts) {
            double a[3];
            for (int d = 0; d < 3; ++d) a[d] = tpl.P[3 * size_t(v) + d] - rc[d];
            for (int d = 0; d < 3; ++d) points[3 * size_t(v) + d] = fc[d] + place[d][0] * a[0] + place[d][1] * a[1] + place[d][2] * a[2];
        }
    }
}

void refine_surface(const avc_template& tpl, vector<ViewState>& views, double smoothness, vector<double>& points) {
    const double radius = 0.03, max_shift_mm = 6.0;
    const int rounds = 2;
    vector<double> lm;
    tpl.landmark_positions(points.data(), lm);
    vector<int> region;
    for (int v : tpl.skin) {
        double best = std::numeric_limits<double>::max();
        for (int l = 0; l < LM; ++l) {
            if (!tpl.valid[l]) continue;
            double dx = points[3 * v] - lm[3 * l], dy = points[3 * v + 1] - lm[3 * l + 1], dz = points[3 * v + 2] - lm[3 * l + 2];
            best = std::min(best, dx * dx + dy * dy + dz * dz);
        }
        if (best < radius * radius) region.push_back(v);
    }
    const int n = int(region.size());
    if (n == 0) return;
    vector<int> slot(tpl.N, -1);
    for (int i = 0; i < n; ++i) slot[region[i]] = i;
    // Mesh edges inside the region and to its border (the border is held at zero shift).
    vector<std::pair<int, int>> edges;
    for (size_t t = 0; t < tpl.tris.size(); t += 3) {
        int v[3] = {tpl.tris[t], tpl.tris[t + 1], tpl.tris[t + 2]};
        if (slot[v[0]] < 0 && slot[v[1]] < 0 && slot[v[2]] < 0) continue;
        for (int k = 0; k < 3; ++k) {
            int a = v[k], b = v[(k + 1) % 3];
            edges.emplace_back(std::min(a, b), std::max(a, b));
        }
    }
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    vector<vector<std::pair<int, double>>> rows(n);
    vector<double> degree(n, 0.0);
    for (auto& e : edges) {
        int a = slot[e.first], b = slot[e.second];
        if (a >= 0) degree[a] += 1;
        if (b >= 0) degree[b] += 1;
        if (a >= 0 && b >= 0) {
            rows[a].emplace_back(b, -1.0);
            rows[b].emplace_back(a, -1.0);
        }
    }
    auto build = [&](double scale, const vector<uint8_t>* keep) {
        // scale * laplacian, optionally restricted to the vertices with keep != 0.
        Sparse m;
        vector<int> index(n, -1);
        int count = 0;
        for (int i = 0; i < n; ++i)
            if (!keep || (*keep)[i]) index[i] = count++;
        m.n = count;
        m.start.push_back(0);
        for (int i = 0; i < n; ++i) {
            if (index[i] < 0) continue;
            m.col.push_back(index[i]);
            m.val.push_back(scale * degree[i]);
            for (auto& [j, value] : rows[i])
                if (index[j] >= 0) {
                    m.col.push_back(index[j]);
                    m.val.push_back(scale * value);
                }
            m.start.push_back(int(m.col.size()));
        }
        return m;
    };
    Sparse smooth = build(smoothness, nullptr);

    LocalNormals local;
    local.build(tpl.tris, region, tpl.N);
    vector<uint8_t> can(n), hidden(n);
    vector<double> trust(n);
    int hidden_count = 0;
    for (int i = 0; i < n; ++i) {
        can[i] = tpl.measurable[region[i]];
        hidden[i] = !can[i];
        hidden_count += hidden[i];
        trust[i] = tpl.trust[region[i]];
    }
    Sparse inner = build(1.0, &hidden);

    vector<double> normals, X, pts(size_t(n) * 3), mp, mn, pc(size_t(n) * 3), nc(size_t(n) * 3), r, w;
    for (int round = 0; round < rounds; ++round) {
        local.compute(points.data(), normals);
        vector<double> num(n, 0.0), den(n, 0.0);
        for (auto& vs : views) {
            if (vs.v->depth == nullptr) continue;
            tpl.landmark_positions(points.data(), X);
            mp.clear();
            mn.clear();
            for (int i = 0; i < n; ++i) {
                for (int d = 0; d < 3; ++d) pts[3 * i + d] = points[3 * region[i] + d];
                if (!can[i]) continue;
                mp.insert(mp.end(), {pts[3 * i], pts[3 * i + 1], pts[3 * i + 2]});
                mn.insert(mn.end(), {normals[3 * i], normals[3 * i + 1], normals[3 * i + 2]});
            }
            refine_pose(vs, X, mp, mn, false, 0.5, 3);
            for (int i = 0; i < n; ++i) {
                mat_vec(vs.R, &pts[3 * i], &pc[3 * i]);
                pc[3 * i] += vs.t[0]; pc[3 * i + 1] += vs.t[1]; pc[3 * i + 2] += vs.t[2];
                mat_vec(vs.R, &normals[3 * i], &nc[3 * i]);
            }
            depth_residuals(*vs.v, pc, nc, false, r, w);
            for (int i = 0; i < n; ++i) {
                double wi = w[i] * trust[i];
                num[i] += wi * r[i];
                den[i] += wi;
            }
        }
        vector<double> extra(n), rhs(n), shift;
        for (int i = 0; i < n; ++i) {
            double target = den[i] > 0.05 ? num[i] / std::max(den[i], 1e-9) : 0.0;
            extra[i] = den[i] + 1e-3;
            rhs[i] = den[i] * target;
        }
        smooth.solve(extra, rhs, shift);
        vector<double> move(size_t(n) * 3);
        for (int i = 0; i < n; ++i) {
            double s = std::min(std::max(shift[i], -max_shift_mm), max_shift_mm) / 1000.0;
            for (int d = 0; d < 3; ++d) move[3 * i + d] = normals[3 * i + d] * s;
        }
        if (hidden_count > 0) {
            // Hidden skin (inside the nostrils, behind the lips) follows its surroundings as a
            // whole instead of sliding along its own normal.
            vector<int> index(n, -1);
            int count = 0;
            for (int i = 0; i < n; ++i)
                if (hidden[i]) index[i] = count++;
            vector<double> eps(count, 1e-6), b(count), x;
            for (int d = 0; d < 3; ++d) {
                for (int i = 0; i < n; ++i) {
                    if (!hidden[i]) continue;
                    double s = 0;
                    for (auto& [j, value] : rows[i])
                        if (!hidden[j]) s += value * move[3 * j + d];
                    b[index[i]] = -s;
                }
                inner.solve(eps, b, x);
                for (int i = 0; i < n; ++i)
                    if (hidden[i]) move[3 * i + d] = x[index[i]];
            }
        }
        for (int i = 0; i < n; ++i)
            for (int d = 0; d < 3; ++d) points[3 * region[i] + d] += move[3 * i + d];
    }
}

void set_error(char* error, size_t size, const std::string& message) {
    if (error && size > 0) {
        std::strncpy(error, message.c_str(), size - 1);
        error[size - 1] = '\0';
    }
}

double seconds_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

} // namespace

// ---------------------------------------------------------------- C interface

avc_template* avc_template_load(const char* path, char* error, size_t error_size) {
    try {
        avc::Pack pack = avc::read_pack(path);
        auto get = [&](const char* name) -> const avc::Array& {
            auto it = pack.find(name);
            if (it == pack.end()) throw std::runtime_error(std::string("template pack lacks '") + name + "'");
            return it->second;
        };
        auto* tpl = new avc_template();
        const avc::Array &points = get("points"), &tris = get("tris"), &basis = get("basis"), &skin = get("skin");
        tpl->N = int(points.shape[0]);
        tpl->K = int(basis.shape[0]);
        tpl->P.assign(points.f32(), points.f32() + points.count());
        tpl->tris.assign(tris.i32(), tris.i32() + tris.count());
        tpl->basis.assign(basis.f32(), basis.f32() + basis.count());
        tpl->skin.assign(skin.i32(), skin.i32() + skin.count());
        const avc::Array &btri = get("binding_tri"), &bary = get("binding_bary"), &valid = get("binding_valid");
        if (btri.count() != size_t(LM)) throw std::runtime_error("template pack has the wrong number of landmarks");
        tpl->btri.assign(btri.i32(), btri.i32() + LM);
        tpl->bary.assign(bary.f32(), bary.f32() + size_t(LM) * 3);
        tpl->valid.assign(valid.u8(), valid.u8() + LM);
        for (uint8_t v : tpl->valid) tpl->valid_count += v ? 1 : 0;
        const avc::Array &meas = get("measurable"), &trust = get("depth_trust");
        tpl->measurable.assign(meas.u8(), meas.u8() + meas.count());
        tpl->trust.assign(trust.f32(), trust.f32() + trust.count());
        auto optional = [&](const char* name) -> const avc::Array* {
            auto it = pack.find(name);
            return it == pack.end() ? nullptr : &it->second;
        };
        if (const avc::Array* a = optional("uv")) tpl->uv.assign(a->f32(), a->f32() + a->count());
        if (const avc::Array* a = optional("tri_corners")) tpl->tri_corners.assign(a->i32(), a->i32() + a->count());
        if (const avc::Array* a = optional("skin_tris")) tpl->skin_tris.assign(a->i32(), a->i32() + a->count());
        if (const avc::Array* a = optional("draw_tris")) tpl->draw_tris.assign(a->i32(), a->i32() + a->count());
        if (const avc::Array* a = optional("skin_extra_tris")) tpl->skin_extra_tris.assign(a->i32(), a->i32() + a->count());
        if (const avc::Array* a = optional("render_src_v")) tpl->render_src_v.assign(a->i32(), a->i32() + a->count());
        if (const avc::Array* a = optional("eye_vertices_0")) tpl->eye_vertices[0].assign(a->i32(), a->i32() + a->count());
        if (const avc::Array* a = optional("eye_vertices_1")) tpl->eye_vertices[1].assign(a->i32(), a->i32() + a->count());
        if (const avc::Array* a = optional("skin_tone"))
            for (int c = 0; c < 3; ++c) tpl->skin_tone[c] = a->f32()[c];
        tpl->prepare(1500);
        return tpl;
    } catch (...) {
        const avc::Caught e;
        set_error(error, error_size, e.what());
        return nullptr;
    }
}

void avc_template_free(avc_template* tpl) { delete tpl; }

int avc_template_vertex_count(const avc_template* tpl) { return tpl ? tpl->N : 0; }

avc_options avc_default_options(void) {
    avc_options o;
    o.iterations = 8;
    o.prior_weight = 10.0;
    o.normal_weight = 2.0;
    o.depth_weight = 1.0;
    o.refine_surface = 1;
    o.smoothness = 8.0;
    return o;
}

int avc_fit(const avc_template* tpl, const avc_view* views, int view_count, const avc_options* options,
            avc_result* out, char* error, size_t error_size) {
    if (!tpl || !views || !out || view_count < 2) {
        set_error(error, error_size, "at least two photos from different angles are needed");
        return 1;
    }
    try {
        avc_options opt = options ? *options : avc_default_options();
        vector<ViewState> states(view_count);
        bool any_depth = false;
        for (int i = 0; i < view_count; ++i) {
            if (!views[i].landmarks) throw std::runtime_error("a photo has no landmarks");
            states[i].v = &views[i];
            any_depth |= views[i].depth != nullptr && opt.depth_weight > 0;
        }
        vector<double> a, points;
        auto t0 = std::chrono::steady_clock::now();
        fit_identity(*tpl, states, opt, a, points);
        straighten_eyes(*tpl, points);
        final_cameras(*tpl, states, points);
        double fit_seconds = seconds_since(t0);
        vector<double> basis_points = points;
        auto t1 = std::chrono::steady_clock::now();
        if (any_depth && opt.refine_surface) {
            refine_surface(*tpl, states, opt.smoothness, points);
            final_cameras(*tpl, states, points);
        }
        double refine_seconds = seconds_since(t1);

        std::memset(out, 0, sizeof(*out));
        out->vertex_count = tpl->N;
        out->mode_count = tpl->K;
        out->view_count = view_count;
        out->points = static_cast<float*>(std::malloc(sizeof(float) * points.size()));
        out->points_basis = static_cast<float*>(std::malloc(sizeof(float) * points.size()));
        out->coefficients = static_cast<double*>(std::malloc(sizeof(double) * a.size()));
        out->rotations = static_cast<double*>(std::malloc(sizeof(double) * 9 * view_count));
        out->translations = static_cast<double*>(std::malloc(sizeof(double) * 3 * view_count));
        for (size_t i = 0; i < points.size(); ++i) {
            out->points[i] = float(points[i]);
            out->points_basis[i] = float(basis_points[i]);
        }
        std::memcpy(out->coefficients, a.data(), sizeof(double) * a.size());
        for (int i = 0; i < view_count; ++i) {
            std::memcpy(out->rotations + 9 * i, states[i].R, sizeof(double) * 9);
            std::memcpy(out->translations + 3 * i, states[i].t, sizeof(double) * 3);
        }
        out->seconds_fit = fit_seconds;
        out->seconds_refine = refine_seconds;
        return 0;
    } catch (...) {
        const avc::Caught e;
        set_error(error, error_size, e.what());
        return 2;
    }
}

void avc_result_free(avc_result* r) {
    if (!r) return;
    std::free(r->points);
    std::free(r->points_basis);
    std::free(r->coefficients);
    std::free(r->rotations);
    std::free(r->translations);
    std::memset(r, 0, sizeof(*r));
}
