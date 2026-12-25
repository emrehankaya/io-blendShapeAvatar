package com.emrehan.avatarproto

import android.content.Context
import android.os.Handler
import android.os.HandlerThread
import android.util.Log
import android.view.Choreographer
import android.view.GestureDetector
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.VelocityTracker
import android.view.ViewConfiguration
import com.emrehan.avatarproto.studio.AvatarDriver
import com.emrehan.avatarproto.studio.BodyView
import com.emrehan.avatarproto.studio.FaceInputs
import com.emrehan.avatarproto.studio.MeshPart
import com.emrehan.avatarproto.studio.Scenes
import java.util.concurrent.CountDownLatch

/**
 * The avatar on screen. Filament draws into this view's surface from one dedicated thread
 * (the engine must be created, used and destroyed on the same thread); a Choreographer on that
 * thread asks for a frame at every screen refresh.
 *
 * What the avatar does at each moment (the speech, the person's own face, the feeling, the head, the light) is
 * AvatarDriver's, from what `inputs` holds. show() picks the scene, how much of the body is under the head, and the
 * camera's distance; where `leadable` is set the camera is led round him by the fingers (inputs.orbit).
 * onFrame is called on the drawing thread for every screen refresh with whether a frame was drawn and the
 * refresh's time in nanoseconds.
 */
