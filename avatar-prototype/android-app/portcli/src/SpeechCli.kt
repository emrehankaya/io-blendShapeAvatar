// Turns a speech clip into blendshape weights (as the phone apps do), on the Mac.
// Kotlin twin of core/tools/speech_cli.cpp: the same arguments, the same arrays in out.pack, the same checks of
// itself with the same exit codes, the same printed lines.
//
//   speech_cli <speech_model.pack> <in.wav> <blendshapes.txt> <out.pack> [closures.json|-] [rig.txt|-] [speech_model.txt]
//
// out.pack: model_scores [frames, model width], avatar_frames [frames, avatar width], mel [80, mel
// frames], and what the layered controller (Controller.kt) gives with this take as its
// speech layer and blinks on top: control_times [n], control_clip_times [n], control_weights
// [n, avatar width]; the same clip handed over as a stream (stream_frames); the WAV as it was read
// (wav_samples, wav_rate). Compare with tools/compare_speech.py; tests/run.py runs it on its own clips.
//
// The program checks itself as it goes: the streamed clip must give the take's frames exactly, no
// frame may wait longer than the stream's stated look-ahead, and a controller fed a few frames at a
// time must agree with one given the whole clip. If any of that fails it says so and exits with 3.
//
// Only here, for timing: with the environment variable PORT_REPEAT set to a number, the take is made that many
// times more in the same process at the end, and each one's times are printed (the JVM is warm by then).
package portcli

import com.emrehan.avatarproto.core.Brows
import com.emrehan.avatarproto.core.CoreException
import com.emrehan.avatarproto.core.FaceLayers
import com.emrehan.avatarproto.core.Pack
import com.emrehan.avatarproto.core.PackArray
import com.emrehan.avatarproto.core.Speech
import com.emrehan.avatarproto.core.SpeechFrameStream
import com.emrehan.avatarproto.core.SpeechModel
import com.emrehan.avatarproto.core.SpeechOptions
import com.emrehan.avatarproto.core.SpeechTake
import com.emrehan.avatarproto.core.writePack
import java.io.File
import java.math.BigDecimal
import java.math.MathContext
import java.math.RoundingMode
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.sin
import kotlin.system.exitProcess

// std::max as the C++ has it (the first value unless the second is larger).
private fun speechCliHigher(a: Double, b: Double): Double = if (a < b) b else a

// A number as C's printf writes it with "%.3g".
private fun speechCliG3(v: Double): String {
    if (v.isNaN()) return "nan"
    if (v.isInfinite()) return if (v < 0) "-inf" else "inf"
    if (v == 0.0) return if (1 / v < 0) "-0" else "0"
    val r = BigDecimal(v).round(MathContext(3, RoundingMode.HALF_EVEN)).stripTrailingZeros()
    val exponent = r.precision() - r.scale() - 1
    if (exponent >= -4 && exponent < 3) return r.toPlainString()
    val digits = r.unscaledValue().abs().toString()
    val text = StringBuilder()
    if (r.signum() < 0) text.append('-')
    text.append(digits[0])
    if (digits.length > 1) text.append('.').append(digits, 1, digits.length)
    text.append('e').append(if (exponent < 0) '-' else '+')
    if (abs(exponent) < 10) text.append('0')
    text.append(abs(exponent))
    return text.toString()
}

// A number as C's printf writes it with "%.<places>f".
private fun speechCliFixed(v: Double, places: Int): String {
    if (v.isNaN()) return "nan"
    if (v.isInfinite()) return if (v < 0) "-inf" else "inf"
    val r = BigDecimal(v).setScale(places, RoundingMode.HALF_EVEN)
    return (if (r.signum() == 0 && (v < 0 || 1 / v < 0)) "-" else "") + r.toPlainString()
}

// The C++ program keeps a message in 256 bytes, so it prints at most 255 of them.
private fun speechCliError(e: Exception) {
    val message = (e.message ?: e.toString()).toByteArray(Charsets.UTF_8)
    System.out.flush()
    System.err.write("error: ".toByteArray(Charsets.UTF_8))
    System.err.write(message, 0, minOf(message.size, 255))
    System.err.write('\n'.code)
    System.err.flush()
}

