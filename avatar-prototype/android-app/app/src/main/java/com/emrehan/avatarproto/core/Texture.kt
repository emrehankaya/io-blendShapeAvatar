// Bakes the photos into the template's skin texture.
// Kotlin twin of core/src/texture.cpp (itself a port of avatarproto/texture.py: bake_texture, remove_shading,
// without_eyeballs); core/include/avatar_core_texture.h describes every field and option.
//
// For every texel of the skin's UV map the 3D point on the fitted head is known. That point is
// projected into each photo; a photo contributes where the point is visible, faces the camera
// and shows facial skin. The photos' smooth lighting is divided out, their exposures are
// matched, and texels no photo sees well fall back to the person's average skin tone.
//
// The arithmetic is the C++ file's, step for step and with its number types (Float where it has float,
// Double where it has double), so the two agree to rounding. The long function of the C++ is cut into
// one function per step here: the JVM does not compile a very long method, and the hot loops must be compiled.
package com.emrehan.avatarproto.core

import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.sqrt

/** One photo for the texture (avc_texture_view). */
class TextureView(
    val width: Int, val height: Int,                                // photo size, pixels
    val fx: Double, val fy: Double, val cx: Double, val cy: Double, // photo intrinsics
    val R: DoubleArray,                                             // 9, row-major: x_camera = R * X + t (FitResult.rotations)
    val t: DoubleArray,                                             // 3
    val pixels: ByteArray,                                          // height x width x channels, red green blue first
    val channels: Int,                                              // 3 or 4
    val landmarks: FloatArray,                                      // LANDMARK_COUNT x 2, photo pixels (used to paint over the eye openings)
) {
    var skinMask: FloatArray? = null    // mh x mw, 0..1: how surely a pixel is facial skin; may be absent
    var mw = 0                          // the mask may be smaller than the photo; it is stretched over it
    var mh = 0
    var hairMask: FloatArray? = null    // hh x hw, 0..1: how surely a pixel is hair of the head (not a beard, not brows); may be absent.
    var hw = 0                          // Nothing is taken from a photo on that hair or close beside it.
    var hh = 0
}

/** The defaults are avc_default_texture_options. */
class TextureOptions(
    var size: Int = 2048,           // texture is size x size
    var delight: Boolean = true,    // divide out the photos' smooth lighting
    var reach: Double = 0.024,      // how far from a face landmark, in metres, a texel may still be taken from the photos (fading out
                                    // over the last centimetre). Beyond it the skin is the person's median tone. A capture that also
                                    // sees the face from further to the sides can use more (0.05, with belowChin: the outside of the
                                    // jaw back to the ear; from about 0.065 on the ears come too, smeared); its skin masks should then
                                    // count the neck as skin too.
    var belowChin: Double = -1.0,   // with a reach beyond the face itself: how far under the chin (the lowest point of the face
                                    // outline, metres along the head's up axis) the photos are still used, fading out over the
                                    // centimetre above that. What lies straight under the chin no photo sees, so the front of the
                                    // neck would come as a strip of its own under an empty band, with the collar on it.
                                    // Negative: no such limit.
    var detailSigma: Double = 0.0,  // 0: a texel is the weighted mean of the photos that see it. The photos never lie on the head
                                    // to the hair's width, so with more than three of them that mean smears a beard. Above 0 the
                                    // photos are blended in two bands: what is left of each after a blur of this many texels (8) is
                                    // blended as before, the fine detail above it is taken almost wholly from the photo that sees
                                    // the texel best.
    var detailPower: Double = 8.0,  // the fine detail's weights are the blend weights to this power
)

/** What a bake gives (avc_texture). */
class BakedTexture(
    val size: Int,
    val rgb: ByteArray,         // size x size x 3, row 0 = top of the texture image (v = 1)
    val coverage: Float,        // share of the skin's texels taken from the photos
    val seconds: Double,
    val skinTone: FloatArray,   // the person's median skin colour, 0..255
)

// How far from the hair of the head nothing is taken from a photo, as a share of the face's height in the photo
// (about 9 mm). With 0.07 and 0.09 the last thin strand on one forehead faded further, and the outer half of a
// brow that lay under a fringe went with it.
private const val HAIR_REACH = 0.05

// std::min and std::max as C++ has them (they differ from Kotlin's for NaN and for -0.0 against 0.0).
// Inline, so that every place they are used is compiled for the values that pass there.
@Suppress("NOTHING_TO_INLINE") private inline fun smaller(a: Double, b: Double): Double = if (b < a) b else a
@Suppress("NOTHING_TO_INLINE") private inline fun larger(a: Double, b: Double): Double = if (a < b) b else a
@Suppress("NOTHING_TO_INLINE") private inline fun smaller(a: Float, b: Float): Float = if (b < a) b else a
@Suppress("NOTHING_TO_INLINE") private inline fun larger(a: Float, b: Float): Float = if (a < b) b else a

private fun interface TextureRangeBody {
    fun run(begin: Int, end: Int)
}

// Runs fn(begin, end) over [0, n) on all cores.
private fun parallelFor(n: Int, fn: TextureRangeBody) {
    val workers = max(1, min(Runtime.getRuntime().availableProcessors(), 8))
    if (n < 64 || workers == 1) {
        fn.run(0, n)
        return
    }
    val pool = ArrayList<Thread>()
    val failed = arrayOfNulls<Throwable>(1)
    val chunk = (n + workers - 1) / workers
    var b = 0
    while (b < n) {
        val begin = b
        val end = min(n, b + chunk)
        val thread = Thread {
            try {
                fn.run(begin, end)
            } catch (problem: Throwable) {
                synchronized(failed) { failed[0] = problem }
            }
        }
        thread.start()
        pool.add(thread)
        b += chunk
    }
    for (thread in pool) thread.join()
    synchronized(failed) { failed[0]?.let { throw it } }
}

private fun mirror(index: Int, size: Int): Int {            // BORDER_REFLECT_101
    var i = index
    while (i < 0 || i >= size) i = if (i < 0) -i else 2 * (size - 1) - i
    return i
}

// The blur along the rows y0..y1 of img, into tmp.
private fun blurRows(img: FloatArray, tmp: FloatArray, w: Int, channels: Int, k: FloatArray, n: Int, r: Int, y0: Int, y1: Int) {
    val idx = IntArray(w + 2 * r)
    for (x in -r until w + r) idx[x + r] = mirror(x, w) * channels
    for (y in y0 until y1) {
        val row = y * w * channels
        for (x in 0 until w)
            for (c in 0 until channels) {
                var s = 0.0f
                val at = row + c
                for (i in 0 until n) s += k[i] * img[at + idx[x + i]]
                tmp[row + x * channels + c] = s
            }
    }
}

// The blur down the columns of tmp, rows y0..y1, into img.
private fun blurColumns(tmp: FloatArray, img: FloatArray, w: Int, h: Int, channels: Int, k: FloatArray, n: Int, r: Int, y0: Int, y1: Int) {
    val length = w * channels
    val acc = FloatArray(length)
    for (y in y0 until y1) {
        java.util.Arrays.fill(acc, 0.0f)
        for (i in 0 until n) {
            val row = mirror(y + i - r, h) * length
            val ki = k[i]
            for (j in 0 until length) acc[j] += ki * tmp[row + j]
        }
        System.arraycopy(acc, 0, img, y * length, length)
    }
}

// cv2.GaussianBlur(img, (0, 0), sigma) for float images: kernel of 8 sigma + 1 taps, mirrored borders.
private fun gaussianBlur(img: FloatArray, w: Int, h: Int, channels: Int, sigma: Double) {
    val n = Math.round(sigma * 8 + 1).toInt() or 1
    val r = n / 2
    val k = FloatArray(n)
    var sum = 0.0
    for (i in 0 until n) {
        k[i] = exp(-((i - r) * (i - r)).toDouble() / (2 * sigma * sigma)).toFloat()
        sum += k[i]
    }
    for (i in 0 until n) k[i] = (k[i] / sum).toFloat()
    val tmp = FloatArray(img.size)
    parallelFor(h) { y0, y1 -> blurRows(img, tmp, w, channels, k, n, r, y0, y1) }
    parallelFor(h) { y0, y1 -> blurColumns(tmp, img, w, h, channels, k, n, r, y0, y1) }
}

