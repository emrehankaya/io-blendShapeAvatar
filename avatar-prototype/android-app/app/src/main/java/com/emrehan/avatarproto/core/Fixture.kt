// Runs the fitting core on a recorded capture ("fixture", written by tools/export_core.py), and writes a
// capture in the fixture's layout. Used by the test program on the Mac and by the speed test inside the
// phone app, so both measure exactly the same work.
// Kotlin twin of core/src/fixture.cpp (core/include/avatar_core_fixture.h says what every value is).
package com.emrehan.avatarproto.core

import kotlin.math.sqrt

/** avc_fixture_timing. */
class FixtureTiming(
    val secondsLoadTemplate: Double,    // reading the template pack and preparing it
    val secondsFit: Double,             // identity fit (best of `repeat` runs)
    val secondsRefine: Double,          // free surface step (0 without depth)
    val vertexCount: Int,
    val viewCount: Int,
    val coefficientRms: Double,         // size of the fitted identity coefficients, as a sanity value
)

object Fixture {
    // What std::map::at says in the C++ (libc++) when a fixture lacks an array, so that the message is the same.
    private fun at(pack: Pack, name: String): PackArray = pack[name] ?: throw CoreException("map::at:  key not found")

    // A float array of the given shape from the first values of `values` (the C++ copies that many from a pointer).
    private fun f32(shape: IntArray, values: FloatArray): PackArray {
        var count = 1
        for (s in shape) count *= s
        return PackArray.floats(shape, if (values.size == count) values else values.copyOf(count))
    }

    private fun toFloats(values: DoubleArray, count: Int): FloatArray {
        val out = FloatArray(count)
        for (i in 0 until count) out[i] = values[i].toFloat()
        return out
    }

    /**
     * avc_run_fixture. useDepth false = photos only (the Android path), true = with the depth maps (iPhone
     * TrueDepth). outputPath may be null; otherwise the fitted arrays are written there as a pack.
     * Throws CoreException where the C++ returns an error.
     */
    fun run(templatePath: String, fixturePath: String, useDepth: Boolean, repeat: Int, outputPath: String?): FixtureTiming {
        val start = System.nanoTime()
        val tpl = HeadTemplate.load(templatePath)
        val loadSeconds = (System.nanoTime() - start) / 1e9
        val input = readPack(fixturePath)
        val count = at(input, "view_count").ints()[0]
        val views = ArrayList<FitView>(count)
        for (i in 0 until count) {
            val p = "v${i}_"
            val size = at(input, p + "size").ints()
            val K = at(input, p + "K").floats()
            val v = FitView(size[0], size[1], K[0].toDouble(), K[1].toDouble(), K[2].toDouble(), K[3].toDouble(),
                            at(input, p + "landmarks").floats())
            v.normalScale = 1.0
            val normals = input[p + "normals"]          // absent when the capture had no normal model
            if (normals != null) {
                v.normals = normals.floats()
                v.nh = normals.shape[0]
                v.nw = normals.shape[1]
                val mask = input[p + "normal_mask"]
                if (mask != null) v.normalMask = mask.floats()
            }
            val rect = input[p + "normal_rect"] // the normal map may cover only the face
            if (rect != null) {
                val values = rect.floats()
                v.normalOriginX = values[0].toDouble()
                v.normalOriginY = values[1].toDouble()
                v.normalScale = values[2].toDouble()
            }
            if (useDepth && input.containsKey(p + "depth")) {
                val d = at(input, p + "depth")
                val DK = at(input, p + "depth_K").floats()
                v.depth = d.floats()
                v.dh = d.shape[0]
                v.dw = d.shape[1]
                v.dfx = DK[0].toDouble(); v.dfy = DK[1].toDouble(); v.dcx = DK[2].toDouble(); v.dcy = DK[3].toDouble()
            }
            views.add(v)
        }
        val opt = FitOptions()
        var res: FitResult? = null
        var bestFit = 1e9
        var bestRefine = 1e9
        for (k in 0 until maxOf(repeat, 1)) {
            res = Fit.fit(tpl, views, opt)
            bestFit = minOf(bestFit, res.secondsFit)
            bestRefine = minOf(bestRefine, res.secondsRefine)
        }
        val result = res!!
        val modeCount = result.coefficients.size
        var sum = 0.0
        for (m in 0 until modeCount) sum += result.coefficients[m] * result.coefficients[m]
        val timing = FixtureTiming(loadSeconds, bestFit, bestRefine, result.vertexCount, count, sqrt(sum / maxOf(modeCount, 1)))
        if (outputPath != null) {
            val out = Pack()
            out["coefficients"] = f32(intArrayOf(modeCount), toFloats(result.coefficients, modeCount))
            out["points_basis"] = f32(intArrayOf(result.vertexCount, 3), result.pointsBasis)
            out["points"] = f32(intArrayOf(result.vertexCount, 3), result.points)
            out["R"] = f32(intArrayOf(count, 3, 3), toFloats(result.rotations, 9 * count))
            out["t"] = f32(intArrayOf(count, 3), toFloats(result.translations, 3 * count))
            out["seconds"] = f32(intArrayOf(2), floatArrayOf(bestFit.toFloat(), bestRefine.toFloat()))
            writePack(outputPath, out)
        }
        return timing
    }

