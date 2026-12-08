// Speech clip -> blendshape weights per video frame, in Kotlin: the twin of core/src/speech.cpp
// (its interface is described in core/include/avatar_core_speech.h). The same steps in the same order
// with the same number types, so that the two can be compared number by number.
//
//   samples -> 16 kHz -> mel spectrogram (80 bands, 12.5 ms hop) -> a window of 16 mel frames per
//   video frame -> the lip-sync network -> the avatar's own blendshapes (by the model's config)
//   -> jaw gain from the rig, limit, smoothing, M/B/P closures
//
// Each part follows the code it stands in for:
//   mel spectrogram   the main app's MelSpectromConverter.swift (copied to ios-capture/Sources/Audio)
//   framing           AudioProcessor.chunkMelForFPS
//   the network       the Core ML model, step by step (tools/export_speech_model.py)
//   shaping           ios-capture/Sources/SpeechDriver.swift as it was before it called the shared code
package com.emrehan.avatarproto.core

import java.io.File
import java.util.TreeMap
import kotlin.math.abs
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.hypot
import kotlin.math.ln
import kotlin.math.log10
import kotlin.math.sin

private const val PI = 3.14159265358979323846

// std::min and std::max as the C++ has them (the first value unless the second is smaller, or larger), so
// that a NaN or a -0 goes the same way in both.
private fun lower(a: Double, b: Double): Double = if (b < a) b else a
private fun higher(a: Double, b: Double): Double = if (a < b) b else a
private fun lower(a: Float, b: Float): Float = if (b < a) b else a
private fun higher(a: Float, b: Float): Float = if (a < b) b else a

private fun readBytes(path: String): ByteArray = try {
    File(path).readBytes()
} catch (e: java.io.IOException) {
    throw CoreException("cannot open $path")
}

private fun readText(path: String): String = String(readBytes(path), Charsets.UTF_8)

// The lines of a text without the white space at their ends; empty lines are left out.
private fun linesOf(text: String): ArrayList<String> {
    val out = ArrayList<String>()
    var from = 0
    while (from < text.length) {
        var to = text.indexOf('\n', from)
        if (to < 0) to = text.length
        var end = to
        while (end > from && (text[end - 1] == '\r' || text[end - 1] == ' ')) end--
        if (end > from) out.add(text.substring(from, end))
        from = to + 1
    }
    return out
}

private fun isSpace(c: Char): Boolean = c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\u000B' || c == '\u000C'

// The number at text[from...] as C's strtod reads it: white space, a sign, then a decimal or hexadecimal
// number, "inf", "infinity" or "nan". end[0]: where it stopped, or `from` when there is no number (the value is 0 then).
private fun strtod(text: String, from: Int, end: IntArray): Double {
    val n = text.length
    var at = from
    while (at < n && isSpace(text[at])) at++
    var negative = false
    if (at < n && (text[at] == '+' || text[at] == '-')) {
        negative = text[at] == '-'
        at++
    }
    fun digit(i: Int) = i < n && text[i] >= '0' && text[i] <= '9'
    fun hex(i: Int) = i < n && (text[i] in '0'..'9' || text[i] in 'a'..'f' || text[i] in 'A'..'F')
    val value: Double
    if (text.regionMatches(at, "inf", 0, 3, ignoreCase = true)) {
        at += if (text.regionMatches(at, "infinity", 0, 8, ignoreCase = true)) 8 else 3
        value = Double.POSITIVE_INFINITY
    } else if (text.regionMatches(at, "nan", 0, 3, ignoreCase = true)) {
        at += 3
        if (at < n && text[at] == '(') {
            var close = at + 1
            while (close < n && (digit(close) || text[close] in 'a'..'z' || text[close] in 'A'..'Z' || text[close] == '_')) close++
            if (close < n && text[close] == ')') at = close + 1
        }
        value = Double.NaN
    } else if (at + 2 < n && text[at] == '0' && (text[at + 1] == 'x' || text[at + 1] == 'X') && (hex(at + 2) || (text[at + 2] == '.' && hex(at + 3)))) {
        var i = at + 2
        while (hex(i)) i++
        if (i < n && text[i] == '.') {
            i++
            while (hex(i)) i++
        }
        val mantissa = text.substring(at + 2, i)
        var exponent = "p0"
        if (i < n && (text[i] == 'p' || text[i] == 'P')) {
            var j = i + 1
            if (j < n && (text[j] == '+' || text[j] == '-')) j++
            if (digit(j)) {
                while (digit(j)) j++
                exponent = "p" + text.substring(i + 1, j)
                i = j
            }
        }
        value = java.lang.Double.parseDouble("0x$mantissa$exponent")
        at = i
    } else {
        var i = at
        while (digit(i)) i++
        var digits = i - at
        if (i < n && text[i] == '.') {
            val point = i
            i++
            while (digit(i)) i++
            digits += i - point - 1
        }
        if (digits == 0) {
            end[0] = from
            return 0.0
        }
        if (i < n && (text[i] == 'e' || text[i] == 'E')) {
            var j = i + 1
            if (j < n && (text[j] == '+' || text[j] == '-')) j++
            if (digit(j)) {
                while (digit(j)) j++
                i = j
            }
        }
        value = java.lang.Double.parseDouble(text.substring(at, i))
        at = i
    }
    end[0] = at
    return if (negative) -value else value
}

// Lists of numbers that grow at the end and can be cut at the front (std::vector in the C++).
private class SpeechFloats {
    var v = FloatArray(1024)
    var size = 0

    private fun room(more: Int) {
        if (size + more > v.size) v = v.copyOf(maxOf(v.size * 2, size + more))
    }

    fun add(x: Float) {
        room(1)
        v[size++] = x
    }

    fun add(x: FloatArray, from: Int, count: Int) {
        room(count)
        System.arraycopy(x, from, v, size, count)
        size += count
    }

    fun dropFirst(count: Int) {
        System.arraycopy(v, count, v, 0, size - count)
        size -= count
    }
}

private class SpeechDoubles {
    var v = DoubleArray(1024)
    var size = 0

    private fun room(more: Int) {
        if (size + more > v.size) v = v.copyOf(maxOf(v.size * 2, size + more))
    }

    fun add(x: Double) {
        room(1)
        v[size++] = x
    }

    // Makes the list `count` longer; returns where the new part starts.
    fun grow(count: Int): Int {
        room(count)
        size += count
        return size - count
    }

    fun dropFirst(count: Int) {
        System.arraycopy(v, count, v, 0, size - count)
        size -= count
    }

    fun toArray(): DoubleArray = v.copyOf(size)
}

// ---------------------------------------------------------------------------------- WAV file

private class SpeechWav(
    val samples: FloatArray,    // one channel
    val rate: Double,
)