// Spreads valid pixels into invalid ones (normalised blur); valid pixels keep their value.
private fun fillInvalid(img: FloatArray, valid: BooleanArray, size: Int, sigma: Double) {
    val px = size * size
    val num = FloatArray(px * 3)
    val den = FloatArray(px)
    for (i in 0 until px) {
        den[i] = if (valid[i]) 1.0f else 0.0f
        for (c in 0 until 3) num[3 * i + c] = if (valid[i]) img[3 * i + c] else 0.0f
    }
    gaussianBlur(num, size, size, 3, sigma)
    gaussianBlur(den, size, size, 1, sigma)
    for (i in 0 until px)
        if (!valid[i])
            for (c in 0 until 3) img[3 * i + c] = num[3 * i + c] / larger(den[i], 1e-6f)
}

// Puts the value that sorting would bring to place m there, the smaller ones before it (std::nth_element).
private fun nthElement(v: DoubleArray, count: Int, m: Int) {
    var lo = 0
    var hi = count - 1
    while (lo < hi) {
        val pivot = v[(lo + hi) ushr 1]
        var i = lo
        var j = hi
        while (i <= j) {
            while (v[i] < pivot) i++
            while (v[j] > pivot) j--
            if (i <= j) {
                val swap = v[i]
                v[i] = v[j]
                v[j] = swap
                i++
                j--
            }
        }
        if (m <= j) hi = j else if (m >= i) lo = i else return
    }
}

// The median of the first `count` values of v, which it reorders.
private fun medianOf(v: DoubleArray, count: Int): Double {
    if (count == 0) return 0.0
    val m = count / 2
    nthElement(v, count, m)
    val hi = v[m]
    if (count % 2 != 0) return hi
    var below = v[0]
    for (i in 1 until m) if (below < v[i]) below = v[i]
    return 0.5 * (hi + below)
}

// Same sampling as texture._sample: pixel centres at +0.5, coordinates clamped to the image.
private fun sampleRgb(img: ByteArray, w: Int, h: Int, u: Double, v: Double, out: FloatArray, at: Int) {
    val x = smaller(larger(u - 0.5, 0.0), w - 1.001)
    val y = smaller(larger(v - 0.5, 0.0), h - 1.001)
    val x0 = x.toInt()
    val y0 = y.toInt()
    val fx = (x - x0).toFloat()
    val fy = (y - y0).toFloat()
    val p00 = (y0 * w + x0) * 3
    val p10 = p00 + w * 3
    for (c in 0 until 3) {
        val top = (img[p00 + c].toInt() and 0xFF) * (1 - fx) + (img[p00 + 3 + c].toInt() and 0xFF) * fx
        val bottom = (img[p10 + c].toInt() and 0xFF) * (1 - fx) + (img[p10 + 3 + c].toInt() and 0xFF) * fx
        out[at + c] = top * (1 - fy) + bottom * fy
    }
}

private fun sampleMask(img: FloatArray, w: Int, h: Int, u: Double, v: Double): Float {
    val x = smaller(larger(u - 0.5, 0.0), w - 1.001)
    val y = smaller(larger(v - 0.5, 0.0), h - 1.001)
    val x0 = x.toInt()
    val y0 = y.toInt()
    val fx = (x - x0).toFloat()
    val fy = (y - y0).toFloat()
    val p0 = y0 * w + x0
    val p1 = p0 + w
    return (img[p0] * (1 - fx) + img[p0 + 1] * fx) * (1 - fy) + (img[p1] * (1 - fx) + img[p1 + 1] * fx) * fy
}

private fun hairAlongRows(hair: FloatArray, rows: FloatArray, w: Int, rx: Int, r0: Int, r1: Int) {
    for (r in r0 until r1)
        for (c in 0 until w) {
            var most = hair[r * w + c]
            val end = min(c + rx, w - 1) + 1
            for (k in max(c - rx, 0) until end) most = larger(most, hair[r * w + k])
            rows[r * w + c] = most
        }
}

private fun hairDownColumns(rows: FloatArray, out: FloatArray, w: Int, h: Int, ry: Int, r0: Int, r1: Int) {
    for (r in r0 until r1)
        for (c in 0 until w) {
            var most = rows[r * w + c]
            val end = min(r + ry, h - 1) + 1
            for (k in max(r - ry, 0) until end) most = larger(most, rows[k * w + c])
            val t = smaller(larger((most - 0.1f) / 0.4f, 0.0f), 1.0f)
            out[r * w + c] = 1 - t * t * (3 - 2 * t)
        }
}

// How far a photo can be trusted beside the hair of the head: 0 on the hair and within rx, ry mask pixels of it,
// 1 away from it. `hair` is the segmentation model's hair class, which marks the hair of the head and neither a
// beard nor the brows. The facial-skin mask alone let hair into the skin: it is soft and a little wide where hair
// lies over the face, and a strand's small weight still wins where no photo has a larger one. (Drawing the skin
// mask itself in removed the hair, and the edge of every beard with it.) The greatest value in that box, then 1
// where that is at most 0.1 and 0 from 0.5. Same as texture.clear_of_hair.
private fun clearOfHair(hair: FloatArray, w: Int, h: Int, rx: Int, ry: Int): FloatArray {
    val rows = FloatArray(w * h)
    val out = FloatArray(w * h)
    parallelFor(h) { r0, r1 -> hairAlongRows(hair, rows, w, rx, r0, r1) }
    parallelFor(h) { r0, r1 -> hairDownColumns(rows, out, w, h, ry, r0, r1) }
    return out
}

// ---------------------------------------------------------------- eye openings

// MediaPipe landmark rings around each eye opening.
private val EYE_RINGS = arrayOf(
    intArrayOf(263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466),
    intArrayOf(33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246),
)

private fun nearestAlongRows(zbuf: FloatArray, rows: FloatArray, w: Int, radius: Int, r0: Int, r1: Int) {
    for (r in r0 until r1)
        for (c in 0 until w) {
            var best = zbuf[r * w + c]
            val end = min(c + radius, w - 1) + 1
            for (x in max(c - radius, 0) until end) best = smaller(best, zbuf[r * w + x])
            rows[r * w + c] = best
        }
}

private fun nearestDownColumns(rows: FloatArray, nearest: FloatArray, w: Int, h: Int, radius: Int, r0: Int, r1: Int) {
    for (r in r0 until r1)
        for (c in 0 until w) {
            var best = rows[r * w + c]
            val end = min(r + radius, h - 1) + 1
            for (y in max(r - radius, 0) until end) best = smaller(best, rows[y * w + c])
            nearest[r * w + c] = best
        }
}

// How far a photo can be trusted next to something that hides the surface behind it (texture.occlusion_falloff):
// 1 where no pixel within `radius` has a surface at least `step` metres nearer, falling to 0 where half the
// surroundings do. zbuf: nearest surface per pixel, a very large number where there is none.
private fun occlusionFalloff(zbuf: FloatArray, w: Int, h: Int, radius: Int, step: Float = 0.008f): FloatArray {
    // Nearest surface within the square around each pixel: rows, then columns.
    val rows = FloatArray(zbuf.size)
    val nearest = FloatArray(zbuf.size)
    parallelFor(h) { r0, r1 -> nearestAlongRows(zbuf, rows, w, radius, r0, r1) }
    parallelFor(h) { r0, r1 -> nearestDownColumns(rows, nearest, w, h, radius, r0, r1) }
    // Marked pixels, summed so that the count in any rectangle is four look-ups.
    val total = IntArray((w + 1) * (h + 1))
    for (r in 0 until h) {
        var run = 0
        for (c in 0 until w) {
            run += if ((zbuf[r * w + c] - nearest[r * w + c]) > step) 1 else 0
            total[(r + 1) * (w + 1) + c + 1] = total[r * (w + 1) + c + 1] + run
        }
    }
    val out = FloatArray(zbuf.size)
    for (r in 0 until h) {
        val y0 = max(r - radius, 0)
        val y1 = min(r + radius + 1, h)
        for (c in 0 until w) {
            val x0 = max(c - radius, 0)
            val x1 = min(c + radius + 1, w)
            val marked = total[y1 * (w + 1) + x1].toDouble() - total[y0 * (w + 1) + x1] - total[y1 * (w + 1) + x0] + total[y0 * (w + 1) + x0]
            val share = marked / ((y1 - y0).toDouble() * (x1 - x0).toDouble())
            out[r * w + c] = smaller(larger(1.0 - 2.0 * share, 0.0), 1.0).toFloat()
        }
    }
    return out
}

