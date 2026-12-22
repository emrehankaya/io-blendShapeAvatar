package com.emrehan.avatarproto

import android.graphics.Bitmap
import android.graphics.SurfaceTexture
import android.media.Image
import android.media.MediaCodec
import android.media.MediaExtractor
import android.media.MediaFormat
import android.opengl.EGL14
import android.opengl.EGLConfig
import android.opengl.EGLContext
import android.opengl.EGLSurface
import android.opengl.GLES11Ext
import android.opengl.GLES20
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.view.Surface
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer
import java.util.concurrent.ExecutionException
import java.util.concurrent.FutureTask
import java.util.concurrent.Semaphore
import java.util.concurrent.TimeUnit
import java.util.concurrent.TimeoutException
import kotlin.math.roundToInt

/**
 * Reads a video's pictures upright, at the size and as often as asked. The phone's decoder hands them to the graphics chip
 * (Canvas), which turns and shrinks those that are asked for; the others are decoded and never drawn, which is what makes
 * going through a whole video quick. (The Galaxy A56's decoder gives nothing the processor could read: into an
 * ImageReader it writes packed pictures, and without a surface it fails.)
 */
class VideoReader(private val file: File) {
    val seconds: Double
    /** Upright. */
    val width: Int
    val height: Int
    private val turn: Int
    private val storedWidth: Int
    private val storedHeight: Int

    init {
        val extractor = MediaExtractor()
        try {
            extractor.setDataSource(file.path)
            val format = extractor.getTrackFormat(track(extractor))
            storedWidth = if (format.containsKey("crop-right")) format.getInteger("crop-right") - format.getInteger("crop-left") + 1 else format.getInteger(MediaFormat.KEY_WIDTH)
            storedHeight = if (format.containsKey("crop-bottom")) format.getInteger("crop-bottom") - format.getInteger("crop-top") + 1 else format.getInteger(MediaFormat.KEY_HEIGHT)
            turn = if (format.containsKey(MediaFormat.KEY_ROTATION)) ((format.getInteger(MediaFormat.KEY_ROTATION) % 360) + 360) % 360 else 0
            seconds = if (format.containsKey(MediaFormat.KEY_DURATION)) format.getLong(MediaFormat.KEY_DURATION) / 1e6 else 0.0
            width = if (turn % 180 == 0) storedWidth else storedHeight
            height = if (turn % 180 == 0) storedHeight else storedWidth
        } catch (e: java.io.IOException) {
            throw IllegalStateException("Video açılamadı: ${e.message}")
        } finally {
            extractor.release()
        }
    }

    private fun track(extractor: MediaExtractor): Int =
        (0 until extractor.trackCount).firstOrNull { extractor.getTrackFormat(it).getString(MediaFormat.KEY_MIME)?.startsWith("video/") == true }
            ?: throw IllegalStateException("Video açılamadı: dosyada okunabilir bir görüntü yok.")

    /**
     * wide: of the pictures (null: as filmed). rate: pictures a second (null: every one there is). each gets a picture,
     * which is used again for the next one, and its time; it returns false to stop.
     */
    fun read(from: Double = 0.0, to: Double = seconds, wide: Int? = null, rate: Double? = null, each: (Bitmap, Double) -> Boolean) =
        readParts(listOf(from to to), wide, rate) { _, picture, time -> each(picture, time) }

