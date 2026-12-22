package com.emrehan.avatarproto

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Matrix
import android.media.Image
import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaFormat
import android.media.MediaMuxer
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.util.Log
import android.view.SurfaceView
import java.io.File
import java.util.Locale
import kotlin.concurrent.thread

/**
 * Writes what is drawn into `surface` to a video file. The surface stays the same from one film to the next, so a camera
 * session made with it can go on.
 */
class FilmWriter(private val width: Int, private val height: Int, private val rate: Int) {
    val surface = MediaCodec.createPersistentInputSurface()
    private var codec: MediaCodec? = null
    private var draining: Thread? = null
    @Volatile private var seconds = 0.0
    @Volatile private var problem: String? = null

    /** Makes the encoder ready; before the camera's session is made, and again after every film. */
    fun prepare() {
        codec?.release()
        val format = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, width, height).apply {
            setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface)
            setInteger(MediaFormat.KEY_BIT_RATE, 24_000_000)
            setInteger(MediaFormat.KEY_FRAME_RATE, rate)
            setFloat(MediaFormat.KEY_I_FRAME_INTERVAL, 0.5f)
            setInteger(MediaFormat.KEY_COLOR_STANDARD, MediaFormat.COLOR_STANDARD_BT709)
            setInteger(MediaFormat.KEY_COLOR_RANGE, MediaFormat.COLOR_RANGE_LIMITED)
            setInteger(MediaFormat.KEY_COLOR_TRANSFER, MediaFormat.COLOR_TRANSFER_SDR_VIDEO)
        }
        codec = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_VIDEO_AVC).apply {
            configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
            setInputSurface(surface)
        }
    }

    /** turn: degrees clockwise that make the picture upright; the file says so to whoever plays it. */
    fun start(file: File, turn: Int) {
        val codec = codec!!
        seconds = 0.0
        problem = null
        codec.start()
        draining = thread(name = "film-writer") {
            var muxer: MediaMuxer? = null
            var started = false
            try {
                muxer = MediaMuxer(file.path, MediaMuxer.OutputFormat.MUXER_OUTPUT_MPEG_4).apply { setOrientationHint(turn) }
                var track = 0
                var first = -1L
                val info = MediaCodec.BufferInfo()
                while (true) {
                    val slot = codec.dequeueOutputBuffer(info, 10_000)
                    if (slot == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                        track = muxer.addTrack(codec.outputFormat)
                        muxer.start()
                        started = true
                    } else if (slot >= 0) {
                        if (info.size > 0 && info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG == 0 && started) {
                            if (first < 0) first = info.presentationTimeUs
                            info.presentationTimeUs -= first
                            seconds = info.presentationTimeUs / 1e6
                            muxer.writeSampleData(track, codec.getOutputBuffer(slot)!!, info)
                        }
                        codec.releaseOutputBuffer(slot, false)
                        if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) break
                    }
                }
                if (first < 0) problem = "görüntü gelmedi"
            } catch (e: Exception) {
                problem = e.message ?: e.toString()
            } finally {
                runCatching { if (started) muxer?.stop() }.onFailure { problem = problem ?: it.message }
                runCatching { muxer?.release() }
            }
        }
    }

    /** Closes the file; nothing may be drawing into the surface any more. Returns its length, or throws. */
    fun stop(): Double {
        runCatching { codec?.signalEndOfInputStream() }
        draining?.join(5_000)
        draining = null
        runCatching { codec?.stop() }
        codec?.release()
        codec = null
        problem?.let { throw IllegalStateException(it) }
        return seconds
    }

    fun release() {
        if (draining != null) runCatching { stop() }
        codec?.release()
        codec = null
        surface.release()
    }
}

/** What the shared guide says now (avc_film_state). */
class FilmState(v: FloatArray) {
    val part = v[0].toInt()
    val advice = v[1].toInt()
    val ready = v[2] > 0
    val progress = v[3]
    val turn = v[4]
    val side = v[5].toInt()
    val maySkip = v[6] > 0
    val seconds = v[7].toDouble()
    val turned = BooleanArray(TURNS) { v[8 + it] > 0 }

    companion object {
        const val TURNS = 37                    // AVC_FILM_TURNS
        const val REACH = 48f                   // AVC_FILM_REACH, degrees
        const val FRONT = 0; const val SIDE = 1; const val OTHER_SIDE = 2; const val BELOW = 3; const val TOP = 4; const val TEETH = 5; const val DONE = 6
        const val PARTS = 6
        const val KEEP = 0; const val NO_FACE = 1; const val SLOWER = 12; const val LOWER = 14; const val RAISE = 16; const val BEND = 18; const val BENT = 19       // AVC_ADVICE_*
    }
}

/**
 * Films the person with the front camera while the shared guide (core/include/avatar_core_film.h) leads them round (the iPhone
 * app's FilmCamera.swift): every picture goes into the video, and about ten times a second one is looked at for where the
 * face is. onChange is called on the main thread whenever something the screen shows has changed.
 *
 * standIn: a video that was filmed before, played at its own speed in the camera's place: the screen, the guide and the
 * writing of the video can then be tried without the camera.
 */