private fun cross(ox: Long, oy: Long, ax: Long, ay: Long, bx: Long, by: Long): Long = (ax - ox) * (by - oy) - (ay - oy) * (bx - ox)

// The two eye openings, grown a little (more vertically: lids move that way).
private fun eyeOpeningMask(lm: FloatArray, w: Int, h: Int): BooleanArray {
    val mask = BooleanArray(w * h)
    for (ring in EYE_RINGS) {
        var cx = 0.0
        var cy = 0.0
        for (i in ring) {
            cx += lm[2 * i] / 16.0
            cy += lm[2 * i + 1] / 16.0
        }
        val px = LongArray(16)
        val py = LongArray(16)
        for (j in 0 until 16) {
            px[j] = (cx + (lm[2 * ring[j]] - cx) * 1.15).toLong()
            py[j] = (cy + (lm[2 * ring[j] + 1] - cy) * 1.6).toLong()
        }
        // Sorted by x, then y, and each point once.
        for (j in 1 until 16) {
            val x = px[j]
            val y = py[j]
            var at = j
            while (at > 0 && (px[at - 1] > x || (px[at - 1] == x && py[at - 1] > y))) {
                px[at] = px[at - 1]
                py[at] = py[at - 1]
                at--
            }
            px[at] = x
            py[at] = y
        }
        var count = 1
        for (j in 1 until 16)
            if (px[j] != px[count - 1] || py[j] != py[count - 1]) {
                px[count] = px[j]
                py[count] = py[j]
                count++
            }
        if (count < 3) continue
        val hx = LongArray(2 * count)                              // Andrew's monotone chain
        val hy = LongArray(2 * count)
        var k = 0
        for (i in 0 until count) {
            while (k >= 2 && cross(hx[k - 2], hy[k - 2], hx[k - 1], hy[k - 1], px[i], py[i]) <= 0) --k
            hx[k] = px[i]
            hy[k] = py[i]
            k++
        }
        val t = k + 1
        var i = count - 1
        while (i > 0) {
            while (k >= t && cross(hx[k - 2], hy[k - 2], hx[k - 1], hy[k - 1], px[i - 1], py[i - 1]) <= 0) --k
            hx[k] = px[i - 1]
            hy[k] = py[i - 1]
            k++
            --i
        }
        val corners = k - 1
        var x0 = hx[0]
        var x1 = x0
        var y0 = hy[0]
        var y1 = y0
        for (j in 0 until corners) {
            x0 = min(x0, hx[j]); x1 = max(x1, hx[j])
            y0 = min(y0, hy[j]); y1 = max(y1, hy[j])
        }
        x0 = max(x0, 0L); y0 = max(y0, 0L)
        x1 = min(x1, (w - 1).toLong()); y1 = min(y1, (h - 1).toLong())
        var y = y0
        while (y <= y1) {
            var x = x0
            while (x <= x1) {
                var pos = true                                     // inside = on the same side of every edge
                var neg = true
                for (j in 0 until corners) {
                    val n = (j + 1) % corners
                    val c = (hx[n] - hx[j]) * (y - hy[j]) - (hy[n] - hy[j]) * (x - hx[j])
                    pos = pos && c >= 0
                    neg = neg && c <= 0
                }
                if (pos || neg) mask[(y * w + x).toInt()] = true
                ++x
            }
            ++y
        }
    }
    return mask
}

// Paints the hole pixels of an RGB image from the pixels around it: grows inward one ring at a
// time, then smooths the filled area (texture.fill_from_surroundings).
private fun fillFromSurroundings(image: ByteArray, w: Int, h: Int, hole: BooleanArray, smoothPasses: Int = 12) {
    var ymin = h
    var ymax = -1
    var xmin = w
    var xmax = -1
    for (y in 0 until h)
        for (x in 0 until w)
            if (hole[y * w + x]) {
                ymin = min(ymin, y); ymax = max(ymax, y)
                xmin = min(xmin, x); xmax = max(xmax, x)
            }
    if (ymax < 0) return
    val y0 = max(ymin - 2, 0)
    val y1 = min(ymax + 3, h)
    val x0 = max(xmin - 2, 0)
    val x1 = min(xmax + 3, w)
    val cw = x1 - x0
    val ch = y1 - y0
    var img = FloatArray(cw * ch * 3)
    var next = FloatArray(cw * ch * 3)
    val todo = BooleanArray(cw * ch)
    val known = BooleanArray(cw * ch)
    for (y in 0 until ch)
        for (x in 0 until cw) {
            val i = y * cw + x
            val src = (y + y0) * w + (x + x0)
            for (c in 0 until 3) img[3 * i + c] = (image[3 * src + c].toInt() and 0xFF).toFloat()
            todo[i] = hole[src]
            known[i] = !hole[src]
        }
    val ring = BooleanArray(known.size)
    var progress = true
    while (progress) {
        progress = false
        java.util.Arrays.fill(ring, false)
        System.arraycopy(img, 0, next, 0, img.size)
        for (y in 0 until ch)
            for (x in 0 until cw) {
                val i = y * cw + x
                if (known[i]) continue
                var total0 = 0.0f
                var total1 = 0.0f
                var total2 = 0.0f
                var count = 0.0f
                for (dy in -1..1)
                    for (dx in -1..1) {
                        val yy = y + dy
                        val xx = x + dx
                        if ((dy == 0 && dx == 0) || yy < 0 || yy >= ch || xx < 0 || xx >= cw) continue
                        val j = yy * cw + xx
                        if (!known[j]) continue
                        count += 1
                        total0 += img[3 * j]
                        total1 += img[3 * j + 1]
                        total2 += img[3 * j + 2]
                    }
                if (count > 0) {
                    next[3 * i] = total0 / count
                    next[3 * i + 1] = total1 / count
                    next[3 * i + 2] = total2 / count
                    ring[i] = true
                    progress = true
                }
            }
        val swap = img
        img = next
        next = swap
        for (i in known.indices) known[i] = known[i] || ring[i]
    }
    for (pass in 0 until smoothPasses) {
        System.arraycopy(img, 0, next, 0, img.size)
        for (y in 0 until ch)
            for (x in 0 until cw) {
                val i = y * cw + x
                if (!todo[i]) continue
                var total0 = 0.0f
                var total1 = 0.0f
                var total2 = 0.0f
                var count = 0.0f
                for (dy in -1..1)
                    for (dx in -1..1) {
                        val yy = y + dy
                        val xx = x + dx
                        if (yy < 0 || yy >= ch || xx < 0 || xx >= cw) continue
                        val j = yy * cw + xx
                        count += 1
                        total0 += img[3 * j]
                        total1 += img[3 * j + 1]
                        total2 += img[3 * j + 2]
                    }
                next[3 * i] = total0 / count
                next[3 * i + 1] = total1 / count
                next[3 * i + 2] = total2 / count
            }
        val swap = img
        img = next
        next = swap
    }
    for (y in 0 until ch)
        for (x in 0 until cw) {
            val i = y * cw + x
            if (!todo[i]) continue
            for (c in 0 until 3)
                image[3 * ((y + y0) * w + (x + x0)) + c] =
                    smaller(larger(Math.rint(img[3 * i + c].toDouble()).toFloat(), 0.0f), 255.0f).toInt().toByte()
        }
}

// ---------------------------------------------------------------- lighting removal

// The nine basis values of a normal (x, y, z) are, in order (the C++ sh_basis):
//   1, x, y, z, x y, y z, 3 z z - 1, x z, x x - y y
// The C++ fills an array with them and loops over it; here they stay in local values, in the same order.

// The lighting the fit gives for the normal at n[at]: the basis values times their coefficients, summed in order.
private fun fittedShade(
    n: FloatArray, at: Int,
    c0: Double, c1: Double, c2: Double, c3: Double, c4: Double, c5: Double, c6: Double, c7: Double, c8: Double,
): Double {
    val x = n[at].toDouble()
    val y = n[at + 1].toDouble()
    val z = n[at + 2].toDouble()
    var s = 0.0
    s += 1.0 * c0
    s += x * c1
    s += y * c2
    s += z * c3
    s += (x * y) * c4
    s += (y * z) * c5
    s += (3 * z * z - 1) * c6
    s += (x * z) * c7
    s += (x * x - y * y) * c8
    return s
}