// The lines of a file that are not empty; none when it cannot be read.
private fun speechCliLines(path: String): List<String> {
    val text = try {
        String(File(path).readBytes(), Charsets.UTF_8)
    } catch (e: java.io.IOException) {
        return emptyList()
    }
    val out = ArrayList<String>()
    var from = 0
    while (from < text.length) {
        var to = text.indexOf('\n', from)
        if (to < 0) to = text.length
        if (to > from) out.add(text.substring(from, to))
        from = to + 1
    }
    return out
}

// Floats collected one after another (std::vector<float> in the C++).
private class SpeechCliFloats {
    var v = FloatArray(1024)
    var size = 0

    fun add(x: Float) {
        if (size == v.size) v = v.copyOf(2 * size)
        v[size++] = x
    }

    fun add(x: FloatArray) {
        for (value in x) add(value)
    }

    fun toArray(): FloatArray = v.copyOf(size)
}

// An array of floats for the pack: the first values of `values`, as many as the shape holds.
private fun speechCliF32(shape: IntArray, values: FloatArray): PackArray {
    var count = 1
    for (s in shape) count *= s
    return PackArray.floats(shape, if (values.size == count) values else values.copyOf(count))
}

// A row's value, or not a number where the avatar has no such shape.
private fun speechCliAt(row: FloatArray, i: Int): Float = if (i >= 0) row[i] else Float.NaN