class FilmCamera(private val context: Context, private val root: File, private val standIn: File?, private val onChange: () -> Unit) {
    enum class Phase { PREPARING, FRAMING, FILMING, SAVING, DONE, FAILED }

    var phase = Phase.PREPARING; private set
    var problem = ""; private set
    var session: File? = null; private set      // where the film is, once there is one
    var dim = false; private set
    @Volatile var state = FilmState(FloatArray(8 + FilmState.TURNS)); private set

    private val main = Handler(Looper.getMainLooper())
    private val camera = if (standIn == null) FrontCamera(context) else null
    private val looker = HandlerThread("film-looking").apply { start() }
    private val looking = Handler(looker.looper)
    private val writer = (camera?.filmSize ?: android.util.Size(1920, 1080)).let { FilmWriter(it.width, it.height, 30) }

    // On `looking`.
    private val guide = Native.filmingCreate()
    private var reader: FaceReader? = null
    private var small: Bitmap? = null
    private var filming = false
    private var guideBegan = false
    private var lastLook = 0.0
    private var lastTime = 0.0
    private var doneAt = -1.0
    private var poster: Bitmap? = null
    private var said = -1 to -1
    private val values = FloatArray(8 + FilmState.TURNS)

    @Volatile private var closed = false
    @Volatile private var drawing = false       // the stand-in's pictures go into the film as well

    /** preview: shows the camera's pictures; its surface is ready, filmSize large. */
    fun open(preview: SurfaceView) {
        looking.post { reader = runCatching { FaceReader(context, true) }.getOrNull() }
        try { writer.prepare() } catch (e: Exception) { return fail("Video yazılamıyor: ${e.message}") }
        if (standIn != null) {
            phase = Phase.FRAMING
            onChange()
            thread(name = "film-stand-in") { play(preview, standIn) }
            return
        }
        if (camera?.canFilm != true) return fail("Bu telefonda uygun bir ön kamera bulunamadı")
        camera.openFilm(preview.holder.surface, writer.surface, looking, { took(it) }, { dim = it; onChange() }) { error ->
            if (closed) return@openFilm
            if (error != null) fail(error) else {
                Log.i("AvatarProto", "FILM camera ${camera.filmSize}, focal %.0f".format(Locale.US, camera.filmFocal ?: 0.0))
                phase = Phase.FRAMING
                onChange()
            }
        }
    }

    val filmSize get() = camera?.filmSize

    private fun fail(why: String) {
        Log.i("AvatarProto", "FILM error: $why")
        phase = Phase.FAILED
        problem = why
        onChange()
    }

    /** Filming begins. */
    fun start() {
        if (phase != Phase.FRAMING) return
        val folder = File(root, FilmInfo.newName())
        FilmInfo.folder(folder).mkdirs()
        session = folder
        try { writer.start(File(FilmInfo.folder(folder), "film.mp4"), camera?.sensorTurn ?: 270) } catch (e: Exception) {
            discard()
            return fail("Video başlatılamadı: ${e.message}")
        }
        phase = Phase.FILMING
        onChange()
        if (camera != null) camera.film(true) { looking.post { filming = true } } else { drawing = true; looking.post { filming = true } }
    }

    fun skipPart() { looking.post { Native.filmingSkip(guide, lastTime); tell() } }

    /** Ends the filming here: the parts that were filmed are kept. */
    fun finish() {
        if (phase != Phase.FILMING) return
        phase = Phase.SAVING
        onChange()
        val folder = session!!
        val done = {
            looking.post {
                filming = false
                val parts = ArrayList<FilmInfo.Part>()
                val span = DoubleArray(2)
                for (k in 0 until FilmState.PARTS) if (Native.filmingPart(guide, k, span)) parts += FilmInfo.Part(FilmInfo.partNames[k], span[0], span[1])
                val picture = poster
                thread(name = "film-saving") {
                    val outcome = runCatching {
                        val seconds = writer.stop()
                        val made = VideoReader(File(FilmInfo.folder(folder), "film.mp4"))
                        FilmInfo("camera", "film.mp4", standIn?.name, seconds, made.width, made.height, camera?.filmFocal, parts).save(folder)
                        picture?.let { p -> FilmInfo.poster(folder).outputStream().use { p.compress(Bitmap.CompressFormat.JPEG, 80, it) } }
                        Log.i("AvatarProto", "FILM saved %s: %.1f s, %d x %d, %.1f MB; %s".format(Locale.US, folder.name, seconds, made.width, made.height,
                            File(FilmInfo.folder(folder), "film.mp4").length() / 1048576.0, parts.joinToString { "%s %.1f-%.1f".format(Locale.US, it.name, it.from, it.to) }))
                    }
                    main.post {
                        if (closed) { folder.deleteRecursively(); return@post }
                        outcome.onSuccess { phase = Phase.DONE; onChange() }.onFailure { folder.deleteRecursively(); session = null; fail("Video kaydedilemedi: ${it.message}") }
                    }
                }
            }
            Unit
        }
        if (camera != null) camera.film(false, done) else { drawing = false; main.postDelayed(done, 100) }
    }

