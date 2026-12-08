package com.emrehan.avatarproto

import android.util.Log
import com.emrehan.avatarproto.core.AvatarFiles
import com.emrehan.avatarproto.core.Brows
import com.emrehan.avatarproto.core.Capture
import com.emrehan.avatarproto.core.FaceLayers
import com.emrehan.avatarproto.core.Fixture
import com.emrehan.avatarproto.core.HeadTemplate
import com.emrehan.avatarproto.core.PackArray
import com.emrehan.avatarproto.core.Speech
import com.emrehan.avatarproto.core.SpeechFrameStream
import com.emrehan.avatarproto.core.SpeechModel
import com.emrehan.avatarproto.core.SpeechOptions
import com.emrehan.avatarproto.core.Texture
import com.emrehan.avatarproto.core.TextureOptions
import com.emrehan.avatarproto.core.TextureView
import com.emrehan.avatarproto.core.readPack
import com.emrehan.avatarproto.core.writePack
import java.io.File
import java.util.Locale
import java.util.TreeMap
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicLong

/**
 * The work the phone does on a capture and on speech (fit, texture, avatar files, speech to weights, the
 * layered face), in one of its two writings: this app's own Kotlin (the core package) or the shared C++
 * code (Native). The drawing is the shared Filament renderer either way.
 *
 * Every function here has the name, the arguments and the result of the one in Native, so the screens
 * call Core and never know which writing answered. `--ez shared true` at launch chooses the C++.
 */
object Core {
    /** true: this app's own Kotlin does the work; false: the shared C++ code. */
    @Volatile var kotlin = true
    val writing: String get() = if (kotlin) "Kotlin" else "C++"

    private val handles = ConcurrentHashMap<Long, Any>()
    private val nextHandle = AtomicLong(1)
    private fun keep(thing: Any): Long = nextHandle.getAndIncrement().also { handles[it] = thing }

    private fun line(format: String, vararg values: Any?) = String.format(Locale.US, format, *values)

    // ---- from a capture to an avatar

    /** Runs the fit on a recorded capture and reports the timings as one line of text. */
    fun runFixture(templatePath: String, fixturePath: String, useDepth: Boolean, repeat: Int): String {
        if (!kotlin) return Native.runFixture(templatePath, fixturePath, useDepth, repeat)
        return try {
            val t = Fixture.run(templatePath, fixturePath, useDepth, repeat, null)
            line("%s: template %.0f ms, fit %.0f ms, free surface %.0f ms, coefficient rms %.3f", if (useDepth) "depth" else "photo",
                t.secondsLoadTemplate * 1000, t.secondsFit * 1000, t.secondsRefine * 1000, t.coefficientRms)
        } catch (e: Exception) {
            "error: ${e.message}"
        }
    }

