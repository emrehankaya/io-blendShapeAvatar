// The head template every fit starts from, and what is derived from it once.
// Kotlin twin of core/src/internal.h (avc_template) and avc_template_load in core/src/avatar_core.cpp.
package com.emrehan.avatarproto.core

import kotlin.math.max
import kotlin.math.min
import kotlin.math.sqrt

const val LANDMARK_COUNT = 478 // MediaPipe Face Landmarker points, in its order (AVC_LANDMARKS)

/** Vertex normals for a subset of the vertices, from the triangles that touch them. */
class LocalNormals {
    var tris = IntArray(0)  // (t,3) vertex ids
    var slot = IntArray(0)  // (t,3) index into the subset, or -1
    var count = 0

    fun build(allTris: IntArray, verts: IntArray, pointCount: Int) {
        val lookup = IntArray(pointCount) { -1 }
        for (i in verts.indices) lookup[verts[i]] = i
        count = verts.size
        val t = ArrayList<Int>()
        val s = ArrayList<Int>()
        var i = 0
        while (i < allTris.size) {
            val s0 = lookup[allTris[i]]
            val s1 = lookup[allTris[i + 1]]
            val s2 = lookup[allTris[i + 2]]
            if (!(s0 < 0 && s1 < 0 && s2 < 0)) {
                t.add(allTris[i]); t.add(allTris[i + 1]); t.add(allTris[i + 2])
                s.add(s0); s.add(s1); s.add(s2)
            }
            i += 3
        }
        tris = t.toIntArray()
        slot = s.toIntArray()
    }

    /** pts: (N,3). Fills out with (count,3) unit normals; out is made anew when it has another size. */
    fun compute(pts: DoubleArray, out: DoubleArray = DoubleArray(count * 3)): DoubleArray {
        out.fill(0.0)
        var t = 0
        while (t < tris.size) {
            val a = 3 * tris[t]
            val b = 3 * tris[t + 1]
            val c = 3 * tris[t + 2]
            val u0 = pts[b] - pts[a]; val u1 = pts[b + 1] - pts[a + 1]; val u2 = pts[b + 2] - pts[a + 2]
            val v0 = pts[c] - pts[a]; val v1 = pts[c + 1] - pts[a + 1]; val v2 = pts[c + 2] - pts[a + 2]
            val f0 = u1 * v2 - u2 * v1
            val f1 = u2 * v0 - u0 * v2
            val f2 = u0 * v1 - u1 * v0
            for (k in 0 until 3) {
                val s = slot[t + k]
                if (s < 0) continue
                out[3 * s] += f0; out[3 * s + 1] += f1; out[3 * s + 2] += f2
            }
            t += 3
        }
        for (s in 0 until count) {
            val len = max(sqrt(out[3 * s] * out[3 * s] + out[3 * s + 1] * out[3 * s + 1] + out[3 * s + 2] * out[3 * s + 2]), 1e-12)
            out[3 * s] /= len; out[3 * s + 1] /= len; out[3 * s + 2] /= len
        }
        return out
    }
}

class HeadTemplate {
    val LM = LANDMARK_COUNT
    var N = 0
    var K = 0
    var P = DoubleArray(0)          // (N,3)
    var tris = IntArray(0)          // (T,3)
    var basis = FloatArray(0)       // (K,N,3)
    var skin = IntArray(0)
    var btri = IntArray(0)          // (LM)
    var bary = DoubleArray(0)       // (LM,3)
    var valid = BooleanArray(0)     // (LM)
    var validCount = 0
    var measurable = BooleanArray(0) // (N)
    var trust = FloatArray(0)        // (N)

    // For texture baking (absent in packs written before it existed).
    var uv = FloatArray(0)          // (U,2)
    var triCorners = IntArray(0)    // (T,3) index into uv
    var skinTris = IntArray(0)      // triangles of the skin
    var drawTris = IntArray(0)      // triangles that are drawn (hide what is behind them)
    var skinTone = floatArrayOf(204.0f, 158.0f, 133.0f)

    // For writing a drawable avatar.
    var renderSrcV = IntArray(0)    // template vertex of every drawn vertex
    val eyeVertices = arrayOf(IntArray(0), IntArray(0))

    // Derived once.
    var P0 = DoubleArray(0)         // landmark positions on the average face, (LM,3)
    var N0 = DoubleArray(0)         // and their normals
    var Lb = DoubleArray(0)         // (LM,3,K): how each landmark moves per identity coefficient
    var samples = IntArray(0)       // skin vertices the normal and depth terms are evaluated on
    val sampleNormals = LocalNormals()
    var sampleRing = IntArray(0)    // every vertex of the triangles around the samples
    var Bs = DoubleArray(0)         // (S,3,K): the basis at the samples

    /** pts: (N,3). Returns the (LM,3) positions of the landmarks on that surface. */
    fun landmarkPositions(pts: DoubleArray): DoubleArray {
        val out = DoubleArray(LM * 3)
        for (l in 0 until LM)
            for (k in 0 until 3) {
                val p = 3 * tris[3 * btri[l] + k]
                val w = bary[3 * l + k]
                for (d in 0 until 3) out[3 * l + d] += w * pts[p + d]
            }
        return out
    }