private fun solve9(A: DoubleArray, b: DoubleArray): Boolean {            // Gaussian elimination with partial pivoting
    for (i in 0 until 9) {
        var p = i
        for (r in i + 1 until 9)
            if (abs(A[r * 9 + i]) > abs(A[p * 9 + i])) p = r
        if (abs(A[p * 9 + i]) < 1e-14) return false
        if (p != i) {
            for (c in 0 until 9) {
                val swap = A[i * 9 + c]
                A[i * 9 + c] = A[p * 9 + c]
                A[p * 9 + c] = swap
            }
            val swap = b[i]
            b[i] = b[p]
            b[p] = swap
        }
        for (r in i + 1 until 9) {
            val f = A[r * 9 + i] / A[i * 9 + i]
            for (c in i until 9) A[r * 9 + c] -= f * A[i * 9 + c]
            b[r] -= f * b[i]
        }
    }
    for (i in 8 downTo 0) {
        for (c in i + 1 until 9) b[i] -= A[i * 9 + c] * b[c]
        b[i] /= A[i * 9 + i]
    }
    return true
}

// One row of the lighting fit's normal equations: b[r] += wy lum, A[r][c] += wy Y[c], where wy = w Y[r].
private fun shadingRow(
    A: DoubleArray, b: DoubleArray, r: Int, wy: Double, lum: Double,
    y0: Double, y1: Double, y2: Double, y3: Double, y4: Double, y5: Double, y6: Double, y7: Double, y8: Double,
) {
    val row = 9 * r
    b[r] += wy * lum
    A[row] += wy * y0
    A[row + 1] += wy * y1
    A[row + 2] += wy * y2
    A[row + 3] += wy * y3
    A[row + 4] += wy * y4
    A[row + 5] += wy * y5
    A[row + 6] += wy * y6
    A[row + 7] += wy * y7
    A[row + 8] += wy * y8
}

// The normal equations of the lighting fit: A += w Y Y', b += w Y lum over the chosen samples. (The C++ has this
// as two loops over the nine basis values; here they are written out, so that the values stay in registers.)
private fun shadingEquations(normals: FloatArray, sel: IntArray, w: DoubleArray, lum: DoubleArray, A: DoubleArray, b: DoubleArray) {
    for (k in sel.indices) {
        val at = 3 * sel[k]
        val x = normals[at].toDouble()
        val y = normals[at + 1].toDouble()
        val z = normals[at + 2].toDouble()
        val y0 = 1.0; val y1 = x; val y2 = y; val y3 = z; val y4 = x * y; val y5 = y * z; val y6 = 3 * z * z - 1; val y7 = x * z; val y8 = x * x - y * y
        val wk = w[k]
        val lk = lum[k]
        shadingRow(A, b, 0, wk * y0, lk, y0, y1, y2, y3, y4, y5, y6, y7, y8)
        shadingRow(A, b, 1, wk * y1, lk, y0, y1, y2, y3, y4, y5, y6, y7, y8)
        shadingRow(A, b, 2, wk * y2, lk, y0, y1, y2, y3, y4, y5, y6, y7, y8)
        shadingRow(A, b, 3, wk * y3, lk, y0, y1, y2, y3, y4, y5, y6, y7, y8)
        shadingRow(A, b, 4, wk * y4, lk, y0, y1, y2, y3, y4, y5, y6, y7, y8)
        shadingRow(A, b, 5, wk * y5, lk, y0, y1, y2, y3, y4, y5, y6, y7, y8)
        shadingRow(A, b, 6, wk * y6, lk, y0, y1, y2, y3, y4, y5, y6, y7, y8)
        shadingRow(A, b, 7, wk * y7, lk, y0, y1, y2, y3, y4, y5, y6, y7, y8)
        shadingRow(A, b, 8, wk * y8, lk, y0, y1, y2, y3, y4, y5, y6, y7, y8)
    }
}

// Takes the smooth lighting out of one photo's skin samples: brightness is fitted as a
// second-order spherical-harmonic function of the surface normal and divided out.
private fun removeShading(color: FloatArray, normals: FloatArray, weight: FloatArray, strength: Double = 0.75) {
    val n = weight.size
    var chosen = 0
    for (i in 0 until n) if (weight[i] > 0.15f) chosen++
    if (chosen < 2000) return
    val sel = IntArray(chosen)
    chosen = 0
    for (i in 0 until n) if (weight[i] > 0.15f) sel[chosen++] = i
    val lum = DoubleArray(chosen)
    val w = DoubleArray(chosen)
    val resid = DoubleArray(chosen)
    for (k in 0 until chosen) {
        val i = sel[k]
        lum[k] = (color[3 * i].toDouble() + color[3 * i + 1] + color[3 * i + 2]) / 3.0
        w[k] = weight[i].toDouble()
    }
    val coeff = DoubleArray(9)
    val mag = DoubleArray(chosen)
    for (it in 0 until 4) {
        val A = DoubleArray(81)
        val b = DoubleArray(9)
        shadingEquations(normals, sel, w, lum, A, b)
        if (!solve9(A, b)) return
        System.arraycopy(b, 0, coeff, 0, 9)
        val c0 = b[0]; val c1 = b[1]; val c2 = b[2]; val c3 = b[3]; val c4 = b[4]; val c5 = b[5]; val c6 = b[6]; val c7 = b[7]; val c8 = b[8]
        for (k in 0 until chosen) resid[k] = lum[k] - fittedShade(normals, 3 * sel[k], c0, c1, c2, c3, c4, c5, c6, c7, c8)
        for (k in 0 until chosen) mag[k] = abs(resid[k])
        val scale = 1.4826 * medianOf(mag, chosen) + 1e-6
        for (k in 0 until chosen) w[k] = weight[sel[k]] / (1.0 + (resid[k] / (2.0 * scale)) * (resid[k] / (2.0 * scale)))
    }
    val shade = DoubleArray(n)
    val typical = DoubleArray(chosen)
    val c0 = coeff[0]; val c1 = coeff[1]; val c2 = coeff[2]; val c3 = coeff[3]; val c4 = coeff[4]; val c5 = coeff[5]; val c6 = coeff[6]; val c7 = coeff[7]; val c8 = coeff[8]
    for (i in 0 until n) shade[i] = fittedShade(normals, 3 * i, c0, c1, c2, c3, c4, c5, c6, c7, c8)
    for (k in 0 until chosen) typical[k] = shade[sel[k]]
    val middle = medianOf(typical, chosen)
    for (i in 0 until n) {
        // Partial and bounded: surfaces that are dark because they are tucked away (under the
        // nose, under the lip) are not just badly lit, and brightening them fully makes them glow.
        val s = smaller(larger(1.0 + strength * (shade[i] / middle - 1.0), 0.72), 1.45)
        color[3 * i] = (color[3 * i] / s).toFloat()
        color[3 * i + 1] = (color[3 * i + 1] / s).toFloat()
        color[3 * i + 2] = (color[3 * i + 2] / s).toFloat()
    }
}

// ---------------------------------------------------------------- the steps of a bake

// Vertex normals of the fitted head.
private fun vertexNormals(tris: IntArray, P: DoubleArray, N: Int): DoubleArray {
    val vn = DoubleArray(N * 3)
    var t = 0
    while (t < tris.size) {
        val a = 3 * tris[t]
        val b = 3 * tris[t + 1]
        val c = 3 * tris[t + 2]
        val u0 = P[b] - P[a]; val u1 = P[b + 1] - P[a + 1]; val u2 = P[b + 2] - P[a + 2]
        val v0 = P[c] - P[a]; val v1 = P[c + 1] - P[a + 1]; val v2 = P[c + 2] - P[a + 2]
        val f0 = u1 * v2 - u2 * v1
        val f1 = u2 * v0 - u0 * v2
        val f2 = u0 * v1 - u1 * v0
        for (k in 0 until 3) {
            val at = 3 * tris[t + k]
            vn[at] += f0; vn[at + 1] += f1; vn[at + 2] += f2
        }
        t += 3
    }
    for (i in 0 until N) {
        val len = larger(sqrt(vn[3 * i] * vn[3 * i] + vn[3 * i + 1] * vn[3 * i + 1] + vn[3 * i + 2] * vn[3 * i + 2]), 1e-12)
        vn[3 * i] /= len; vn[3 * i + 1] /= len; vn[3 * i + 2] /= len
    }
    return vn
}

