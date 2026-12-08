// The head fit: the person's identity coefficients and the cameras from the photos' landmarks (and from
// surface normals and measured depth where the views carry them), then the free surface step.
// Kotlin twin of core/src/avatar_core.cpp, which is itself a port of avatarproto/fit.py (fit_identity and
// refine_surface_with_depth). Everything but the loading of the template, which is in HeadTemplate.kt.
// Kept close to the C++ so the two can be compared line by line: the same steps in the same order, Double
// where the C++ has double and Float where it has float. Where the C++ walks a pointer into an array, this
// passes the array and an offset; where it lets a vector grow, this keeps an array and a count.
// One thing is laid out differently, for speed on the JVM: while the identity system is being summed, its
// matrix is one array per row (see addRowWide). The numbers and the order they are added in are the same.
package com.emrehan.avatarproto.core

import java.util.Arrays
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.sin
import kotlin.math.sqrt

object Fit {
    private const val LM = LANDMARK_COUNT

    // ---------------------------------------------------------------- small linear algebra

    // std::min and std::max as C++ defines them: the first argument is the answer unless the second is
    // strictly smaller (larger), which also settles what a NaN does.
    private fun cmin(a: Double, b: Double): Double = if (b < a) b else a
    private fun cmax(a: Double, b: Double): Double = if (a < b) b else a

    // y[yo..] = R * x[xo..]
    private fun matVec(R: DoubleArray, x: DoubleArray, xo: Int, y: DoubleArray, yo: Int) {
        y[yo] = R[0] * x[xo] + R[1] * x[xo + 1] + R[2] * x[xo + 2]
        y[yo + 1] = R[3] * x[xo] + R[4] * x[xo + 1] + R[5] * x[xo + 2]
        y[yo + 2] = R[6] * x[xo] + R[7] * x[xo + 1] + R[8] * x[xo + 2]
    }

    // C = A * B; C may be A or B.
    private fun matMul(A: DoubleArray, B: DoubleArray, C: DoubleArray) {
        val out = DoubleArray(9)
        for (i in 0 until 3)
            for (j in 0 until 3) out[i * 3 + j] = A[i * 3] * B[j] + A[i * 3 + 1] * B[3 + j] + A[i * 3 + 2] * B[6 + j]
        System.arraycopy(out, 0, C, 0, 9)
    }