    fun prepare(normalSamples: Int) {
        P0 = landmarkPositions(P)
        // Landmark normals: barycentric blend of the template's vertex normals.
        val vn = DoubleArray(N * 3)
        var t = 0
        while (t < tris.size) {
            val a = 3 * tris[t]
            val b = 3 * tris[t + 1]
            val c = 3 * tris[t + 2]
            val u0 = P[b] - P[a]; val u1 = P[b + 1] - P[a + 1]; val u2 = P[b + 2] - P[a + 2]
            val v0 = P[c] - P[a]; val v1 = P[c + 1] - P[a + 1]; val v2 = P[c + 2] - P[a + 2]
            val fn = doubleArrayOf(u1 * v2 - u2 * v1, u2 * v0 - u0 * v2, u0 * v1 - u1 * v0)
            for (k in 0 until 3)
                for (d in 0 until 3) vn[3 * tris[t + k] + d] += fn[d]
            t += 3
        }
        for (i in 0 until N) {
            val len = max(sqrt(vn[3 * i] * vn[3 * i] + vn[3 * i + 1] * vn[3 * i + 1] + vn[3 * i + 2] * vn[3 * i + 2]), 1e-12)
            vn[3 * i] /= len; vn[3 * i + 1] /= len; vn[3 * i + 2] /= len
        }
        N0 = DoubleArray(LM * 3)
        for (l in 0 until LM) {
            for (k in 0 until 3)
                for (d in 0 until 3) N0[3 * l + d] += bary[3 * l + k] * vn[3 * tris[3 * btri[l] + k] + d]
            val len = max(sqrt(N0[3 * l] * N0[3 * l] + N0[3 * l + 1] * N0[3 * l + 1] + N0[3 * l + 2] * N0[3 * l + 2]), 1e-12)
            N0[3 * l] /= len; N0[3 * l + 1] /= len; N0[3 * l + 2] /= len
        }
        Lb = DoubleArray(LM * 3 * K)
        for (m in 0 until K) {
            val B = m * N * 3
            for (l in 0 until LM)
                for (k in 0 until 3) {
                    val b = B + 3 * tris[3 * btri[l] + k]
                    val w = bary[3 * l + k]
                    for (d in 0 until 3) Lb[(l * 3 + d) * K + m] += w * basis[b + d].toDouble()
                }
        }
        // Skin near the landmarks that a camera can measure, thinned to about normalSamples vertices.
        val near = ArrayList<Int>()
        for (v in skin) {
            if (!measurable[v]) continue
            var best = Double.MAX_VALUE
            for (l in 0 until LM) {
                if (!valid[l]) continue
                val dx = P[3 * v] - P0[3 * l]
                val dy = P[3 * v + 1] - P0[3 * l + 1]
                val dz = P[3 * v + 2] - P0[3 * l + 2]
                best = min(best, dx * dx + dy * dy + dz * dz)
            }
            if (best < 0.02 * 0.02) near.add(v)
        }
        val step = max(near.size / normalSamples, 1)
        samples = (0 until near.size step step).map { near[it] }.toIntArray()
        sampleNormals.build(tris, samples, N)
        val used = BooleanArray(N)
        for (v in sampleNormals.tris) used[v] = true
        sampleRing = (0 until N).filter { used[it] }.toIntArray()
        val S = samples.size
        Bs = DoubleArray(S * 3 * K)
        for (m in 0 until K)
            for (s in 0 until S)
                for (d in 0 until 3) Bs[(s * 3 + d) * K + m] = basis[(m * N + samples[s]) * 3 + d].toDouble()
    }

    companion object {
        /** Reads a template pack (assets/core/template_ict.pack) and prepares it, as avc_template_load does. */
        fun load(path: String): HeadTemplate {
            val pack = readPack(path)
            fun get(name: String) = pack[name] ?: throw CoreException("template pack lacks '$name'")
            val tpl = HeadTemplate()
            val points = get("points")
            val basis = get("basis")
            tpl.N = points.shape[0]
            tpl.K = basis.shape[0]
            tpl.P = points.floats().let { f -> DoubleArray(f.size) { f[it].toDouble() } }
            tpl.tris = get("tris").ints()
            tpl.basis = basis.floats()
            tpl.skin = get("skin").ints()
            val btri = get("binding_tri")
            if (btri.count != tpl.LM) throw CoreException("template pack has the wrong number of landmarks")
            tpl.btri = btri.ints()
            tpl.bary = get("binding_bary").floats().let { f -> DoubleArray(tpl.LM * 3) { f[it].toDouble() } }
            tpl.valid = get("binding_valid").bytes().let { b -> BooleanArray(tpl.LM) { b[it].toInt() != 0 } }
            tpl.validCount = tpl.valid.count { it }
            tpl.measurable = get("measurable").bytes().let { b -> BooleanArray(b.size) { b[it].toInt() != 0 } }
            tpl.trust = get("depth_trust").floats()
            pack["uv"]?.let { tpl.uv = it.floats() }
            pack["tri_corners"]?.let { tpl.triCorners = it.ints() }
            pack["skin_tris"]?.let { tpl.skinTris = it.ints() }
            pack["draw_tris"]?.let { tpl.drawTris = it.ints() }
            pack["render_src_v"]?.let { tpl.renderSrcV = it.ints() }
            pack["eye_vertices_0"]?.let { tpl.eyeVertices[0] = it.ints() }
            pack["eye_vertices_1"]?.let { tpl.eyeVertices[1] = it.ints() }
            pack["skin_tone"]?.let { a -> val f = a.floats(); for (c in 0 until 3) tpl.skinTone[c] = f[c] }
            tpl.prepare(1500)
            return tpl
        }
    }
}