private fun readWavFile(path: String): SpeechWav {
    val d = readBytes(path)
    val n = d.size.toLong()
    fun u16(at: Long): Long = (d[at.toInt()].toLong() and 255) or ((d[at.toInt() + 1].toLong() and 255) shl 8)
    fun u32(at: Long): Long = u16(at) or (u16(at + 2) shl 16)
    fun tag(at: Long, name: String): Boolean {
        for (k in 0 until 4) if (d[at.toInt() + k] != name[k].code.toByte()) return false
        return true
    }
    if (n < 12 || !tag(0, "RIFF") || !tag(8, "WAVE")) throw CoreException("not a WAV file: $path")
    var format = 0L
    var channels = 0L
    var rate = 0L
    var bits = 0L
    var dataAt = 0L
    var dataSize = 0L
    var at = 12L
    while (at + 8 <= n) {
        val size = u32(at + 4)
        val body = at + 8
        if (tag(at, "fmt ") && body + 16 <= n) {
            format = u16(body)
            channels = u16(body + 2)
            rate = u32(body + 4)
            bits = u16(body + 14)
            if (format == 0xFFFEL && size >= 26 && body + 26 <= n) format = u16(body + 24)     // "extensible": the real format follows
        } else if (tag(at, "data")) {
            dataAt = body
            dataSize = minOf(size, n - body)
            break
        }
        at = body + size + (size and 1)
    }
    val isFloat = format == 3L && bits == 32L
    val isPcm = format == 1L && (bits == 8L || bits == 16L || bits == 24L || bits == 32L)
    if (dataAt == 0L || channels == 0L || rate == 0L || !(isFloat || isPcm)) throw CoreException("unsupported WAV (need PCM or 32-bit float): $path")
    val width = (bits / 8).toInt()
    val count = channels.toInt()
    val frames = (dataSize / (width * channels)).toInt()
    val samples = FloatArray(frames)
    for (f in 0 until frames) {
        var sum = 0.0
        for (c in 0 until count) {
            val p = (dataAt + (f.toLong() * count + c) * width).toInt()
            if (isFloat) {
                val v = Float.fromBits((d[p].toInt() and 255) or ((d[p + 1].toInt() and 255) shl 8) or ((d[p + 2].toInt() and 255) shl 16) or ((d[p + 3].toInt() and 255) shl 24))
                sum += v
            } else if (bits == 8L) {
                sum += ((d[p].toInt() and 255).toDouble() - 128) / 128
            } else if (bits == 16L) {
                sum += ((d[p].toInt() and 255) or ((d[p + 1].toInt() and 255) shl 8)).toShort().toDouble() / 32768
            } else if (bits == 24L) {
                val v = (((d[p].toInt() and 255) shl 8) or ((d[p + 1].toInt() and 255) shl 16) or ((d[p + 2].toInt() and 255) shl 24)) shr 8
                sum += v.toDouble() / 8388608
            } else {
                sum += ((d[p].toInt() and 255) or ((d[p + 1].toInt() and 255) shl 8) or ((d[p + 2].toInt() and 255) shl 16) or ((d[p + 3].toInt() and 255) shl 24)).toDouble() / 2147483648.0
            }
        }
        samples[f] = (sum / count).toFloat()
    }
    return SpeechWav(samples, rate.toDouble())
}

// To 16 kHz with a windowed sinc (16 zero crossings each side). The iPhone app leaves this to the
// system's converter, so clips that are not 16 kHz already will not match it sample for sample.
private fun to16k(x: FloatArray, n: Int, rate: Double): DoubleArray {
    val target = 16000.0
    if (abs(rate - target) < 1e-6) {
        val same = DoubleArray(n)
        for (i in 0 until n) same[i] = x[i].toDouble()
        return same
    }
    val ratio = target / rate
    val cutoff = lower(1.0, ratio)
    val half = 16 / cutoff
    val count = floor(n.toDouble() * ratio).toInt()
    val out = DoubleArray(count)
    for (i in 0 until count) {
        val at = i.toDouble() / ratio
        var sum = 0.0
        val first = ceil(at - half).toLong()
        val last = floor(at + half).toLong()
        var j = maxOf(0L, first).toInt()
        val to = minOf(n.toLong() - 1, last).toInt()
        while (j <= to) {
            val t = j.toDouble() - at
            val s = cutoff * t
            val sinc = if (abs(s) < 1e-12) 1.0 else sin(PI * s) / (PI * s)
            sum += x[j] * cutoff * sinc * (0.5 + 0.5 * cos(PI * t / half))
            j++
        }
        out[i] = sum
    }
    return out
}

// --------------------------------------------------------------------------- mel spectrogram

private class SpeechMelConfig {
    val sampleRate = 16000.0
    val nFft = 800
    val hop = 200
    val mels = 80
    val fMin = 55.0
    val fMax = 7600.0
    val preemphasis = 0.97
    val minLevelDb = -100.0
    val refLevelDb = 20.0
    val maxAbs = 7.5
}

// A plain discrete Fourier transform for any length whose factors are small (800 = 2^5 * 5^2).
// Complex numbers are kept as pairs: [2 * i] the real part, [2 * i + 1] the imaginary part.
private class SpeechFourier(val n: Int) {
    private val factors: IntArray
    private val turn = DoubleArray(2 * n)       // turn[j] = e^(-2 pi i j / n)
    private val part: DoubleArray

    init {
        for (j in 0 until n) {
            val angle = -2 * PI * j / n
            turn[2 * j] = cos(angle)
            turn[2 * j + 1] = sin(angle)
        }
        val found = IntArray(32)
        var count = 0
        var most = 16
        var rest = n
        var p = 2
        while (rest > 1) {
            while (rest % p == 0) {
                found[count++] = p
                if (p > most) most = p
                rest /= p
            }
            p++
        }
        factors = found.copyOf(count)
        part = DoubleArray(2 * most)        // the values being combined; a level is done with it before the level above uses it
    }

    fun run(input: DoubleArray, out: DoubleArray) = work(input, 0, out, 0, n, 1, 0)

    private fun work(input: DoubleArray, in0: Int, out: DoubleArray, out0: Int, size: Int, stride: Int, level: Int) {
        val p = factors[level]
        val m = size / p
        if (m == 1) {
            var q = 0
            while (q < p) {
                out[2 * (out0 + q)] = input[2 * (in0 + q * stride)]
                out[2 * (out0 + q) + 1] = input[2 * (in0 + q * stride) + 1]
                q++
            }
        } else {
            var q = 0
            while (q < p) {
                work(input, in0 + q * stride, out, out0 + q * m, m, stride * p, level + 1)
                q++
            }
        }
        val step = n / size        // e^(-2 pi i x / size) = turn[x * step]
        val t = part
        val turn = turn
        var k = 0
        while (k < m) {
            var q = 0
            while (q < p) {
                t[2 * q] = out[2 * (out0 + q * m + k)]
                t[2 * q + 1] = out[2 * (out0 + q * m + k) + 1]
                q++
            }
            var r = 0
            while (r < p) {
                val index = k + r * m
                var sumRe = t[0]
                var sumIm = t[1]
                q = 1
                while (q < p) {
                    val w = 2 * ((q.toLong() * index) % size * step).toInt()
                    val a = t[2 * q]
                    val b = t[2 * q + 1]
                    val c = turn[w]
                    val d = turn[w + 1]
                    sumRe += a * c - b * d
                    sumIm += a * d + b * c
                    q++
                }
                out[2 * (out0 + index)] = sumRe
                out[2 * (out0 + index) + 1] = sumIm
                r++
            }
            k++
        }
    }
}