    private fun rodrigues(w: DoubleArray, R: DoubleArray) {
        val th = sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2])
        val a = if (th < 1e-12) 1.0 else sin(th) / th
        val b = if (th < 1e-12) 0.5 else (1.0 - cos(th)) / (th * th)
        val x = w[0]
        val y = w[1]
        val z = w[2]
        R[0] = 1 - b * (y * y + z * z); R[1] = -a * z + b * x * y;      R[2] = a * y + b * x * z
        R[3] = a * z + b * x * y;       R[4] = 1 - b * (x * x + z * z); R[5] = -a * x + b * y * z
        R[6] = -a * y + b * x * z;      R[7] = a * x + b * y * z;       R[8] = 1 - b * (x * x + y * y)
    }

    // Solves the symmetric positive definite system A x = b in place (A is n x n, row-major).
    private fun choleskySolve(A: DoubleArray, b: DoubleArray, n: Int): Boolean {
        for (j in 0 until n) {
            var d = A[j * n + j]
            for (k in 0 until j) d -= A[j * n + k] * A[j * n + k]
            if (d <= 0) return false
            d = sqrt(d)
            A[j * n + j] = d
            for (i in j + 1 until n) {
                var s = A[i * n + j]
                for (k in 0 until j) s -= A[i * n + k] * A[j * n + k]
                A[i * n + j] = s / d
            }
        }
        for (i in 0 until n) {
            var s = b[i]
            for (k in 0 until i) s -= A[i * n + k] * b[k]
            b[i] = s / A[i * n + i]
        }
        for (i in n - 1 downTo 0) {
            var s = b[i]
            for (k in i + 1 until n) s -= A[k * n + i] * b[k]
            b[i] = s / A[i * n + i]
        }
        return true
    }

    // lhs (upper triangle) += w * j j^T, rhs += w * j * r, for one row j of length n.
    private fun addRow(lhs: DoubleArray, rhs: DoubleArray, j: DoubleArray, w: Double, r: Double, n: Int) {
        for (m in 0 until n) {
            val wm = w * j[m]
            if (wm == 0.0) continue
            rhs[m] += wm * r
            val row = m * n
            for (k in m until n) lhs[row + k] += wm * j[k]
        }
    }

    // The same sum for the identity system (n = the number of identity coefficients), with lhs as one array
    // per row. Most of a fit's time goes into the innermost loop here, and the JVM's compiler (HotSpot) only
    // does that loop two numbers at a time, as the C++ compiler does, when both arrays are indexed by the
    // loop's counter alone: with lhs[m * n + k] it does one number at a time, and the whole fit took about
    // 1.5 times as long on the Mac. It is a function of its own, not shared with the 6 x 6 camera systems,
    // because HotSpot shapes a function's loops by the calls it has seen when it compiles it, and the many
    // short camera rows come first.
    private fun addRowWide(lhs: Array<DoubleArray>, rhs: DoubleArray, j: DoubleArray, w: Double, r: Double, n: Int) {
        for (m in 0 until n) {
            val wm = w * j[m]
            if (wm == 0.0) continue
            rhs[m] += wm * r
            val row = lhs[m]
            for (k in m until n) row[k] += wm * j[k]
        }
    }

    // Sparse symmetric matrix in CSR form with a conjugate-gradient solver.
    private class Sparse(val n: Int, val start: IntArray, val col: IntArray, val value: DoubleArray) {
        fun multiply(x: DoubleArray, y: DoubleArray) {
            for (i in 0 until n) {
                var s = 0.0
                for (k in start[i] until start[i + 1]) s += value[k] * x[col[k]]
                y[i] = s
            }
        }

        // Solves (this + diag(extra)) x = b.
        fun solve(extra: DoubleArray, b: DoubleArray): DoubleArray {
            val x = DoubleArray(n)
            val r = b.copyOf(n)
            val p = b.copyOf(n)
            val Ap = DoubleArray(n)
            var rr = 0.0
            var bb = 0.0
            for (i in 0 until n) { rr += r[i] * r[i]; bb += b[i] * b[i] }
            if (bb == 0.0) return x
            var it = 0
            while (it < 4 * n && rr > 1e-22 * bb) {
                multiply(p, Ap)
                var pAp = 0.0
                for (i in 0 until n) { Ap[i] += extra[i] * p[i]; pAp += p[i] * Ap[i] }
                val alpha = rr / pAp
                var next = 0.0
                for (i in 0 until n) { x[i] += alpha * p[i]; r[i] -= alpha * Ap[i]; next += r[i] * r[i] }
                val beta = next / rr
                for (i in 0 until n) p[i] = r[i] + beta * p[i]
                rr = next
                ++it
            }
            return x
        }
    }

    // ---------------------------------------------------------------- mesh helpers

    // Same sampling as fit._bilinear: pixel centres at +0.5, coordinates clamped to the image.
    private fun bilinear(img: FloatArray, w: Int, h: Int, channels: Int, u: Double, v: Double, out: DoubleArray) {
        val x = cmin(cmax(u - 0.5, 0.0), w - 1.001)
        val y = cmin(cmax(v - 0.5, 0.0), h - 1.001)
        val x0 = x.toInt()
        val y0 = y.toInt()
        val fx = x - x0
        val fy = y - y0
        val p00 = (y0 * w + x0) * channels
        val p01 = p00 + channels
        val p10 = p00 + w * channels
        val p11 = p10 + channels
        for (c in 0 until channels)
            out[c] = (img[p00 + c] * (1 - fx) + img[p01 + c] * fx) * (1 - fy) + (img[p10 + c] * (1 - fx) + img[p11 + c] * fx) * fy
    }

    private class ViewState(val v: FitView) {
        val R = doubleArrayOf(1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
        val t = doubleArrayOf(0.0, 0.0, 0.0)
        var hasPose = false
        var w = DoubleArray(0) // (LM) how well each landmark is seen
    }

    // ---------------------------------------------------------------- camera pose from landmarks

    // X: (n,3) points, uv: (n,2) pixels.
    private fun reprojectionCost(X: DoubleArray, uv: DoubleArray, n: Int, v: FitView, R: DoubleArray, t: DoubleArray): Double {
        var cost = 0.0
        for (i in 0 until n) {
            var c0 = R[0] * X[3 * i] + R[1] * X[3 * i + 1] + R[2] * X[3 * i + 2]
            var c1 = R[3] * X[3 * i] + R[4] * X[3 * i + 1] + R[5] * X[3 * i + 2]
            var c2 = R[6] * X[3 * i] + R[7] * X[3 * i + 1] + R[8] * X[3 * i + 2]
            c0 += t[0]; c1 += t[1]; c2 += t[2]
            if (c2 <= 1e-6) return Double.MAX_VALUE
            val du = v.fx * c0 / c2 + v.cx - uv[2 * i]
            val dv = v.fy * c1 / c2 + v.cy - uv[2 * i + 1]
            cost += du * du + dv * dv
        }
        return cost
    }

    // d(camera point)/d(rotation, translation) = [-[P]x, I], as a (3,6) matrix in M.
    private fun motion(p0: Double, p1: Double, p2: Double, M: DoubleArray) {
        M[0] = 0.0;  M[1] = p2;   M[2] = -p1;  M[3] = 1.0;  M[4] = 0.0;  M[5] = 0.0
        M[6] = -p2;  M[7] = 0.0;  M[8] = p0;   M[9] = 0.0;  M[10] = 1.0; M[11] = 0.0
        M[12] = p1;  M[13] = -p0; M[14] = 0.0; M[15] = 0.0; M[16] = 0.0; M[17] = 1.0
    }

    // Levenberg-Marquardt on the pixel reprojection error (what cv2.solvePnP's iterative mode minimises).
    private fun refinePnp(X: DoubleArray, uv: DoubleArray, n: Int, v: FitView, R: DoubleArray, t: DoubleArray, iterations: Int): Double {
        var cost = reprojectionCost(X, uv, n, v, R, t)
        var lambda = 1e-3
        val lhs = DoubleArray(36)
        val rhs = DoubleArray(6)
        val M = DoubleArray(18)
        val Ju = DoubleArray(6)
        val Jv = DoubleArray(6)
        val A = DoubleArray(36)
        val step = DoubleArray(6)
        val dR = DoubleArray(9)
        val Rn = DoubleArray(9)
        val tn = DoubleArray(3)
        for (it in 0 until iterations) {
            Arrays.fill(lhs, 0.0)
            Arrays.fill(rhs, 0.0)
            for (i in 0 until n) {
                var c0 = R[0] * X[3 * i] + R[1] * X[3 * i + 1] + R[2] * X[3 * i + 2]
                var c1 = R[3] * X[3 * i] + R[4] * X[3 * i + 1] + R[5] * X[3 * i + 2]
                var c2 = R[6] * X[3 * i] + R[7] * X[3 * i + 1] + R[8] * X[3 * i + 2]
                c0 += t[0]; c1 += t[1]; c2 += t[2]
                val iz = 1.0 / c2
                val ru = uv[2 * i] - (v.fx * c0 * iz + v.cx)
                val rv = uv[2 * i + 1] - (v.fy * c1 * iz + v.cy)
                motion(c0, c1, c2, M)
                for (k in 0 until 6) {
                    Ju[k] = v.fx * (M[k] - c0 * iz * M[12 + k]) * iz
                    Jv[k] = v.fy * (M[6 + k] - c1 * iz * M[12 + k]) * iz
                }
                addRow(lhs, rhs, Ju, 1.0, ru, 6)
                addRow(lhs, rhs, Jv, 1.0, rv, 6)
            }
            for (a in 0 until 6)
                for (b in 0 until a) lhs[a * 6 + b] = lhs[b * 6 + a]
            var improved = false
            var attempt = 0
            while (attempt < 8 && !improved) {
                ++attempt
                System.arraycopy(lhs, 0, A, 0, 36)
                System.arraycopy(rhs, 0, step, 0, 6)
                for (a in 0 until 6) A[a * 6 + a] *= 1.0 + lambda
                if (!choleskySolve(A, step, 6)) { lambda *= 10.0; continue }
                rodrigues(step, dR)
                matMul(dR, R, Rn)
                matVec(dR, t, 0, tn, 0)
                tn[0] += step[3]; tn[1] += step[4]; tn[2] += step[5]
                val next = reprojectionCost(X, uv, n, v, Rn, tn)
                if (next < cost) {
                    improved = true
                    val gain = cost - next
                    System.arraycopy(Rn, 0, R, 0, 9)
                    System.arraycopy(tn, 0, t, 0, 3)
                    cost = next
                    lambda = cmax(lambda / 3.0, 1e-9)
                    if (gain < 1e-10 * (cost + 1e-12)) return cost
                } else {
                    lambda *= 5.0
                }
            }
            if (!improved) break
        }
        return cost
    }

    // Pose of the template (Z up, facing -Y) in the camera (x right, y down, z forward).
    // X: (n,3) landmark positions, uv: (n,2) where the photo shows them.
    private fun solvePose(X: DoubleArray, uv: DoubleArray, n: Int, vs: ViewState) {
        val v = vs.v
        if (vs.hasPose) {
            refinePnp(X, uv, n, v, vs.R, vs.t, 30)
            return
        }
        // No estimate yet: start from the head facing the camera and from a quarter turn to
        // either side, and keep the best.
        var best = Double.MAX_VALUE
        val yaws = doubleArrayOf(0.0, 35.0, -35.0)
        val R = DoubleArray(9)
        val cam = DoubleArray(n * 3)
        for (y in 0 until 3) {
            val a = yaws[y] * Math.PI / 180.0
            val c = cos(a)
            val s = sin(a)
            val base = doubleArrayOf(1.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 1.0, 0.0)
            val turn = doubleArrayOf(c, -s, 0.0, s, c, 0.0, 0.0, 0.0, 1.0)
            matMul(base, turn, R)
            val mean3 = doubleArrayOf(0.0, 0.0, 0.0)
            val mean2 = doubleArrayOf(0.0, 0.0)
            for (i in 0 until n) {
                matVec(R, X, 3 * i, cam, 3 * i)
                for (d in 0 until 3) mean3[d] += cam[3 * i + d] / n.toDouble()
                mean2[0] += uv[2 * i] / n.toDouble()
                mean2[1] += uv[2 * i + 1] / n.toDouble()
            }
            var spread3 = 0.0
            var spread2 = 0.0
            for (i in 0 until n) {
                val dx = cam[3 * i] - mean3[0]
                val dy = cam[3 * i + 1] - mean3[1]
                val du = uv[2 * i] - mean2[0]
                val dv = uv[2 * i + 1] - mean2[1]
                spread3 += dx * dx + dy * dy
                spread2 += du * du + dv * dv
            }
            val z = v.fx * sqrt(spread3 / cmax(spread2, 1e-12))
            val t = doubleArrayOf((mean2[0] - v.cx) / v.fx * z - mean3[0], (mean2[1] - v.cy) / v.fy * z - mean3[1], z - mean3[2])
            val cost = refinePnp(X, uv, n, v, R, t, 50)
            if (cost < best) {
                best = cost
                System.arraycopy(R, 0, vs.R, 0, 9)
                System.arraycopy(t, 0, vs.t, 0, 3)
            }
        }
        vs.hasPose = true
    }

    // ---------------------------------------------------------------- depth

    // What depthResiduals gives (r, w) and what it works with (the C++ has d, gap and ok as locals).
    private class DepthTerm(capacity: Int) {
        val r = DoubleArray(capacity)
        val w = DoubleArray(capacity)
        val d = DoubleArray(capacity)
        val gap = DoubleArray(capacity)
        val ok = BooleanArray(capacity)
    }

    // Point-to-plane distance (mm) between model points and what the sensor measured along the
    // same pixel rays. pc, nc: (n,3) points and normals in camera axes. Fills out.r and out.w.
    private fun depthResiduals(v: FitView, pc: DoubleArray, nc: DoubleArray, n: Int, absolute: Boolean, out: DepthTerm) {
        val r = out.r
        val w = out.w
        val d = out.d
        val gap = out.gap
        val ok = out.ok
        val map = v.depth!!
        Arrays.fill(r, 0, n, 0.0)
        Arrays.fill(w, 0, n, 0.0)
        var gaps = 0
        for (i in 0 until n) {
            val p0 = pc[3 * i]
            val p1 = pc[3 * i + 1]
            val p2 = pc[3 * i + 2]
            val z = p2
            val u = p0 / z * v.dfx + v.dcx
            val vv = p1 / z * v.dfy + v.dcy
            val inside = u >= 0 && u < v.dw - 1 && vv >= 0 && vv < v.dh - 1
            val ui = minOf(maxOf(Math.rint(u - 0.5).toInt(), 0), v.dw - 1)
            val vi = minOf(maxOf(Math.rint(vv - 0.5).toInt(), 0), v.dh - 1)
            val depth = map[vi * v.dw + ui].toDouble()
            val len = sqrt(p0 * p0 + p1 * p1 + p2 * p2)
            val look = -(nc[3 * i] * p0 + nc[3 * i + 1] * p1 + nc[3 * i + 2] * p2) / len
            d[i] = depth
            ok[i] = inside && !depth.isNaN() && !depth.isInfinite() && depth > 0.05 && look > 0.3
            if (ok[i]) gap[gaps++] = depth - z
        }
        var bias = 0.0
        if (!absolute && gaps > 50) {
            // Only the relief is used: a constant offset is as likely head size or camera distance as shape.
            Arrays.sort(gap, 0, gaps)
            val m = gaps / 2
            bias = if (gaps % 2 != 0) gap[m] else 0.5 * (gap[m - 1] + gap[m])
        }
        for (i in 0 until n) {
            if (!ok[i]) continue
            val p0 = pc[3 * i]
            val p1 = pc[3 * i + 1]
            val p2 = pc[3 * i + 2]
            val scale = (d[i] - bias) / p2 - 1.0
            r[i] = (nc[3 * i] * p0 + nc[3 * i + 1] * p1 + nc[3 * i + 2] * p2) * scale * 1000.0
            if (abs(r[i]) < 20.0) w[i] = 1.0 / (1.0 + (r[i] / 4.0) * (r[i] / 4.0))
        }
    }

    // Small rigid correction of one camera so the model agrees with landmarks AND measured depth.
    // X: (LM,3) landmark positions; pts, nrm: (n,3) surface samples in template axes.
    private fun refinePose(vs: ViewState, X: DoubleArray, pts: DoubleArray, nrm: DoubleArray, n: Int,
                           absolute: Boolean, depthShare: Double, steps: Int, term: DepthTerm) {
        val v = vs.v
        val f = v.fx
        val R = vs.R
        val t = vs.t
        val vw = vs.w
        val landmarks = v.landmarks
        var wsum = 0.0
        for (l in 0 until vw.size) wsum += vw[l]
        val pc = DoubleArray(n * 3)
        val nc = DoubleArray(n * 3)
        val r = term.r
        val wd = term.w
        val lhs = DoubleArray(36)
        val rhs = DoubleArray(6)
        val M = DoubleArray(18)
        val Ju = DoubleArray(6)
        val Jv = DoubleArray(6)
        val Jd = DoubleArray(6)
        val dR = DoubleArray(9)
        val tn = DoubleArray(3)
        for (step in 0 until steps) {
            Arrays.fill(lhs, 0.0)
            Arrays.fill(rhs, 0.0)
            for (a in 0 until 6) lhs[a * 6 + a] = 1e-3
            for (l in 0 until LM) {
                if (vw[l] == 0.0) continue
                var c0 = R[0] * X[3 * l] + R[1] * X[3 * l + 1] + R[2] * X[3 * l + 2]
                var c1 = R[3] * X[3 * l] + R[4] * X[3 * l + 1] + R[5] * X[3 * l + 2]
                var c2 = R[6] * X[3 * l] + R[7] * X[3 * l + 1] + R[8] * X[3 * l + 2]
                c0 += t[0]; c1 += t[1]; c2 += t[2]
                val z = c2
                val resU = (landmarks[2 * l] - (c0 / z * f + v.cx)) * (z / f) * 1000.0
                val resV = (landmarks[2 * l + 1] - (c1 / z * f + v.cy)) * (z / f) * 1000.0
                motion(c0, c1, c2, M)
                for (k in 0 until 6) {
                    Ju[k] = (M[k] - c0 / z * M[12 + k]) * 1000.0
                    Jv[k] = (M[6 + k] - c1 / z * M[12 + k]) * 1000.0
                }
                addRow(lhs, rhs, Ju, vw[l], resU, 6)
                addRow(lhs, rhs, Jv, vw[l], resV, 6)
            }
            for (i in 0 until n) {
                matVec(R, pts, 3 * i, pc, 3 * i)
                pc[3 * i] += t[0]; pc[3 * i + 1] += t[1]; pc[3 * i + 2] += t[2]
                matVec(R, nrm, 3 * i, nc, 3 * i)
            }
            depthResiduals(v, pc, nc, n, absolute, term)
            val share = depthShare * (wsum * 2.0 / cmax(n.toDouble(), 1.0))
            for (i in 0 until n) {
                if (wd[i] == 0.0) continue
                motion(pc[3 * i], pc[3 * i + 1], pc[3 * i + 2], M)
                for (k in 0 until 6) Jd[k] = (nc[3 * i] * M[k] + nc[3 * i + 1] * M[6 + k] + nc[3 * i + 2] * M[12 + k]) * 1000.0
                addRow(lhs, rhs, Jd, share * wd[i], r[i], 6)
            }
            for (a in 0 until 6)
                for (b in 0 until a) lhs[a * 6 + b] = lhs[b * 6 + a]
            if (!choleskySolve(lhs, rhs, 6)) return
            rodrigues(rhs, dR)
            matMul(dR, R, R)
            matVec(dR, t, 0, tn, 0)
            t[0] = tn[0] + rhs[3]; t[1] = tn[1] + rhs[4]; t[2] = tn[2] + rhs[5]
        }
    }

    // ---------------------------------------------------------------- the identity fit

    // out = the average face plus the identity basis times a. out: (N,3).
    private fun addBasis(tpl: HeadTemplate, a: DoubleArray, out: DoubleArray) {
        val size = tpl.N * 3
        val basis = tpl.basis
        System.arraycopy(tpl.P, 0, out, 0, size)
        for (m in 0 until tpl.K) {
            if (a[m] == 0.0) continue
            val B = m * size
            val am = a[m]
            for (i in 0 until size) out[i] += am * basis[B + i]
        }
    }

    // Fills a (K) and points (N,3).
    private fun fitIdentity(tpl: HeadTemplate, views: Array<ViewState>, opt: FitOptions, a: DoubleArray, points: DoubleArray) {
        val K = tpl.K
        val S = tpl.samples.size
        val N3 = tpl.N * 3
        val basis = tpl.basis
        val Lb = tpl.Lb
        val Bs = tpl.Bs
        val samples = tpl.samples
        val ring = tpl.sampleRing
        var useNormals = false
        var useDepth = false
        for (vs in views) {
            useNormals = useNormals or (opt.normalWeight > 0 && vs.v.normals != null)
            useDepth = useDepth or (opt.depthWeight > 0 && vs.v.depth != null)
            vs.w = DoubleArray(LM)
            for (l in 0 until LM) vs.w[l] = if (tpl.valid[l]) 1.0 else 0.0
        }
        // A normal error of 10 degrees weighs about as much as 1 mm of landmark error; one
        // millimetre of depth error as much as one millimetre of landmark error.
        val perSample = opt.normalWeight * (1.0 / 0.17) * (1.0 / 0.17) * (tpl.validCount * 2.0 / S)
        val perDepth = opt.depthWeight * (tpl.validCount * 2.0 / S)

        Arrays.fill(a, 0.0)
        val X = DoubleArray(LM * 3)
        val full = DoubleArray(N3)
        val nModel = DoubleArray(S * 3)
        val work = DoubleArray(N3)
        val nStep = DoubleArray(S * 3)
        val dn = DoubleArray(S * 3 * K)
        val row = DoubleArray(K)
        val row2 = DoubleArray(K)
        val selX = DoubleArray(LM * 3)
        val selUv = DoubleArray(LM * 2)
        val sp = DoubleArray(S * 3)
        val pc = DoubleArray(S * 3)
        val nc = DoubleArray(S * 3)
        val term = DepthTerm(S)
        val r = term.r
        val wd = term.w
        val lhs = DoubleArray(K * K)
        val lhsRows = Array(K) { DoubleArray(K) }   // lhs while it is being summed (see addRowWide)
        val rhs = DoubleArray(K)
        val obs = DoubleArray(3)
        val trustAt = DoubleArray(1)
        val res = DoubleArray(3)
        for (it in 0 until opt.iterations) {
            for (l in 0 until LM)
                for (d in 0 until 3) {
                    var x = tpl.P0[3 * l + d]
                    val Lr = (l * 3 + d) * K
                    for (m in 0 until K) x += a[m] * Lb[Lr + m]
                    X[3 * l + d] = x
                }
            for (m in 0 until K) Arrays.fill(lhsRows[m], 0.0)
            Arrays.fill(rhs, 0.0)
            for (m in 0 until K) {
                lhsRows[m][m] = opt.priorWeight
                rhs[m] = -opt.priorWeight * a[m]
            }
            if (useNormals || useDepth) {
                addBasis(tpl, a, full)
                tpl.sampleNormals.compute(full, nModel)
                for (s in 0 until S)
                    for (d in 0 until 3) sp[3 * s + d] = full[3 * samples[s] + d]
            }
            if (useNormals) {
                // How each sample's normal turns per unit of each identity coefficient (finite differences).
                val eps = 0.5
                System.arraycopy(full, 0, work, 0, N3)
                for (m in 0 until K) {
                    val B = m * N3
                    for (j in 0 until ring.size) {
                        val v = ring[j]
                        for (d in 0 until 3) work[3 * v + d] = full[3 * v + d] + eps * basis[B + 3 * v + d]
                    }
                    tpl.sampleNormals.compute(work, nStep)
                    for (i in 0 until S * 3) dn[i * K + m] = (nStep[i] - nModel[i]) / eps
                    for (j in 0 until ring.size) {
                        val v = ring[j]
                        for (d in 0 until 3) work[3 * v + d] = full[3 * v + d]
                    }
                }
            }
            for (vs in views) {
                val v = vs.v
                val landmarks = v.landmarks
                val vw = vs.w
                var sel = 0
                for (l in 0 until LM) {
                    if (vw[l] <= 0.25) continue
                    selX[3 * sel] = X[3 * l]; selX[3 * sel + 1] = X[3 * l + 1]; selX[3 * sel + 2] = X[3 * l + 2]
                    selUv[2 * sel] = landmarks[2 * l].toDouble(); selUv[2 * sel + 1] = landmarks[2 * l + 1].toDouble()
                    ++sel
                }
                solvePose(selX, selUv, sel, vs)
                val R = vs.R
                val t = vs.t
                // Landmarks count by how squarely this camera sees them.
                for (l in 0 until LM) {
                    var c0 = R[0] * X[3 * l] + R[1] * X[3 * l + 1] + R[2] * X[3 * l + 2]
                    var c1 = R[3] * X[3 * l] + R[4] * X[3 * l + 1] + R[5] * X[3 * l + 2]
                    var c2 = R[6] * X[3 * l] + R[7] * X[3 * l + 1] + R[8] * X[3 * l + 2]
                    c0 += t[0]; c1 += t[1]; c2 += t[2]
                    val n0 = R[0] * tpl.N0[3 * l] + R[1] * tpl.N0[3 * l + 1] + R[2] * tpl.N0[3 * l + 2]
                    val n1 = R[3] * tpl.N0[3 * l] + R[4] * tpl.N0[3 * l + 1] + R[5] * tpl.N0[3 * l + 2]
                    val n2 = R[6] * tpl.N0[3 * l] + R[7] * tpl.N0[3 * l + 1] + R[8] * tpl.N0[3 * l + 2]
                    val len = sqrt(c0 * c0 + c1 * c1 + c2 * c2)
                    val facing = cmin(cmax(-(n0 * c0 + n1 * c1 + n2 * c2) / len, 0.0), 1.0)
                    vw[l] = if (tpl.valid[l]) facing * facing else 0.0
                }
                val depthHere = useDepth && v.depth != null
                if (depthHere) refinePose(vs, X, sp, nModel, S, false, cmin(opt.depthWeight, 0.5), 3, term)

                val f = v.fx
                for (l in 0 until LM) {
                    if (vw[l] == 0.0) continue
                    var c0 = R[0] * X[3 * l] + R[1] * X[3 * l + 1] + R[2] * X[3 * l + 2]
                    var c1 = R[3] * X[3 * l] + R[4] * X[3 * l + 1] + R[5] * X[3 * l + 2]
                    var c2 = R[6] * X[3 * l] + R[7] * X[3 * l + 1] + R[8] * X[3 * l + 2]
                    c0 += t[0]; c1 += t[1]; c2 += t[2]
                    val z = c2
                    // Residual and Jacobian in millimetres at the landmark's depth (pixel error * z / f).
                    val resU = (landmarks[2 * l] - (c0 / z * f + v.cx)) * (z / f) * 1000.0
                    val resV = (landmarks[2 * l + 1] - (c1 / z * f + v.cy)) * (z / f) * 1000.0
                    val L0 = (l * 3) * K
                    val L1 = L0 + K
                    val L2 = L1 + K
                    for (m in 0 until K) {
                        val d0 = R[0] * Lb[L0 + m] + R[1] * Lb[L1 + m] + R[2] * Lb[L2 + m]
                        val d1 = R[3] * Lb[L0 + m] + R[4] * Lb[L1 + m] + R[5] * Lb[L2 + m]
                        val d2 = R[6] * Lb[L0 + m] + R[7] * Lb[L1 + m] + R[8] * Lb[L2 + m]
                        row[m] = (d0 - d2 * c0 / z) * 1000.0
                        row2[m] = (d1 - d2 * c1 / z) * 1000.0
                    }
                    addRowWide(lhsRows, rhs, row, vw[l], resU, K)
                    addRowWide(lhsRows, rhs, row2, vw[l], resV, K)
                }
                if (useNormals || depthHere)
                    for (s in 0 until S) {
                        matVec(R, sp, 3 * s, pc, 3 * s)
                        pc[3 * s] += t[0]; pc[3 * s + 1] += t[1]; pc[3 * s + 2] += t[2]
                        matVec(R, nModel, 3 * s, nc, 3 * s)
                    }
                val normals = v.normals
                if (useNormals && normals != null) {
                    val mask = v.normalMask
                    for (s in 0 until S) {
                        val p0 = pc[3 * s]
                        val p1 = pc[3 * s + 1]
                        val p2 = pc[3 * s + 2]
                        val n0 = nc[3 * s]
                        val n1 = nc[3 * s + 1]
                        val n2 = nc[3 * s + 2]
                        val len = sqrt(p0 * p0 + p1 * p1 + p2 * p2)
                        val look = -(n0 * p0 + n1 * p1 + n2 * p2) / len
                        val u = (p0 / p2 * f + v.cx - v.normalOriginX) * v.normalScale
                        val w_ = (p1 / p2 * f + v.cy - v.normalOriginY) * v.normalScale
                        val inside = u > 1 && u < v.nw - 2 && w_ > 1 && w_ < v.nh - 2
                        if (!inside || look <= 0.35) continue
                        var trust = 1.0
                        bilinear(normals, v.nw, v.nh, 3, u, w_, obs)
                        val on = cmax(sqrt(obs[0] * obs[0] + obs[1] * obs[1] + obs[2] * obs[2]), 1e-9)
                        if (mask != null) {
                            bilinear(mask, v.nw, v.nh, 1, u, w_, trustAt)
                            trust = trustAt[0]
                        }
                        res[0] = obs[0] / on - n0; res[1] = obs[1] / on - n1; res[2] = obs[2] / on - n2
                        val err = sqrt(res[0] * res[0] + res[1] * res[1] + res[2] * res[2])
                        val wn = cmin(cmax(look, 0.0), 1.0) * trust / (1.0 + (err / 0.5) * (err / 0.5))
                        if (wn <= 0) continue
                        val D0 = (s * 3) * K
                        val D1 = D0 + K
                        val D2 = D1 + K
                        for (c in 0 until 3) {
                            val r0 = R[3 * c]
                            val r1 = R[3 * c + 1]
                            val r2 = R[3 * c + 2]
                            for (m in 0 until K) row[m] = r0 * dn[D0 + m] + r1 * dn[D1 + m] + r2 * dn[D2 + m]
                            addRowWide(lhsRows, rhs, row, perSample * wn, res[c], K)
                        }
                    }
                }
                if (depthHere) {
                    depthResiduals(v, pc, nc, S, false, term)
                    for (s in 0 until S) {
                        if (wd[s] == 0.0) continue
                        // How the point-to-plane distance changes with each identity coefficient.
                        val g0 = nc[3 * s] * R[0] + nc[3 * s + 1] * R[3] + nc[3 * s + 2] * R[6]
                        val g1 = nc[3 * s] * R[1] + nc[3 * s + 1] * R[4] + nc[3 * s + 2] * R[7]
                        val g2 = nc[3 * s] * R[2] + nc[3 * s + 1] * R[5] + nc[3 * s + 2] * R[8]
                        val B0 = (s * 3) * K
                        val B1 = B0 + K
                        val B2 = B1 + K
                        for (m in 0 until K) row[m] = (g0 * Bs[B0 + m] + g1 * Bs[B1 + m] + g2 * Bs[B2 + m]) * 1000.0
                        addRowWide(lhsRows, rhs, row, perDepth * wd[s], r[s], K)
                    }
                }
            }
            for (m in 0 until K) System.arraycopy(lhsRows[m], 0, lhs, m * K, K)    // now as the C++ has it, for the solver
            for (m in 0 until K)
                for (k in 0 until m) lhs[m * K + k] = lhs[k * K + m]
            if (!choleskySolve(lhs, rhs, K)) break
            for (m in 0 until K) a[m] += rhs[m]
        }
        addBasis(tpl, a, points)
    }

    // Re-estimates every camera from the landmarks against the fitted mesh (as the reference does
    // after each stage; these are the cameras the texture is later projected with).
    private fun finalCameras(tpl: HeadTemplate, views: Array<ViewState>, points: DoubleArray) {
        val X = tpl.landmarkPositions(points)
        val selX = DoubleArray(LM * 3)
        val selUv = DoubleArray(LM * 2)
        for (vs in views) {
            val landmarks = vs.v.landmarks
            var sel = 0
            for (l in 0 until LM) {
                if (vs.w[l] <= 0.25) continue
                selX[3 * sel] = X[3 * l]; selX[3 * sel + 1] = X[3 * l + 1]; selX[3 * sel + 2] = X[3 * l + 2]
                selUv[2 * sel] = landmarks[2 * l].toDouble(); selUv[2 * sel + 1] = landmarks[2 * l + 1].toDouble()
                ++sel
            }
            solvePose(selX, selUv, sel, vs)
        }
    }

    // ---------------------------------------------------------------- free surface step

    // Takes the sideways turn out of each fitted eyeball (fit.straighten_eyes): the identity basis turns the
    // eyeballs along with the face, mostly each towards the nose, and the head looks cross-eyed. Each eyeball's
    // change from the template is split into a turn and a stretch; the stretch and the place are kept, and of
    // the turn only the part that looks up or down. The template looks along -y, with +z up.
    // The 3 x 3 matrices are row-major arrays of nine.
    private fun straightenEyes(tpl: HeadTemplate, points: DoubleArray) {
        val P = tpl.P
        for (verts in tpl.eyeVertices) {
            if (verts.size < 4) continue
            val rc = doubleArrayOf(0.0, 0.0, 0.0)
            val fc = doubleArrayOf(0.0, 0.0, 0.0)
            for (v in verts)
                for (d in 0 until 3) {
                    rc[d] += P[3 * v + d] / verts.size.toDouble()
                    fc[d] += points[3 * v + d] / verts.size.toDouble()
                }
            // change = (sum b a^T) (sum a a^T)^-1, with a the template's and b the fitted offsets from the centres.
            val aa = DoubleArray(9)
            val ba = DoubleArray(9)
            val a = DoubleArray(3)
            val b = DoubleArray(3)
            for (v in verts) {
                for (d in 0 until 3) {
                    a[d] = P[3 * v + d] - rc[d]
                    b[d] = points[3 * v + d] - fc[d]
                }
                for (i in 0 until 3)
                    for (j in 0 until 3) {
                        aa[i * 3 + j] += a[i] * a[j]
                        ba[i * 3 + j] += b[i] * a[j]
                    }
            }
            val det = aa[0] * (aa[4] * aa[8] - aa[5] * aa[7]) - aa[1] * (aa[3] * aa[8] - aa[5] * aa[6]) +
                      aa[2] * (aa[3] * aa[7] - aa[4] * aa[6])
            if (abs(det) < 1e-30) continue
            val inv = DoubleArray(9)
            for (i in 0 until 3)
                for (j in 0 until 3) {
                    val i1 = (i + 1) % 3
                    val i2 = (i + 2) % 3
                    val j1 = (j + 1) % 3
                    val j2 = (j + 2) % 3
                    inv[j * 3 + i] = (aa[i1 * 3 + j1] * aa[i2 * 3 + j2] - aa[i1 * 3 + j2] * aa[i2 * 3 + j1]) / det
                }
            val change = DoubleArray(9)
            for (i in 0 until 3)
                for (j in 0 until 3)
                    for (k in 0 until 3) change[i * 3 + j] += ba[i * 3 + k] * inv[k * 3 + j]
            // stretch = sqrt(change^T change), from the eigenvectors of that symmetric matrix (Jacobi rotations).
            val m = DoubleArray(9)
            val e = doubleArrayOf(1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
            for (i in 0 until 3)
                for (j in 0 until 3)
                    for (k in 0 until 3) m[i * 3 + j] += change[k * 3 + i] * change[k * 3 + j]
            for (sweep in 0 until 30)
                for (p in 0 until 2)
                    for (q in p + 1 until 3) {
                        if (abs(m[p * 3 + q]) < 1e-300) continue
                        val theta = 0.5 * atan2(2 * m[p * 3 + q], m[q * 3 + q] - m[p * 3 + p])
                        val c = cos(theta)
                        val s = sin(theta)
                        for (k in 0 until 3) {       // columns p and q of m and of e
                            val mp = m[k * 3 + p]
                            val mq = m[k * 3 + q]
                            val ep = e[k * 3 + p]
                            val eq = e[k * 3 + q]
                            m[k * 3 + p] = c * mp - s * mq; m[k * 3 + q] = s * mp + c * mq
                            e[k * 3 + p] = c * ep - s * eq; e[k * 3 + q] = s * ep + c * eq
                        }
                        for (k in 0 until 3) {       // rows p and q of m
                            val mp = m[p * 3 + k]
                            val mq = m[q * 3 + k]
                            m[p * 3 + k] = c * mp - s * mq; m[q * 3 + k] = s * mp + c * mq
                        }
                    }
            val stretch = DoubleArray(9)
            val unstretch = DoubleArray(9)
            for (i in 0 until 3)
                for (j in 0 until 3)
                    for (k in 0 until 3) {
                        val root = sqrt(cmax(m[k * 3 + k], 1e-30))
                        stretch[i * 3 + j] += e[i * 3 + k] * root * e[j * 3 + k]
                        unstretch[i * 3 + j] += e[i * 3 + k] / root * e[j * 3 + k]
                    }
            // turn = change stretch^-1; where it sends "straight ahead" says how far the eye looks up or down.
            val gaze = doubleArrayOf(0.0, 0.0, 0.0)
            for (i in 0 until 3)
                for (k in 0 until 3) gaze[i] += change[i * 3 + k] * -unstretch[k * 3 + 1]
            val pitch = atan2(gaze[2], hypot(gaze[0], gaze[1]))
            val c = cos(pitch)
            val s = sin(pitch)
            val kept = doubleArrayOf(1.0, 0.0, 0.0, 0.0, c, s, 0.0, -s, c)      // about x: -y towards +z
            val place = DoubleArray(9)
            for (i in 0 until 3)
                for (j in 0 until 3)
                    for (k in 0 until 3) place[i * 3 + j] += kept[i * 3 + k] * stretch[k * 3 + j]
            for (v in verts) {
                for (d in 0 until 3) a[d] = P[3 * v + d] - rc[d]
                for (d in 0 until 3) points[3 * v + d] = fc[d] + place[d * 3] * a[0] + place[d * 3 + 1] * a[1] + place[d * 3 + 2] * a[2]
            }
        }
    }

    // Moves the fitted skin along its normals towards the measured depth, smoothly.
    private fun refineSurface(tpl: HeadTemplate, views: Array<ViewState>, smoothness: Double, points: DoubleArray) {
        val radius = 0.03
        val maxShiftMm = 6.0
        val rounds = 2
        val lm = tpl.landmarkPositions(points)
        val regionAll = IntArray(tpl.skin.size)
        var n = 0
        for (v in tpl.skin) {
            var best = Double.MAX_VALUE
            for (l in 0 until LM) {
                if (!tpl.valid[l]) continue
                val dx = points[3 * v] - lm[3 * l]
                val dy = points[3 * v + 1] - lm[3 * l + 1]
                val dz = points[3 * v + 2] - lm[3 * l + 2]
                best = cmin(best, dx * dx + dy * dy + dz * dz)
            }
            if (best < radius * radius) regionAll[n++] = v
        }
        if (n == 0) return
        val region = regionAll.copyOf(n)
        val slot = IntArray(tpl.N)
        Arrays.fill(slot, -1)
        for (i in 0 until n) slot[region[i]] = i
        // Mesh edges inside the region and to its border (the border is held at zero shift).
        // An edge is its two vertices in one number, the smaller one in the upper half, so that sorting the
        // numbers sorts the edges as the C++ sorts its pairs.
        val tris = tpl.tris
        val edges = LongArray(tris.size)
        var edgeCount = 0
        var tri = 0
        while (tri < tris.size) {
            val v0 = tris[tri]
            val v1 = tris[tri + 1]
            val v2 = tris[tri + 2]
            if (!(slot[v0] < 0 && slot[v1] < 0 && slot[v2] < 0)) {
                edges[edgeCount++] = (minOf(v0, v1).toLong() shl 32) or maxOf(v0, v1).toLong()
                edges[edgeCount++] = (minOf(v1, v2).toLong() shl 32) or maxOf(v1, v2).toLong()
                edges[edgeCount++] = (minOf(v2, v0).toLong() shl 32) or maxOf(v2, v0).toLong()
            }
            tri += 3
        }
        Arrays.sort(edges, 0, edgeCount)
        var unique = 0
        for (i in 0 until edgeCount)
            if (unique == 0 || edges[i] != edges[unique - 1]) edges[unique++] = edges[i]
        edgeCount = unique
        // rows[i]: the neighbours of region vertex i inside the region, in the order of the edges
        // (rowStart[i] until rowStart[i + 1] of rowCol and rowValue).
        val degree = DoubleArray(n)
        val rowStart = IntArray(n + 1)
        for (i in 0 until edgeCount) {
            val a = slot[(edges[i] ushr 32).toInt()]
            val b = slot[edges[i].toInt()]
            if (a >= 0) degree[a] += 1.0
            if (b >= 0) degree[b] += 1.0
            if (a >= 0 && b >= 0) {
                ++rowStart[a + 1]
                ++rowStart[b + 1]
            }
        }
        for (i in 0 until n) rowStart[i + 1] += rowStart[i]
        val rowCol = IntArray(rowStart[n])
        val rowValue = DoubleArray(rowStart[n])
        val rowFill = rowStart.copyOf(n)
        for (i in 0 until edgeCount) {
            val a = slot[(edges[i] ushr 32).toInt()]
            val b = slot[edges[i].toInt()]
            if (a >= 0 && b >= 0) {
                rowCol[rowFill[a]] = b; rowValue[rowFill[a]++] = -1.0
                rowCol[rowFill[b]] = a; rowValue[rowFill[b]++] = -1.0
            }
        }
        // scale * laplacian, optionally restricted to the vertices with keep true.
        fun build(scale: Double, keep: BooleanArray?): Sparse {
            val index = IntArray(n)
            Arrays.fill(index, -1)
            var count = 0
            for (i in 0 until n)
                if (keep == null || keep[i]) index[i] = count++
            val start = IntArray(count + 1)
            val col = IntArray(count + rowCol.size)
            val value = DoubleArray(count + rowCol.size)
            var filled = 0
            var at = 0
            for (i in 0 until n) {
                if (index[i] < 0) continue
                col[filled] = index[i]
                value[filled++] = scale * degree[i]
                for (k in rowStart[i] until rowStart[i + 1]) {
                    val j = rowCol[k]
                    if (index[j] >= 0) {
                        col[filled] = index[j]
                        value[filled++] = scale * rowValue[k]
                    }
                }
                start[++at] = filled
            }
            return Sparse(count, start, col, value)
        }
        val smooth = build(smoothness, null)

        val local = LocalNormals()
        local.build(tris, region, tpl.N)
        val can = BooleanArray(n)
        val hidden = BooleanArray(n)
        val trust = DoubleArray(n)
        var hiddenCount = 0
        for (i in 0 until n) {
            can[i] = tpl.measurable[region[i]]
            hidden[i] = !can[i]
            if (hidden[i]) ++hiddenCount
            trust[i] = tpl.trust[region[i]].toDouble()
        }
        val inner = build(1.0, hidden)

        val normals = DoubleArray(n * 3)
        val pts = DoubleArray(n * 3)
        val mp = DoubleArray(n * 3)
        val mn = DoubleArray(n * 3)
        val pc = DoubleArray(n * 3)
        val nc = DoubleArray(n * 3)
        val term = DepthTerm(n)
        val r = term.r
        val w = term.w
        for (round in 0 until rounds) {
            local.compute(points, normals)
            val num = DoubleArray(n)
            val den = DoubleArray(n)
            for (vs in views) {
                if (vs.v.depth == null) continue
                val X = tpl.landmarkPositions(points)
                var seen = 0
                for (i in 0 until n) {
                    for (d in 0 until 3) pts[3 * i + d] = points[3 * region[i] + d]
                    if (!can[i]) continue
                    mp[3 * seen] = pts[3 * i]; mp[3 * seen + 1] = pts[3 * i + 1]; mp[3 * seen + 2] = pts[3 * i + 2]
                    mn[3 * seen] = normals[3 * i]; mn[3 * seen + 1] = normals[3 * i + 1]; mn[3 * seen + 2] = normals[3 * i + 2]
                    ++seen
                }
                refinePose(vs, X, mp, mn, seen, false, 0.5, 3, term)
                val R = vs.R
                val t = vs.t
                for (i in 0 until n) {
                    matVec(R, pts, 3 * i, pc, 3 * i)
                    pc[3 * i] += t[0]; pc[3 * i + 1] += t[1]; pc[3 * i + 2] += t[2]
                    matVec(R, normals, 3 * i, nc, 3 * i)
                }
                depthResiduals(vs.v, pc, nc, n, false, term)
                for (i in 0 until n) {
                    val wi = w[i] * trust[i]
                    num[i] += wi * r[i]
                    den[i] += wi
                }
            }
            val extra = DoubleArray(n)
            val rhs = DoubleArray(n)
            for (i in 0 until n) {
                val target = if (den[i] > 0.05) num[i] / cmax(den[i], 1e-9) else 0.0
                extra[i] = den[i] + 1e-3
                rhs[i] = den[i] * target
            }
            val shift = smooth.solve(extra, rhs)
            val move = DoubleArray(n * 3)
            for (i in 0 until n) {
                val s = cmin(cmax(shift[i], -maxShiftMm), maxShiftMm) / 1000.0
                for (d in 0 until 3) move[3 * i + d] = normals[3 * i + d] * s
            }
            if (hiddenCount > 0) {
                // Hidden skin (inside the nostrils, behind the lips) follows its surroundings as a
                // whole instead of sliding along its own normal.
                val index = IntArray(n)
                Arrays.fill(index, -1)
                var count = 0
                for (i in 0 until n)
                    if (hidden[i]) index[i] = count++
                val eps = DoubleArray(count)
                Arrays.fill(eps, 1e-6)
                val b = DoubleArray(count)
                for (d in 0 until 3) {
                    for (i in 0 until n) {
                        if (!hidden[i]) continue
                        var s = 0.0
                        for (k in rowStart[i] until rowStart[i + 1]) {
                            val j = rowCol[k]
                            if (!hidden[j]) s += rowValue[k] * move[3 * j + d]
                        }
                        b[index[i]] = -s
                    }
                    val x = inner.solve(eps, b)
                    for (i in 0 until n)
                        if (hidden[i]) move[3 * i + d] = x[index[i]]
                }
            }
            for (i in 0 until n)
                for (d in 0 until 3) points[3 * region[i] + d] += move[3 * i + d]
        }
    }

    // ---------------------------------------------------------------- the interface

    /**
     * Fits the head template to the views (avc_fit). Throws CoreException where the C++ returns an error.
     * A view without landmarks cannot be made here (FitView.landmarks is not optional), so the C++'s
     * "a photo has no landmarks" has no twin.
     */
    fun fit(template: HeadTemplate, views: List<FitView>, options: FitOptions = FitOptions()): FitResult {
        val viewCount = views.size
        if (viewCount < 2) throw CoreException("at least two photos from different angles are needed")
        val tpl = template
        val opt = options
        var anyDepth = false
        val states = Array(viewCount) { ViewState(views[it]) }
        for (i in 0 until viewCount) anyDepth = anyDepth or (views[i].depth != null && opt.depthWeight > 0)
        val a = DoubleArray(tpl.K)
        val points = DoubleArray(tpl.N * 3)
        val t0 = System.nanoTime()
        fitIdentity(tpl, states, opt, a, points)
        straightenEyes(tpl, points)
        finalCameras(tpl, states, points)
        val fitSeconds = (System.nanoTime() - t0) / 1e9
        val basisPoints = points.copyOf()
        val t1 = System.nanoTime()
        if (anyDepth && opt.refineSurface) {
            refineSurface(tpl, states, opt.smoothness, points)
            finalCameras(tpl, states, points)
        }
        val refineSeconds = (System.nanoTime() - t1) / 1e9

        val outPoints = FloatArray(points.size)
        val outBasis = FloatArray(points.size)
        for (i in 0 until points.size) {
            outPoints[i] = points[i].toFloat()
            outBasis[i] = basisPoints[i].toFloat()
        }
        val rotations = DoubleArray(9 * viewCount)
        val translations = DoubleArray(3 * viewCount)
        for (i in 0 until viewCount) {
            System.arraycopy(states[i].R, 0, rotations, 9 * i, 9)
            System.arraycopy(states[i].t, 0, translations, 3 * i, 3)
        }
        return FitResult(tpl.N, outPoints, outBasis, a, rotations, translations, fitSeconds, refineSeconds)
    }
}