    /** Bakes the texture for a texture fixture and writes the drawable avatar into outDir (and texture.rgb beside it). */
    fun avatarFromFixture(templatePath: String, fixturePath: String, staticDir: String, outDir: String): String {
        if (!kotlin) return Native.avatarFromFixture(templatePath, fixturePath, staticDir, outDir)
        return try {
            val template = HeadTemplate.load(templatePath)
            val pack = readPack(fixturePath)
            fun at(name: String): PackArray = pack[name] ?: throw IllegalStateException("the fixture lacks '$name'")
            val count = at("view_count").ints()[0]
            val views = List(count) { i ->
                val p = "v${i}_"
                val image = at(p + "image")
                val k = at(p + "K").floats()
                val r = at(p + "R").floats()
                val t = at(p + "t").floats()
                TextureView(image.shape[1], image.shape[0], k[0].toDouble(), k[1].toDouble(), k[2].toDouble(), k[3].toDouble(),
                    DoubleArray(9) { r[it].toDouble() }, DoubleArray(3) { t[it].toDouble() }, image.bytes(), image.shape[2], at(p + "landmarks").floats()).also { v ->
                    val mask = at(p + "skin_mask")
                    v.skinMask = mask.floats(); v.mh = mask.shape[0]; v.mw = mask.shape[1]
                    pack[p + "hair_mask"]?.let { hair -> v.hairMask = hair.floats(); v.hh = hair.shape[0]; v.hw = hair.shape[1] }
                }
            }
            val points = at("points").floats()
            val options = TextureOptions()
            pack["texture_reach"]?.let { options.reach = it.floats()[0].toDouble() }
            pack["texture_below_chin"]?.let { options.belowChin = it.floats()[0].toDouble() }
            pack["texture_detail_sigma"]?.let { options.detailSigma = it.floats()[0].toDouble() }
            pack["texture_detail_power"]?.let { options.detailPower = it.floats()[0].toDouble() }
            val texture = Texture.bake(template, points, views, options)
            val iris = AvatarFiles.irisColor(views)
            AvatarFiles.write(template, points, texture.rgb, texture.size, texture.skinTone, iris, staticDir, outDir)
            AvatarFiles.addEyes(template, points, views, outDir)
            File(outDir, "texture.rgb").writeBytes(texture.rgb)
            line("texture %d px in %.2f s, coverage %.3f, skin tone %.0f %.0f %.0f, iris %.0f %.0f %.0f", texture.size, texture.seconds, texture.coverage,
                texture.skinTone[0], texture.skinTone[1], texture.skinTone[2], iris[0], iris[1], iris[2])
        } catch (e: Exception) {
            "error: ${e.message}"
        }
    }

    /** Fit, texture and avatar files from a capture pack the app wrote. One line; it starts with "error:" on failure. */
    fun avatarFromCapture(templatePath: String, packPath: String, staticDir: String, outDir: String, resultPack: String): String {
        if (!kotlin) return Native.avatarFromCapture(templatePath, packPath, staticDir, outDir, resultPack)
        return try {
            val r = Capture.avatarFromCapture(templatePath, packPath, staticDir, outDir, resultPack.ifEmpty { null })
            line("fit %.0f ms, free surface %.0f ms, texture %.0f ms, write %.0f ms; %d photos, depth %s, normals %s, coefficient rms %.3f, coverage %.3f",
                r.secondsFit * 1000, r.secondsRefine * 1000, r.secondsTexture * 1000, r.secondsWrite * 1000, r.viewCount,
                if (r.withDepth) "yes" else "no", if (r.withNormals) "yes" else "no", r.coefficientRms, r.textureCoverage)
        } catch (e: Exception) {
            "error: ${e.message}"
        } catch (e: OutOfMemoryError) {
            "error: bellek yetmedi (${e.message})"
        }
    }

    // ---- speech

    /** The model's settings as both writings take them: defaults, the rig's two numbers when the file gives them, the config file. */
    private fun speechOptions(rigPath: String, configPath: String): SpeechOptions {
        val options = SpeechOptions()
        val rig = try { File(rigPath).readText().trim().split(Regex("\\s+")) } catch (e: Exception) { emptyList() }
        val mm = rig.getOrNull(0)?.toDoubleOrNull()
        val seal = rig.getOrNull(1)?.toDoubleOrNull()
        if (mm != null && seal != null) {
            options.jawMmPerUnit = mm
            options.sealRatio = seal
        }
        options.configPath = configPath
        return options
    }

