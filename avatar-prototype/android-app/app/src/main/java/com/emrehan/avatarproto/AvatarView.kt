package com.emrehan.avatarproto

import android.content.Context
import android.os.Handler
import android.os.HandlerThread
import android.util.Log
import android.view.Choreographer
import android.view.SurfaceHolder
import android.view.SurfaceView
import com.emrehan.avatarproto.studio.AvatarDriver
import com.emrehan.avatarproto.studio.FaceInputs
import com.emrehan.avatarproto.studio.MeshPart
import java.util.concurrent.CountDownLatch

/**
 * The avatar on screen. Filament draws into this view's surface from one dedicated thread
 * (the engine must be created, used and destroyed on the same thread); a Choreographer on that
 * thread asks for a frame at every screen refresh.
 *
 * What the avatar does at each moment (the speech, the person's own face, the feeling, the head, the light) is
 * AvatarDriver's, from what `inputs` holds. show() picks the scene and the camera's distance.
 * onFrame is called on the drawing thread for every screen refresh with whether a frame was drawn and the
 * refresh's time in nanoseconds.
 */
class AvatarView(
    context: Context,
    private val avatarDir: String,
    private val resources: String,
    private var scene: String,
    private val inputs: FaceInputs,
    private val shapeNames: Array<String>,
    private var framing: Double = 1.0,      // how far the camera stands, in the scene's own distances
    private var quality: String = "",       // extra render-job lines, e.g. "msaa 1\nshadowtype pcf"
    private val force: Boolean = true,      // draw every refresh even when Filament advises skipping
    // Ask the display for this refresh rate (0 = leave it alone). 60 unless told otherwise: on a 120 Hz screen the
    // avatar was drawn 81 times a second, the processor's work follows the frame count, and the phone heated.
    private val frameRate: Float = DEFAULT_FRAME_RATE,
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
    private val anchors = FloatArray(shapeNames.size * 3)
    private val late = FloatArray(4)
    private var lateSecond = -1
    // Touched only on the drawing thread.
    private var renderer = 0L
    private var driver: AvatarDriver? = null
    private var started = 0L
    private var running = false
    private var ended = false
    private var width = 0
    private var height = 0
    private var loadedStepBack = 1.0

    init {
        holder.addCallback(this)
    }

    /**
     * Another scene, distance of the camera or quality of drawing. The three are in the job the renderer is built from, so
     * the avatar is loaded again (the last picture stays meanwhile); while the distance's slider is dragged, only once it has
     * stood still for a quarter of a second (as in the Mac and iPhone apps).
     */
    fun show(scene: String, framing: Double, quality: String) {
        if (scene == this.scene && framing == this.framing && quality == this.quality) return
        val onlyFraming = scene == this.scene && quality == this.quality
        if (scene != this.scene) inputs.lighting = null         // another scene: its own light until the light card says otherwise
        this.scene = scene
        this.framing = framing
        this.quality = quality
        handler.removeCallbacks(rebuild)
        handler.postDelayed(rebuild, if (onlyFraming) 250 else 0)
    }

    private val rebuild = Runnable { if (renderer != 0L) build() }

    override fun surfaceCreated(holder: SurfaceHolder) {}

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        handler.post {
            this.width = width
            this.height = height
            if (ended || !holder.surface.isValid) return@post
            // (a narrower or wider view: the camera's distance is in the job)
            if (renderer == 0L || Math.abs(stepBack(width, height) - loadedStepBack) > 0.02) build() else Native.resizeRenderer(renderer, width, height)
        }
    }

    /** Builds the renderer for the avatar, in place of the one there is. Drawing thread only. */
    private fun build() {
        val began = System.nanoTime()
        stop()
        if (frameRate > 0f) holder.surface.setFrameRate(frameRate, android.view.Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE)
        renderer = Native.createRenderer(holder.surface, width, height)
        if (renderer == 0L) return
        val shown = scene
        Native.loadAvatar(renderer, avatarDir, resources, shown, width, height, "framing $framing\n$quality")?.let {
            Log.i("AvatarProto", "RENDER error: $it")
            return
        }
        loadedStepBack = stepBack(width, height)
        Native.setFramesAhead(renderer, framesAhead)
        val driver = driver ?: AvatarDriver(shapeNames).also { fresh ->
            driver = fresh
            fresh.onMesh = { parts -> post { onMesh?.invoke(parts) } }
            started = System.nanoTime()
        }
        driver.loaded(renderer)
        val own = FloatArray(9)
        Native.lighting(renderer, own)
        post { onLighting?.invoke(shown, own) }
        Log.i("AvatarProto", "RENDER $shown, camera at %.2f, %dx%d: ready in %.0f ms".format(framing, width, height, (System.nanoTime() - began) / 1e6))
        running = true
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
        inputs.live?.noteAvatar(driver.weights)
        val drawn = Native.drawFrame(renderer, driver.weights, driver.yaw, force)
        driver.count(renderer, AvatarDriver.threadNanos() - began, drawn, inputs)
        if (t.toInt() != lateSecond) {          // once a second: how far behind its weights the picture is
            lateSecond = t.toInt()
            Native.lateness(renderer, late)
            val stats = inputs.frameStats
            Log.i("AvatarProto", ("DRAW a frame is taken up %.0f ms after it is asked for, sent after %.0f, finished by the GPU after %.0f, shown after %.0f (at most %d on their way); " +
                "%.0f pictures of the avatar in the last second, %.1f ms of the processor each").format(late[0], late[1], late[2], late[3], framesAhead, stats.fps, stats.stepMs))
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

    companion object {
        /** Frames a second every avatar view asks the display for. */
        const val DEFAULT_FRAME_RATE = 60f

        /** How many times further back the camera stands in a view of this size, to keep the head's width in it (avatar::composeJob). */
        private fun stepBack(width: Int, height: Int): Double {
            val aspect = width.toDouble() / maxOf(height, 1)
            return if (aspect < 0.72) minOf(0.72 / aspect, 1.6) else 1.0
        }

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
