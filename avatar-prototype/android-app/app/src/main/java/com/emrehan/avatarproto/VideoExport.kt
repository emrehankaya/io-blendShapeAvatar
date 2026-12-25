package com.emrehan.avatarproto

import android.graphics.Bitmap
import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaFormat
import android.media.MediaMuxer
import com.emrehan.avatarproto.studio.BodyGuide
import com.emrehan.avatarproto.studio.BodyMotion
import com.emrehan.avatarproto.studio.BodyView
import com.emrehan.avatarproto.studio.OrbitCamera
import com.emrehan.avatarproto.studio.Scenes
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.ceil
import kotlin.math.roundToInt
import kotlin.math.sin

/**
 * Writes the avatar speaking a clip to a video file, on the phone: every frame is drawn off screen
 * by the same renderer that draws the screen, with the face the shared controller gives for that
 * frame's moment of the audio, and encoded together with the clip's sound (H.264 + AAC in an .mp4).
 * The iPhone app's VideoExport.swift.
 *
 * Nothing here follows a clock: every frame is drawn for its own moment of the audio however long
 * drawing takes, so the lips are on the sound in the file even on a slow phone.
 *
 * Android's AAC encoder puts the sound into the file late (by 2048 samples on the Galaxy A56: 128 ms
 * for a 16 kHz clip) and the file does not say so, so a player would show the lips ahead of the
 * voice. The delay is measured here for every video (the encoded sound is decoded again and laid
 * over the clip); the video then begins with as many frames of the resting face as cover it (4 at
 * 30 fps), and the sound with the few milliseconds of silence that make the two meet exactly.
 *
 * `run` does all its work on the calling thread (the renderer must be used from one thread) and
 * blocks until the file is finished; call it from a thread of its own, while nothing else draws.
 */
object VideoExport {
    enum class Shape(val width: Int, val height: Int, val label: String, val ratio: String, val slug: String) {
        PORTRAIT(1080, 1920, "Dikey", "9:16", "dikey"),
        SQUARE(1080, 1080, "Kare", "1:1", "kare"),
        LANDSCAPE(1920, 1080, "Yatay", "16:9", "yatay");

        companion object {
            fun named(slug: String?) = entries.firstOrNull { it.slug == slug }
        }
    }

    class Outcome(
        val file: File, val width: Int, val height: Int, val frames: Int, val fps: Double,
        val seconds: Double,            // length of the video
        val took: Double,               // wall time of the whole export
        val secondsDrawing: Double,     // of which: drawing the frames and reading them back
        val secondsEncoding: Double,    // of which: the encoders and finishing the file
        val bytes: Long,
    )

    /**
     * How the avatar is shown in the video: the camera's distance, the head's motion with the speech (null: a still head)
     * and the light, as the cards set them; the body under the head, how its joints are set, and whether it stands alive and
     * talks with its hands; and where the camera was led by hand, from where it no longer sways.
     */
    class Look(val framing: Double = 1.0, val head: com.emrehan.avatarproto.studio.HeadStyle? = null, val headAmount: Float = 1f, val lighting: FloatArray? = null,
               val body: BodyView = BodyView.OFF, val pose: Map<String, Float> = emptyMap(), val motion: BodyMotion = BodyMotion(), val camera: OrbitCamera.View = OrbitCamera.View())

    class Failure(message: String) : Exception(message)
    class Cancelled : Exception()

    /** Where finished videos are kept (the app's own folder; "Galeriye kaydet" puts a copy among the phone's videos). */
    fun folder(shared: File) = File(shared, "Videolar")

    /** Where the drawn frames asked for with `dumpFrames` go. */
    fun checkFolder(shared: File) = File(shared, "video_check")

    /** The file a video of this avatar, clip, scene and shape is written to; making it again replaces it. */
    fun file(shared: File, avatar: File, clipName: String, scene: String, shape: Shape): File {
        val who = (avatar.parentFile?.name ?: "avatar").replace("capture_", "")
        val clip = clipName.map { if (it.isLetterOrDigit() || it == '-') it else '_' }.joinToString("")
        return File(folder(shared), "${clip}_${scene}_${shape.slug}_$who.mp4")
    }

    /** The camera's slow sway, the same as on screen (AvatarView). */
    fun sway(t: Double) = (12 * sin(t * 0.4)).toFloat()

    private const val TIMEOUT_US = 10_000L

