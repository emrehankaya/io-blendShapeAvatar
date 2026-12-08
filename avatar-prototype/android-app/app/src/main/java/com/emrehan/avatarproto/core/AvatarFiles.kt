// Writes a fitted, textured head as the files the renderer draws (filament_renderer/).
// Kotlin twin of core/src/avatar.cpp (itself a port of the per-person part of avatarproto/export_scn.py and of
// texture.iris_color and texture.eye_picture); core/include/avatar_core_avatar.h describes the interface.
//
// What differs from person to person is written to `outDir`: positions.f32, normals.f32,
// M_Face.rgba (the skin texture) and avatar.job (the avatar's lines of a render job: where
// its files are, the mesh size, the look-at point and one line per part with its colour).
// What is the same for everyone (texture coordinates, triangles, blendshape deltas, ambient
// occlusion, the list of parts) is read from `staticDir`, exported once per template by
// tools/export_core.py.
package com.emrehan.avatarproto.core

import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.math.BigDecimal
import java.math.MathContext
import java.math.RoundingMode
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.ceil
import kotlin.math.floor
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin
import kotlin.math.sqrt

// std::min and std::max as C++ has them (they differ from Kotlin's for NaN and for -0.0 against 0.0).
private fun smaller(a: Double, b: Double): Double = if (b < a) b else a
private fun larger(a: Double, b: Double): Double = if (a < b) b else a

private fun writeFile(path: String, data: ByteArray) {
    val file = try {
        FileOutputStream(File(path))
    } catch (e: IOException) {
        throw CoreException("cannot write $path")
    }
    try {
        file.use { it.write(data) }
    } catch (e: IOException) {
        throw CoreException("short write: $path")
    }
}

private fun floatBytes(values: FloatArray): ByteArray {
    val data = ByteArray(values.size * 4)
    ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN).asFloatBuffer().put(values)
    return data
}

/** A number as a C++ stream writes it by default: "%g", six significant digits, no trailing zeros. */
private fun general(value: Double): String {
    if (value.isNaN()) return "nan"
    if (value.isInfinite()) return if (value < 0) "-inf" else "inf"
    val sign = if (value < 0 || (value == 0.0 && 1.0 / value < 0)) "-" else ""
    if (value == 0.0) return sign + "0"
    val rounded = BigDecimal(abs(value)).round(MathContext(6, RoundingMode.HALF_EVEN))     // the exact value, rounded as printf rounds
    val all = rounded.unscaledValue().toString()
    val exponent = all.length - rounded.scale() - 1                                         // of the first digit
    val digits = all.trimEnd('0').ifEmpty { "0" }
    if (exponent < -4 || exponent >= 6) {
        val mantissa = if (digits.length > 1) digits.substring(0, 1) + "." + digits.substring(1) else digits
        val e = abs(exponent)
        return sign + mantissa + "e" + (if (exponent < 0) "-" else "+") + (if (e < 10) "0" else "") + e
    }
    if (exponent < 0) return sign + "0." + "0".repeat(-exponent - 1) + digits
    if (digits.length <= exponent + 1) return sign + digits + "0".repeat(exponent + 1 - digits.length)
    return sign + digits.substring(0, exponent + 1) + "." + digits.substring(exponent + 1)
}

/** Numbers gathered one at a time (a std::vector<double>). */
private class AvatarNumbers {
    var values = DoubleArray(64)
    var size = 0

    fun add(value: Double) {
        if (size == values.size) values = values.copyOf(2 * size)
        values[size++] = value
    }

    fun sorted(): DoubleArray = values.copyOf(size).also { it.sort() }
}

private fun percentile(v: AvatarNumbers, q: Double): Double {          // numpy's default: linear between ranks
    val s = v.sorted()
    val pos = q / 100.0 * (s.size - 1)
    val lo = floor(pos).toInt()
    val hi = min(lo + 1, s.size - 1)
    return s[lo] + (s[hi] - s[lo]) * (pos - lo)
}