    /**
     * The same for several parts of the video, in its order, each told by its number: with one decoder, which goes on from part to
     * part and leaps where a later picture stands on its own. (A new decoder for every part, three at once, left the Galaxy
     * A56's decoding service hanging for every app until the phone was restarted, 21 December 2026.)
     */
    fun readParts(parts: List<Pair<Double, Double>>, wide: Int? = null, rate: Double? = null, each: (Int, Bitmap, Double) -> Boolean) {
        if (parts.isEmpty()) return
        val scale = if (wide != null) minOf(wide.toDouble() / width, 1.0) else 1.0
        val bitmap = Bitmap.createBitmap((width * scale / 2).roundToInt() * 2, (height * scale / 2).roundToInt() * 2, Bitmap.Config.ARGB_8888)
        val extractor = MediaExtractor()
        val scout = if (parts.size > 1) MediaExtractor() else null         // finds where a part can be leapt to
        var codec: MediaCodec? = null
        var canvas: Canvas? = null
        try {
            val drawing = Canvas(bitmap.width, bitmap.height, turn)
            canvas = drawing
            extractor.setDataSource(file.path)
            val index = track(extractor)
            extractor.selectTrack(index)
            scout?.setDataSource(file.path)
            scout?.selectTrack(index)
            val format = extractor.getTrackFormat(index)
            format.setInteger(MediaFormat.KEY_ROTATION, 0)          // turned by the canvas
            // An HDR video (a phone's camera may film in it) is brought down to ordinary colours.
            if (Build.VERSION.SDK_INT >= 31) format.setInteger(MediaFormat.KEY_COLOR_TRANSFER_REQUEST, MediaFormat.COLOR_TRANSFER_SDR_VIDEO)
            val plain = format.getString(MediaFormat.KEY_MIME) == MediaFormat.MIMETYPE_VIDEO_AVC
            val decoder = openDecoder(format, drawing.surface)
            codec = decoder
            var part = 0
            var next = parts[0].first
            val end = parts.maxOf { it.second }
            extractor.seekTo((next * 1e6).toLong(), MediaExtractor.SEEK_TO_PREVIOUS_SYNC)
            val info = MediaCodec.BufferInfo()
            var sentEnd = false
            var sent = 0L                                           // the time of the latest picture handed to the decoder
            var idle = 0
            while (true) {
                while (!sentEnd) {
                    val slot = decoder.dequeueInputBuffer(0)
                    if (slot < 0) break
                    val input = decoder.getInputBuffer(slot)!!
                    var size = extractor.readSampleData(input, 0)
                    // Looking through a video, a picture no other is built on need not be decoded at all: every other one of an
                    // iPhone's at sixty a second, which halves the time.
                    while (rate != null && size > 0 && plain && unneeded(input, size) && extractor.advance()) size = extractor.readSampleData(input, 0)
                    sentEnd = size < 0 || extractor.sampleTime > (end + 0.5) * 1e6
                    sent = maxOf(extractor.sampleTime, 0)
                    decoder.queueInputBuffer(slot, 0, if (sentEnd) 0 else size, sent, if (sentEnd) MediaCodec.BUFFER_FLAG_END_OF_STREAM else 0)
                    if (!sentEnd) extractor.advance()
                }
                val slot = decoder.dequeueOutputBuffer(info, 5_000)
                if (slot == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) continue
                if (slot < 0) {
                    if (++idle > 1000) throw IllegalStateException("Video okunamadı: çözücü yanıt vermiyor.")
                    continue
                }
                idle = 0
                val time = info.presentationTimeUs / 1e6
                val last = info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0
                val before = part
                while (part < parts.size && time > parts[part].second + 1e-3) part++
                if (part >= parts.size) { decoder.releaseOutputBuffer(slot, false); break }
                if (part != before) next = parts[part].first
                val wanted = info.size > 0 && time >= next - 1e-3
                decoder.releaseOutputBuffer(slot, wanted)
                if (wanted) {
                    if (rate != null) next = maxOf(next + 1 / rate, time)
                    if (!drawing.draw(bitmap)) throw IllegalStateException("Video okunamadı: kare gelmedi.")
                    if (!each(part, bitmap, time)) break
                }
                if (last) break
                if (part != before && !wanted && scout != null) {
                    scout.seekTo((next * 1e6).toLong(), MediaExtractor.SEEK_TO_PREVIOUS_SYNC)
                    if (scout.sampleTime > sent) {
                        decoder.flush()
                        extractor.seekTo((next * 1e6).toLong(), MediaExtractor.SEEK_TO_PREVIOUS_SYNC)
                        sentEnd = false
                    }
                }
            }
        } catch (e: MediaCodec.CodecException) {
            throw IllegalStateException("Video okunamadı: ${e.diagnosticInfo}")
        } finally {
            runCatching { codec?.stop() }
            codec?.release()
            canvas?.release()
            extractor.release()
            scout?.release()
            bitmap.recycle()
        }
    }

    /** Whether an H.264 picture says of itself that no other one is built on it (nal_ref_idc 0 in its first slice). */
    private fun unneeded(data: ByteBuffer, size: Int): Boolean {
        var at = 0
        while (at + 4 < size) {
            if (data.get(at).toInt() == 0 && data.get(at + 1).toInt() == 0 && data.get(at + 2).toInt() == 1) {
                val head = data.get(at + 3).toInt()
                when (head and 31) {
                    1 -> return head shr 5 and 3 == 0
                    5 -> return false
                }
                at += 3
            }
            at += 1
        }
        return false
    }