/** The skin's texels: which texture pixel each is, and the point of the head and the normal it shows. */
private class TextureTexels(val px: IntArray, val pos: FloatArray, val nrm: FloatArray) {
    val count: Int get() = px.size
}

// 1. Which point of the head each texel of the skin shows.
private fun skinTexels(tpl: HeadTemplate, P: DoubleArray, vn: DoubleArray, S: Int): TextureTexels {
    val texelOf = IntArray(S * S)       // texture pixel -> index into the lists below
    java.util.Arrays.fill(texelOf, -1)
    var texelPx = IntArray(1 shl 16)
    var pos = FloatArray(3 shl 16)
    var nrm = FloatArray(3 shl 16)
    var count = 0
    val uv = tpl.uv
    val corners = tpl.triCorners
    val tris = tpl.tris
    for (t in tpl.skinTris) {
        val k0 = 2 * corners[3 * t]
        val k1 = 2 * corners[3 * t + 1]
        val k2 = 2 * corners[3 * t + 2]
        val x0 = (uv[k0] * S).toDouble(); val y0 = (1.0 - uv[k0 + 1]) * S
        val x1 = (uv[k1] * S).toDouble(); val y1 = (1.0 - uv[k1 + 1]) * S
        val x2 = (uv[k2] * S).toDouble(); val y2 = (1.0 - uv[k2 + 1]) * S
        val area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if (abs(area) < 1e-12) continue
        val c0 = max(floor(smaller(smaller(x0, x1), x2) - 0.5).toInt(), 0)
        val c1 = min(ceil(larger(larger(x0, x1), x2) - 0.5).toInt(), S - 1)
        val r0 = max(floor(smaller(smaller(y0, y1), y2) - 0.5).toInt(), 0)
        val r1 = min(ceil(larger(larger(y0, y1), y2) - 0.5).toInt(), S - 1)
        val a = 3 * tris[3 * t]
        val b = 3 * tris[3 * t + 1]
        val c = 3 * tris[3 * t + 2]
        for (r in r0 until r1 + 1)
            for (col in c0 until c1 + 1) {
                val qx = col + 0.5
                val qy = r + 0.5
                val b0 = ((x1 - qx) * (y2 - qy) - (x2 - qx) * (y1 - qy)) / area
                val b1 = ((x2 - qx) * (y0 - qy) - (x0 - qx) * (y2 - qy)) / area
                val b2 = 1.0 - b0 - b1
                if (b0 < 0 || b1 < 0 || b2 < 0) continue
                val p0 = b0 * P[a] + b1 * P[b] + b2 * P[c]
                val p1 = b0 * P[a + 1] + b1 * P[b + 1] + b2 * P[c + 1]
                val p2 = b0 * P[a + 2] + b1 * P[b + 2] + b2 * P[c + 2]
                val n0 = b0 * vn[a] + b1 * vn[b] + b2 * vn[c]
                val n1 = b0 * vn[a + 1] + b1 * vn[b + 1] + b2 * vn[c + 1]
                val n2 = b0 * vn[a + 2] + b1 * vn[b + 2] + b2 * vn[c + 2]
                val len = larger(sqrt(n0 * n0 + n1 * n1 + n2 * n2), 1e-12)
                var id = texelOf[r * S + col]
                if (id < 0) {
                    id = count
                    texelOf[r * S + col] = id
                    if (count == texelPx.size) {
                        texelPx = texelPx.copyOf(2 * count)
                        pos = pos.copyOf(6 * count)
                        nrm = nrm.copyOf(6 * count)
                    }
                    texelPx[count++] = r * S + col
                }
                pos[3 * id] = p0.toFloat(); pos[3 * id + 1] = p1.toFloat(); pos[3 * id + 2] = p2.toFloat()
                nrm[3 * id] = (n0 / len).toFloat(); nrm[3 * id + 1] = (n1 / len).toFloat(); nrm[3 * id + 2] = (n2 / len).toFloat()
            }
    }
    return TextureTexels(texelPx.copyOf(count), pos.copyOf(3 * count), nrm.copyOf(3 * count))
}

/**
 * The landmarks by the cell of space they lie in. The C++ keeps them in an unordered_map from a cell's key to
 * the list of its landmarks; this is the same table with the keys kept as plain numbers (no object per look-up)
 * and the lists laid end to end, each landmark's position beside it. Cells whose keys happen to be equal share
 * a list, as there.
 */
private class TextureLandmarkGrid(tpl: HeadTemplate, lm: DoubleArray, private val cell: Double) {
    private val mask = 2047                         // slots: a power of two, well above the number of landmarks
    private val keys = LongArray(mask + 1)
    val count = IntArray(mask + 1)                  // landmarks in a slot's cell; 0 for an empty slot
    val start = IntArray(mask + 1)                  // where they begin in xyz (times 3)
    val xyz: DoubleArray                            // the landmarks' positions, cell after cell, in the landmarks' order within a cell

    init {
        val LM = tpl.LM
        val slotOf = IntArray(LM)
        var valid = 0
        for (l in 0 until LM) {
            if (!tpl.valid[l]) continue
            val key = key(index(lm[3 * l]), index(lm[3 * l + 1]), index(lm[3 * l + 2]))
            val s = slot(key)
            keys[s] = key
            count[s]++
            slotOf[l] = s
            valid++
        }
        var at = 0
        for (s in 0 until mask + 1) {
            start[s] = at
            at += 3 * count[s]
        }
        xyz = DoubleArray(3 * valid)
        val filled = IntArray(mask + 1)
        for (l in 0 until LM) {
            if (!tpl.valid[l]) continue
            val s = slotOf[l]
            val to = start[s] + 3 * filled[s]++
            xyz[to] = lm[3 * l]; xyz[to + 1] = lm[3 * l + 1]; xyz[to + 2] = lm[3 * l + 2]
        }
    }

    /** The cell a coordinate lies in, along one axis. */
    fun index(x: Double): Long = floor(x / cell).toLong()

    fun key(ix: Long, iy: Long, iz: Long): Long = (ix * 73856093L) xor (iy * 19349663L) xor (iz * 83492791L)

    /** The slot of the cell with this key; its count is 0 when no landmark lies in such a cell. */
    fun slot(key: Long): Int {
        var s = ((key xor (key ushr 29)) * -0x61c8864680b583ebL ushr 40).toInt() and mask
        while (count[s] > 0 && keys[s] != key) s = (s + 1) and mask
        return s
    }
}

// 2. Only the face itself is taken from the photos: within faceRadius of a fitted
//    landmark, fading out over the last centimetre. Fills region (per texel); lm is the landmarks' positions
//    on the fitted head.
private fun faceRegion(tpl: HeadTemplate, lm: DoubleArray, pos: FloatArray, M: Int, faceRadius: Double, belowChin: Double, region: FloatArray) {
    val cell = faceRadius + 0.012
    val grid = TextureLandmarkGrid(tpl, lm, cell)
    val start = grid.start
    val count = grid.count
    val xyz = grid.xyz
    val ix = LongArray(3)       // the cells around a texel along each axis: those of p - cell, p, p + cell
    val iy = LongArray(3)
    val iz = LongArray(3)
    for (i in 0 until M) {
        val p0 = pos[3 * i]
        val p1 = pos[3 * i + 1]
        val p2 = pos[3 * i + 2]
        for (d in -1..1) {
            ix[d + 1] = grid.index(p0 + d * cell)
            iy[d + 1] = grid.index(p1 + d * cell)
            iz[d + 1] = grid.index(p2 + d * cell)
        }
        var best = Double.MAX_VALUE
        for (dx in 0 until 3)
            for (dy in 0 until 3)
                for (dz in 0 until 3) {
                    val s = grid.slot(grid.key(ix[dx], iy[dy], iz[dz]))
                    var j = start[s]
                    val end = j + 3 * count[s]
                    while (j < end) {
                        val ex = p0 - xyz[j]
                        val ey = p1 - xyz[j + 1]
                        val ez = p2 - xyz[j + 2]
                        best = smaller(best, ex * ex + ey * ey + ez * ez)
                        j += 3
                    }
                }
        region[i] = smaller(larger((faceRadius - sqrt(best)) / 0.01, 0.0), 1.0).toFloat()
        if (belowChin >= 0)        // nothing from lower than a little under the chin (landmark 152; up is +Z)
            region[i] *= smaller(larger((p2 - (lm[3 * 152 + 2] - belowChin)) / 0.01, 0.0), 1.0).toFloat()
    }
}