    /**
     * A speech clip (WAV) to blendshape weights in the avatar's order, one row per video frame. info gets: frames,
     * shapes per frame, jaw gain, closures used, seconds for the mel spectrogram, seconds for the network, seconds
     * of audio. dumpPath, when not empty, receives the take as a pack. Null on failure (reason in the log).
     */
    fun speechFromWav(modelPath: String, wavPath: String, closuresPath: String, namesPath: String, rigPath: String, configPath: String,
                      dumpPath: String, info: DoubleArray): FloatArray? {
        if (!kotlin) return Native.speechFromWav(modelPath, wavPath, closuresPath, namesPath, rigPath, configPath, dumpPath, info)
        return try {
            val model = SpeechModel.load(modelPath)
            val take = Speech.fromWav(model, wavPath, closuresPath.ifEmpty { null }, namesPath, speechOptions(rigPath, configPath))
            if (dumpPath.isNotEmpty()) {
                try {
                    val pack = TreeMap<String, PackArray>()
                    pack["model_scores"] = PackArray.floats(intArrayOf(take.frameCount, take.modelWidth), take.modelScores)
                    pack["avatar_frames"] = PackArray.floats(intArrayOf(take.frameCount, take.avatarWidth), take.avatarFrames)
                    pack["mel"] = PackArray.floats(intArrayOf(80, take.melFrames), take.mel)
                    writePack(dumpPath, pack)
                } catch (e: Exception) {
                    Log.i("AvatarProto", "SPEECH could not write $dumpPath: ${e.message}")
                }
            }
            if (info.size >= 7) {
                info[0] = take.frameCount.toDouble(); info[1] = take.avatarWidth.toDouble(); info[2] = take.jawGain; info[3] = take.closureCount.toDouble()
                info[4] = take.secondsMel; info[5] = take.secondsModel; info[6] = take.sampleCount / 16000.0
            }
            take.avatarFrames
        } catch (e: Exception) {
            Log.i("AvatarProto", "SPEECH error: ${e.message}")
            null
        }
    }

    /** A WAV's samples as one channel of floats at the file's own rate (written to rate[0]), for playing it. */
    fun wavSamples(wavPath: String, rate: IntArray): FloatArray? {
        if (!kotlin) return Native.wavSamples(wavPath, rate)
        return try {
            val (samples, sampleRate) = Speech.readWav(wavPath)
            rate[0] = (sampleRate + 0.5).toInt()
            samples
        } catch (e: Exception) {
            Log.i("AvatarProto", "SPEECH error: ${e.message}")
            null
        }
    }

    private class Stream(val stream: SpeechFrameStream, val width: Int) {
        var taken = 0       // frames handed out so far
    }

    /** The frames made since the last call, row after row. */
    private fun freshFrames(s: Stream, made: Int): FloatArray {
        val count = maxOf(made - s.taken, 0)
        val out = FloatArray(count * s.width)
        val copied = if (count > 0) s.stream.read(s.taken, count, out) else 0
        s.taken += copied
        return if (copied == count) out else out.copyOf(copied * s.width)
    }

    /** Speech that arrives piece by piece. info gets: frames per second, seconds a frame needs beyond its own moment, values per frame. 0 on failure. */
    fun createSpeechStream(modelPath: String, configPath: String, rigPath: String, closuresPath: String, sampleRate: Double,
                           shapeNames: Array<String>, info: DoubleArray): Long {
        if (!kotlin) return Native.createSpeechStream(modelPath, configPath, rigPath, closuresPath, sampleRate, shapeNames, info)
        return try {
            val model = SpeechModel.load(modelPath)
            val made = SpeechFrameStream(model, sampleRate, shapeNames.toList(), speechOptions(rigPath, configPath))
            if (closuresPath.isNotEmpty()) {
                try {
                    made.addClosuresJson(closuresPath)
                } catch (e: Exception) {
                    Log.i("AvatarProto", "STREAM closures: ${e.message}")
                }
            }
            if (info.size >= 3) {
                info[0] = made.fps; info[1] = made.lookahead; info[2] = shapeNames.size.toDouble()
            }
            keep(Stream(made, shapeNames.size))
        } catch (e: Exception) {
            Log.i("AvatarProto", "STREAM error: ${e.message}")
            0
        }
    }

    fun pushSpeechStream(handle: Long, samples: FloatArray): FloatArray {
        if (!kotlin) return Native.pushSpeechStream(handle, samples)
        val s = handles[handle] as Stream
        return freshFrames(s, s.stream.push(samples))
    }

    fun finishSpeechStream(handle: Long): FloatArray {
        if (!kotlin) return Native.finishSpeechStream(handle)
        val s = handles[handle] as Stream
        return freshFrames(s, try { s.stream.finish() } catch (e: Exception) { -1 })
    }

    fun destroySpeechStream(handle: Long) {
        if (!kotlin) return Native.destroySpeechStream(handle)
        handles.remove(handle)
    }