    /**
     * The phone's decoder, or words for the person when it does not answer: its service can hang, for every app, until the phone
     * is restarted. (Android's own decoder in plain code is no way round it: it is asked for through the same service.)
     */
    private fun openDecoder(format: MediaFormat, surface: Surface): MediaCodec {
        val asked = FutureTask { startDecoder(format, surface) }
        Thread(asked, "video-decoder").start()
        try { return asked.get(8, TimeUnit.SECONDS) } catch (e: TimeoutException) {
            throw IllegalStateException("Telefonun video çözücüsü yanıt vermiyor. Telefonu yeniden başlatıp yeniden deneyin.")
        } catch (e: ExecutionException) { throw e.cause ?: e }
    }

    /** A decoder told to work faster than the video is played: its clock goes by that. As fast as this phone lets it be asked. */
    private fun startDecoder(format: MediaFormat, surface: Surface): MediaCodec {
        for (rate in listOf(240, 180, 120, 0)) {
            if (rate > 0) format.setInteger(MediaFormat.KEY_OPERATING_RATE, rate) else if (Build.VERSION.SDK_INT >= 29) format.removeKey(MediaFormat.KEY_OPERATING_RATE)
            val decoder = MediaCodec.createDecoderByType(format.getString(MediaFormat.KEY_MIME)!!)
            try {
                decoder.configure(format, surface, null, 0)
                decoder.start()
                return decoder
            } catch (e: Exception) {
                decoder.release()
                if (rate == 0) throw e
            }
        }
        throw IllegalStateException("Video okunamadı: çözücü açılamadı.")
    }

    /** The first picture at or after `time`, or null. */
    fun picture(time: Double, wide: Int? = null): Bitmap? {
        var found: Bitmap? = null
        read(time, time + 1, wide) { picture, _ -> found = picture.copy(Bitmap.Config.ARGB_8888, false); false }
        return found
    }

    /**
     * A surface for the decoder, and what it draws there as a bitmap of width x height, turned `turn` degrees clockwise. All
     * from one thread. Colours come out as the graphics chip makes them from the video's own description.
     */
    private class Canvas(private val width: Int, private val height: Int, turn: Int) {
        private val display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY)
        private val context: EGLContext
        private val place: EGLSurface
        private val texture: SurfaceTexture
        val surface: Surface
        private val waiter = HandlerThread("video-pictures").apply { start() }
        private val arrived = Semaphore(0)
        private val program: Int
        private val corners: FloatBuffer
        private val pixels = ByteBuffer.allocateDirect(width * height * 4)
        private val matrix = FloatArray(16)