    /**
     * avc_save_capture. Writes what went into a fit and what came out as one pack file, in the fixture's
     * layout (v0_landmarks, v0_depth, ... plus points, coefficients, R, t), so a run on the phone can be
     * replayed and checked on the Mac (tools/compare_device.py). `result` may be null.
     */
    fun saveCapture(path: String, views: List<FitView>, result: FitResult?) {
        val out = Pack()
        out["view_count"] = PackArray.ints(intArrayOf(1), intArrayOf(views.size))
        for (i in views.indices) {
            val v = views[i]
            val p = "v${i}_"
            out[p + "size"] = PackArray.ints(intArrayOf(2), intArrayOf(v.width, v.height))
            out[p + "K"] = f32(intArrayOf(4), floatArrayOf(v.fx.toFloat(), v.fy.toFloat(), v.cx.toFloat(), v.cy.toFloat()))
            out[p + "landmarks"] = f32(intArrayOf(LANDMARK_COUNT, 2), v.landmarks)
            val normals = v.normals
            if (normals != null) {
                out[p + "normals"] = f32(intArrayOf(v.nh, v.nw, 3), normals)
                out[p + "normal_rect"] = f32(intArrayOf(3), floatArrayOf(v.normalOriginX.toFloat(), v.normalOriginY.toFloat(), v.normalScale.toFloat()))
                val mask = v.normalMask
                if (mask != null) out[p + "normal_mask"] = f32(intArrayOf(v.nh, v.nw), mask)
            }
            val depth = v.depth
            if (depth != null) {
                out[p + "depth"] = f32(intArrayOf(v.dh, v.dw), depth)
                out[p + "depth_K"] = f32(intArrayOf(4), floatArrayOf(v.dfx.toFloat(), v.dfy.toFloat(), v.dcx.toFloat(), v.dcy.toFloat()))
            }
        }
        if (result != null) {
            // FitResult keeps no counts of its own: the modes are its coefficients, the views its rotations.
            val modeCount = result.coefficients.size
            val viewCount = result.rotations.size / 9
            out["coefficients"] = f32(intArrayOf(modeCount), toFloats(result.coefficients, modeCount))
            out["points_basis"] = f32(intArrayOf(result.vertexCount, 3), result.pointsBasis)
            out["points"] = f32(intArrayOf(result.vertexCount, 3), result.points)
            out["R"] = f32(intArrayOf(viewCount, 3, 3), toFloats(result.rotations, 9 * viewCount))
            out["t"] = f32(intArrayOf(viewCount, 3), toFloats(result.translations, 3 * viewCount))
        }
        writePack(path, out)
    }
}