    /** Back to the start: the video that was filmed is deleted. */
    fun again() {
        discard()
        looking.post {
            Native.filmingReset(guide)
            guideBegan = false
            doneAt = -1.0
            poster = null
            said = -1 to -1
            tell()
        }
        try { writer.prepare() } catch (e: Exception) { return fail("Video yazılamıyor: ${e.message}") }
        phase = Phase.FRAMING
        onChange()
    }

    private fun discard() {
        session?.deleteRecursively()
        session = null
    }

    /** Lets the camera go. A video that is still being filmed is thrown away; one that is done stays. */
    fun close() {
        closed = true
        drawing = false
        val unfinished = session.takeIf { phase == Phase.FILMING || phase == Phase.SAVING }
        val saving = phase == Phase.SAVING
        camera?.close()
        looking.post {
            filming = false
            reader?.close()
            reader = null
            Native.filmingFree(guide)
            looker.quitSafely()
        }
        thread {
            if (!saving) { runCatching { writer.release() }; unfinished?.deleteRecursively() }
        }
    }

    // ---- pictures

    /** A picture of the camera, as the sensor holds it. On `looking`; closes it. */
    private fun took(image: Image) {
        val time = image.timestamp / 1e9
        try {
            if (closed || time - lastLook < 0.095) return
            lastLook = time
            val turn = camera!!.sensorTurn
            val upright = if (turn % 180 == 0) image.width to image.height else image.height to image.width
            val picture = small ?: Bitmap.createBitmap(480, 480 * upright.second / upright.first / 2 * 2, Bitmap.Config.ARGB_8888).also { small = it }
            if (!VideoReader.draw(image, picture, turn)) return
            look(picture, time)
        } finally { image.close() }
    }

    private fun look(picture: Bitmap, time: Double) {
        val reader = reader ?: return
        lastTime = time
        if (filming && !guideBegan) {
            guideBegan = true
            Native.filmingStart(guide, time)
        }
        Native.filmingReading(guide, time, reader.look(picture)?.face)
        tell()
        val now = state
        if (filming && poster == null && now.part > FilmState.FRONT) poster = picture.copy(Bitmap.Config.ARGB_8888, false)
        if (now.part to now.advice != said) {
            said = now.part to now.advice
            Log.i("AvatarProto", "FILMGUIDE %.1f s part %d %.0f%% turn %.0f: %s | %s".format(Locale.US, now.seconds, now.part, now.progress * 100, now.turn, Native.filmTitle(now.part), Native.filmWords(now.advice)))
        }
        if (filming && now.part == FilmState.DONE) {
            if (doneAt < 0) doneAt = time
            if (time - doneAt >= 0.3) { filming = false; main.post { finish() } }
        } else if (filming && now.seconds > LONGEST) { filming = false; main.post { finish() } }
    }

    private fun tell() {
        Native.filmingState(guide, values)
        state = FilmState(values)
        main.post { if (!closed) onChange() }
    }

    // ---- the stand-in

    private fun play(preview: SurfaceView, file: File) {
        val began = System.nanoTime()
        try {
            VideoReader(file).read(wide = 720, rate = 30.0) { picture, time ->
                val ahead = time - (System.nanoTime() - began) / 1e9
                if (ahead > 0) Thread.sleep((ahead * 1000).toLong())
                if (preview.holder.surface.isValid) runCatching {
                    val canvas = preview.holder.surface.lockHardwareCanvas()
                    // Over the whole surface, a mirror as the camera's preview is.
                    canvas.drawBitmap(picture, Matrix().apply { setScale(-canvas.width / picture.width.toFloat(), canvas.height / picture.height.toFloat()); postTranslate(canvas.width.toFloat(), 0f) }, null)
                    preview.holder.surface.unlockCanvasAndPost(canvas)
                }
                if (drawing) runCatching {
                    // Lying on its side, as the sensor holds it (to be turned 270 degrees clockwise to stand).
                    val canvas = writer.surface.lockHardwareCanvas()
                    val s = canvas.height / picture.width.toFloat()
                    canvas.drawBitmap(picture, Matrix().apply { setScale(s, s); postRotate(90f); postTranslate(canvas.width.toFloat(), 0f) }, null)
                    writer.surface.unlockCanvasAndPost(canvas)
                }
                if (time - lastLook >= 0.095) {
                    lastLook = time
                    val copy = Bitmap.createScaledBitmap(picture, 480, 480 * picture.height / picture.width / 2 * 2, true)
                    looking.post { if (!closed) look(copy, time) }
                }
                !closed
            }
        } catch (e: Exception) { Log.i("AvatarProto", "FILM stand-in: ${e.message}") }
        Log.i("AvatarProto", "FILM the stand-in video is over")
    }

    private companion object { const val LONGEST = 120.0 }
}