    // ---- the face: a speech clip, the person's own face followed live, blinks on top. Use a face from one thread.

    fun createFace(shapeNames: Array<String>): Long {
        if (!kotlin) return Native.createFace(shapeNames)
        return keep(FaceLayers.face(shapeNames.toList()))
    }

    private fun face(handle: Long) = handles[handle] as FaceLayers

    /** The take the speech layer plays: frames x shapes weights in the avatar's order; an empty array silences it. */
    fun setFaceSpeech(handle: Long, frames: FloatArray, fps: Double) {
        if (!kotlin) return Native.setFaceSpeech(handle, frames, fps)
        val f = face(handle)
        f.setClip(FaceLayers.FACE_SPEECH, frames, if (f.shapeCount > 0) frames.size / f.shapeCount else 0, fps)
    }

    fun appendFaceSpeech(handle: Long, frames: FloatArray, fps: Double) {
        if (!kotlin) return Native.appendFaceSpeech(handle, frames, fps)
        val f = face(handle)
        if (frames.isEmpty() || f.shapeCount == 0) return
        f.appendClip(FaceLayers.FACE_SPEECH, frames, frames.size / f.shapeCount, fps)
    }

    /** The weights for this moment. now: the view's own clock (drives the blinks); heard: seconds into the clip, negative while nothing plays. */
    fun faceWeights(handle: Long, now: Double, heard: Double, weights: FloatArray) {
        if (!kotlin) return Native.faceWeights(handle, now, heard, weights)
        val f = face(handle)
        f.setClipTime(FaceLayers.FACE_SPEECH, heard)
        f.evaluate(now, weights)
    }

    fun setFaceLive(handle: Long, names: Array<String>, values: FloatArray, mirror: Boolean) {
        if (!kotlin) return Native.setFaceLive(handle, names, values, mirror)
        val count = minOf(names.size, values.size)
        face(handle).setLive(FaceLayers.FACE_LIVE, names.take(count), values, mirror)
    }

    /** which 0: the resting face's values; 1: gains; 2: mouthClose per unit, `most` the most of it. */
    fun setFaceLiveTable(handle: Long, which: Int, names: Array<String>, values: FloatArray, most: Float, mirror: Boolean) {
        if (!kotlin) return Native.setFaceLiveTable(handle, which, names, values, most, mirror)
        val count = minOf(names.size, values.size)
        val f = face(handle)
        val named = names.take(count)
        val given = if (values.size == count) values else values.copyOf(count)
        when (which) {
            0 -> f.setLiveRest(FaceLayers.FACE_LIVE, named, given, mirror)
            1 -> f.setLiveGains(FaceLayers.FACE_LIVE, named, given, mirror)
            else -> f.setLiveSeal(FaceLayers.FACE_LIVE, named, given, most, mirror)
        }
    }

    fun setFaceLiveBrows(handle: Long, rise: FloatArray?, mirror: Boolean) {
        if (!kotlin) return Native.setFaceLiveBrows(handle, rise, mirror)
        val seen = rise != null && rise.size == 4
        face(handle).setLiveBrows(FaceLayers.FACE_LIVE, if (seen) rise!! else FloatArray(4), seen, mirror)
    }

    fun browHeights(points: FloatArray, heights: FloatArray): Boolean {
        if (!kotlin) return Native.browHeights(points, heights)
        if (points.size < 478 * 3 || heights.size < 4) return false
        val found = Brows.heights(points) ?: return false
        found.copyInto(heights, 0, 0, 4)
        return true
    }

    fun restingValue(values: FloatArray, count: Int): Float {
        if (!kotlin) return Native.restingValue(values, count)
        return Brows.restingValue(values, minOf(values.size, count))
    }

    fun faceLiveActivity(handle: Long): Float {
        if (!kotlin) return Native.faceLiveActivity(handle)
        return face(handle).liveActivity(FaceLayers.FACE_LIVE)
    }

    fun destroyFace(handle: Long) {
        if (!kotlin) return Native.destroyFace(handle)
        handles.remove(handle)
    }
}