private fun median(v: AvatarNumbers): Double {
    val s = v.sorted()
    val m = s.size / 2
    return if (s.size % 2 != 0) s[m] else 0.5 * (s[m - 1] + s[m])
}

// The lids' outline in MediaPipe's landmarks, one ring per eye (texture.EYE_OUTLINES).
private val EYE_OUTLINES = arrayOf(
    intArrayOf(33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246),
    intArrayOf(362, 382, 381, 380, 374, 373, 390, 249, 263, 466, 388, 387, 386, 385, 384, 398),
)
private const val IRIS_REACH = 1.3          // the iris picture reaches this many iris radii from its centre
private const val IRIS_RINGS = 26
private const val IRIS_SIDE = 128
private val IRIS_CENTRES = intArrayOf(468, 473)
private val IRIS_OUTLINES = arrayOf(intArrayOf(469, 470, 471, 472), intArrayOf(474, 475, 476, 477))

// Inside the closed outline (16 x,y pairs) and at least `margin` away from it (texture._inside_outline).
private fun insideOutline(x: Double, y: Double, outline: DoubleArray, margin: Double): Boolean {
    var inside = false
    var near = 1e300
    for (i in 0 until 16) {
        val ax = outline[2 * i]
        val ay = outline[2 * i + 1]
        val bx = outline[2 * ((i + 1) % 16)]
        val by = outline[2 * ((i + 1) % 16) + 1]
        if ((ay > y) != (by > y) && x < ax + (y - ay) * (bx - ax) / (if (by == ay) 1e-12 else by - ay)) inside = !inside
        var along = ((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / larger((bx - ax) * (bx - ax) + (by - ay) * (by - ay), 1e-12)
        along = smaller(larger(along, 0.0), 1.0)
        near = smaller(near, hypot(x - ax - along * (bx - ax), y - ay - along * (by - ay)))
    }
    return inside && near >= margin
}

private fun smoothstep(a: Double, b: Double, x: Double): Double {
    val t = smaller(larger((x - a) / (b - a), 0.0), 1.0)
    return t * t * (3 - 2 * t)
}

private class AvatarEyes {
    var picture = false
    var rgba = ByteArray(0)                             // IRIS_SIDE x IRIS_SIDE x 4
    val sclera = doubleArrayOf(196.0, 186.0, 178.0)     // texture.SCLERA_FALLBACK
    var radius = 0.0                                    // of the iris, as a share of the distance between the two iris centres
}

// The most frontal photo: the head's forward axis (-Y) points straight at the camera.
private fun mostFrontal(views: List<TextureView>): TextureView {
    var best = 0
    var bestYaw = 1e9
    for (k in views.indices) {
        val R = views[k].R
        val yaw = abs(atan2(-R[1], R[7]))           // forward = R * (0,-1,0); yaw = atan2(fx, -fz)
        if (yaw < bestYaw) {
            bestYaw = yaw
            best = k
        }
    }
    return views[best]
}

// texture.eye_picture and texture.paint_iris.
private fun readEyes(views: List<TextureView>): AvatarEyes {
    val out = AvatarEyes()
    if (views.isEmpty()) return out
    val v = mostFrontal(views)
    if (v.landmarks.isEmpty() || v.pixels.isEmpty()) return out
    val lm = v.landmarks
    val pixels = v.pixels
    val channels = v.channels
    val across = larger(hypot(lm[2 * 473].toDouble() - lm[2 * 468].toDouble(), lm[2 * 473 + 1].toDouble() - lm[2 * 468 + 1].toDouble()), 1e-9)
    val ringPx = Array(IRIS_RINGS) { Array(3) { AvatarNumbers() } }
    val white = Array(3) { AvatarNumbers() }
    val skinLum = AvatarNumbers()
    var radiusSum = 0.0
    for (e in 0 until 2) {
        val cx = lm[2 * IRIS_CENTRES[e]].toDouble()
        val cy = lm[2 * IRIS_CENTRES[e] + 1].toDouble()
        var radius = 0.0
        for (i in IRIS_OUTLINES[e]) radius += hypot(lm[2 * i] - cx, lm[2 * i + 1] - cy) / 4.0
        radius = larger(radius, 1.0)
        radiusSum += radius
        val outline = DoubleArray(32)                       // the lids' outline whose middle is nearest this iris
        var nearest = 1e300
        for (ring in EYE_OUTLINES) {
            var mx = 0.0
            var my = 0.0
            for (i in ring) {
                mx += lm[2 * i].toDouble() / 16.0
                my += lm[2 * i + 1].toDouble() / 16.0
            }
            val d = hypot(mx - cx, my - cy)
            if (d < nearest) {
                nearest = d
                for (i in 0 until 16) {
                    outline[2 * i] = lm[2 * ring[i]].toDouble()
                    outline[2 * i + 1] = lm[2 * ring[i] + 1].toDouble()
                }
            }
        }
        val reach = ceil(2.4 * radius).toInt()
        val x0 = max(cx.toInt() - reach, 0)
        val x1 = min(cx.toInt() + reach, v.width - 1)
        val y0 = max(cy.toInt() - reach, 0)
        val y1 = min(cy.toInt() + reach, v.height - 1)
        if (x1 < x0 || y1 < y0) continue
        val w = x1 - x0 + 1
        val h = y1 - y0 + 1
        val seen = BooleanArray(w * h)
        val rho = DoubleArray(w * h)
        val lum = DoubleArray(w * h)
        val irisLum = AvatarNumbers()
        for (y in y0 until y1 + 1)
            for (x in x0 until x1 + 1) {
                val i = (y - y0) * w + (x - x0)
                val p = (y * v.width + x) * channels
                rho[i] = hypot(x - cx, y - cy) / radius
                lum[i] = ((pixels[p].toInt() and 0xFF).toDouble() + (pixels[p + 1].toInt() and 0xFF) + (pixels[p + 2].toInt() and 0xFF)) / 3.0
                seen[i] = insideOutline(x.toDouble(), y.toDouble(), outline, 0.07 * radius) && abs(y - cy) < 0.4 * radius
                if (!insideOutline(x.toDouble(), y.toDouble(), outline, 0.0) && abs(y - cy) > 0.9 * radius) skinLum.add(lum[i])
                if (seen[i] && rho[i] < 0.9) irisLum.add(lum[i])
            }
        if (irisLum.size < 12) continue
        // Reflections of the screen and the room: far brighter than the iris they sit on.
        val glint = 1.8 * median(irisLum) + 12.0
        for (y in y0 until y1 + 1)
            for (x in x0 until x1 + 1) {
                val i = (y - y0) * w + (x - x0)
                if (!seen[i]) continue
                val p = (y * v.width + x) * channels
                for (k in 0 until IRIS_RINGS) {
                    val lo = k * IRIS_REACH / IRIS_RINGS
                    val hi = (k + 1) * IRIS_REACH / IRIS_RINGS
                    if (rho[i] >= lo && rho[i] < hi && !(lum[i] > glint && rho[i] < 1.0))
                        for (c in 0 until 3) ringPx[k][c].add((pixels[p + c].toInt() and 0xFF).toDouble())
                }
                if (rho[i] >= 1.15 && rho[i] < 2.3)
                    for (c in 0 until 3) white[c].add((pixels[p + c].toInt() and 0xFF).toDouble())
            }
    }
    out.radius = radiusSum / 2.0 / across
    val profile = Array(IRIS_RINGS) { DoubleArray(3) }
    val have = IntArray(IRIS_RINGS)
    var haveCount = 0
    for (k in 0 until IRIS_RINGS)
        if (ringPx[k][0].size >= 6) {
            for (c in 0 until 3) profile[k][c] = median(ringPx[k][c])
            have[haveCount++] = k
        }
    if (haveCount < IRIS_RINGS / 2) return out                     // too little of the eyes shows in the photo
    for (k in 0 until IRIS_RINGS) {                                // a ring nothing was read from takes its nearest neighbour's colour
        if (ringPx[k][0].size >= 6) continue
        var from = have[0]
        for (j in 0 until haveCount)
            if (abs(have[j] - k) < abs(from - k)) from = have[j]
        for (c in 0 until 3) profile[k][c] = profile[from][c]
    }
    val smooth = Array(IRIS_RINGS) { DoubleArray(3) }
    for (k in 0 until IRIS_RINGS)
        for (c in 0 until 3)
            smooth[k][c] = if (k == 0 || k == IRIS_RINGS - 1) profile[k][c] else 0.25 * profile[k - 1][c] + 0.5 * profile[k][c] + 0.25 * profile[k + 1][c]
    if (white[0].size >= 30 && skinLum.size >= 30) {
        // The brighter part of what lies beside the iris (not lashes, not the lids' shadow), and the least coloured of that (not skin).
        val count = white[0].size
        val w0 = white[0].values
        val w1 = white[1].values
        val w2 = white[2].values
        val lum = AvatarNumbers()
        for (i in 0 until count) lum.add((w0[i] + w1[i] + w2[i]) / 3.0)
        val dimmest = percentile(lum, 60.0)
        val bright = Array(3) { AvatarNumbers() }
        val chroma = AvatarNumbers()
        for (i in 0 until count) {
            if (lum.values[i] < dimmest) continue
            val hi = larger(larger(w0[i], w1[i]), w2[i])
            val lo = smaller(smaller(w0[i], w1[i]), w2[i])
            chroma.add((hi - lo) / larger(hi, 1.0))
            bright[0].add(w0[i]); bright[1].add(w1[i]); bright[2].add(w2[i])
        }
        val ceiling = percentile(chroma, 40.0)
        val keep = Array(3) { AvatarNumbers() }
        for (i in 0 until chroma.size)
            if (chroma.values[i] <= ceiling)
                for (c in 0 until 3) keep[c].add(bright[c].values[i])
        val s = DoubleArray(3)
        var mean = 0.0
        for (c in 0 until 3) {
            s[c] = median(keep[c])
            mean += s[c] / 3.0
        }
        for (c in 0 until 3) s[c] = 0.5 * s[c] + 0.5 * mean      // half of its colour is the light's and the lids'
        val around = median(skinLum)
        val level = smaller(larger(mean, 1.2 * around), 1.6 * around)
        for (c in 0 until 3) out.sclera[c] = smaller(larger(s[c] * level / larger(mean, 1.0), 0.0), 255.0)
    }
    // The round picture: the rings' colours, faint fibres, a pupil that is always dark, the white beyond the edge.
    val rgba = ByteArray(IRIS_SIDE * IRIS_SIDE * 4)
    java.util.Arrays.fill(rgba, 255.toByte())
    for (r in 0 until IRIS_SIDE)
        for (c in 0 until IRIS_SIDE) {
            val x = ((c + 0.5) / IRIS_SIDE * 2 - 1) * IRIS_REACH
            val y = ((r + 0.5) / IRIS_SIDE * 2 - 1) * IRIS_REACH
            val rho = hypot(x, y)
            val phi = atan2(y, x)
            val at = smaller(larger(rho / IRIS_REACH * IRIS_RINGS - 0.5, 0.0), IRIS_RINGS - 1.0)
            val lo = min(at.toInt(), IRIS_RINGS - 2)
            val f = at - lo
            val fibres = 1 + (0.06 * sin(19 * phi + 4 * rho) + 0.04 * sin(43 * phi - 7 * rho)) * smoothstep(0.3, 0.45, rho) * (1 - smoothstep(0.85, 1.0, rho))
            val pupil = 1 - smoothstep(0.24, 0.36, rho)
            val beyond = smoothstep(1.1, 1.25, rho)
            for (k in 0 until 3) {
                var col = (smooth[lo][k] * (1 - f) + smooth[lo + 1][k] * f) * fibres * (1 - 0.8 * pupil)
                col = col * (1 - beyond) + out.sclera[k] * beyond
                rgba[(r * IRIS_SIDE + c) * 4 + k] = smaller(larger(Math.rint(col), 0.0), 255.0).toInt().toByte()
            }
        }
    out.rgba = rgba
    out.picture = true
    return out
}

object AvatarFiles {
    /** The person's eye colour (0..255), from the iris ring in the most frontal photo. Twin of avc_iris_color. */
    fun irisColor(views: List<TextureView>): FloatArray {
        val rgb = floatArrayOf(90.0f, 65.0f, 45.0f)         // a plain brown when the photo gives too little
        if (views.isEmpty()) return rgb
        val v = mostFrontal(views)
        if (v.landmarks.isEmpty() || v.pixels.isEmpty()) return rgb
        val lm = v.landmarks
        val pixels = v.pixels
        val px = Array(3) { AvatarNumbers() }
        for (e in 0 until 2) {
            val cx = lm[2 * IRIS_CENTRES[e]].toDouble()
            val cy = lm[2 * IRIS_CENTRES[e] + 1].toDouble()
            var radius = 0.0
            for (i in IRIS_OUTLINES[e]) radius += hypot(lm[2 * i] - cx, lm[2 * i + 1] - cy) / 4.0
            val r = ceil(radius).toInt()
            val x0 = cx.toInt()
            val y0 = cy.toInt()
            for (y in max(y0 - r, 0) until min(y0 + r, v.height - 1) + 1)
                for (x in max(x0 - r, 0) until min(x0 + r, v.width - 1) + 1) {
                    val d = hypot(x - cx, y - cy) / larger(radius, 1.0)
                    if (!(d > 0.45 && d < 0.85)) continue
                    val p = (y * v.width + x) * v.channels
                    for (c in 0 until 3) px[c].add((pixels[p + c].toInt() and 0xFF).toDouble())
                }
        }
        if (px[0].size < 20) return rgb
        val lum = AvatarNumbers()
        for (i in 0 until px[0].size) lum.add((px[0].values[i] + px[1].values[i] + px[2].values[i]) / 3.0)
        val lo = percentile(lum, 20.0)                      // drop lashes and highlights
        val hi = percentile(lum, 85.0)
        val keep = Array(3) { AvatarNumbers() }
        for (i in 0 until lum.size)
            if (lum.values[i] > lo && lum.values[i] < hi)
                for (c in 0 until 3) keep[c].add(px[c].values[i])
        if (keep[0].size == 0) return rgb
        for (c in 0 until 3) rgb[c] = median(keep[c]).toFloat()
        return rgb
    }

    /**
     * The person's own eyes, added to an avatar that write() has written to outDir (port of avatarproto/texture.py
     * eye_picture): the iris as a round picture and the colour of the white of the eye, both read from the most
     * frontal photo, and how large the iris is. Writes outDir/iris.rgba and the lines
     * "iris iris.rgba <side> <radius in metres>" and "sclera r g b" (0..1) at the end of outDir/avatar.job; the
     * renderer paints an iris from the iris part's colour when the iris line is missing (too little of the eyes
     * showed in the photo). `points` is the fitted head. Returns whether the photo gave a picture.
     * Twin of avc_add_eyes.
     */
    fun addEyes(template: HeadTemplate, points: FloatArray, views: List<TextureView>, outDir: String): Boolean {
        if (template.eyeVertices[0].isEmpty() || template.eyeVertices[1].isEmpty()) throw CoreException("the template pack has no drawing data (re-export it)")
        val eyes = readEyes(views)
        // The photo gives the iris' size next to the distance between the eyes; the fitted head gives that distance in metres.
        val centre = Array(2) { DoubleArray(3) }
        for (e in 0 until 2) {
            val group = template.eyeVertices[e]
            for (v in group)
                for (d in 0 until 3) centre[e][d] += points[3 * v + d] / group.size.toDouble()
        }
        val apart = sqrt((centre[0][0] - centre[1][0]) * (centre[0][0] - centre[1][0]) + (centre[0][1] - centre[1][1]) * (centre[0][1] - centre[1][1]) +
            (centre[0][2] - centre[1][2]) * (centre[0][2] - centre[1][2]))
        val lines = StringBuilder()
        if (eyes.picture) {
            writeFile("$outDir/iris.rgba", eyes.rgba)
            lines.append("iris iris.rgba ").append(IRIS_SIDE).append(" ").append(general(eyes.radius * apart)).append("\n")
        }
        lines.append("sclera ").append(general(eyes.sclera[0] / 255.0)).append(" ").append(general(eyes.sclera[1] / 255.0)).append(" ")
            .append(general(eyes.sclera[2] / 255.0)).append("\n")
        val file = try {
            FileOutputStream(File("$outDir/avatar.job"), true)
        } catch (e: IOException) {
            throw CoreException("no avatar.job in $outDir (write the avatar first)")
        }
        try {
            file.use { it.write(lines.toString().toByteArray(Charsets.UTF_8)) }
        } catch (e: IOException) {
            throw CoreException("short write: $outDir/avatar.job")
        }
        return eyes.picture
    }

    /**
     * textureRgb: size x size x 3, as Texture.bake returns it (an empty array: no texture, the skin is drawn in
     * the skin tone). skinTone and irisRgb: 0..255. Twin of avc_write_avatar.
     */
    fun write(
        template: HeadTemplate, points: FloatArray, textureRgb: ByteArray, textureSize: Int, skinTone: FloatArray, irisRgb: FloatArray,
        staticDir: String, outDir: String,
    ) {
        if (template.renderSrcV.isEmpty() || template.eyeVertices[0].isEmpty()) throw CoreException("the template pack has no drawing data (re-export it)")
        val N = template.N
        val tris = template.tris
        val textured = textureRgb.isNotEmpty()

        // Smooth vertex normals of the fitted head.
        val vn = DoubleArray(N * 3)
        var t = 0
        while (t < tris.size) {
            val a = 3 * tris[t]
            val b = 3 * tris[t + 1]
            val c = 3 * tris[t + 2]
            val u0 = points[b].toDouble() - points[a]; val u1 = points[b + 1].toDouble() - points[a + 1]; val u2 = points[b + 2].toDouble() - points[a + 2]
            val v0 = points[c].toDouble() - points[a]; val v1 = points[c + 1].toDouble() - points[a + 1]; val v2 = points[c + 2].toDouble() - points[a + 2]
            val f0 = u1 * v2 - u2 * v1
            val f1 = u2 * v0 - u0 * v2
            val f2 = u0 * v1 - u1 * v0
            for (k in 0 until 3) {
                val at = 3 * tris[t + k]
                vn[at] += f0; vn[at + 1] += f1; vn[at + 2] += f2
            }
            t += 3
        }
        // Template axes (X right, Y back, Z up) -> renderer axes (X right, Y up, Z towards the viewer).
        val M = template.renderSrcV.size
        val pos = FloatArray(M * 3)
        val nrm = FloatArray(M * 3)
        for (i in 0 until M) {
            val v = template.renderSrcV[i]
            val n0 = vn[3 * v]
            val n1 = vn[3 * v + 1]
            val n2 = vn[3 * v + 2]
            val len = larger(sqrt(n0 * n0 + n1 * n1 + n2 * n2), 1e-12)
            pos[3 * i] = points[3 * v]; pos[3 * i + 1] = points[3 * v + 2]; pos[3 * i + 2] = -points[3 * v + 1]
            nrm[3 * i] = (n0 / len).toFloat(); nrm[3 * i + 1] = (n2 / len).toFloat(); nrm[3 * i + 2] = (-n1 / len).toFloat()
        }
        writeFile("$outDir/positions.f32", floatBytes(pos))
        writeFile("$outDir/normals.f32", floatBytes(nrm))

        if (textured && textureSize > 0) {
            val px = textureSize * textureSize
            val rgba = ByteArray(px * 4)
            for (i in 0 until px) {
                rgba[4 * i] = textureRgb[3 * i]; rgba[4 * i + 1] = textureRgb[3 * i + 1]; rgba[4 * i + 2] = textureRgb[3 * i + 2]
                rgba[4 * i + 3] = 255.toByte()
            }
            writeFile("$outDir/M_Face.rgba", rgba)
        }

        // Where the camera looks: between the eyes, a little below them (scene.head_center).
        val lo = doubleArrayOf(1e9, 1e9, 1e9)
        val hi = doubleArrayOf(-1e9, -1e9, -1e9)
        val eyes = DoubleArray(3)
        for (v in template.skin)
            for (d in 0 until 3) {
                lo[d] = smaller(lo[d], points[3 * v + d].toDouble())
                hi[d] = larger(hi[d], points[3 * v + d].toDouble())
            }
        for (group in template.eyeVertices) {
            val c = DoubleArray(3)
            for (v in group)
                for (d in 0 until 3) c[d] += points[3 * v + d] / group.size.toDouble()
            for (d in 0 until 3) eyes[d] += c[d] / 2.0
        }
        val centre = doubleArrayOf(eyes[0], (lo[1] + hi[1]) / 2, eyes[2] - 0.03)

        val mesh: String
        val parts: String
        try {
            mesh = String(File("$staticDir/mesh.txt").readBytes(), Charsets.UTF_8)
            parts = String(File("$staticDir/parts.txt").readBytes(), Charsets.UTF_8)
        } catch (e: IOException) {
            throw CoreException("drawing data not found in $staticDir")
        }
        val job = StringBuilder()
        job.append("dir ").append(outDir).append("\n").append("static ").append(staticDir).append("\n").append("mesh ").append(mesh.substringBefore('\n')).append("\n")
        // The renderer's camera line lowers the look-at point by 12 mm (filament_scene.render).
        job.append("target ").append(general(centre[0])).append(" ").append(general(centre[2] - 0.012)).append(" ").append(general(-centre[1])).append("\n")
        val color = FloatArray(3)
        for (line in parts.split('\n')) {
            val words = line.split(' ', '\t', '\r', '\u000B', '\u000C').filter { it.isNotEmpty() }
            if (words.size < 9) continue
            val name = words[0]
            val material = words[1]
            val offset = words[2].toULongOrNull() ?: continue
            val count = words[3].toULongOrNull() ?: continue
            color[0] = words[4].toFloatOrNull() ?: continue
            color[1] = words[5].toFloatOrNull() ?: continue
            color[2] = words[6].toFloatOrNull() ?: continue
            val roughness = words[7].toFloatOrNull() ?: continue
            val kind = words[8]
            var texture = "-"
            var tw = 0
            var th = 0
            if (kind == "texture" && textured) {
                texture = "$outDir/M_Face.rgba"
                tw = textureSize
                th = textureSize
            } else if (kind == "tone" || kind == "texture") {
                for (c in 0 until 3) color[c] = skinTone[c] / 255.0f
            } else if (kind == "iris") {
                for (c in 0 until 3) color[c] = irisRgb[c] / 255.0f
            }
            job.append("part ").append(name).append(" ").append(material).append(" ").append(offset.toString()).append(" ").append(count.toString()).append(" ")
                .append(general(color[0].toDouble())).append(" ").append(general(color[1].toDouble())).append(" ").append(general(color[2].toDouble())).append(" ")
                .append(general(roughness.toDouble())).append(" ").append(texture).append(" ").append(tw).append(" ").append(th).append("\n")
        }
        writeFile("$outDir/avatar.job", job.toString().toByteArray(Charsets.UTF_8))
    }
}