fun main(args: Array<String>) {
    // argv(i) is the C++ program's argv[i]: its argv[0] is the program itself.
    val argc = args.size + 1
    fun argv(i: Int): String = args[i - 1]
    if (argc < 5) {
        System.err.println("usage: speech_cli <speech_model.pack> <in.wav> <blendshapes.txt> <out.pack> [closures.json|-] [rig.txt|-] [speech_model.txt]")
        exitProcess(2)
    }
    val model = try {
        SpeechModel.load(argv(1))
    } catch (e: CoreException) {
        speechCliError(e)
        exitProcess(1)
    }
    val options = SpeechOptions()
    fun given(i: Int): Boolean = argc > i && argv(i) != "-"
    if (argc > 7) options.configPath = argv(7)
    if (given(6)) {
        val rig = Speech.Words(try {
            String(File(argv(6)).readBytes(), Charsets.UTF_8)
        } catch (e: java.io.IOException) {
            ""
        })
        options.jawMmPerUnit = rig.double(options.jawMmPerUnit)
        options.sealRatio = rig.double(options.sealRatio)
        if (rig.failed) {
            System.err.println("error: cannot read two numbers from ${argv(6)}")
            exitProcess(1)
        }
    }
    var failures = 0
    val take: SpeechTake = try {
        Speech.fromWav(model, argv(2), if (given(5)) argv(5) else null, argv(3), options)
    } catch (e: CoreException) {
        speechCliError(e)
        exitProcess(1)
    }
    val out = Pack()
    val frames = take.frameCount
    out["model_scores"] = speechCliF32(intArrayOf(frames, take.modelWidth), take.modelScores)
    out["avatar_frames"] = speechCliF32(intArrayOf(frames, take.avatarWidth), take.avatarFrames)
    out["mel"] = speechCliF32(intArrayOf(80, take.melFrames), take.mel)
    // The controller as the apps use it: the take as a clip that starts 0.5 s in, blinks on top,
    // looked at 60 times a second (a quarter of a refresh off the frame boundaries, so rounding
    // cannot decide which frame a moment belongs to) until a second after the clip has ended.
    run {
        val names = speechCliLines(argv(3))
        val speech = FaceLayers.FACE_SPEECH
        val live = FaceLayers.FACE_LIVE
        var c = FaceLayers.face(names)
        c.setClip(speech, take.avatarFrames, take.frameCount, options.fps)
        val length = take.frameCount / options.fps
        val times = SpeechCliFloats()
        val clipTimes = SpeechCliFloats()
        val weights = SpeechCliFloats()
        val row = FloatArray(names.size)
        var i = 0
        while (i / 60.0 < length + 1.5) {
            val now = (i + 0.25) / 60.0
            var heard = now - 0.5
            if (heard < 0 || heard >= length) heard = -1.0
            c.setClipTime(speech, heard)
            c.evaluate(now, row)
            times.add(now.toFloat())
            clipTimes.add(heard.toFloat())
            weights.add(row)
            ++i
        }

        // The live layer: a "tracker" that reports, 30 times a second and in ARKit's spelling, a jaw that
        // opens and closes and a wink of the person's left eye, from 1 s to 3 s; the avatar mirrors it.
        // Looked at 60 times a second for 4.5 s, with nothing playing.
        run {
            c = FaceLayers.face(names)
            val tracked = listOf("jawOpen", "eyeBlink_L", "mouthSmile_R", "noSuchShape")
            val liveTimes = SpeechCliFloats()
            val liveWeights = SpeechCliFloats()
            val liveActivity = SpeechCliFloats()
            for (k in 0 until 270) {
                val now = (k + 0.25) / 60.0
                if (now >= 1 && now < 3 && k % 2 == 0) {
                    val fed = floatArrayOf((0.5 + 0.5 * sin(now * 6)).toFloat(), 1.0f, 0.4f, 0.9f)
                    c.setLive(live, tracked, fed, true, 4)
                }
                c.evaluate(now, row)
                liveTimes.add(now.toFloat())
                liveActivity.add(c.liveActivity(live))
                liveWeights.add(row)
            }
            // The same tracker with the person's face at rest measured first: a jaw that rests at 0.2 and the
            // person's left eye at 0.1. Held at rest the avatar must rest; half-way between rest and full it must be
            // half-way; full must stay full; and the rest belongs to the mirrored side like the values do.
            run {
                c = FaceLayers.face(names)
                val restNames = listOf("jawOpen", "eyeBlink_L")
                val restValues = floatArrayOf(0.2f, 0.1f)
                c.setLiveRest(live, restNames, restValues, true, 2)
                val jaw = c.shapeIndex("jawOpen")
                val right = c.shapeIndex("eyeBlinkRight")
                val left = c.shapeIndex("eyeBlinkLeft")
                val cases = arrayOf(floatArrayOf(0.2f, 0.1f, 0.0f, 0.0f), floatArrayOf(0.6f, 0.55f, 0.5f, 0.5f), floatArrayOf(1.0f, 1.0f, 1.0f, 1.0f), floatArrayOf(0.05f, 0.0f, 0.0f, 0.0f))
                var now = 0.0
                var worst = 0.0
                for (one in cases) {
                    for (k in 0 until 90) {              // a second and a half of the same measurement, for the smoothing to settle
                        now += 1 / 60.0
                        val fed = floatArrayOf(one[0], one[1])
                        c.setLive(live, restNames, fed, true, 2)
                        c.evaluate(now, row)
                    }
                    worst = speechCliHigher(worst, abs(speechCliAt(row, jaw) - one[2]).toDouble())
                    worst = speechCliHigher(worst, abs(speechCliAt(row, right) - one[3]).toDouble())
                    worst = speechCliHigher(worst, speechCliAt(row, left).toDouble())     // nothing was said about the person's right eye
                }
                print("live layer with a measured rest: largest difference from the expected weights ${speechCliG3(worst)}\n")
                if (jaw < 0 || right < 0 || left < 0 || worst > 1e-4) {
                    System.err.print("SELF-CHECK FAILED: the live layer does not count from the measured rest (${speechCliG3(worst)})\n")
                    ++failures
                }
            }
            // Lids with a gain, for a tracker whose blink stops well short of 1 for a shut eye: counted from the rest,
            // multiplied, and never past shut; a jaw with a gain may pass 1.
            run {
                c = FaceLayers.face(names)
                val lidNames = listOf("eyeBlink_L", "eyeBlink_R", "jawOpen")
                val lidRest = floatArrayOf(0.18f, 0.18f, 0.0f)
                val lidGains = floatArrayOf(2.4f, 2.4f, 1.5f)
                c.setLiveRest(live, lidNames, lidRest, true, 3)
                c.setLiveGains(live, lidNames, lidGains, true, 3)
                val jaw = c.shapeIndex("jawOpen")
                val right = c.shapeIndex("eyeBlinkRight")
                val left = c.shapeIndex("eyeBlinkLeft")
                // fed: the person's left lid, right lid, jaw; expected: the avatar's right lid, left lid, jaw
                val cases = arrayOf(
                    floatArrayOf(0.18f, 0.18f, 0.0f, 0.0f, 0.0f, 0.0f), floatArrayOf(0.385f, 0.18f, 0.5f, 0.6f, 0.0f, 0.75f),
                    floatArrayOf(0.6f, 0.53f, 1.0f, 1.0f, 1.0f, 1.5f), floatArrayOf(1.0f, 0.1f, 0.2f, 1.0f, 0.0f, 0.3f),
                )
                var now = 0.0
                var worst = 0.0
                for (one in cases) {
                    for (k in 0 until 90) {
                        now += 1 / 60.0
                        val fed = floatArrayOf(one[0], one[1], one[2])
                        c.setLive(live, lidNames, fed, true, 3)
                        c.evaluate(now, row)
                    }
                    worst = speechCliHigher(worst, abs(speechCliAt(row, right) - one[3]).toDouble())
                    worst = speechCliHigher(worst, abs(speechCliAt(row, left) - one[4]).toDouble())
                    worst = speechCliHigher(worst, abs(speechCliAt(row, jaw) - one[5]).toDouble())
                }
                print("live layer's lids with a gain (never past shut): largest difference from the expected weights ${speechCliG3(worst)}\n")
                if (jaw < 0 || right < 0 || left < 0 || worst > 1e-4) {
                    System.err.print("SELF-CHECK FAILED: the live layer's lids with a gain are not as expected (${speechCliG3(worst)})\n")
                    ++failures
                }
            }
            // Brows. The tracker gives one value for both inner brows; an avatar with a shape for each side must get it on
            // the side whose outer brow is up, and on both when the outer brows are level. Gains multiply what is left
            // after the rest is taken off. Mirrored: the person's left is the avatar's right.
            run {
                val browShapes = listOf("browInnerUp", "browInnerUpLeft", "browInnerUpRight", "browOuterUpLeft", "browOuterUpRight", "browDownLeft", "jawOpen")
                c = FaceLayers.face(browShapes)
                val told = listOf("browInnerUp", "browOuterUp_L", "browOuterUp_R", "browDown_R", "jawOpen")
                val gains = floatArrayOf(2.0f, 1.5f, 1.5f, 1.25f)
                val rests = floatArrayOf(0.2f, 0.0f, 0.0f, 0.2f, 0.0f)
                c.setLiveGains(live, told, gains, true, 4)
                c.setLiveRest(live, told, rests, true, 5)
                // fed: inner, the person's left outer, right outer, right down, jaw; expected: merged, inner left, inner right, outer left, outer right, down left, jaw
                val cases = arrayOf(
                    floatArrayOf(0.6f, 0.0f, 0.0f, 0.2f, 0.3f, 0f, 1.0f, 1.0f, 0f, 0f, 0f, 0.3f),                           // both inner brows, outer level
                    floatArrayOf(0.6f, 0.85f, 0.05f, 0.2f, 0.0f, 0f, 0.2f, 1.0f, 0.075f, 1.275f, 0f, 0f),                   // the person's left brow: the avatar's right
                    floatArrayOf(0.6f, 0.05f, 0.85f, 0.6f, 0.0f, 0f, 1.0f, 0.2f, 1.275f, 0.075f, 0.625f, 0f),               // the person's right brow, and that side's brow down
                    floatArrayOf(0.2f, 0.4f, 0.4f, 0.2f, 1.0f, 0f, 0f, 0f, 0.6f, 0.6f, 0f, 1.0f),                           // inner at rest
                )
                val browRow = FloatArray(7)
                var now = 0.0
                var worst = 0.0
                for (one in cases) {
                    for (k in 0 until 90) {
                        now += 1 / 60.0
                        c.setLive(live, told, one, true, 5)
                        c.evaluate(now, browRow)
                    }
                    for (k in 0 until 7) worst = speechCliHigher(worst, abs(browRow[k] - one[5 + k]).toDouble())
                }
                // An avatar with one shape for both inner brows gets the value there, with its gain; and without gains nothing changes.
                val plainShapes = listOf("browInnerUp", "browOuterUpLeft")
                c = FaceLayers.face(plainShapes)
                c.setLiveGains(live, told, gains, true, 4)
                val fed = floatArrayOf(0.5f, 0.0f, 0.8f, 0.0f, 0.0f)
                for (k in 0 until 90) {
                    now += 1 / 60.0
                    c.setLive(live, told, fed, true, 5)
                    c.evaluate(now, browRow)
                }
                worst = speechCliHigher(speechCliHigher(worst, abs(browRow[0] - 1.0f).toDouble()), abs(browRow[1] - 1.2f).toDouble())
                c.setLiveGains(live, null, null, true, 0)
                for (k in 0 until 90) {
                    now += 1 / 60.0
                    c.setLive(live, told, fed, true, 5)
                    c.evaluate(now, browRow)
                }
                worst = speechCliHigher(speechCliHigher(worst, abs(browRow[0] - 0.5f).toDouble()), abs(browRow[1] - 0.8f).toDouble())
                print("live layer's brows (one inner value shared between the sides, gains): largest difference from the expected weights ${speechCliG3(worst)}\n")
                if (worst > 1e-4) {
                    System.err.print("SELF-CHECK FAILED: the live layer's brows are not as expected (${speechCliG3(worst)})\n")
                    ++failures
                }
            }
            // The brows from a picture of the face. A tracker that gives both outer brows the same value whichever brow
            // is up (ARKit did), or misses a raise, is put right by how high each brow stands in the picture.
            run {
                val browShapes = listOf("browInnerUpLeft", "browInnerUpRight", "browOuterUpLeft", "browOuterUpRight")
                c = FaceLayers.face(browShapes)
                val told = listOf("browInnerUp", "browOuterUp_L", "browOuterUp_R")
                val gains = floatArrayOf(2.0f, 1.5f, 1.5f)
                c.setLiveGains(live, told, gains, true, 3)
                // fed: inner, the person's left outer, right outer; the picture: rise of the person's left brow (outer half, inner
                // half) and of the right, seen; expected: inner left, inner right, outer left, outer right (the avatar's, mirrored)
                val cases = arrayOf(
                    floatArrayOf(0.6f, 0.6f, 0.6f, 0.065f, 0.0875f, 0.015f, 0.015f, 1f, 0f, 1.2f, 0f, 0.9f),               // the tracker says both, the picture the person's left
                    floatArrayOf(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.065f, 0.0875f, 1f, 1.0f, 0f, 0.75f, 0f),                  // the tracker saw nothing, the picture the person's right half up
                    floatArrayOf(0.8f, 0.7f, 0.7f, 0.10f, 0.12f, 0.09f, 0.11f, 1f, 1.6f, 1.6f, 1.125f, 1.275f),            // both up; the picture sees the outer halves higher than the tracker
                    floatArrayOf(0.5f, 0.4f, 0.4f, 0.01f, -0.02f, 0.0f, 0.01f, 1f, 1.0f, 1.0f, 0.6f, 0.6f),                // the picture sees no rise: as the tracker says
                    floatArrayOf(0.6f, 0.6f, 0.6f, 0.075f, 0.075f, 0.039f, 0.039f, 1f, 0.6f, 1.2f, 0.45f, 0.9f),           // the right up 0.4 as far as the left: half a share
                    floatArrayOf(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.115f, 0.01f, 1f, 0f, 0f, 1.5f, 0f),                       // an arched brow: its outer half up, its inner half not
                    floatArrayOf(0.6f, 0.85f, 0.05f, 0.14f, 0.14f, 0.14f, 0.14f, 0f, 0.24f, 1.2f, 0.075f, 1.275f),         // no picture: the outer brows decide, as before
                )
                val browRow = FloatArray(4)
                var now = 0.0
                var worst = 0.0
                for (one in cases) {
                    c.setLiveBrows(live, one.copyOfRange(3, 7), one[7].toInt() != 0, true)
                    for (k in 0 until 90) {
                        now += 1 / 60.0
                        c.setLive(live, told, one, true, 3)
                        c.evaluate(now, browRow)
                    }
                    for (k in 0 until 4) worst = speechCliHigher(worst, abs(browRow[k] - one[8 + k]).toDouble())
                }
                // How high the brows stand: a made-up face whose left brow is 0.35 (outer half) and 0.45 (inner half) of the eyes'
                // distance above the eyes and whose right brow 0.25 and 0.35, turned, tilted, scaled, moved and flipped (a picture's
                // y points down): the heights must not change.
                val face = FloatArray(478 * 3)
                fun put(at: Int, x: Float, y: Float, z: Float) {
                    face[3 * at] = x
                    face[3 * at + 1] = y
                    face[3 * at + 2] = z
                }
                put(33, -45f, 0f, 0f)
                put(133, -15f, 0f, 0f)
                put(362, 15f, 0f, 0f)
                put(263, 45f, 0f, 0f)
                put(168, 0f, 5f, 3f)
                put(2, 0f, -40f, 3f)
                val halves = arrayOf(intArrayOf(300, 293, 276, 283), intArrayOf(296, 336, 295, 285), intArrayOf(70, 63, 46, 53), intArrayOf(66, 107, 65, 55))
                val truth = floatArrayOf(0.35f, 0.45f, 0.25f, 0.35f)
                for (h in 0 until 4)
                    for (k in 0 until 4) {
                        val d = k.toFloat() - 1.5f
                        put(halves[h][k], (if (h < 2) 30.0f else -30.0f) + 3 * d, 60 * truth[h] + 0.5f * d, d)
                    }
                var heights = floatArrayOf(0f, 0f, 0f, 0f)
                var bad = 0
                var measured = Brows.heights(face)
                if (measured == null) ++bad else heights = measured
                var off = 0.0
                for (h in 0 until 4) off = speechCliHigher(off, abs(heights[h] - truth[h]).toDouble())
                val yaw = 0.44
                val pitch = -0.26
                val roll = 0.17
                for (k in 0 until 478) {
                    val x = face[3 * k].toDouble()
                    val y = face[3 * k + 1].toDouble()
                    val z = face[3 * k + 2].toDouble()
                    val x1 = cos(yaw) * x + sin(yaw) * z
                    val z1 = -sin(yaw) * x + cos(yaw) * z
                    val y2 = cos(pitch) * y - sin(pitch) * z1
                    val z2 = sin(pitch) * y + cos(pitch) * z1
                    val x3 = cos(roll) * x1 - sin(roll) * y2
                    val y3 = sin(roll) * x1 + cos(roll) * y2
                    put(k, (3.7 * x3 + 210).toFloat(), (-3.7 * y3 + 480).toFloat(), (3.7 * z2 - 60).toFloat())
                }
                measured = Brows.heights(face)
                if (measured == null) ++bad else heights = measured
                for (h in 0 until 4) off = speechCliHigher(off, abs(heights[h] - truth[h]).toDouble())
                // Where a brow rests, from what it did: at 0.30 three fifths of the time, raised to 0.42 a quarter of it, pulled down
                // to 0.25 for the rest. Raises held early on must not be taken for the rest either.
                val seenHeights = SpeechCliFloats()
                for (k in 0 until 12) seenHeights.add(0.42f)
                for (k in 0 until 30) seenHeights.add(0.30f)
                for (k in 0 until 8) seenHeights.add(0.25f)
                off = speechCliHigher(
                    speechCliHigher(off, abs(Brows.restingValue(seenHeights.v, seenHeights.size) - 0.30f).toDouble()),
                    abs(Brows.restingValue(seenHeights.v, 0)).toDouble(),
                )
                // Lips that part further than the tracker means: mouthClose is added per unit of the shapes named, after their
                // rest and gain; mirrored names; forgotten again with count 0.
                var sealOff = 0.0
                run {
                    val shapes = listOf("mouthClose", "mouthFunnel", "noseSneerLeft", "noseSneerRight", "jawOpen")
                    c = FaceLayers.face(shapes)
                    val fedNames = listOf("mouthClose", "mouthFunnel", "noseSneer_L", "noseSneer_R", "jawOpen")
                    val sealed = listOf("mouthFunnel", "noseSneer_L")
                    val perUnit = floatArrayOf(0.1f, 0.2f)
                    val rests = floatArrayOf(0f, 0.2f, 0f, 0f, 0f)
                    val fed = floatArrayOf(0.05f, 0.6f, 0.5f, 0.9f, 0.3f)
                    c.setLiveSeal(live, sealed, perUnit, 1.0f, true, 2)
                    c.setLiveRest(live, fedNames, rests, true, 5)
                    val sealRow = FloatArray(5)
                    for (k in 0 until 90) {
                        now += 1 / 60.0
                        c.setLive(live, fedNames, fed, true, 5)
                        c.evaluate(now, sealRow)
                    }
                    // funnel (0.6 - 0.2) / 0.8 = 0.5; the person's left sneer is the avatar's right: 0.5; mouthClose 0.05 + 0.1 * 0.5 + 0.2 * 0.5
                    val expected = floatArrayOf(0.2f, 0.5f, 0.9f, 0.5f, 0.3f)
                    for (k in 0 until 5) sealOff = speechCliHigher(sealOff, abs(sealRow[k] - expected[k]).toDouble())
                    // No more than the most allowed: 0.15 would be added, 0.04 is.
                    c.setLiveSeal(live, sealed, perUnit, 0.04f, true, 2)
                    for (k in 0 until 90) {
                        now += 1 / 60.0
                        c.setLive(live, fedNames, fed, true, 5)
                        c.evaluate(now, sealRow)
                    }
                    sealOff = speechCliHigher(sealOff, abs(sealRow[0] - 0.09f).toDouble())
                    c.setLiveSeal(live, null, null, 0.04f, true, 0)
                    for (k in 0 until 90) {
                        now += 1 / 60.0
                        c.setLive(live, fedNames, fed, true, 5)
                        c.evaluate(now, sealRow)
                    }
                    sealOff = speechCliHigher(sealOff, abs(sealRow[0] - 0.05f).toDouble())
                }
                print("live layer's lips shut where the avatar parts them further than the tracker means: largest difference from the expected weights ${speechCliG3(sealOff)}\n")
                if (sealOff > 1e-4) {
                    System.err.print("SELF-CHECK FAILED: the live layer's lip seal is not as expected (${speechCliG3(sealOff)})\n")
                    ++failures
                }
                print("live layer's brows from a picture: largest difference from the expected weights ${speechCliG3(worst)}, " +
                    "from the brows' heights on a turned face ${speechCliG3(off)}\n")
                if (worst > 1e-4 || off > 1e-4 || bad != 0) {
                    System.err.print("SELF-CHECK FAILED: the brows from a picture are not as expected (${speechCliG3(worst)}, ${speechCliG3(off)})\n")
                    ++failures
                }
            }
            out["live_times"] = speechCliF32(intArrayOf(liveTimes.size), liveTimes.toArray())
            out["live_activity"] = speechCliF32(intArrayOf(liveTimes.size), liveActivity.toArray())
            out["live_weights"] = speechCliF32(intArrayOf(liveTimes.size, names.size), liveWeights.toArray())
        }
        out["control_times"] = speechCliF32(intArrayOf(times.size), times.toArray())
        out["control_clip_times"] = speechCliF32(intArrayOf(times.size), clipTimes.toArray())
        out["control_weights"] = speechCliF32(intArrayOf(times.size, names.size), weights.toArray())
    }
    // The same clip as a stream: pushed in pieces of uneven sizes (from one sample to a quarter of a
    // second), then whole in one piece, then in tenths of a second. All must give the frames the take has. While the pieces come
    // in, every frame must exist by the time the sound has arrived up to its own moment plus the
    // look-ahead the stream states.
    run {
        val names = speechCliLines(argv(3))
        val samples: FloatArray
        val rate: Double
        try {
            val wav = Speech.readWav(argv(2))
            samples = wav.first
            rate = wav.second
        } catch (e: CoreException) {
            speechCliError(e)
            exitProcess(1)
        }
        val count = samples.size
        val sizes = intArrayOf(1, 37, 160, 1024, 4000, 311, 2, 799, 3200, 53)
        var streamed = FloatArray(0)
        val ways = arrayOf("in uneven pieces", "in one piece", "in tenths of a second")
        for (way in 0 until 3) {
            val whole = way == 1
            val stream = try {
                SpeechFrameStream(model, rate, names, options)
            } catch (e: CoreException) {
                speechCliError(e)
                exitProcess(1)
            }
            if (given(5)) {
                try {
                    stream.addClosuresJson(argv(5))
                } catch (e: CoreException) {
                    // as the C++ program: gone unnoticed
                }
            }
            val lookahead = stream.lookahead
            val fps = stream.fps
            var worstWait = 0.0
            var worstPush = 0.0
            var late = 0
            var pieces = 0
            var at = 0
            var k = 0
            while (at < count) {
                val n = if (whole) count else minOf(if (way == 2) (rate / 10).toInt() else sizes[k % 10], count - at)
                val began = System.nanoTime()
                val made = stream.push(samples, n, at)
                worstPush = speechCliHigher(worstPush, (System.nanoTime() - began) / 1e9)
                at += n
                if (made < 0) {
                    System.out.flush()
                    System.err.print("error: the stream refused a piece\n")
                    exitProcess(1)
                }
                // The first frame that does not exist yet: the sound must not have arrived past its moment + look-ahead.
                val arrived = at.toDouble() / rate
                val waitingFor = made / fps + lookahead
                if (arrived > waitingFor + 1e-9) ++late
                worstWait = speechCliHigher(worstWait, arrived - made / fps)
                ++k
                ++pieces
            }
            val total = try {
                stream.finish()
            } catch (e: CoreException) {
                speechCliError(e)
                exitProcess(1)
            }
            val got = FloatArray(total * names.size)
            stream.read(0, total, got)
            var worst = 0.0
            val compared = minOf(total, take.frameCount)
            for (i in 0 until compared * names.size) worst = speechCliHigher(worst, abs(got[i] - take.avatarFrames[i]).toDouble())
            print("stream ${ways[way]}: $total frames (take: ${take.frameCount}), largest difference from the take ${speechCliG3(worst)}; look-ahead ${speechCliFixed(lookahead, 4)} s")
            if (!whole) print("; $pieces pieces, $late of them left a frame waiting longer than the look-ahead (longest wait ${speechCliFixed(worstWait, 4)} s), slowest piece ${speechCliFixed(worstPush * 1000, 2)} ms")
            print("\n")
            if (total != take.frameCount || worst > 0 || late > 0) {
                System.err.print("SELF-CHECK FAILED: the stream ${ways[way]} does not give the take (frames $total vs ${take.frameCount}, difference ${speechCliG3(worst)}, late pieces $late)\n")
                ++failures
            }
            if (way == 0) streamed = got
        }
        out["stream_frames"] = speechCliF32(intArrayOf(if (names.isEmpty()) 0 else streamed.size / names.size, names.size), streamed)

        // The controller with frames appended a few at a time gives what it gives with the whole clip set at once.
        val speech = FaceLayers.FACE_SPEECH
        val wholeClip = FaceLayers.face(names)
        val grown = FaceLayers.face(names)
        wholeClip.setClip(speech, take.avatarFrames, take.frameCount, options.fps)
        var at = 0
        while (at < take.frameCount) {
            grown.appendClip(speech, take.avatarFrames, minOf(7, take.frameCount - at), options.fps, at * names.size)
            at += 7
        }
        val one = FloatArray(names.size)
        val other = FloatArray(names.size)
        var worst = 0.0
        var i = 0
        while (i / 60.0 < take.frameCount / options.fps + 0.5) {
            val now = (i + 0.25) / 60.0
            wholeClip.setClipTime(speech, now)
            grown.setClipTime(speech, now)
            wholeClip.evaluate(now, one)
            grown.evaluate(now, other)
            for (k in names.indices) worst = speechCliHigher(worst, abs(one[k] - other[k]).toDouble())
            ++i
        }
        print("controller with appended frames: largest difference from the whole clip ${speechCliG3(worst)}\n")
        if (worst > 0) {
            System.err.print("SELF-CHECK FAILED: a controller given frames a few at a time differs from one given the whole clip (${speechCliG3(worst)})\n")
            ++failures
        }
        out["wav_samples"] = speechCliF32(intArrayOf(count), samples)
        out["wav_rate"] = speechCliF32(intArrayOf(1), floatArrayOf(rate.toFloat()))
    }
    writePack(argv(4), out)
    print("${take.frameCount} frames (${speechCliFixed(take.sampleCount / 16000.0, 2)} s of audio, ${take.melFrames} mel frames), ${take.modelWidth} values -> " +
        "${take.avatarWidth} avatar shapes, jaw gain ${speechCliFixed(take.jawGain, 4)}, ${take.closureCount} closures; " +
        "mel ${speechCliFixed(take.secondsMel * 1000, 0)} ms, model ${speechCliFixed(take.secondsModel * 1000, 0)} ms\n")
    // Only for timing: the same take again, now that the JVM has compiled what is hot.
    val repeat = System.getenv("PORT_REPEAT")?.toIntOrNull() ?: 0
    for (k in 1..repeat) {
        val began = System.nanoTime()
        val again = Speech.fromWav(model, argv(2), if (given(5)) argv(5) else null, argv(3), options)
        val whole = (System.nanoTime() - began) / 1e9
        print("repeat $k: mel ${speechCliFixed(again.secondsMel * 1000, 2)} ms, model ${speechCliFixed(again.secondsModel * 1000, 2)} ms, the whole take ${speechCliFixed(whole * 1000, 2)} ms\n")
    }
    System.out.flush()
    exitProcess(if (failures != 0) 3 else 0)
}