// Slaney-style mel filter bank, in single precision like the Swift code.
private fun melBasis(c: SpeechMelConfig): DoubleArray {
    val fSp = 200.0f / 3.0f
    val minLogHz = 1000.0f
    val minLogMel = minLogHz / fSp
    val logStep = ln(6.4).toFloat() / 27.0f
    fun hzToMel(f: Float): Float = if (f >= minLogHz) minLogMel + ln(f / minLogHz) / logStep else f / fSp
    fun melToHz(m: Float): Float = if (m >= minLogMel) minLogHz * exp(logStep * (m - minLogMel)) else fSp * m
    val points = c.mels + 2
    val bins = c.nFft / 2 + 1
    val lo = hzToMel(c.fMin.toFloat())
    val hi = hzToMel(c.fMax.toFloat())
    val edge = FloatArray(points)
    for (i in 0 until points) edge[i] = melToHz(lo + (i.toFloat() * (hi - lo) / (points - 1).toFloat()))
    val basis = DoubleArray(c.mels * bins)
    for (i in 0 until c.mels) {
        val below = edge[i + 1] - edge[i]
        val above = edge[i + 2] - edge[i + 1]
        val scale = 2.0f / (edge[i + 2] - edge[i])
        for (j in 0 until bins) {
            val freq = j.toFloat() * c.sampleRate.toFloat() / c.nFft.toFloat()
            val weight = higher(0.0f, lower((freq - edge[i]) / below, (edge[i + 2] - freq) / above))
            basis[i * bins + j] = (weight * scale).toDouble()
        }
    }
    return basis
}

// One mel frame at a time: the same sums in the same order whether a whole clip is processed or a
// stream, piece by piece, so the two give the same numbers.
private class SpeechMelMaker(val c: SpeechMelConfig) {
    private val bins = c.nFft / 2 + 1
    private val window = DoubleArray(c.nFft)
    private val basis = melBasis(c)
    private val magnitude = DoubleArray(c.nFft / 2 + 1)
    private val fourier = SpeechFourier(c.nFft)
    private val input = DoubleArray(2 * c.nFft)
    private val out = DoubleArray(2 * c.nFft)
    private val floorLevel = exp(c.minLevelDb / 20.0 * ln(10.0))

    init {
        for (i in 0 until c.nFft) window[i] = (0.5f * (1.0f - cos((2 * PI * i / c.nFft).toFloat()))).toDouble()     // Hann, single precision as in the app
    }

    // at[at0...]: n_fft pre-emphasised samples (silence where the clip has none). mel[mel0...]: c.mels values in -max_abs..max_abs.
    fun frame(at: DoubleArray, at0: Int, mel: DoubleArray, mel0: Int) {
        val n = c.nFft
        val input = input
        val window = window
        var i = 0
        while (i < n) {
            input[2 * i] = at[at0 + i] * window[i]
            input[2 * i + 1] = 0.0
            i++
        }
        fourier.run(input, out)
        val magnitude = magnitude
        val out = out
        val bins = bins
        var j = 0
        while (j < bins) {
            magnitude[j] = hypot(out[2 * j], out[2 * j + 1])
            j++
        }
        val basis = basis
        i = 0
        while (i < c.mels) {
            var sum = 0.0
            val row = i * bins
            j = 0
            while (j < bins) {
                val w = basis[row + j]
                if (w != 0.0) sum += w * magnitude[j]
                j++
            }
            // Decibels, then to -max_abs..max_abs.
            val db = 20.0 * log10(higher(floorLevel, sum)) - c.refLevelDb
            val scaled = (db - c.minLevelDb) * (-1.0 / c.minLevelDb) * (2.0 * c.maxAbs) - c.maxAbs
            mel[mel0 + i] = lower(higher(scaled, -c.maxAbs), c.maxAbs)
            i++
        }
    }
}

// mel[band * frames + frame], values in -7.5..7.5. The number of frames is mel.size / c.mels.
private fun melSpectrogram(audio: DoubleArray, c: SpeechMelConfig): DoubleArray {
    val n = c.nFft
    val frames = 1 + audio.size / c.hop
    // Pre-emphasis, then half a window of silence on both sides.
    val padded = DoubleArray(audio.size + n)
    for (i in audio.indices) padded[n / 2 + i] = audio[i] - (if (i != 0) c.preemphasis * audio[i - 1] else 0.0)
    val maker = SpeechMelMaker(c)
    val mel = DoubleArray(c.mels * frames)
    val one = DoubleArray(c.mels)
    for (f in 0 until frames) {
        maker.frame(padded, f * c.hop, one, 0)
        for (i in 0 until c.mels) mel[i * frames + f] = one[i]
    }
    return mel
}

// ------------------------------------------------------------------------------- the network

// Sum of products in eight separate running sums: fast, and the same order on every machine.
private fun dot(a: FloatArray, a0: Int, b: FloatArray, b0: Int, n: Int): Float {
    var s0 = 0f
    var s1 = 0f
    var s2 = 0f
    var s3 = 0f
    var s4 = 0f
    var s5 = 0f
    var s6 = 0f
    var s7 = 0f
    var k = 0
    while (k + 8 <= n) {
        s0 += a[a0 + k] * b[b0 + k]
        s1 += a[a0 + k + 1] * b[b0 + k + 1]
        s2 += a[a0 + k + 2] * b[b0 + k + 2]
        s3 += a[a0 + k + 3] * b[b0 + k + 3]
        s4 += a[a0 + k + 4] * b[b0 + k + 4]
        s5 += a[a0 + k + 5] * b[b0 + k + 5]
        s6 += a[a0 + k + 6] * b[b0 + k + 6]
        s7 += a[a0 + k + 7] * b[b0 + k + 7]
        k += 8
    }
    var tail = 0f
    while (k < n) {
        tail += a[a0 + k] * b[b0 + k]
        k++
    }
    return ((s0 + s4) + (s1 + s5)) + ((s2 + s6) + (s3 + s7)) + tail
}

