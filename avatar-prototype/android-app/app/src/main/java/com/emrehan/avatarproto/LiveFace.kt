package com.emrehan.avatarproto

import android.content.Context
import android.graphics.Bitmap
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.util.Log
import android.view.PixelCopy
import android.view.SurfaceHolder
import android.view.SurfaceView
import com.google.mediapipe.framework.image.BitmapImageBuilder
import com.google.mediapipe.tasks.core.BaseOptions
import com.google.mediapipe.tasks.vision.core.RunningMode
import com.google.mediapipe.tasks.vision.facelandmarker.FaceLandmarker
import kotlin.math.atan2

/**
 * The person's own face, followed live by the front camera (the iPhone app's LiveFace.swift,
 * which uses ARKit; here MediaPipe does the measuring): the camera's picture, as it is shown in a
 * small preview, is copied many times a second and MediaPipe gives the 52 blendshape values of
 * the face in it and its landmarks, from which the head's turn is worked out as in FaceGuide.
 *
 * The values are named for the picture as it is shown: "Left" is the eye on the right of the
 * picture. The avatar faces the person, so its left is on the right of the screen too, and the
 * values go to the avatar under the same names: whatever happens on one side of the small picture
 * happens on the same side of the avatar, like a reflection.
 */
class LiveFace(context: Context) : SurfaceHolder.Callback {
    /** One measurement. yaw: degrees, positive when the face is turned towards the right of the picture as shown. */
    class Frame(val names: Array<String>, val values: FloatArray, val yaw: Float, val stamp: Int)

    private val landmarker: FaceLandmarker? = runCatching {
        FaceLandmarker.createFromOptions(context, FaceLandmarker.FaceLandmarkerOptions.builder()
            .setBaseOptions(BaseOptions.builder().setModelAssetPath("face_landmarker.task").build())
            .setRunningMode(RunningMode.IMAGE).setNumFaces(1).setOutputFaceBlendshapes(true)
            .setMinFaceDetectionConfidence(0.4f).setMinFacePresenceConfidence(0.4f).build())
    }.getOrNull()
    private val camera = FrontCamera(context)
    private val thread = HandlerThread("live-face").apply { start() }
    private val worker = Handler(thread.looper)
    private val main = Handler(Looper.getMainLooper())
    private val picture = Bitmap.createBitmap(240, 320, Bitmap.Config.ARGB_8888)
    private var preview: SurfaceView? = null
    private var onState: ((Boolean, String?) -> Unit)? = null
    @Volatile private var running = false
    private var opened = false
    private var stamp = 0
    private var lastLog = 0L
    private var tracking = false

    /** The latest measurement, or null while no face is seen. Read from any thread. */
    @Volatile var latest: Frame? = null
        private set

    val available get() = landmarker != null && camera.available
    val previewSize get() = camera.previewSize

    /**
     * Starts the camera on `view` (a small preview the person sees) and the measuring.
     * onState, on the main thread: whether a face is being followed, and what went wrong if something did.
     */
    fun start(view: SurfaceView, onState: (Boolean, String?) -> Unit) {
        this.onState = onState
        if (!available) return onState(false, "Bu telefonda canlı yüz izleme kullanılamıyor")
        preview = view
        view.holder.setFixedSize(camera.previewSize.width, camera.previewSize.height)
        view.holder.addCallback(this)
    }

    override fun surfaceCreated(holder: SurfaceHolder) {}

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        if (opened || width != camera.previewSize.width || height != camera.previewSize.height) return
        opened = true
        camera.open(holder.surface) { error ->
            if (error != null) {
                Log.i("AvatarProto", "LIVE error: $error")
                onState?.invoke(false, "Kamera açılamadı")
            } else {
                running = true
                worker.post(step)
            }
        }
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        running = false
    }

    private val step = object : Runnable {
        override fun run() {
            val view = preview
            if (!running || view == null) return
            val began = System.nanoTime()
            val again = { worker.postDelayed(this, maxOf(5L, 40L - (System.nanoTime() - began) / 1_000_000)); Unit }
            if (!view.holder.surface.isValid) return again()
            try {
                PixelCopy.request(view, picture, { result ->
                    if (!running) return@request
                    val frame = if (result == PixelCopy.SUCCESS) measure(picture) else null
                    latest = frame
                    val now = System.nanoTime()
                    if (now - lastLog > 1_000_000_000L) {       // once a second, for checking from a computer
                        lastLog = now
                        Log.i("AvatarProto", frame?.let { describe(it) } ?: "LIVE no face")
                    }
                    if ((frame != null) != tracking) {
                        tracking = frame != null
                        val seen = tracking
                        main.post { onState?.invoke(seen, null) }
                    }
                    again()
                }, worker)
            } catch (e: Exception) {
                again()
            }
        }
    }

    /** The face in an upright picture: its blendshape values and how far the head is turned; null when there is none. */
    fun measure(bitmap: Bitmap): Frame? {
        val result = landmarker?.detect(BitmapImageBuilder(bitmap).build()) ?: return null
        val points = result.faceLandmarks().firstOrNull() ?: return null
        val shapes = result.faceBlendshapes().orElse(null)?.firstOrNull() ?: return null
        if (points.size < 264) return null
        // Outer eye corners: x is a fraction of the picture's width, z is depth on the same scale.
        val a = points[33]
        val b = points[263]
        val yaw = Math.toDegrees(atan2((b.z() - a.z()).toDouble(), (b.x() - a.x()).toDouble())).toFloat()
        stamp += 1
        return Frame(Array(shapes.size) { shapes[it].categoryName() }, FloatArray(shapes.size) { shapes[it].score() }, yaw, stamp)
    }

    fun describe(frame: Frame): String {
        fun value(name: String) = frame.names.indexOf(name).let { if (it >= 0) frame.values[it] else 0f }
        return "LIVE jawOpen %.2f eyeBlinkLeft %.2f eyeBlinkRight %.2f mouthSmileLeft %.2f yaw %.0f".format(
            value("jawOpen"), value("eyeBlinkLeft"), value("eyeBlinkRight"), value("mouthSmileLeft"), frame.yaw)
    }

    /** Stops measuring and releases the camera. */
    fun close() {
        running = false
        latest = null
        preview?.holder?.removeCallback(this)
        camera.close()
        worker.removeCallbacksAndMessages(null)
        worker.post {
            landmarker?.close()
            thread.quitSafely()
        }
    }
}
