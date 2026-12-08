package com.emrehan.avatarproto

import android.content.Context
import android.os.Handler
import android.os.HandlerThread
import android.util.Log
import android.view.Choreographer
import android.view.SurfaceHolder
import android.view.SurfaceView
import java.util.concurrent.CountDownLatch
import kotlin.math.sin

/**
 * The avatar on screen. Filament draws into this view's surface from one dedicated thread
 * (the engine must be created, used and destroyed on the same thread); a Choreographer on that
 * thread asks for a frame at every screen refresh.
 *
 * What the face does comes from the shared layered controller (Native.createFace): the speech
 * layer plays `frames` (blendshape weights per video frame at 30 fps, avatar order; null for a
 * still face) and blinks go on top. Without a clock the frames are played in a loop. With one
 * (seconds into a speech clip, or null while nothing is playing) the frame shown is the one that
 * belongs to that moment of the audio, and the face rests while nothing plays. onFrame is called
 * on the drawing thread for every screen refresh with whether a frame was drawn and the refresh's
 * time in nanoseconds.
 */
class AvatarView(
    context: Context,
    private val avatarDir: String,
    private val resources: String,
    private val scene: String,
    frames: Array<FloatArray>?,
    private val shapeNames: Array<String>,
    private val quality: String = "",       // extra render-job lines, e.g. "msaa 1\nshadowtype pcf"
    private val force: Boolean = false,     // draw every refresh even when Filament advises skipping
    // Ask the display for this refresh rate (0 = leave it alone). 60 unless told otherwise: on a 120 Hz screen the
    // avatar was drawn 81 times a second, the processor's work follows the frame count, and the phone heated.
    private val frameRate: Float = DEFAULT_FRAME_RATE,
    clock: (() -> Double?)? = null,
    private val onFrame: ((Boolean, Long) -> Unit)? = null,
) : SurfaceView(context), SurfaceHolder.Callback, Choreographer.FrameCallback {

    private val thread = HandlerThread("avatar-render").apply { start() }
    private val handler = Handler(thread.looper)
    @Volatile private var frames: Array<FloatArray>? = frames
    @Volatile private var clock: (() -> Double?)? = clock
    /** The person's own face, followed live (LiveFace.latest): while it gives measurements the avatar mirrors them. */
    @Volatile var live: (() -> LiveFace.Frame?)? = null
    /**
     * Called on the drawing thread after every picture, while set, with the weights the face has and where each
     * blendshape acts in the picture (Native.anchors): what the filters lay over the avatar. The arrays are reused.
     */
    @Volatile var onDrawn: ((FloatArray, FloatArray) -> Unit)? = null
    private val anchors = FloatArray(shapeNames.size * 3)
    /** Called on the drawing thread with the weights of every picture drawn while a face is followed (for a recording). */
    @Volatile var onLiveWeights: ((FloatArray) -> Unit)? = null
    @Volatile private var stream: StreamPlayback? = null
    private var streamTaken = 0         // values of the stream's frames already given to the face; drawing thread only
    private var liveStamp = -1
    private var liveRestStamp = -1
    private var liveYaw = 0f
    private val late = FloatArray(4)
    private var lateSecond = -1
    private var renderer = 0L           // touched only on the drawing thread
    private var face = 0L               // likewise
    private val weights = FloatArray(shapeNames.size)
    private var started = 0L
    private var running = false
    private var loggedSecond = -1

    init {
        holder.addCallback(this)
    }

    override fun surfaceCreated(holder: SurfaceHolder) {}

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        handler.post {
            if (renderer == 0L) {
                if (frameRate > 0f) holder.surface.setFrameRate(frameRate, android.view.Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE)
                renderer = Native.createRenderer(holder.surface, width, height)
                if (renderer == 0L) return@post
                Native.loadAvatar(renderer, avatarDir, resources, scene, width, height, quality)?.let {
                    Log.i("AvatarProto", "RENDER error: $it")
                    return@post
                }
                Native.setFramesAhead(renderer, framesAhead)
                face = Native.createFace(shapeNames)
                loadSpeech()
                started = System.nanoTime()
                running = true
                Choreographer.getInstance().postFrameCallback(this)
            } else {
                Native.resizeRenderer(renderer, width, height)
            }
        }
    }

    /** The surface is about to go away: stop and free the renderer before returning. */
    override fun surfaceDestroyed(holder: SurfaceHolder) {
        val done = CountDownLatch(1)
        val asked = handler.post {
            release()
            done.countDown()
        }
        // After shutdown() the thread takes nothing more: it is already freeing the renderer, so wait for it to end
        // instead (waiting for an answer it will never give froze the app whenever a screen with an avatar was left).
        if (asked) done.await() else thread.join(3000)
    }

    /** Stops drawing and frees the renderer and the face. Drawing thread only; harmless when done twice. */
    private fun release() {
        running = false
        Choreographer.getInstance().removeFrameCallback(this)
        if (renderer != 0L) Native.destroyRenderer(renderer)
        renderer = 0L
        if (face != 0L) Native.destroyFace(face)
        face = 0L
    }

    /** Hands the current take to the face's speech layer. Drawing thread only. */
    private fun loadSpeech() {
        if (face == 0L) return
        val rows = frames ?: emptyArray()
        val flat = FloatArray(rows.size * shapeNames.size)
        rows.forEachIndexed { f, row -> row.copyInto(flat, f * shapeNames.size) }
        Native.setFaceSpeech(face, flat, 30.0)
    }

    /** Another take for the face to speak (null: none), and the clock that says where its sound is. */
    fun setSpeech(frames: Array<FloatArray>?, clock: (() -> Double?)?) {
        this.clock = null               // the old clock must not pick frames of the new take meanwhile
        this.frames = frames
        handler.post {
            loadSpeech()
            this.clock = clock
        }
    }

    /**
     * Speech that is still arriving (null: none): the face speaks its frames as they come, at the moment the
     * stream says is being heard, and the take set with setSpeech waits until the stream is taken away again.
     */
    fun setStream(stream: StreamPlayback?) {
        this.stream = null
        handler.post {
            streamTaken = 0
            if (stream != null) {
                if (face != 0L) Native.setFaceSpeech(face, FloatArray(0), 30.0)
            } else {
                loadSpeech()
            }
            this.stream = stream
        }
    }

    override fun doFrame(frameTimeNanos: Long) {
        if (!running) return
        Choreographer.getInstance().postFrameCallback(this)
        val t = (frameTimeNanos - started) / 1e9
        val clock = clock
        val count = frames?.size ?: 0
        // Where in the take to be: looping on the view's clock, or where the sound is; negative = the face rests.
        val stream = stream
        val heard = when {
            stream != null -> {
                val fresh = stream.framesFrom(streamTaken)
                if (fresh.isNotEmpty()) {
                    Native.appendFaceSpeech(face, fresh, stream.fps)
                    streamTaken += fresh.size
                }
                stream.advance() ?: -1.0
            }
            count == 0 -> -1.0
            clock == null -> t % (count / 30.0)
            else -> clock.invoke() ?: -1.0
        }
        if (stream == null && clock != null && heard >= 0 && heard.toInt() != loggedSecond) {     // once per second of speech
            loggedSecond = heard.toInt()
            Log.i("AvatarProto", "SPEECH heard %.3f s, frame %d of %d".format(heard, minOf((heard * 30).toInt(), count - 1), count))
        } else if (heard < 0) {
            loggedSecond = -1
        }
        live?.invoke()?.let { frame ->
            if (frame.stamp != liveStamp) {
                liveStamp = frame.stamp
                // Named for the picture as shown, which is how the avatar faces the person: no swap (see LiveFace).
                if (frame.restStamp != liveRestStamp) {
                    // The resting face has been measured (again): the avatar counts from there, with the brows'
                    // gains and the lips' seal the iPhone uses.
                    liveRestStamp = frame.restStamp
                    Native.setFaceLiveTable(face, 0, frame.names, frame.rest ?: FloatArray(0), 0f, false)
                    val gains = LiveFace.avatarGains + LiveFace.lidGains(frame.names, frame.rest)
                    Native.setFaceLiveTable(face, 1, gains.keys.toTypedArray(), gains.values.toFloatArray(), 0f, false)
                    Native.setFaceLiveTable(face, 2, LiveFace.avatarLipSeal.keys.toTypedArray(), LiveFace.avatarLipSeal.values.toFloatArray(),
                        LiveFace.avatarLipSealMost, false)
                }
                Native.setFaceLiveBrows(face, frame.browRise, false)
                Native.setFaceLive(face, frame.names, frame.values, false)
                liveYaw = frame.yaw
            }
        }
        Native.faceWeights(face, t, heard, weights)
        if (live != null) onLiveWeights?.invoke(weights)
        // The slow sway gives way to the person's own head turn while their face is followed: a face turned
        // to the right of the small picture turns the avatar to the right of the screen (the limit keeps it in view).
        val followed = Native.faceLiveActivity(face)
        val yaw = (12 * sin(t * 0.4)).toFloat() * (1 - followed) + (-liveYaw).coerceIn(-40f, 40f) * followed
        val drawn = Native.drawFrame(renderer, weights, yaw, force)
        if (t.toInt() != lateSecond) {          // once a second: how far behind its weights the picture is
            lateSecond = t.toInt()
            Native.lateness(renderer, late)
            Log.i("AvatarProto", "DRAW a frame is taken up %.0f ms after it is asked for, sent after %.0f, finished by the GPU after %.0f, shown after %.0f (at most %d on their way)"
                .format(late[0], late[1], late[2], late[3], framesAhead))
        }
        onDrawn?.let {
            Native.anchors(renderer, anchors)
            it(weights, anchors)
        }
        onFrame?.invoke(drawn, frameTimeNanos)
    }

    /** Stops drawing, frees the renderer and ends the drawing thread; the view draws nothing after this. */
    fun shutdown() {
        handler.post { release() }
        thread.quitSafely()
    }

    companion object {
        /** Frames a second every avatar view asks the display for. */
        const val DEFAULT_FRAME_RATE = 60f

        /**
         * How many frames may be on their way to the screen at once (Native.setFramesAhead; 0: no limit), for the
         * views made from here on. A Galaxy A56 draws about 80 frames a second on a display that asks for 120;
         * without a limit the frames queued up and each was shown 0.65 s after its weights were set (measured,
         * 7 Dec 2026: lips behind the sound, the mirror behind the face). With one frame on its way: 29 ms, at
         * the same rate. With two: 43 ms.
         */
        @Volatile var framesAhead = 1
    }
}