/** The lip-sync network: a pack written by tools/export_speech_model.py from the Core ML file (avc_speech_model). */
class SpeechModel private constructor(
    private val steps: Array<Step>,
    internal val names: List<String>,
    /** Values per frame. */
    val width: Int,
) {
    /** Name of value i. */
    fun name(i: Int): String = if (i >= 0 && i < width) names[i] else ""

    private class Step(val kind: Int) {
        var strideH = 1
        var strideW = 1
        var out = 0
        var inputs = 0
        var kh = 0
        var kw = 0
        var same = false
        var w = FloatArray(0)
        var b = FloatArray(0)
    }

    internal class Tensor {
        var c = 0
        var h = 0
        var w = 0
        var v = FloatArray(0)       // [c][h][w]

        fun room(count: Int) {
            if (v.size < count) v = FloatArray(count)
        }
    }

    /** What one thread needs while it runs the network. */
    internal class Scratch {
        var a = Tensor()
        var b = Tensor()
        var cols = FloatArray(0)
    }

    // One 80 x 16 window (mel[band][time]) -> width values at out[outAt...]. `scratch` is scratch space.
    internal fun run(window: FloatArray, out: FloatArray, outAt: Int, scratch: Scratch) {
        var a = scratch.a
        var b = scratch.b
        a.c = 1
        a.h = 80
        a.w = 16
        a.room(80 * 16)
        System.arraycopy(window, 0, a.v, 0, 80 * 16)
        for (s in steps) {
            when (s.kind) {
                CONV -> {
                    val oh: Int
                    val ow: Int
                    var top = 0
                    var left = 0
                    if (s.same) {
                        oh = (a.h + s.strideH - 1) / s.strideH
                        ow = (a.w + s.strideW - 1) / s.strideW
                        top = maxOf((oh - 1) * s.strideH + s.kh - a.h, 0) / 2
                        left = maxOf((ow - 1) * s.strideW + s.kw - a.w, 0) / 2
                    } else {
                        oh = (a.h - s.kh) / s.strideH + 1
                        ow = (a.w - s.kw) / s.strideW + 1
                    }
                    val k = s.inputs * s.kh * s.kw
                    val pixels = oh * ow
                    if (scratch.cols.size < pixels * k) scratch.cols = FloatArray(pixels * k)
                    val cols = scratch.cols
                    java.util.Arrays.fill(cols, 0, pixels * k, 0.0f)
                    val av = a.v
                    val ah = a.h
                    val aw = a.w
                    val kh = s.kh
                    val kw = s.kw
                    var r = 0
                    while (r < oh) {
                        var q = 0
                        while (q < ow) {
                            val col = (r * ow + q) * k
                            var ch = 0
                            while (ch < s.inputs) {
                                var i = 0
                                while (i < kh) {
                                    val y = r * s.strideH + i - top
                                    if (y >= 0 && y < ah) {
                                        var j = 0
                                        while (j < kw) {
                                            val x = q * s.strideW + j - left
                                            if (x >= 0 && x < aw) cols[col + (ch * kh + i) * kw + j] = av[(ch * ah + y) * aw + x]
                                            j++
                                        }
                                    }
                                    i++
                                }
                                ch++
                            }
                            q++
                        }
                        r++
                    }
                    b.c = s.out
                    b.h = oh
                    b.w = ow
                    b.room(s.out * pixels)
                    val bv = b.v
                    val weights = s.w
                    var o = 0
                    while (o < s.out) {
                        val weight = o * k
                        val bias = s.b[o]
                        var p = 0
                        while (p < pixels) {
                            bv[o * pixels + p] = bias + dot(weights, weight, cols, p * k, k)
                            p++
                        }
                        o++
                    }
                    val swap = a
                    a = b
                    b = swap
                }
                RELU -> {
                    val v = a.v
                    val count = a.c * a.h * a.w
                    var i = 0
                    while (i < count) {
                        v[i] = higher(v[i], 0.0f)
                        i++
                    }
                }
                SIGMOID -> {
                    val v = a.v
                    val count = a.c * a.h * a.w
                    var i = 0
                    while (i < count) {
                        v[i] = 1.0f / (1.0f + exp(-v[i]))
                        i++
                    }
                }
                FLATTEN -> {
                    a.c = a.c * a.h * a.w
                    a.h = 1
                    a.w = 1
                }
                SCALE, SHIFT -> {
                    val v = a.v
                    val per = a.h * a.w
                    for (ch in 0 until a.c) {
                        val value = if (s.w.size == 1) s.w[0] else s.w[ch]
                        var p = 0
                        while (p < per) {
                            val x = v[ch * per + p]
                            v[ch * per + p] = if (s.kind == SCALE) x * value else x + value
                            p++
                        }
                    }
                }
                LINEAR -> {
                    b.c = s.out
                    b.h = 1
                    b.w = 1
                    b.room(s.out)
                    val bv = b.v
                    val av = a.v
                    var o = 0
                    while (o < s.out) {
                        bv[o] = s.b[o] + dot(s.w, o * s.inputs, av, 0, s.inputs)
                        o++
                    }
                    val swap = a
                    a = b
                    b = swap
                }
            }
        }
        System.arraycopy(a.v, 0, out, outAt, width)
    }

    companion object {
        private const val CONV = 0
        private const val RELU = 1
        private const val SIGMOID = 2
        private const val FLATTEN = 3
        private const val SCALE = 4
        private const val SHIFT = 5
        private const val LINEAR = 6

        /** avc_speech_model_load. */
        fun load(packPath: String): SpeechModel {
            val pack = readPack(packPath)
            fun at(name: String): PackArray = pack[name] ?: throw CoreException("map::at:  key not found")
            fun textOf(a: PackArray): String = String(a.data, 0, minOf(a.count, a.data.size), Charsets.UTF_8)
            val names = linesOf(textOf(at("names")))
            val program = linesOf(textOf(at("program")))
            var channels = 1        // the shape going into each step, to catch a pack that does not fit
            var height = 80
            var width = 16
            var flat = false
            val steps = ArrayList<Step>()
            for (i in program.indices) {
                val line = Speech.Words(program[i])
                val kind = line.word() ?: ""
                val id = "s$i"
                val s: Step
                if (kind == "conv") {
                    s = Step(CONV)
                    s.strideH = line.int(s.strideH)
                    s.strideW = line.int(s.strideW)
                    val padding = line.word() ?: ""
                    val w = at(id + "_w")
                    if (flat || w.shape.size != 4 || w.shape[1] != channels || s.strideH < 1 || s.strideW < 1) throw CoreException("speech model: step $id does not fit")
                    s.same = padding == "same"
                    s.out = w.shape[0]
                    s.inputs = w.shape[1]
                    s.kh = w.shape[2]
                    s.kw = w.shape[3]
                    s.w = w.floats()
                    s.b = at(id + "_b").floats()
                    if (s.b.size != s.out) throw CoreException("speech model: step $id does not fit")
                    height = if (s.same) (height + s.strideH - 1) / s.strideH else (height - s.kh) / s.strideH + 1
                    width = if (s.same) (width + s.strideW - 1) / s.strideW else (width - s.kw) / s.strideW + 1
                    if (height < 1 || width < 1) throw CoreException("speech model: step $id leaves nothing")
                    channels = s.out
                } else if (kind == "linear") {
                    s = Step(LINEAR)
                    val w = at(id + "_w")
                    if (!flat || w.shape.size != 2 || w.shape[1] != channels) throw CoreException("speech model: step $id does not fit")
                    s.out = w.shape[0]
                    s.inputs = w.shape[1]
                    s.w = w.floats()
                    s.b = at(id + "_b").floats()
                    if (s.b.size != s.out) throw CoreException("speech model: step $id does not fit")
                    channels = s.out
                } else if (kind == "scale" || kind == "shift") {
                    s = Step(if (kind == "scale") SCALE else SHIFT)
                    s.w = at(id + "_w").floats()
                    if (s.w.size != 1 && s.w.size != channels) throw CoreException("speech model: step $id does not fit")
                } else if (kind == "flatten") {
                    s = Step(FLATTEN)
                    channels *= height * width
                    height = 1
                    width = 1
                    flat = true
                } else if (kind == "relu") {
                    s = Step(RELU)
                } else if (kind == "sigmoid") {
                    s = Step(SIGMOID)
                } else {
                    throw CoreException("speech model: unknown step '$kind'")
                }
                steps.add(s)
            }
            val outputs = channels * height * width
            if (names.size < outputs) throw CoreException("speech model: fewer names than outputs")
            return SpeechModel(steps.toTypedArray(), ArrayList(names.subList(0, outputs)), outputs)
        }
    }
}