class AvatarView(
    context: Context,
    private val avatarDir: String,
    private val resources: String,
    @Volatile private var scene: String,
    private val inputs: FaceInputs,
    private val shapeNames: Array<String>,
    @Volatile private var framing: Double = 1.0,      // how far the camera stands, in the scene's own distances
    @Volatile private var quality: String = "",       // extra render-job lines, e.g. "msaa 1\nshadowtype pcf"
    private val force: Boolean = true,      // draw every refresh even when Filament advises skipping
    // Ask the display for this refresh rate (0 = leave it alone). 60 unless told otherwise: on a 120 Hz screen the
    // avatar was drawn 81 times a second, the processor's work follows the frame count, and the phone heated.
    private val frameRate: Float = DEFAULT_FRAME_RATE,
    @Volatile private var body: BodyView = BodyView.OFF,
    private val onFrame: ((Boolean, Long) -> Unit)? = null,
) : SurfaceView(context), SurfaceHolder.Callback, Choreographer.FrameCallback {

    private val thread = HandlerThread("avatar-render").apply { start() }
    private val handler = Handler(thread.looper)
    /**
     * Called on the drawing thread after every picture, while set, with the weights the face has and where each
     * blendshape acts in the picture (Native.anchors): what the filters lay over the avatar. The arrays are reused.
     */
    @Volatile var onDrawn: ((FloatArray, FloatArray) -> Unit)? = null
    /** The scene's own light (nine numbers, Native.lighting) and its name, each time the avatar is loaded. Main thread. */
    var onLighting: ((String, FloatArray) -> Unit)? = null
    /** What the mesh is made of, when it is first shown for this avatar. Main thread. */
    var onMesh: ((List<MeshPart>) -> Unit)? = null
    /** A place is being loaded (its name), which takes a moment in which nothing is drawn; null: it is over. Main thread. */
    var onLoading: ((String?) -> Unit)? = null
    /** The avatar could not be drawn, and why. Main thread. */
    var onProblem: ((String) -> Unit)? = null
    /** The camera was led by hand. */
    var onLed: (() -> Unit)? = null
    /** One finger turns the camera round him, two bring it nearer, two taps put it back. */
    var leadable = false
    private val fingers by lazy { Fingers() }
    private val anchors = FloatArray(shapeNames.size * 3)
    private val late = FloatArray(4)
    private var lateSecond = -1
    // Touched only on the drawing thread.
    private var renderer = 0L
    private var driver: AvatarDriver? = null
    private var started = 0L
    private var running = false
    private var ended = false
    private var wide = 0                                // the surface's size
    private var high = 0
    private var zoomShown = 1.0

    init {
        holder.addCallback(this)
        inputs.orbit.body = body
    }

    /**
     * Another scene, view of the body, distance of the camera or quality of drawing. The distance alone moves the camera; for
     * the others the avatar is loaded again (the last picture stays meanwhile).
     */
    fun show(scene: String, framing: Double, body: BodyView, quality: String) {
        if (scene == this.scene && framing == this.framing && body == this.body && quality == this.quality) return
        val onlyFraming = scene == this.scene && body == this.body && quality == this.quality
        if (scene != this.scene) inputs.lighting = null         // another scene: its own light until the light card says otherwise
        this.scene = scene
        this.framing = framing
        this.quality = quality
        this.body = body
        inputs.orbit.body = body
        if (onlyFraming) {
            handler.post { placeCamera() }
            return
        }
        handler.removeCallbacks(rebuild)
        handler.post(rebuild)
    }

    /** The camera's distance alone, while its slider is dragged, two fingers bring it nearer or the view changes its shape: nothing is loaded again. */
    private fun placeCamera() {
        if (renderer == 0L || !running) return
        zoomShown = inputs.orbit.shown.zoom
        val (metres, times) = Scenes.distances(resources, scene, framing * zoomShown, wide, high, body)
        Native.setDistance(renderer, metres, times)
    }

    private val rebuild = Runnable { if (renderer != 0L) build() }

    override fun surfaceCreated(holder: SurfaceHolder) {}

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        handler.post {
            wide = width
            high = height
            if (ended || !holder.surface.isValid) return@post
            if (renderer == 0L || !running) build() else {
                Native.resizeRenderer(renderer, width, height)
                placeCamera()
            }
        }
    }

    /** Builds the renderer for the avatar, in place of the one there is. Drawing thread only. */
    private fun build() {
        val began = System.nanoTime()
        stop()
        if (frameRate > 0f) holder.surface.setFrameRate(frameRate, android.view.Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE)
        renderer = Native.createRenderer(holder.surface, wide, high)
        if (renderer == 0L) return
        val shown = scene
        val figure = body
        if (Scenes.isPlace(shown)) post { onLoading?.invoke(Scenes.label(shown)) }
        // On the screen he keeps moving smoothly on a warm phone, too: rather fewer pixels then than fewer pictures (`adapt`).
        val lines = listOf("framing $framing", onScreen, Scenes.bodyLines(resources, figure), quality).filter { it.isNotEmpty() }.joinToString("\n")
        val problem = try {
            Scenes.ready(context, shown, resources)
            Native.loadAvatar(renderer, avatarDir, resources, shown, wide, high, lines)
        } catch (e: java.io.IOException) { e.message ?: "sahne okunamadı" }
        post { onLoading?.invoke(null) }
        if (problem != null) {
            Log.i("AvatarProto", "RENDER error: $problem")
            post { onProblem?.invoke(problem) }
            return
        }
        Native.setFramesAhead(renderer, framesAhead)
        val driver = driver ?: AvatarDriver(shapeNames, resources).also { fresh ->
            driver = fresh
            fresh.onMesh = { parts -> post { onMesh?.invoke(parts) } }
            started = System.nanoTime()
        }
        driver.loaded(renderer)
        val own = FloatArray(9)
        Native.lighting(renderer, own)
        post { onLighting?.invoke(shown, own) }
        running = true
        placeCamera()                                   // (as near as two fingers had it)
        Log.i("AvatarProto", "RENDER $shown (${figure.key}), camera at %.2f, %dx%d: ready in %.0f ms".format(framing, wide, high, (System.nanoTime() - began) / 1e6))
        Choreographer.getInstance().postFrameCallback(this)
    }

    /** The surface is about to go away: stop and free the renderer before returning. */
    override fun surfaceDestroyed(holder: SurfaceHolder) {
        val done = CountDownLatch(1)
        val asked = handler.post {
            stop()
            done.countDown()
        }
        // After shutdown() the thread takes nothing more: it is already freeing the renderer, so wait for it to end
        // instead (waiting for an answer it will never give froze the app whenever a screen with an avatar was left).
        if (asked) done.await() else thread.join(3000)
    }

    /** Stops drawing and frees the renderer. Drawing thread only; harmless when done twice. */
    private fun stop() {
        running = false
        Choreographer.getInstance().removeFrameCallback(this)
        if (renderer != 0L) Native.destroyRenderer(renderer)
        renderer = 0L
    }

    override fun doFrame(frameTimeNanos: Long) {
        val driver = driver ?: return
        if (!running) return
        Choreographer.getInstance().postFrameCallback(this)
        val began = AvatarDriver.threadNanos()
        val t = (frameTimeNanos - started) / 1e9
        driver.pose(renderer, inputs, t)
        if (Math.abs(inputs.orbit.shown.zoom - zoomShown) > 0.0005) placeCamera()
        inputs.live?.noteAvatar(driver.weights)
        val drawn = Native.drawFrame(renderer, driver.weights, driver.yaw, force)
        driver.count(renderer, AvatarDriver.threadNanos() - began, drawn, inputs)
        if (t.toInt() != lateSecond) {          // once a second: how far behind its weights the picture is
            lateSecond = t.toInt()
            Native.lateness(renderer, late)
            val stats = inputs.frameStats
            Log.i("AvatarProto", ("DRAW a frame is taken up %.0f ms after it is asked for, sent after %.0f, finished by the GPU after %.0f, shown after %.0f (at most %d on their way); " +
                "%.0f pictures of the avatar in the last second, %.1f ms of the processor each, %.0f %% of the width drawn").format(late[0], late[1], late[2], late[3], framesAhead, stats.fps, stats.stepMs,
                Native.resolution(renderer) * 100))
        }
        onDrawn?.let {
            Native.anchors(renderer, anchors)
            it(driver.weights, anchors)
        }
        onFrame?.invoke(drawn, frameTimeNanos)
    }

    /** Stops drawing, frees the renderer and ends the drawing thread; the view draws nothing after this. */
    fun shutdown() {
        handler.post {
            ended = true
            stop()
            driver?.close()
            driver = null
        }
        thread.quitSafely()
    }

    @android.annotation.SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean = if (leadable) fingers.touch(event) else super.onTouchEvent(event)

    /** The fingers on the avatar, told to the camera: turned and brought nearer in one go. */
    private inner class Fingers {
        private val pinch = ScaleGestureDetector(context, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
            override fun onScale(detector: ScaleGestureDetector): Boolean {
                inputs.orbit.pinch(detector.scaleFactor.toDouble())
                onLed?.invoke()
                return true
            }
        }).apply { isQuickScaleEnabled = false }
        private val taps = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
            override fun onDoubleTap(e: MotionEvent): Boolean { inputs.orbit.reset(); return true }
        })
        private val slop = ViewConfiguration.get(context).scaledTouchSlop
        private var speed: VelocityTracker? = null
        private var x = 0f
        private var y = 0f
        private var turning = false

        fun touch(event: MotionEvent): Boolean {
            pinch.onTouchEvent(event)
            taps.onTouchEvent(event)
            val action = event.actionMasked
            if (action == MotionEvent.ACTION_DOWN) { speed?.recycle(); speed = VelocityTracker.obtain(); turning = false }
            speed?.addMovement(event)
            // Where the fingers are, taken together; one put down or lifted is no movement.
            val lifted = if (action == MotionEvent.ACTION_POINTER_UP) event.actionIndex else -1
            val down = (0 until event.pointerCount).filter { it != lifted }
            val nowX = down.map { event.getX(it) }.average().toFloat()
            val nowY = down.map { event.getY(it) }.average().toFloat()
            val across = maxOf(minOf(width, height), 1).toDouble()          // (this view's own, on the main thread)
            when (action) {
                MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN, MotionEvent.ACTION_POINTER_UP -> { x = nowX; y = nowY }
                MotionEvent.ACTION_MOVE -> {
                    if (!turning && Math.hypot((nowX - x).toDouble(), (nowY - y).toDouble()) > slop) { turning = true; x = nowX; y = nowY }
                    if (turning) {
                        inputs.orbit.drag((nowX - x) / across, (nowY - y) / across)
                        x = nowX; y = nowY
                        onLed?.invoke()
                    }
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    if (turning) {
                        speed?.computeCurrentVelocity(1000)
                        val on = action == MotionEvent.ACTION_UP
                        inputs.orbit.release(if (on) (speed?.xVelocity ?: 0f) / across else 0.0, if (on) (speed?.yVelocity ?: 0f) / across else 0.0)
                    }
                    turning = false
                    speed?.recycle()
                    speed = null
                }
            }
            return true
        }
    }

    companion object {
        /** Frames a second every avatar view asks the display for. */
        const val DEFAULT_FRAME_RATE = 60f

        /**
         * Job lines of everything drawn on the screen: as on the iPhone, down to six tenths of the width while the graphics chip does
         * not keep up; and, only here, plain shadows from afar (a Galaxy A56 drew the whole of him in the café 40 times a second
         * with soft ones and 52 with these; near, where their soft edge on the neck is seen, they stay soft).
         */
        @Volatile var onScreen = "adapt 0.6\nshadowmap 2048\nfarshadows pcf"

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