    /**
     * take: the clip's blendshape weights, frames x shapes in the avatar's order at `fps` (Native.speechFromWav).
     * samples, sampleRate: the clip's sound, one channel (Native.wavSamples).
     * progress: called on this thread after every frame with (frames written, frames in all); return false to give up.
     * dumpFrames: frame numbers whose drawn picture is also saved as PNG in `dumpTo` (frame_<n>.png), for checking
     * the file against what was drawn.
     */
    fun run(avatar: File, resources: String, scene: String, shapeNames: Array<String>, take: FloatArray, fps: Double,
            samples: FloatArray, sampleRate: Int, shape: Shape, to: File, look: Look = Look(), dumpFrames: Set<Int> = emptySet(), dumpTo: File? = null,
            progress: (Int, Int) -> Boolean = { _, _ -> true }): Outcome {
        val started = System.nanoTime()
        val width = shape.width
        val height = shape.height
        val shapes = shapeNames.size
        val takeFrames = if (shapes > 0) take.size / shapes else 0
        if (fps <= 0 || takeFrames == 0) throw Failure("Ses için yüz hareketi üretilemedi.")
        val spoken = maxOf(takeFrames, ceil(samples.size.toDouble() / sampleRate * fps).toInt())

        to.parentFile?.mkdirs()
        to.delete()
        var renderer = 0L
        var face = 0L
        var video: MediaCodec? = null
        var muxer: MediaMuxer? = null
        var muxing = false
        var finished = false
        try {
            // The sound first, whole: it is small, and the file can then be written picture and sound side by side.
            val (clip, rate) = usualRate(samples, sampleRate)
            val first = encodeSound(clip, rate)
            val delay = soundDelay(first, clip, rate)
            // Frames of the resting face before the speech, and the silence that brings the sound to where they end.
            val lead = ceil(delay * fps / rate - 1e-6).toInt()
            val silence = (lead * rate / fps).roundToInt() - delay
            val sound = if (lead == 0) first else encodeSound(FloatArray(silence) + clip, rate)
            val frameCount = lead + spoken
            android.util.Log.i("AvatarProto", "VIDEO sound: %d Hz, the encoder delays it by %d samples (%.1f ms); %d frames of rest and %d samples of silence lead in".format(
                rate, delay, delay * 1000.0 / rate, lead, silence))

            val format = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, width, height).apply {
                setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible)
                setInteger(MediaFormat.KEY_BIT_RATE, (width * height * fps * 0.13).toInt())
                setInteger(MediaFormat.KEY_FRAME_RATE, fps.roundToInt())
                setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 2)
                // The renderer's picture is sRGB; BT.709 is how video carries that (the planes are filled that way).
                setInteger(MediaFormat.KEY_COLOR_STANDARD, MediaFormat.COLOR_STANDARD_BT709)
                setInteger(MediaFormat.KEY_COLOR_RANGE, MediaFormat.COLOR_RANGE_LIMITED)
                setInteger(MediaFormat.KEY_COLOR_TRANSFER, MediaFormat.COLOR_TRANSFER_SDR_VIDEO)
            }
            val encoder = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_VIDEO_AVC)
            video = encoder
            encoder.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
            encoder.start()
            val file = MediaMuxer(to.absolutePath, MediaMuxer.OutputFormat.MUXER_OUTPUT_MPEG_4)
            muxer = file

            // The avatar, off screen, and the face controller the screen uses too.
            renderer = Native.createOffscreenRenderer(width, height)
            if (renderer == 0L) throw Failure("Çizim başlatılamadı.")
            Native.loadAvatar(renderer, avatar.absolutePath, resources, scene, width, height, "framing ${look.framing * look.camera.zoom}\n" + Scenes.bodyLines(resources, look.body))?.let { throw Failure("Çizim hazırlanamadı: $it") }
            Scenes.distances(resources, scene, look.framing * look.camera.zoom, width, height, look.body).let { Native.setDistance(renderer, it.first, it.second) }
            val joints = if (Native.hasBody(renderer)) BodyGuide.names(resources).let { names -> FloatArray(names.size) { look.pose[names[it]] ?: 0f } } else null
            val bodyHead = FloatArray(3)
            look.lighting?.let { if (it.size == 9) Native.setLighting(renderer, it) }
            face = Native.createFace(shapeNames)
            Native.setFaceTeeth(face, renderer)
            Native.setFaceSpeech(face, take, fps)

            var videoTrack = -1
            var soundTrack = -1
            var soundAt = 0
            val info = MediaCodec.BufferInfo()
            val soundInfo = MediaCodec.BufferInfo()
            fun writeSound(upToUs: Long) {
                while (soundAt < sound.packets.size && sound.packets[soundAt].timeUs <= upToUs) {
                    val packet = sound.packets[soundAt]
                    soundInfo.set(0, packet.data.size, packet.timeUs, MediaCodec.BUFFER_FLAG_KEY_FRAME)
                    file.writeSampleData(soundTrack, ByteBuffer.wrap(packet.data), soundInfo)
                    soundAt += 1
                }
            }
            // Takes what the encoder has finished. toTheEnd: waits until it says that nothing more will come.
            fun drain(toTheEnd: Boolean) {
                var idle = 0
                while (true) {
                    val index = encoder.dequeueOutputBuffer(info, if (toTheEnd) TIMEOUT_US else 0)
                    when {
                        index == MediaCodec.INFO_TRY_AGAIN_LATER -> {
                            if (!toTheEnd) return
                            idle += 1
                            if (idle > 2000) throw Failure("Video kodlayıcı yanıt vermiyor.")
                        }
                        index == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED -> {
                            if (muxing) throw Failure("Video kodlayıcı biçim değiştirdi.")
                            videoTrack = file.addTrack(encoder.outputFormat)
                            soundTrack = file.addTrack(sound.format)
                            file.start()
                            muxing = true
                        }
                        index >= 0 -> {
                            idle = 0
                            val buffer = encoder.getOutputBuffer(index) ?: throw Failure("Video kodlayıcı veri vermedi.")
                            if (info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG != 0) info.size = 0     // already in the track's format
                            if (info.size > 0) {
                                if (!muxing) throw Failure("Video kodlayıcı biçimini bildirmeden veri verdi.")
                                buffer.position(info.offset)
                                buffer.limit(info.offset + info.size)
                                file.writeSampleData(videoTrack, buffer, info)
                                writeSound(info.presentationTimeUs + 500_000)
                            }
                            val last = info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0
                            encoder.releaseOutputBuffer(index, false)
                            if (last) return
                        }
                    }
                }
            }
            fun inputBuffer(): Int {
                var waited = 0
                while (true) {
                    val index = encoder.dequeueInputBuffer(TIMEOUT_US)
                    if (index >= 0) return index
                    drain(false)
                    waited += 1
                    if (waited > 2000) throw Failure("Video kodlayıcı yanıt vermiyor.")
                }
            }

            val weights = FloatArray(shapes)
            val head = FloatArray(6)
            val picture = if (dumpFrames.isNotEmpty() && dumpTo != null) ByteArray(width * height * 4) else null
            var secondsDrawing = 0.0
            for (i in 0 until frameCount) {
                val t = i / fps
                val index = inputBuffer()
                val capacity = encoder.getInputBuffer(index)?.capacity() ?: (width * height * 3 / 2)
                val image = encoder.getInputImage(index) ?: throw Failure("Video kodlayıcı kare belleği vermedi.")
                val planes = image.planes
                val clock = System.nanoTime()
                // Frame n of the take covers audio time [n / fps, (n + 1) / fps): ask for the middle of it. Before the
                // speech begins the face rests.
                Native.faceWeights(face, t, if (i >= lead) (i - lead + 0.5) / fps else -1.0, weights)
                Native.setOrbit(renderer, look.camera.pitch.toFloat(), OrbitCamera.towardsFace(look.camera.zoom, look.body).toFloat(), look.camera.led > 0)
                if (joints != null) Native.moveBody(renderer, look.motion.alive, if (look.motion.handsTalk) 0.8f else 0f, -1, 0, joints, if (i == 0) 0f else (1 / fps).toFloat(), bodyHead)
                look.head?.let { Native.faceHead(face, it.ordinal, look.headAmount, head) }
                if (look.head != null || joints != null) Native.setHeadPose(renderer, head[0] + bodyHead[0], head[1] + bodyHead[1], head[2] + bodyHead[2])
                val turn = sway(t) * (1 - look.camera.led).toFloat() + look.camera.yaw.toFloat()
                val wanted = picture != null && i in dumpFrames
                val drawn = Native.drawFrameYuv(renderer, weights, turn, width, height,
                    planes[0].buffer, planes[0].rowStride, planes[1].buffer, planes[1].rowStride, planes[1].pixelStride,
                    planes[2].buffer, planes[2].rowStride, planes[2].pixelStride, if (wanted) picture else null)
                secondsDrawing += (System.nanoTime() - clock) / 1e9
                if (!drawn) throw Failure("Kare okunamadı ($i).")
                if (wanted && picture != null && dumpTo != null) {
                    dumpTo.mkdirs()
                    val bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
                    bitmap.copyPixelsFromBuffer(ByteBuffer.wrap(picture))
                    File(dumpTo, "frame_$i.png").outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
                    bitmap.recycle()
                }
                encoder.queueInputBuffer(index, 0, capacity, (i * 1_000_000.0 / fps).toLong(), 0)
                drain(false)
                if (!progress(i + 1, frameCount)) throw Cancelled()
            }
            encoder.queueInputBuffer(inputBuffer(), 0, 0, (frameCount * 1_000_000.0 / fps).toLong(), MediaCodec.BUFFER_FLAG_END_OF_STREAM)
            drain(true)
            if (!muxing) throw Failure("Video kodlayıcı hiçbir kare vermedi.")
            writeSound(Long.MAX_VALUE)
            file.stop()
            finished = true
            val took = (System.nanoTime() - started) / 1e9
            return Outcome(to, width, height, frameCount, fps, frameCount / fps, took, secondsDrawing, took - secondsDrawing, to.length())
        } catch (e: Cancelled) {
            throw e
        } catch (e: Failure) {
            throw e
        } catch (e: Exception) {
            throw Failure("Video yazılamadı: ${e.message ?: e.javaClass.simpleName}")
        } finally {
            runCatching { video?.stop() }
            runCatching { video?.release() }
            runCatching { muxer?.release() }
            if (face != 0L) Native.destroyFace(face)
            if (renderer != 0L) Native.destroyRenderer(renderer)
            if (!finished) to.delete()
        }
    }

    private class Packet(val data: ByteArray, val timeUs: Long)
    private class Sound(val format: MediaFormat, val packets: List<Packet>)

    /** The encoder takes the usual rates; a clip at any other is brought to 44.1 kHz first. Returns the samples and their rate. */
    private fun usualRate(samples: FloatArray, sampleRate: Int): Pair<FloatArray, Int> {
        if (sampleRate in setOf(16_000, 22_050, 24_000, 32_000, 44_100, 48_000)) return samples to sampleRate
        val rate = 44_100
        return FloatArray((samples.size.toLong() * rate / sampleRate).toInt()) { i ->
            val at = i.toDouble() * sampleRate / rate
            val a = at.toInt().coerceAtMost(samples.size - 1)
            val b = (a + 1).coerceAtMost(samples.size - 1)
            (samples[a] + (samples[b] - samples[a]) * (at - a)).toFloat()
        } to rate
    }

    /**
     * By how many samples the encoded sound comes out late: the first seconds are decoded again and laid over the
     * clip at every delay up to 4096 samples (in steps of 4, looking at every fourth sample: both are thinned alike, and
     * the whole of it took nine seconds on the Galaxy A56); the delay at which they agree best is the answer.
     * 2048 (what the Galaxy A56's encoder does) when the two never agree, e.g. for a clip that begins with silence.
     */
    private fun soundDelay(encoded: Sound, sound: FloatArray, rate: Int): Int {
        val fallback = 2048
        val wanted = minOf(sound.size, rate * 3)
        val decoded = FloatArray(wanted + 4096 + 2048)
        var filled = 0
        val decoder = MediaCodec.createDecoderByType(MediaFormat.MIMETYPE_AUDIO_AAC)
        try {
            decoder.configure(encoded.format, null, null, 0)
            decoder.start()
            var channels = 1
            val info = MediaCodec.BufferInfo()
            var next = 0
            var sentEnd = false
            var idle = 0
            while (filled < decoded.size) {
                if (!sentEnd) {
                    val index = decoder.dequeueInputBuffer(TIMEOUT_US)
                    if (index >= 0) {
                        if (next < encoded.packets.size) {
                            val packet = encoded.packets[next]
                            decoder.getInputBuffer(index)?.apply { clear(); put(packet.data) }
                            decoder.queueInputBuffer(index, 0, packet.data.size, packet.timeUs, 0)
                            next += 1
                        } else {
                            decoder.queueInputBuffer(index, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM)
                            sentEnd = true
                        }
                    }
                }
                val index = decoder.dequeueOutputBuffer(info, TIMEOUT_US)
                when {
                    index == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED -> channels = maxOf(decoder.outputFormat.getInteger(MediaFormat.KEY_CHANNEL_COUNT), 1)
                    index >= 0 -> {
                        idle = 0
                        val buffer = decoder.getOutputBuffer(index)
                        if (buffer != null && info.size > 0) {
                            buffer.position(info.offset)
                            buffer.limit(info.offset + info.size)
                            val shorts = buffer.order(ByteOrder.nativeOrder()).asShortBuffer()
                            var i = 0
                            while (i + channels <= shorts.remaining() && filled < decoded.size) {
                                decoded[filled] = shorts.get(shorts.position() + i) / 32768f
                                filled += 1
                                i += channels
                            }
                        }
                        val last = info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0
                        decoder.releaseOutputBuffer(index, false)
                        if (last) break
                    }
                    else -> {
                        idle += 1
                        if (idle > 500) break
                    }
                }
            }
        } catch (e: Exception) {
            return fallback
        } finally {
            runCatching { decoder.stop() }
            decoder.release()
        }
        var energy = 0.0
        for (i in 0 until wanted step 4) energy += sound[i] * sound[i]
        var best = fallback
        var bestScore = 0.5         // below this the two do not agree anywhere
        var lag = 0
        while (lag <= 4096 && lag + wanted <= filled) {
            var dot = 0.0
            var other = 0.0
            for (i in 0 until wanted step 4) {
                val d = decoded[lag + i]
                dot += sound[i] * d
                other += d * d
            }
            val score = if (energy > 0 && other > 0) dot / Math.sqrt(energy * other) else 0.0
            if (score > bestScore) {
                bestScore = score
                best = lag
            }
            lag += 4
        }
        return best
    }

    /** Sound as AAC: what the file's sound track is made of. */
    private fun encodeSound(sound: FloatArray, rate: Int): Sound {
        val format = MediaFormat.createAudioFormat(MediaFormat.MIMETYPE_AUDIO_AAC, rate, 1).apply {
            setInteger(MediaFormat.KEY_AAC_PROFILE, MediaCodecInfo.CodecProfileLevel.AACObjectLC)
            setInteger(MediaFormat.KEY_BIT_RATE, 96_000)
            setInteger(MediaFormat.KEY_MAX_INPUT_SIZE, 16_384)
        }
        val encoder = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_AUDIO_AAC)
        try {
            encoder.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
            encoder.start()
            val packets = ArrayList<Packet>()
            var output: MediaFormat? = null
            val info = MediaCodec.BufferInfo()
            var fed = 0
            var sentEnd = false
            var idle = 0
            while (true) {
                if (!sentEnd) {
                    val index = encoder.dequeueInputBuffer(TIMEOUT_US)
                    if (index >= 0) {
                        val buffer = encoder.getInputBuffer(index) ?: throw Failure("Ses kodlayıcı bellek vermedi.")
                        buffer.clear()
                        buffer.order(ByteOrder.nativeOrder())
                        val count = minOf(buffer.remaining() / 2, sound.size - fed)
                        val shorts = buffer.asShortBuffer()
                        for (i in 0 until count) shorts.put((sound[fed + i].coerceIn(-1f, 1f) * 32767f).roundToInt().toShort())
                        val timeUs = fed * 1_000_000L / rate
                        fed += count
                        sentEnd = fed >= sound.size
                        encoder.queueInputBuffer(index, 0, count * 2, timeUs, if (sentEnd) MediaCodec.BUFFER_FLAG_END_OF_STREAM else 0)
                    }
                }
                val index = encoder.dequeueOutputBuffer(info, TIMEOUT_US)
                when {
                    index == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED -> output = encoder.outputFormat
                    index >= 0 -> {
                        idle = 0
                        val buffer = encoder.getOutputBuffer(index)
                        if (buffer != null && info.size > 0 && info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG == 0) {
                            val data = ByteArray(info.size)
                            buffer.position(info.offset)
                            buffer.get(data)
                            packets.add(Packet(data, info.presentationTimeUs))
                        }
                        val last = info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0
                        encoder.releaseOutputBuffer(index, false)
                        if (last) break
                    }
                    else -> {
                        idle += 1
                        if (idle > 2000) throw Failure("Ses kodlayıcı yanıt vermiyor.")
                    }
                }
            }
            return Sound(output ?: throw Failure("Ses kodlanamadı."), packets)
        } finally {
            runCatching { encoder.stop() }
            encoder.release()
        }
    }
}