// {"closures": [{"t0": 4.195, "t1": 4.235, ...}, ...]}: the t0/t1 pairs, in order.
private fun readClosures(path: String, t0: SpeechDoubles, t1: SpeechDoubles) {
    val text = readText(path)
    var at = text.indexOf("\"closures\"")
    val end = IntArray(1)
    var value = 0.0
    // Where the number after `key` ends, or -1 when there is none; the number goes to `value`.
    fun numberAfter(key: String, from: Int): Int {
        val k = text.indexOf(key, from)
        if (k < 0) return -1
        val colon = text.indexOf(':', k + key.length)
        if (colon < 0) return -1
        value = strtod(text, colon + 1, end)
        return end[0]
    }
    while (at >= 0) {
        val after = numberAfter("\"t0\"", at)
        if (after < 0) break
        val a = value
        at = numberAfter("\"t1\"", after)
        if (at < 0) break
        t0.add(a)
        t1.add(value)
    }
}

// The model's config file (config/speech_model.txt): settings go into `o`, "map" lines are returned.
private class SpeechConfig {
    val maps = TreeMap<String, ArrayList<Pair<String, Double>>>()       // model output -> (avatar shape or "-", gain)
}

private fun readConfig(path: String, o: SpeechOptions): SpeechConfig {
    val config = SpeechConfig()
    var number = 0
    for (whole in linesOf(readText(path))) {
        ++number
        val hash = whole.indexOf('#')
        val line = if (hash < 0) whole else whole.substring(0, hash)
        val words = Speech.Words(line)
        val key = words.word() ?: continue
        fun bad() = CoreException("speech config: cannot read line $number of $path: $line")
        if (key == "map") {
            val from = words.word()
            val to = words.word()
            if (from == null || to == null) throw bad()
            val weight = words.double(1.0)
            config.maps.getOrPut(from) { ArrayList() }.add(Pair(to, weight))
        } else {
            val value = words.double(0.0)
            if (words.failed) throw bad()
            when (key) {
                "fps" -> o.fps = value
                "jaw_opening_mm" -> o.jawOpeningMm = value
                "clamp" -> o.clamp = value != 0.0
                "smooth_ms" -> o.smoothMs = value
                else -> throw bad()
            }
        }
    }
    return config
}

// Which model output drives which avatar shape, and how strongly: by name, or as the config says.
private class SpeechRoute(val output: Int, val shape: Int, val weight: Double)

private fun routesOf(model: SpeechModel, config: SpeechConfig, shape: Map<String, Int>): Array<SpeechRoute> {
    val routes = ArrayList<SpeechRoute>()
    for (c in 0 until model.width) {
        val name = model.names[c]
        val listed = config.maps[name]
        val targets: List<Pair<String, Double>> = listed ?: listOf(Pair(name, 1.0))
        for ((target, weight) in targets) {
            if (target == "-") continue
            val index = shape[target]
            if (index == null) {
                if (listed != null) throw CoreException("speech config: the avatar has no shape '$target'")
                continue       // an output the avatar has no shape for
            }
            routes.add(SpeechRoute(c, index, weight))
        }
    }
    for (name in config.maps.keys)
        if (!model.names.contains(name)) throw CoreException("speech config: the model has no output '$name'")
    return routes.toTypedArray()
}

private val OPENERS = arrayOf("mouthFunnel", "mouthLowerDownLeft", "mouthLowerDownRight", "mouthUpperUpLeft", "mouthUpperUpRight", "mouthShrugUpper")

// The avatar's shapes by name; of two with the same name the first counts.
private fun shapesByName(avatarNames: List<String>): HashMap<String, Int> {
    val shape = HashMap<String, Int>()
    for (a in avatarNames.indices) if (!shape.containsKey(avatarNames[a])) shape[avatarNames[a]] = a
    return shape
}

private fun copyOf(o: SpeechOptions) = SpeechOptions(o.fps, o.jawOpeningMm, o.jawMmPerUnit, o.sealRatio, o.clamp, o.smoothMs, o.threads, o.configPath)

/** avc_speech_options; the default arguments are avc_speech_default_options. */
class SpeechOptions(
    var fps: Double = 30.0,                 // video frames per second
    var jawOpeningMm: Double = 10.0,        // how far a model output of 0.1 should open the lips
    var jawMmPerUnit: Double = 32.758,      // from the rig: mm the lips open per unit of jawOpen
    var sealRatio: Double = 0.8412,         // from the rig: how much mouthClose cancels one unit of jawOpen
    var clamp: Boolean = true,              // limit weights to 0..1
    var smoothMs: Double = 36.0,            // one-pole low-pass time constant, 0 = off
    var threads: Int = 0,                   // 0 = as many as the processor has, at most 4
    var configPath: String? = null,         // the model's config file (see config/speech_model.txt); its settings replace the
                                            // ones above. null or "": the values above, each output to the shape of the same name
)

/** avc_speech_take. */
class SpeechTake(
    val frameCount: Int,
    val modelWidth: Int,
    val avatarWidth: Int,
    val modelScores: FloatArray,        // [frameCount * modelWidth]   straight from the network
    val avatarFrames: FloatArray,       // [frameCount * avatarWidth]  the avatar's shapes after mapping, gain, limit,
                                        //                             smoothing and closures; shapes nothing drives stay 0
    val mel: FloatArray,                // [80 * melFrames], band by band
    val melFrames: Int,
    val jawGain: Double,
    val closureCount: Int,
    val sampleCount: Int,               // samples at 16 kHz
    val secondsMel: Double,
    val secondsModel: Double,
)

object Speech {
    /**
     * Text read the way the C++ reads it with `stream >> value`: words between white space, and numbers as the C++
     * library takes them. Once a read has failed, the later ones do nothing and leave their values as they were.
     */
    internal class Words(private val text: String) {
        private var at = 0
        var failed = false
            private set

        // Past the white space; false, and the reading has failed, when nothing is left.
        private fun ready(): Boolean {
            if (failed) return false
            while (at < text.length && isSpace(text[at])) at++
            if (at >= text.length) failed = true
            return !failed
        }

        fun word(): String? {
            if (!ready()) return null
            val from = at
            while (at < text.length && !isSpace(text[at])) at++
            return text.substring(from, at)
        }

        // A whole number: a sign and digits. Without digits the reading fails and the value is 0.
        fun int(old: Int): Int {
            if (!ready()) return old
            val negative = text[at] == '-'
            if (text[at] == '+' || text[at] == '-') at++
            val from = at
            var v = 0L
            while (at < text.length && text[at] >= '0' && text[at] <= '9') {
                v = minOf(v * 10 + (text[at] - '0'), Int.MAX_VALUE + 1L)
                at++
            }
            if (at == from) {
                failed = true
                return 0
            }
            if (negative) v = -v
            if (v < Int.MIN_VALUE || v > Int.MAX_VALUE) {
                failed = true
                return if (v > 0) Int.MAX_VALUE else Int.MIN_VALUE
            }
            return v.toInt()
        }