// What hides what from a camera: nearest surface along every pixel ray.
private fun depthBuffer(tpl: HeadTemplate, P: DoubleArray, v: TextureView, near: Double): FloatArray {
    val w = v.width
    val h = v.height
    val N = tpl.N
    val R = v.R
    val t = v.t
    val zbuf = FloatArray(w * h)
    java.util.Arrays.fill(zbuf, Float.MAX_VALUE)
    val cam = DoubleArray(N * 3)
    for (i in 0 until N)
        for (r in 0 until 3) cam[3 * i + r] = R[3 * r] * P[3 * i] + R[3 * r + 1] * P[3 * i + 1] + R[3 * r + 2] * P[3 * i + 2] + t[r]
    val tris = tpl.tris
    val x = DoubleArray(3)
    val y = DoubleArray(3)
    val iz = DoubleArray(3)
    for (tri in tpl.drawTris) {
        var ok = true
        for (j in 0 until 3) {
            val c = 3 * tris[3 * tri + j]
            if (cam[c + 2] <= near) {
                ok = false
                break
            }
            x[j] = v.fx * cam[c] / cam[c + 2] + v.cx
            y[j] = v.fy * cam[c + 1] / cam[c + 2] + v.cy
            iz[j] = 1.0 / cam[c + 2]
        }
        if (!ok) continue
        val x0 = x[0]; val x1 = x[1]; val x2 = x[2]
        val y0 = y[0]; val y1 = y[1]; val y2 = y[2]
        val iz0 = iz[0]; val iz1 = iz[1]; val iz2 = iz[2]
        val area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if (abs(area) < 1e-12) continue
        val c0 = max(floor(smaller(smaller(x0, x1), x2) - 0.5).toInt(), 0)
        val c1 = min(ceil(larger(larger(x0, x1), x2) - 0.5).toInt(), w - 1)
        val r0 = max(floor(smaller(smaller(y0, y1), y2) - 0.5).toInt(), 0)
        val r1 = min(ceil(larger(larger(y0, y1), y2) - 0.5).toInt(), h - 1)
        for (r in r0 until r1 + 1)
            for (c in c0 until c1 + 1) {
                val qx = c + 0.5
                val qy = r + 0.5
                val b0 = ((x1 - qx) * (y2 - qy) - (x2 - qx) * (y1 - qy)) / area
                val b1 = ((x2 - qx) * (y0 - qy) - (x0 - qx) * (y2 - qy)) / area
                val b2 = 1.0 - b0 - b1
                if (b0 < 0 || b1 < 0 || b2 < 0) continue
                val z = (1.0 / (b0 * iz0 + b1 * iz1 + b2 * iz2)).toFloat()
                if (z < zbuf[r * w + c]) zbuf[r * w + c] = z
            }
    }
    return zbuf
}

// What one photo shows at the texels a0..a1 of the active ones (col) and how much to trust it (wgt).
private fun sampleView(
    a0: Int, a1: Int, v: TextureView, image: ByteArray, zbuf: FloatArray, trust: FloatArray, clear: FloatArray?, eye: DoubleArray,
    pos: FloatArray, anrm: FloatArray, active: IntArray, region: FloatArray, hidden: FloatArray, col: FloatArray, wgt: FloatArray,
    sharpness: Double, near: Double,
) {
    val w = v.width
    val h = v.height
    val R = v.R
    val t = v.t
    val r0 = R[0]; val r1 = R[1]; val r2 = R[2]; val r3 = R[3]; val r4 = R[4]; val r5 = R[5]; val r6 = R[6]; val r7 = R[7]; val r8 = R[8]
    val t0 = t[0]; val t1 = t[1]; val t2 = t[2]
    val fx = v.fx; val fy = v.fy; val cx = v.cx; val cy = v.cy
    val eye0 = eye[0]; val eye1 = eye[1]; val eye2 = eye[2]
    val skin = v.skinMask
    val mw = v.mw; val mh = v.mh; val hw = v.hw; val hh = v.hh
    for (a in a0 until a1) {
        val texel = active[a]
        val p0 = pos[3 * texel]
        val p1 = pos[3 * texel + 1]
        val p2 = pos[3 * texel + 2]
        val c0 = r0 * p0 + r1 * p1 + r2 * p2 + t0
        val c1 = r3 * p0 + r4 * p1 + r5 * p2 + t1
        val c2 = r6 * p0 + r7 * p1 + r8 * p2 + t2
        val pu = fx * c0 / c2 + cx
        val pv = fy * c1 / c2 + cy
        sampleRgb(image, w, h, pu, pv, col, 3 * a)
        val inside = pu > 1 && pu < w - 2 && pv > 1 && pv < h - 2
        if (!inside || c2 <= near) continue
        val sx = smaller(larger(pu - 0.5, 0.0), w - 1.001)
        val sy = smaller(larger(pv - 0.5, 0.0), h - 1.001)
        val pixel = Math.rint(sy).toInt() * w + Math.rint(sx).toInt()
        val seen = zbuf[pixel]
        if (!(c2 < seen + 0.004)) continue
        val d0 = eye0 - p0
        val d1 = eye1 - p1
        val d2 = eye2 - p2
        val len = sqrt(d0 * d0 + d1 * d1 + d2 * d2)
        val facing = smaller(larger((anrm[3 * a] * d0 + anrm[3 * a + 1] * d1 + anrm[3 * a + 2] * d2) / len, 0.0), 1.0)
        var weight = facing.pow(sharpness) * region[texel] * trust[pixel]
        if (clear != null) {
            val free = sampleMask(clear, hw, hh, pu * hw / w, pv * hh / h)
            hidden[a] += (weight * (1 - free)).toFloat()
            weight *= free
        }
        if (skin != null) weight *= sampleMask(skin, mw, mh, pu * mw / w, pv * mh / h)
        wgt[a] = weight.toFloat()
    }
}

// 3. What one photo shows at the active texels, and how much to trust it. Returns how squarely this camera
//    faces the face as a whole (for choosing the colour reference).
private fun readView(
    tpl: HeadTemplate, P: DoubleArray, v: TextureView, pos: FloatArray, anrm: FloatArray, active: IntArray, region: FloatArray,
    hidden: FloatArray, col: FloatArray, wgt: FloatArray, delight: Boolean, sharpness: Double, near: Double,
): Double {
    val w = v.width
    val h = v.height
    val A = active.size
    val image = ByteArray(w * h * 3)
    val pixels = v.pixels
    val channels = v.channels
    for (i in 0 until w * h)
        for (c in 0 until 3) image[3 * i + c] = pixels[i * channels + c]
    val landmarks = v.landmarks
    // The avatar has its own eyeballs: paint the photo's eye openings over with skin.
    if (landmarks.isNotEmpty()) fillFromSurroundings(image, w, h, eyeOpeningMask(landmarks, w, h))

    val zbuf = depthBuffer(tpl, P, v, near)
    // Beside the outline of something nearer the photo is trusted less (see occlusionFalloff):
    // over 1.5 % of the face's height in the photo, or of the photo's height when the face is not given.
    var extent = 0.4 * h
    if (landmarks.isNotEmpty()) {
        var lo = landmarks[1]
        var hi = landmarks[1]
        for (l in 1 until LANDMARK_COUNT) {
            lo = smaller(lo, landmarks[2 * l + 1])
            hi = larger(hi, landmarks[2 * l + 1])
        }
        extent = hi.toDouble() - lo.toDouble()
    }
    val trust = occlusionFalloff(zbuf, w, h, max(2, Math.rint(0.015 * extent).toInt()))
    // Nothing from the hair of the head or from within HAIR_REACH of it (see clearOfHair).
    val hair = v.hairMask
    val clear = if (hair != null)
        clearOfHair(hair, v.hw, v.hh, max(1, Math.rint(HAIR_REACH * extent * v.hw / w).toInt()), max(1, Math.rint(HAIR_REACH * extent * v.hh / h).toInt()))
    else null
    val R = v.R
    val t = v.t
    val eye = DoubleArray(3)
    for (d in 0 until 3) eye[d] = -(R[d] * t[0] + R[3 + d] * t[1] + R[6 + d] * t[2])

    // How squarely this camera faces the face as a whole (for choosing the colour reference below).
    var frontal = 0.0
    for (a in 0 until A) {
        val texel = active[a]
        val d0 = eye[0] - pos[3 * texel]
        val d1 = eye[1] - pos[3 * texel + 1]
        val d2 = eye[2] - pos[3 * texel + 2]
        frontal += region[texel] * (anrm[3 * a] * d0 + anrm[3 * a + 1] * d1 + anrm[3 * a + 2] * d2) / sqrt(d0 * d0 + d1 * d1 + d2 * d2)
    }

    parallelFor(A) { a0, a1 -> sampleView(a0, a1, v, image, zbuf, trust, clear, eye, pos, anrm, active, region, hidden, col, wgt, sharpness, near) }
    if (delight) removeShading(col, anrm, wgt)
    return frontal
}