        init {
            val version = IntArray(2)
            if (!EGL14.eglInitialize(display, version, 0, version, 1)) throw IllegalStateException("Video okunamadı: ekran kartı açılamadı.")
            val configs = arrayOfNulls<EGLConfig>(1)
            EGL14.eglChooseConfig(display, intArrayOf(EGL14.EGL_RED_SIZE, 8, EGL14.EGL_GREEN_SIZE, 8, EGL14.EGL_BLUE_SIZE, 8, EGL14.EGL_ALPHA_SIZE, 8,
                EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT, EGL14.EGL_SURFACE_TYPE, EGL14.EGL_PBUFFER_BIT, EGL14.EGL_NONE), 0, configs, 0, 1, IntArray(1), 0)
            context = EGL14.eglCreateContext(display, configs[0], EGL14.EGL_NO_CONTEXT, intArrayOf(EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE), 0)
            place = EGL14.eglCreatePbufferSurface(display, configs[0], intArrayOf(EGL14.EGL_WIDTH, width, EGL14.EGL_HEIGHT, height, EGL14.EGL_NONE), 0)
            if (!EGL14.eglMakeCurrent(display, place, place, context)) throw IllegalStateException("Video okunamadı: ekran kartı açılamadı.")
            val name = IntArray(1)
            GLES20.glGenTextures(1, name, 0)
            GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, name[0])
            for ((what, how) in listOf(GLES20.GL_TEXTURE_MIN_FILTER to GLES20.GL_LINEAR, GLES20.GL_TEXTURE_MAG_FILTER to GLES20.GL_LINEAR,
                GLES20.GL_TEXTURE_WRAP_S to GLES20.GL_CLAMP_TO_EDGE, GLES20.GL_TEXTURE_WRAP_T to GLES20.GL_CLAMP_TO_EDGE)) GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, what, how)
            texture = SurfaceTexture(name[0]).apply { setOnFrameAvailableListener({ arrived.release() }, Handler(waiter.looper)) }
            surface = Surface(texture)
            fun shader(kind: Int, code: String) = GLES20.glCreateShader(kind).also { GLES20.glShaderSource(it, code); GLES20.glCompileShader(it) }
            program = GLES20.glCreateProgram()
            GLES20.glAttachShader(program, shader(GLES20.GL_VERTEX_SHADER, """
                attribute vec4 corner; uniform mat4 matrix; varying vec2 at;
                void main() { gl_Position = vec4(corner.xy, 0.0, 1.0); at = (matrix * vec4(corner.zw, 0.0, 1.0)).xy; }"""))
            // Four looks a pixel: a picture brought to less than half its size does not shimmer.
            GLES20.glAttachShader(program, shader(GLES20.GL_FRAGMENT_SHADER, """
                #extension GL_OES_EGL_image_external : require
                precision highp float; varying vec2 at; uniform samplerExternalOES film; uniform vec2 stepX; uniform vec2 stepY;
                void main() {
                    gl_FragColor = vec4((texture2D(film, at + stepX + stepY).rgb + texture2D(film, at + stepX - stepY).rgb + texture2D(film, at - stepX + stepY).rgb + texture2D(film, at - stepX - stepY).rgb) * 0.25, 1.0);
                }"""))
            GLES20.glLinkProgram(program)
            val linked = IntArray(1)
            GLES20.glGetProgramiv(program, GLES20.GL_LINK_STATUS, linked, 0)
            if (linked[0] == 0) throw IllegalStateException("Video okunamadı: ${GLES20.glGetProgramInfoLog(program)}")
            // Where each corner of the bitmap lies in the video as it is stored (its top left is 0, 0 here; the texture counts from
            // the bottom). The bitmap's first row is the first to be read back, so its top is at y = -1.
            fun stored(x: Float, y: Float) = when (turn) { 90 -> y to 1 - x; 180 -> 1 - x to 1 - y; 270 -> 1 - y to x; else -> x to y }
            corners = ByteBuffer.allocateDirect(64).order(ByteOrder.nativeOrder()).asFloatBuffer()
            for ((x, y) in listOf(0f to 0f, 1f to 0f, 0f to 1f, 1f to 1f)) stored(x, y).let { (u, v) -> corners.put(2 * x - 1).put(2 * y - 1).put(u).put(1 - v) }
        }

        /** Waits for the picture the decoder is about to draw. False when none comes. */
        fun draw(bitmap: Bitmap): Boolean {
            if (!arrived.tryAcquire(3, TimeUnit.SECONDS)) return false
            texture.updateTexImage()
            texture.getTransformMatrix(matrix)
            GLES20.glViewport(0, 0, width, height)
            GLES20.glUseProgram(program)
            GLES20.glUniformMatrix4fv(GLES20.glGetUniformLocation(program, "matrix"), 1, false, matrix, 0)
            val corner = GLES20.glGetAttribLocation(program, "corner")
            GLES20.glEnableVertexAttribArray(corner)
            corners.position(0)
            GLES20.glVertexAttribPointer(corner, 4, GLES20.GL_FLOAT, false, 0, corners)
            // A quarter of a bitmap's pixel, in the texture: from the corners, through the texture's own matrix.
            fun step(from: Int, to: Int, across: Int, name: String) {
                val u = (corners.get(4 * to + 2) - corners.get(4 * from + 2)) / across / 4
                val v = (corners.get(4 * to + 3) - corners.get(4 * from + 3)) / across / 4
                GLES20.glUniform2f(GLES20.glGetUniformLocation(program, name), matrix[0] * u + matrix[4] * v, matrix[1] * u + matrix[5] * v)
            }
            step(0, 1, width, "stepX")
            step(0, 2, height, "stepY")
            GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, 4)
            pixels.position(0)
            GLES20.glReadPixels(0, 0, width, height, GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, pixels)
            pixels.position(0)
            bitmap.copyPixelsFromBuffer(pixels)
            return true
        }

        fun release() {
            surface.release()
            texture.release()
            EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT)
            EGL14.eglDestroySurface(display, place)
            EGL14.eglDestroyContext(display, context)
            EGL14.eglReleaseThread()
            waiter.quitSafely()
        }
    }

    companion object {
        /** A camera's YUV picture into `bitmap`, turned `turn` degrees clockwise and brought to its size. */
        fun draw(image: Image, bitmap: Bitmap, turn: Int): Boolean {
            val (y, u, v) = image.planes
            val crop = image.cropRect
            return Native.pictureFromYuv(y.buffer, y.rowStride, u.buffer, u.rowStride, u.pixelStride, v.buffer, v.rowStride, v.pixelStride,
                crop.left, crop.top, crop.width(), crop.height(), turn, false, false, true, bitmap)
        }
    }
}