        // A number. The C++ library first collects the characters a number may hold (digits, a to f, x, p, one
        // decimal point, a sign at the start or after the exponent's letter) and then wants all of them to be one
        // number: if they are not, the reading fails and the value is 0; a number out of a double's range fails too.
        fun double(old: Double): Double {
            if (!ready()) return old
            val from = at
            var units = true
            var exponent = 'E'
            while (at < text.length) {
                val c = text[at]
                if (c == '.') {
                    if (!units) break
                    units = false
                } else if (c == '+' || c == '-') {
                    if (!(at == from || text[at - 1].uppercaseChar() == exponent.uppercaseChar())) break
                } else if (c == 'x' || c == 'X') {
                    exponent = 'P'
                } else if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == 'p' || c == 'P') {
                    if (c.uppercaseChar() == exponent) {
                        exponent = exponent.lowercaseChar()
                        units = false
                    }
                } else {
                    break
                }
                at++
            }
            val collected = text.substring(from, at)
            val end = IntArray(1)
            val v = strtod(collected, 0, end)
            if (collected.isEmpty() || end[0] != collected.length) {
                failed = true
                return 0.0
            }
            // Too large, or too small to be held in full.
            if (v.isInfinite() || (v != 0.0 && abs(v) < java.lang.Double.MIN_NORMAL)) failed = true
            if (v == 0.0) {
                val hexadecimal = collected.indexOf('x') >= 0 || collected.indexOf('X') >= 0
                for (c in collected) {
                    if (hexadecimal && (c == 'p' || c == 'P')) break
                    if (!hexadecimal && (c == 'e' || c == 'E')) break
                    if ((c >= '1' && c <= '9') || (hexadecimal && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))) failed = true
                }
            }
            return v
        }
    }

    // The network for frames first, first + workers, ...: the share of one thread.
    private fun runFrames(model: SpeechModel, mel: DoubleArray, melFrames: Int, starts: IntArray, frames: Int, workers: Int, first: Int, raw: FloatArray) {
        val window = 16
        val width = model.width
        val scratch = SpeechModel.Scratch()
        val input = FloatArray(80 * window)
        var f = first
        while (f < frames) {
            val start = starts[f]
            var m = 0
            while (m < 80) {
                var t = 0
                while (t < window) {
                    input[m * window + t] = mel[m * melFrames + start + t].toFloat()
                    t++
                }
                m++
            }
            model.run(input, raw, f * width, scratch)
            f += workers
        }
    }

    /**
     * avc_speech_from_samples. samples: one channel, -1..1, at sampleRate (resampled here when it is not 16 kHz).
     * closureT0/T1: seconds during which the lips must be shut (M/B/P); may be empty.
     * avatarNames: the avatar's blendshape names in drawing order.
     */
    fun fromSamples(
        model: SpeechModel, samples: FloatArray, sampleRate: Double, closureT0: DoubleArray, closureT1: DoubleArray,
        avatarNames: List<String>, options: SpeechOptions = SpeechOptions(),
    ): SpeechTake {
        val o = copyOf(options)
        var config = SpeechConfig()
        val configPath = o.configPath
        if (configPath != null && configPath.isNotEmpty()) config = readConfig(configPath, o)
        if (!(o.fps > 0) || !(sampleRate > 0)) throw CoreException("speech: frame rate and sample rate must be positive")
        val width = model.width
        val window = 16
        val avatarCount = avatarNames.size

        // 1. Mel spectrogram at 16 kHz.
        var clock = System.nanoTime()
        val audio = to16k(samples, samples.size, sampleRate)
        val melConfig = SpeechMelConfig()
        val mel = melSpectrogram(audio, melConfig)
        val melFrames = mel.size / melConfig.mels
        if (melFrames < window) throw CoreException("speech: the clip is too short (under 0.2 s)")
        // 2. One window of 16 mel frames per video frame; the last one ends where the clip ends.
        var starts = IntArray(256)
        var frames = 0
        var i = 0
        while (true) {
            val start = (i.toDouble() * (80.0 / o.fps)).toInt()
            if (frames == starts.size) starts = starts.copyOf(2 * frames)
            if (start + window > melFrames) {
                starts[frames++] = maxOf(0, melFrames - window)
                break
            }
            starts[frames++] = start
            i++
        }
        val secondsMel = (System.nanoTime() - clock) / 1e9

        // 3. The network, frame by frame, on a few threads.
        clock = System.nanoTime()
        val raw = FloatArray(frames * width)
        var workers = if (o.threads > 0) o.threads else maxOf(1, minOf(Runtime.getRuntime().availableProcessors(), 4))
        workers = minOf(workers, frames)
        val failure = arrayOfNulls<Throwable>(1)
        val pool = arrayOfNulls<Thread>(workers)
        for (k in 1 until workers) {
            val thread = Thread {
                try {
                    runFrames(model, mel, melFrames, starts, frames, workers, k, raw)
                } catch (e: Throwable) {
                    synchronized(failure) { failure[0] = e }
                }
            }
            pool[k] = thread
            thread.start()
        }
        try {
            runFrames(model, mel, melFrames, starts, frames, workers, 0, raw)
        } finally {
            for (k in 1 until workers) pool[k]!!.join()
        }
        failure[0]?.let { throw it }
        val secondsModel = (System.nanoTime() - clock) / 1e9

        // 4. From the model's outputs to the avatar's shapes: by name, or as the config says.
        val shape = shapesByName(avatarNames)
        val s = DoubleArray(frames * maxOf(avatarCount, 1))
        for (r in routesOf(model, config, shape))
            for (f in 0 until frames) s[f * avatarCount + r.shape] += r.weight * raw[f * width + r.output].toDouble()

        // 5. Shaping, in the order SpeechDriver.swift did it; from here on only the avatar's names matter.
        val jaw = shape["jawOpen"] ?: -1
        val gain = o.jawOpeningMm / (0.1 * o.jawMmPerUnit)
        if (jaw >= 0)
            for (f in 0 until frames) s[f * avatarCount + jaw] *= gain
        if (o.clamp)
            for (k in s.indices) s[k] = lower(higher(s[k], 0.0), 1.0)
        if (o.smoothMs > 0) {
            val keep = exp(-(1000.0 / o.fps) / o.smoothMs)
            for (f in 1 until frames)
                for (a in 0 until avatarCount) s[f * avatarCount + a] = keep * s[(f - 1) * avatarCount + a] + (1 - keep) * s[f * avatarCount + a]
        }
        var usedClosures = 0
        val closureCount = minOf(closureT0.size, closureT1.size)
        if (closureCount > 0 && jaw >= 0) {
            usedClosures = closureCount
            val env = DoubleArray(frames)
            val attack = 0.07
            val release = 0.05
            for (k in 0 until closureCount) {
                for (f in 0 until frames) {
                    val t = (f + 0.5) / o.fps
                    val up = lower(higher((t - (closureT0[k] - attack)) / attack, 0.0), 1.0)
                    val down = lower(higher(((closureT1[k] + release) - t) / release, 0.0), 1.0)
                    var e = lower(up, down)
                    e = e * e * (3 - 2 * e)
                    env[f] = higher(env[f], e)
                }
                val mid = minOf(maxOf(((closureT0[k] + closureT1[k]) / 2 * o.fps).toInt(), 0), frames - 1)
                env[mid] = 1.0      // at least one frame fully shut
            }
            val close = shape["mouthClose"] ?: -1
            val press = intArrayOf(shape["mouthPressLeft"] ?: -1, shape["mouthPressRight"] ?: -1)
            val openers = IntArray(OPENERS.size) { shape[OPENERS[it]] ?: -1 }
            for (f in 0 until frames) {
                val e = env[f]
                if (!(e > 0)) continue
                val row = f * avatarCount
                for (index in openers)
                    if (index >= 0) s[row + index] *= 1 - e
                val lifted = s[row + jaw] * (1 - 0.5 * e)       // the jaw comes up part of the way...
                s[row + jaw] = lifted
                if (close >= 0) s[row + close] = higher(s[row + close], e * o.sealRatio * lifted)       // ...and the lips cover the rest
                for (index in press)
                    if (index >= 0) s[row + index] = higher(s[row + index], 0.2 * e)
            }
        }

        // 6. Results.
        val melOut = FloatArray(mel.size)
        for (k in mel.indices) melOut[k] = mel[k].toFloat()
        val avatarFrames = FloatArray(s.size)
        for (k in s.indices) avatarFrames[k] = s[k].toFloat()
        return SpeechTake(frames, width, avatarCount, raw, avatarFrames, melOut, melFrames, gain, usedClosures, audio.size, secondsMel, secondsModel)
    }

    /**
     * avc_speech_from_wav: the same from files: a WAV (PCM 8/16/24/32 bit or 32 bit float; several channels are averaged),
     * optionally the clip's closures JSON ({"closures": [{"t0": .., "t1": ..}, ..]}; null or "" for none)
     * and a text file with the avatar's blendshape names, one per line (render data's blendshapes.txt).
     */
    fun fromWav(model: SpeechModel, wavPath: String, closuresJsonPath: String?, avatarNamesPath: String, options: SpeechOptions = SpeechOptions()): SpeechTake {
        val wav = readWavFile(wavPath)
        val t0 = SpeechDoubles()
        val t1 = SpeechDoubles()
        if (closuresJsonPath != null && closuresJsonPath.isNotEmpty()) readClosures(closuresJsonPath, t0, t1)
        val names = linesOf(readText(avatarNamesPath))
        return fromSamples(model, wav.samples, wav.rate, t0.toArray(), t1.toArray(), names, options)
    }

    /** avc_wav_read: a WAV's samples as one channel of floats (-1..1) and the file's own rate, for playing it. */
    fun readWav(path: String): Pair<FloatArray, Double> {
        val wav = readWavFile(path)
        return Pair(wav.samples, wav.rate)
    }
}