// 4. Match every photo's exposure and colour to the front photo's where they overlap. The front
// photo sees both sides of the face under the same light; a side photo taken as the reference
// would pass the colour of whatever lit that one side on to the whole face.
private fun matchExposure(colors: Array<FloatArray>, weights: Array<FloatArray>, frontal: DoubleArray, A: Int) {
    val viewCount = colors.size
    var ref = 0
    for (k in 1 until viewCount)
        if (frontal[k] > frontal[ref]) ref = k
    val refWeights = weights[ref]
    val refColors = colors[ref]
    for (k in 0 until viewCount) {
        if (k == ref) continue
        val weight = weights[k]
        val color = colors[k]
        val mine = DoubleArray(3)
        val theirs = DoubleArray(3)
        var both = 0
        for (a in 0 until A)
            if (weight[a] > 0.15f && refWeights[a] > 0.15f) {
                ++both
                for (c in 0 until 3) {
                    mine[c] += color[3 * a + c]
                    theirs[c] += refColors[3 * a + c]
                }
            }
        if (both <= 500) continue
        for (c in 0 until 3) {
            val gain = smaller(larger((theirs[c] / both) / larger(mine[c] / both, 1.0), 0.6), 1.6)
            for (a in 0 until A) color[3 * a + c] = (color[3 * a + c] * gain).toFloat()
        }
    }
}

// 5. Blend the photos: per active texel the weighted mean of what the photos show, and how well it is covered.
private fun blendPhotos(colors: Array<FloatArray>, weights: Array<FloatArray>, active: IntArray, texelPx: IntArray, photo: FloatArray, cover: FloatArray) {
    val viewCount = colors.size
    for (a in active.indices) {
        var wsum = 0.0
        var s0 = 0.0
        var s1 = 0.0
        var s2 = 0.0
        for (k in 0 until viewCount) {
            val weight = weights[k][a]
            val color = colors[k]
            wsum += weight
            s0 += color[3 * a].toDouble() * weight
            s1 += color[3 * a + 1].toDouble() * weight
            s2 += color[3 * a + 2].toDouble() * weight
        }
        val at = texelPx[active[a]]
        val by = larger(wsum, 1e-6)
        photo[3 * at] = (s0 / by).toFloat()
        photo[3 * at + 1] = (s1 / by).toFloat()
        photo[3 * at + 2] = (s2 / by).toFloat()
        cover[at] = smaller(larger(wsum / 0.25, 0.0), 1.0).toFloat()
    }
}

// In two bands. Each photo is split, in the texture, into what a blur leaves of it and the detail above
// that. The blurred parts are blended with the weights as above: colour and light pass smoothly from one
// photo to the next. The detail comes with the weights to a high power, so nearly all from the photo that
// sees the texel best: hairs and pores are one photo's, not several laid over each other a little apart.
private fun blendInTwoBands(
    colors: Array<FloatArray>, weights: Array<FloatArray>, active: IntArray, texelPx: IntArray, photo: FloatArray, S: Int,
    detailSigma: Double, detailPower: Double,
) {
    val viewCount = colors.size
    val A = active.size
    val px = S * S
    val wsum = DoubleArray(A)
    val ssum = DoubleArray(A)
    for (a in 0 until A)
        for (k in 0 until viewCount) {
            wsum[a] += weights[k][a]
            ssum[a] += weights[k][a].toDouble().pow(detailPower)
        }
    val low = FloatArray(px * 3)
    val seen = FloatArray(px)
    val blend = DoubleArray(A * 3)
    for (k in 0 until viewCount) {
        val weight = weights[k]
        val color = colors[k]
        java.util.Arrays.fill(low, 0.0f)
        java.util.Arrays.fill(seen, 0.0f)
        for (a in 0 until A) {
            if (!(weight[a] > 0)) continue
            val at = texelPx[active[a]]
            seen[at] = 1.0f
            for (c in 0 until 3) low[3 * at + c] = color[3 * a + c]
        }
        gaussianBlur(low, S, S, 3, detailSigma)
        gaussianBlur(seen, S, S, 1, detailSigma)
        for (a in 0 until A) {
            val at = texelPx[active[a]]
            val share = larger(seen[at].toDouble(), 1e-4)
            val coarse = weight[a] / larger(wsum[a], 1e-6)
            val fine = weight[a].toDouble().pow(detailPower) / larger(ssum[a], 1e-30)
            for (c in 0 until 3) {
                val smooth = low[3 * at + c] / share
                blend[3 * a + c] += smooth * coarse + (color[3 * a + c] - smooth) * fine
            }
        }
    }
    for (a in 0 until A) {
        val at = texelPx[active[a]]
        for (c in 0 until 3) photo[3 * at + c] = blend[3 * a + c].toFloat()
    }
}

// Back to full size, as cv2.resize(INTER_LINEAR) does: rows r0..r1 of beyond and byHair from the small sum and under.
private fun enlarge(sum: FloatArray, under: FloatArray, beyond: FloatArray, byHair: FloatArray, S: Int, s: Int, F: Int, r0: Int, r1: Int) {
    for (r in r0 until r1) {
        val y = smaller(larger((r + 0.5) / F - 0.5, 0.0), (s - 1).toDouble())
        val ya = y.toInt()
        val yb = min(ya + 1, s - 1)
        val fy = (y - ya).toFloat()
        for (c in 0 until S) {
            val x = smaller(larger((c + 0.5) / F - 0.5, 0.0), (s - 1).toDouble())
            val xa = x.toInt()
            val xb = min(xa + 1, s - 1)
            val fx = (x - xa).toFloat()
            for (ch in 0 until 3)
                beyond[3 * (r * S + c) + ch] =
                    (sum[3 * (ya * s + xa) + ch] * (1 - fx) + sum[3 * (ya * s + xb) + ch] * fx) * (1 - fy) +
                    (sum[3 * (yb * s + xa) + ch] * (1 - fx) + sum[3 * (yb * s + xb) + ch] * fx) * fy
            byHair[r * S + c] =
                (under[ya * s + xa] * (1 - fx) + under[ya * s + xb] * fx) * (1 - fy) +
                (under[yb * s + xa] * (1 - fx) + under[yb * s + xb] * fx) * fy
        }
    }
}