// ------------------------------------------------------------------------------------ stream

/**
 * avc_speech_stream: the same steps as Speech.fromSamples, each done as soon as the sound it needs has arrived
 * (a voice being generated or sent over a network while the avatar is already speaking): push the samples as they
 * come and read the frames that have become possible. A frame needs the sound up to about 0.21 s after its own
 * moment (lookahead), so the frames trail the sound that has arrived by that much.
 *
 * Pushed whole or in pieces of any size, a clip gives the same frames as Speech.fromSamples.
 * Use a stream from one thread at a time. sampleRate: of the samples that will be pushed (one channel, -1..1).
 */
class SpeechFrameStream(private val model: SpeechModel, sampleRate: Double, avatarNames: List<String>, options: SpeechOptions = SpeechOptions()) {
    private val o = copyOf(options)
    private val rate: Double
    private val ratio: Double
    private val cutoff: Double
    private val half: Double
    private val resample: Boolean
    private val avatarCount: Int
    private val jaw: Int
    private val close: Int
    private val press: IntArray
    private val openers: IntArray
    private val routes: Array<SpeechRoute>
    private val gain: Double
    private val keep: Double
    private val melConfig = SpeechMelConfig()
    private val maker: SpeechMelMaker

    private val input = SpeechFloats()          // the sound at its own rate, from sample inBase on (only when it must be resampled)
    private var inBase = 0L
    private var inTotal = 0L
    private var made16k = 0L
    private val emph = SpeechDoubles()          // 16 kHz, pre-emphasised, from sample emphBase on
    private var emphBase = 0L
    private var audioTotal = 0L
    private var previous = 0.0                  // the 16 kHz sample before the next one
    private val mel = SpeechDoubles()           // [frame][band], from frame melBase on
    private var melBase = 0
    private var melMade = 0
    private val frames = SpeechFloats()         // every frame made so far, [frame][avatar shape]
    private var framesMade = 0
    private val smooth: DoubleArray             // the frame before, after gain, limit and smoothing (before closures)
    private val t0 = SpeechDoubles()
    private val t1 = SpeechDoubles()
    private var finished = false
    private val scratch = SpeechModel.Scratch()
    private val window = FloatArray(80 * 16)
    private val raw: FloatArray
    private val row: DoubleArray
    private val shut: DoubleArray
    private val piece = DoubleArray(melConfig.nFft)

    init {
        var config = SpeechConfig()
        val configPath = o.configPath
        if (configPath != null && configPath.isNotEmpty()) config = readConfig(configPath, o)
        o.configPath = null
        if (!(o.fps > 0) || !(sampleRate > 0)) throw CoreException("speech: frame rate and sample rate must be positive")
        rate = sampleRate
        resample = abs(sampleRate - 16000) >= 1e-6
        ratio = 16000 / sampleRate
        cutoff = lower(1.0, ratio)
        half = 16 / cutoff
        avatarCount = avatarNames.size
        val shape = shapesByName(avatarNames)
        routes = routesOf(model, config, shape)
        jaw = shape["jawOpen"] ?: -1
        close = shape["mouthClose"] ?: -1
        press = intArrayOf(shape["mouthPressLeft"] ?: -1, shape["mouthPressRight"] ?: -1)
        var found = IntArray(0)
        for (name in OPENERS) {
            val index = shape[name] ?: -1
            if (index >= 0) found += index
        }
        openers = found
        gain = o.jawOpeningMm / (0.1 * o.jawMmPerUnit)
        keep = if (o.smoothMs > 0) exp(-(1000.0 / o.fps) / o.smoothMs) else 0.0
        maker = SpeechMelMaker(melConfig)
        raw = FloatArray(model.width)
        row = DoubleArray(avatarCount)
        smooth = DoubleArray(avatarCount)
        shut = DoubleArray(avatarCount)
    }

    private fun add16k(x: Double) {
        emph.add(x - (if (audioTotal != 0L) melConfig.preemphasis * previous else 0.0))
        previous = x
        ++audioTotal
    }