// Where hair hid the face, the skin takes the colour of the covered skin nearest to it instead of the
// person's tone: a forehead or a temple is lit differently from the median of the face, and a patch of
// the tone in the place of a strand would show as much as the strand did. `beyond` is what is added to
// the tone: the covered skin's mean colour around a place less the tone, full where hair hid the face
// and gone about 1.5 cm from there (so the jaw, the neck and the ears are as they were: the tone).
// Worked out on a texture an eighth of the size.
private fun skinUnderHair(
    hidden: FloatArray, active: IntArray, texelPx: IntArray, photo: FloatArray, cover: FloatArray, tone: DoubleArray,
    beyond: FloatArray, byHair: FloatArray, S: Int, F: Int,
) {
    val s = S / F
    val under = FloatArray(s * s)       // how much of each small texel hair hid
    for (a in active.indices) {
        val at = texelPx[active[a]]
        under[(at / S / F) * s + at % S / F] += smaller(larger(hidden[a] / 0.25f, 0.0f), 1.0f) / (F * F)
    }
    gaussianBlur(under, s, s, 1, 8.0)
    val sum = FloatArray(s * s * 3)
    val share = FloatArray(s * s)
    for (r in 0 until S)
        for (c in 0 until S) {
            val i = r * S + c
            val j = (r / F) * s + c / F
            if (cover[i] <= 0.8f) continue
            share[j] += 1.0f / (F * F)
            for (ch in 0 until 3) sum[3 * j + ch] += photo[3 * i + ch] / (F * F)
        }
    gaussianBlur(sum, s, s, 3, 20.0)
    gaussianBlur(share, s, s, 1, 20.0)
    for (j in 0 until s * s) {
        var m = smaller(larger(share[j] / 0.5f, 0.0f), 1.0f)
        val g = smaller(larger(under[j] / 0.25f, 0.0f), 1.0f)
        under[j] = g * g * (3 - 2 * g)
        m = m * m * (3 - 2 * m) * under[j]
        for (ch in 0 until 3) sum[3 * j + ch] = m * (sum[3 * j + ch] / larger(share[j], 1e-4f) - tone[ch].toFloat())
    }
    parallelFor(S) { r0, r1 -> enlarge(sum, under, beyond, byHair, S, s, F, r0, r1) }
}

// The photos' part of the texture laid over the person's tone, with a wide, soft edge.
private fun layOverTone(photo: FloatArray, cover: FloatArray, alpha: FloatArray, beyond: FloatArray, byHair: FloatArray, tone: DoubleArray, px: Int) {
    val tone0 = tone[0].toFloat()
    val tone1 = tone[1].toFloat()
    val tone2 = tone[2].toFloat()
    for (i in 0 until px) {
        val covered = smaller(larger(cover[i] / 0.05f, 0.0f), 1.0f)
        var a = smaller(alpha[i], covered)
        // Where hair hid the face the soft edge lies inside what the photos cover: the blurred cover is one
        // half at the border and the photo fades in from there, so the skin right beside the hair, the least
        // sure of all, counts least. (Elsewhere the edge is as it was: half photo, half tone at the border.)
        val inner = smaller(larger((alpha[i] - 0.5f) / 0.45f, 0.0f), 1.0f)
        a += (smaller(inner * inner * (3 - 2 * inner), covered) - a) * byHair[i]
        photo[3 * i] = a * photo[3 * i] + (1 - a) * (tone0 + beyond[3 * i])
        photo[3 * i + 1] = a * photo[3 * i + 1] + (1 - a) * (tone1 + beyond[3 * i + 1])
        photo[3 * i + 2] = a * photo[3 * i + 2] + (1 - a) * (tone2 + beyond[3 * i + 2])
    }
}

object Texture {
    /** `points`: vertexCount x 3, the fitted head (FitResult.points). Twin of avc_bake_texture. */
    fun bake(template: HeadTemplate, points: FloatArray, views: List<TextureView>, options: TextureOptions = TextureOptions()): BakedTexture {
        if (views.isEmpty()) throw CoreException("nothing to bake a texture from")
        if (template.uv.isEmpty() || template.skinTris.isEmpty() || template.drawTris.isEmpty())
            throw CoreException("the template pack has no texture layout (re-export it)")
        val started = System.nanoTime()
        val viewCount = views.size
        val S = options.size
        val N = template.N
        val faceRadius = if (options.reach > 0) options.reach else 0.024
        val sharpness = 3.0
        val near = 0.05
        val px = S * S

        // Vertex normals of the fitted head.
        val P = DoubleArray(N * 3) { points[it].toDouble() }
        val vn = vertexNormals(template.tris, P, N)

        // 1. Which point of the head each texel of the skin shows.
        val texels = skinTexels(template, P, vn, S)
        val texelPx = texels.px
        val pos = texels.pos
        val nrm = texels.nrm
        val M = texels.count
        if (M == 0) throw CoreException("the skin has no texels")

        // 2. Only the face itself is taken from the photos: within faceRadius of a fitted
        //    landmark, fading out over the last centimetre.
        val lm = template.landmarkPositions(P)
        val region = FloatArray(M)
        faceRegion(template, lm, pos, M, faceRadius, options.belowChin, region)
        var A = 0
        for (i in 0 until M) if (region[i] > 0) A++
        val active = IntArray(A)                // texels a photo may contribute to
        A = 0
        for (i in 0 until M) if (region[i] > 0) active[A++] = i
        val anrm = FloatArray(A * 3)
        for (a in 0 until A)
            for (d in 0 until 3) anrm[3 * a + d] = nrm[3 * active[a] + d]

        // 3. What every photo shows at those texels, and how much to trust it.
        val colors = Array(viewCount) { FloatArray(A * 3) }
        val weights = Array(viewCount) { FloatArray(A) }
        val hidden = FloatArray(A)              // per texel: the weight the photos would have had there but for the hair
        val frontal = DoubleArray(viewCount)
        for (k in 0 until viewCount)
            frontal[k] = readView(template, P, views[k], pos, anrm, active, region, hidden, colors[k], weights[k], options.delight, sharpness, near)

        // 4. Match every photo's exposure and colour to the front photo's where they overlap.
        matchExposure(colors, weights, frontal, A)

        // 5. Blend the photos, then the result with the person's skin tone where no photo reaches.
        val photo = FloatArray(px * 3)
        val cover = FloatArray(px)
        val isTexel = BooleanArray(px)
        for (i in 0 until M) isTexel[texelPx[i]] = true
        blendPhotos(colors, weights, active, texelPx, photo, cover)
        if (options.detailSigma > 0 && viewCount > 1)
            blendInTwoBands(colors, weights, active, texelPx, photo, S, options.detailSigma, options.detailPower)
        // Median, not mean: a beard or brows must not darken the tone used outside the face.
        val tone = doubleArrayOf(template.skinTone[0].toDouble(), template.skinTone[1].toDouble(), template.skinTone[2].toDouble())
        var good = 0
        for (i in 0 until px) if (cover[i] > 0.8f) good++
        if (good > 1000) {
            val channel = DoubleArray(good)
            for (c in 0 until 3) {
                var filled = 0
                for (i in 0 until px)
                    if (cover[i] > 0.8f) channel[filled++] = photo[3 * i + c].toDouble()
                tone[c] = medianOf(channel, filled)
            }
        }
        // Where hair hid the face (see skinUnderHair).
        val beyond = FloatArray(px * 3)
        val byHair = FloatArray(px)             // 1 where hair hid the face, 0 away from there
        val F = 8
        var hairGiven = false
        for (k in 0 until viewCount) hairGiven = hairGiven || views[k].hairMask != null
        if (S % F == 0 && good > 1000 && hairGiven) skinUnderHair(hidden, active, texelPx, photo, cover, tone, beyond, byHair, S, F)
        val has = BooleanArray(px)
        for (i in 0 until px) has[i] = cover[i] > 0.05f
        fillInvalid(photo, has, S, 6.0)
        val alpha = FloatArray(px)
        for (i in 0 until px) alpha[i] = smaller(larger((cover[i] - 0.1f) / 0.6f, 0.0f), 1.0f)
        gaussianBlur(alpha, S, S, 1, 28.0)                      // wide, soft edge
        layOverTone(photo, cover, alpha, beyond, byHair, tone, px)
        fillInvalid(photo, isTexel, S, 3.0)                     // bleed over UV seams

        val rgb = ByteArray(px * 3)
        for (i in 0 until px * 3) rgb[i] = smaller(larger(photo[i], 0.0f), 255.0f).toInt().toByte()
        var taken = 0
        for (i in 0 until M) if (cover[texelPx[i]] > 0.5f) taken++
        val coverage = (taken.toDouble() / M.toDouble()).toFloat()
        val skinTone = floatArrayOf(tone[0].toFloat(), tone[1].toFloat(), tone[2].toFloat())
        return BakedTexture(S, rgb, coverage, (System.nanoTime() - started) / 1e9, skinTone)
    }
}