    // To 16 kHz: the same sum as to16k, for every output sample whose input has all arrived
    // (at the end: for the rest, cut off at the clip's end as there).
    private fun convert(end: Boolean) {
        val limit = if (end) floor(inTotal.toDouble() * ratio).toLong() else Long.MAX_VALUE
        val x = input.v
        while (made16k < limit) {
            val at = made16k.toDouble() / ratio
            var sum = 0.0
            val first = ceil(at - half).toLong()
            val last = floor(at + half).toLong()
            if (!end && last > inTotal - 1) break
            var j = maxOf(0L, first)
            val to = minOf(inTotal - 1, last)
            while (j <= to) {
                val t = j.toDouble() - at
                val s = cutoff * t
                val sinc = if (abs(s) < 1e-12) 1.0 else sin(PI * s) / (PI * s)
                sum += x[(j - inBase).toInt()] * cutoff * sinc * (0.5 + 0.5 * cos(PI * t / half))
                j++
            }
            add16k(sum)
            ++made16k
        }
        val needed = maxOf(0L, ceil(made16k.toDouble() / ratio - half).toLong())       // the next sample's first input
        if (needed > inBase + 4096) {
            input.dropFirst((needed - inBase).toInt())
            inBase = needed
        }
    }

    private fun makeMel(end: Boolean) {
        val n = melConfig.nFft.toLong()
        val hop = melConfig.hop.toLong()
        val total = if (end) 1 + audioTotal / hop else Long.MAX_VALUE
        while (melMade.toLong() < total) {
            val centre = melMade.toLong() * hop
            if (!end && centre + n / 2 > audioTotal) break
            val from = centre - n / 2 - emphBase
            val known = audioTotal - emphBase
            val sound = emph.v
            var k = 0
            while (k < n) {
                val index = from + k
                piece[k] = if (index + emphBase >= 0 && index < known) sound[index.toInt()] else 0.0
                k++
            }
            val at = mel.grow(melConfig.mels)
            maker.frame(piece, 0, mel.v, at)
            ++melMade
        }
        val needed = maxOf(0L, melMade.toLong() * hop - n / 2)
        if (needed > emphBase + 4096) {
            emph.dropFirst((needed - emphBase).toInt())
            emphBase = needed
        }
    }

    private fun startOf(frame: Int): Int = (frame.toDouble() * (80.0 / o.fps)).toInt()

    private fun makeFrames(end: Boolean) {
        val window = 16
        while (startOf(framesMade) + window <= melMade) emit(startOf(framesMade), false)
        if (end) {
            if (melMade < window) throw CoreException("speech: the clip is too short (under 0.2 s)")
            emit(maxOf(0, melMade - window), true)         // the last window ends where the clip ends
        }
        // What the next frame can still need: its own window, or the last 16 mel frames if the clip ends here.
        val needed = maxOf(0, minOf(startOf(framesMade), melMade - window))
        if (needed > melBase + 256) {
            mel.dropFirst((needed - melBase) * melConfig.mels)
            melBase = needed
        }
    }

    private fun emit(start: Int, last: Boolean) {
        val f = framesMade
        val melRows = mel.v
        var m = 0
        while (m < 80) {
            var t = 0
            while (t < 16) {
                window[m * 16 + t] = melRows[(start + t - melBase) * 80 + m].toFloat()
                t++
            }
            m++
        }
        model.run(window, raw, 0, scratch)
        java.util.Arrays.fill(row, 0.0)
        for (r in routes) row[r.shape] += r.weight * raw[r.output].toDouble()
        if (jaw >= 0) row[jaw] *= gain
        if (o.clamp)
            for (i in 0 until avatarCount) row[i] = lower(higher(row[i], 0.0), 1.0)
        if (o.smoothMs > 0 && f > 0)
            for (i in 0 until avatarCount) row[i] = keep * smooth[i] + (1 - keep) * row[i]
        System.arraycopy(row, 0, smooth, 0, avatarCount)
        // M/B/P: how far the lips must be shut in this frame, from the closures known by now.
        var e = 0.0
        if (jaw >= 0) {
            val attack = 0.07
            val release = 0.05
            val t = (f + 0.5) / o.fps
            for (k in 0 until t0.size) {
                val up = lower(higher((t - (t0.v[k] - attack)) / attack, 0.0), 1.0)
                val down = lower(higher(((t1.v[k] + release) - t) / release, 0.0), 1.0)
                val x = lower(up, down)
                e = higher(e, x * x * (3 - 2 * x))
                val mid = maxOf(((t0.v[k] + t1.v[k]) / 2 * o.fps).toInt(), 0)
                if (mid == f || (last && mid > f)) e = 1.0      // at least one frame fully shut
            }
        }
        System.arraycopy(row, 0, shut, 0, avatarCount)
        if (e > 0) {
            for (i in openers) shut[i] *= 1 - e
            val lifted = shut[jaw] * (1 - 0.5 * e)
            shut[jaw] = lifted
            if (close >= 0) shut[close] = higher(shut[close], e * o.sealRatio * lifted)
            for (i in press)
                if (i >= 0) shut[i] = higher(shut[i], 0.2 * e)
        }
        for (i in 0 until avatarCount) frames.add(shut[i].toFloat())
        ++framesMade
    }

    private fun advance(end: Boolean) {
        if (resample) convert(end)
        makeMel(end)
        makeFrames(end)
    }

    /**
     * Seconds (from the stream's start) during which the lips must be shut (M/B/P). It shapes the frames
     * made from now on, so it has to arrive before the sound about 0.3 s ahead of it does.
     */
    fun addClosure(t0: Double, t1: Double) {
        this.t0.add(t0)
        this.t1.add(t1)
    }

    /** All the closures of a clip's closures JSON (as Speech.fromWav reads it). Returns how many. */
    fun addClosuresJson(path: String): Int {
        val before = t0.size
        readClosures(path, t0, t1)
        return t0.size - before
    }

    /** More sound: `count` samples from samples[offset] on. Returns the number of frames made so far, or -1 on failure. */
    fun push(samples: FloatArray, count: Int = samples.size, offset: Int = 0): Int {
        if (finished) return -1
        try {
            if (resample) {
                input.add(samples, offset, count)
                inTotal += count
            } else {
                for (i in 0 until count) add16k(samples[offset + i].toDouble())
            }
            advance(false)
            return framesMade
        } catch (e: Exception) {
            return -1
        }
    }

    /** No more sound will come: makes the frames the clip's end allows. Returns the number of frames in all. */
    fun finish(): Int {
        if (finished) return framesMade
        try {
            advance(true)
            finished = true
            return framesMade
        } catch (e: CoreException) {
            finished = true
            throw e
        }
    }

    val frameCount: Int get() = framesMade

    /** Copies frames [first, first + count) that exist, in the avatar's order, to `out`; returns how many. */
    fun read(first: Int, count: Int, out: FloatArray): Int {
        if (first < 0 || count <= 0) return 0
        val n = minOf(count, framesMade - first)
        if (n <= 0) return 0
        System.arraycopy(frames.v, first * avatarCount, out, 0, n * avatarCount)
        return n
    }

    val fps: Double get() = o.fps

    /** Seconds of sound after a frame's own moment that must have arrived before the frame can be made. */
    val lookahead: Double
        get() {
            val c = melConfig
            // A frame's window is 16 mel frames from (at most one mel frame before) its own moment; the last of
            // them reaches half an FFT window further; resampling needs a few samples more.
            val seconds = (16.0 * c.hop + c.nFft / 2.0) / c.sampleRate
            return seconds + (if (resample) (half + 1) / rate else 0.0)
        }
}
