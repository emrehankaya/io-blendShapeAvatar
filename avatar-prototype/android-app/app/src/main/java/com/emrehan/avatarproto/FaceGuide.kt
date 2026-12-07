package com.emrehan.avatarproto

import android.content.Context
import android.graphics.Bitmap
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.util.Log
import android.view.PixelCopy
import android.view.SurfaceView
import com.google.mediapipe.framework.image.BitmapImageBuilder
import com.google.mediapipe.tasks.core.BaseOptions
import com.google.mediapipe.tasks.vision.core.RunningMode
import com.google.mediapipe.tasks.vision.facelandmarker.FaceLandmarker
import kotlin.math.abs
import kotlin.math.atan2

/** Where the face is in the camera's live picture and which way the head is turned. */
class FaceReading(
    val yaw: Double,        // degrees; positive when the face is turned towards the right side of the picture as it is shown
    val pitch: Double,      // degrees; positive when the phone is below eye level (the person looks down at it)
    val roll: Double,       // degrees
    val height: Double,     // face height / picture height
    val centerX: Double,    // 0 left ... 1 right
    val centerY: Double,    // 0 top ... 1 bottom
)

/** What to tell the person before a shot. */
sealed class GuideAdvice {
    object Unavailable : GuideAdvice()          // no live measurement: the circle is only a frame
    object NoFace : GuideAdvice()
    class Adjust(val what: String) : GuideAdvice()
    object Good : GuideAdvice()

    val text: String
        get() = when (this) {
            Unavailable -> "Yüzünüzü dairenin içine getirip elle çekin"
            NoFace -> "Yüzünüzü dairenin içine getirin"
            is Adjust -> what
            Good -> "Böyle kalın"
        }
}

/**
 * Live guidance during capture (the iPhone app's FaceGuide.swift): about eight times a second the
 * camera preview, as it is shown on screen, is copied into a small picture and MediaPipe's face
 * landmarks are found in it; the head's angles come from where the landmarks lie in depth.
 *
 * The angle formulas and the limits below were set on saved capture photos (see the README):
 * about 1-2 degrees of yaw for the front shots, 17-42 for the side shots, face height 0.28-0.54.
 * Because the picture is taken as it is shown, "towards the right" means the right of the screen
 * whether or not the phone shows the front camera as a mirror.
 *
 * logAll: every measurement is written to the log (GUIDEALL lines), not one a second; for measuring
 * how much the readings of a still head waver.
 */
class FaceGuide(context: Context, private val logAll: Boolean = false) {
    private val landmarker: FaceLandmarker? = runCatching {
        FaceLandmarker.createFromOptions(context, FaceLandmarker.FaceLandmarkerOptions.builder()
            .setBaseOptions(BaseOptions.builder().setModelAssetPath("face_landmarker.task").build())
            .setRunningMode(RunningMode.IMAGE).setNumFaces(1)
            .setMinFaceDetectionConfidence(0.4f).setMinFacePresenceConfidence(0.4f).build())
    }.getOrNull()
    private val thread = HandlerThread("guide").apply { start() }
    private val worker = Handler(thread.looper)
    private val main = Handler(Looper.getMainLooper())
    private val picture = Bitmap.createBitmap(240, 320, Bitmap.Config.ARGB_8888)
    @Volatile private var running = false
    private var lastLog = 0L

    val available get() = landmarker != null

    /** Starts measuring what `view` shows; onReading arrives on the main thread for every measurement (null: no face). */
    fun start(view: SurfaceView, onReading: (FaceReading?) -> Unit) {
        if (landmarker == null || running) return
        running = true
        val step = object : Runnable {
            override fun run() {
                if (!running) return
                val began = System.nanoTime()
                val again = { worker.postDelayed(this, maxOf(10L, 125L - (System.nanoTime() - began) / 1_000_000)); Unit }
                if (!view.holder.surface.isValid) return again()
                try {
                    PixelCopy.request(view, picture, { result ->
                        if (!running) return@request
                        val reading = if (result == PixelCopy.SUCCESS) read(picture) else null
                        val now = System.nanoTime()
                        if (logAll) {
                            Log.i("AvatarProto", reading?.let { "GUIDEALL %.3f yaw %.2f pitch %.2f roll %.2f height %.4f centre %.4f,%.4f".format(java.util.Locale.US,
                                now / 1e9, it.yaw, it.pitch, it.roll, it.height, it.centerX, it.centerY) } ?: "GUIDEALL %.3f no face".format(java.util.Locale.US, now / 1e9))
                        }
                        if (now - lastLog > 1_000_000_000L) {       // once a second, for checking the guidance from a computer
                            lastLog = now
                            Log.i("AvatarProto", reading?.let { "GUIDE yaw %.0f pitch %.0f roll %.0f height %.2f centre %.2f,%.2f".format(it.yaw, it.pitch, it.roll, it.height, it.centerX, it.centerY) } ?: "GUIDE no face")
                        }
                        main.post { if (running) onReading(reading) }
                        again()
                    }, worker)
                } catch (e: Exception) {
                    again()
                }
            }
        }
        worker.post(step)
    }

    fun stop() {
        running = false
        worker.removeCallbacksAndMessages(null)
    }

    fun close() {
        stop()
        worker.post {
            landmarker?.close()
            thread.quitSafely()
        }
    }

    /** The face in an upright picture, or null when there is none. */
    fun read(bitmap: Bitmap): FaceReading? {
        val found = landmarker?.detect(BitmapImageBuilder(bitmap).build())?.faceLandmarks() ?: return null
        if (found.isEmpty() || found[0].size < 264) return null
        val points = found[0]
        val w = bitmap.width.toDouble()
        val h = bitmap.height.toDouble()
        // Outer eye corners (the one on the picture's left, the one on its right), top of the forehead, chin.
        // x and y are fractions of the picture; z is depth on the scale of x (larger = farther away).
        val a = points[33]
        val b = points[263]
        val top = points[10]
        val chin = points[152]
        val yaw = Math.toDegrees(atan2((b.z() - a.z()) * w, (b.x() - a.x()) * w))
        val roll = Math.toDegrees(atan2((b.y() - a.y()) * h, (b.x() - a.x()) * w))
        val pitch = Math.toDegrees(atan2((chin.z() - top.z()) * w, (chin.y() - top.y()) * h))
        var minY = 1f; var maxY = 0f; var sumX = 0f; var sumY = 0f
        for (p in points) {
            minY = minOf(minY, p.y()); maxY = maxOf(maxY, p.y())
            sumX += p.x(); sumY += p.y()
        }
        return FaceReading(yaw, pitch, roll, (maxY - minY).toDouble(), (sumX / points.size).toDouble(), (sumY / points.size).toDouble())
    }

    companion object {
        /**
         * How still the face must be between two measurements (an eighth of a second apart) to count as holding the pose.
         *
         * Measured on the Galaxy A56 (7 Dec 2026, one capture, the head held for the three shots): between two
         * measurements of a held head the yaw moved by 1.3 degrees at most, the pitch by 1.9, the roll by 0.7, the
         * height by 0.004 and the centre by 0.005. The limits are two to eight times that, so the readings' own
         * wavering never stops the count; all three photos were taken by the count, 0.4 s or more after the head
         * had stopped, and are sharp.
         */
        fun steady(a: FaceReading, b: FaceReading) =
            abs(a.yaw - b.yaw) < 4 && abs(a.pitch - b.pitch) < 4 && abs(a.roll - b.roll) < 4 && abs(a.height - b.height) < 0.03 &&
                abs(a.centerX - b.centerX) < 0.04 && abs(a.centerY - b.centerY) < 0.04

        /**
         * The advice for a step (0 front, 1 one side, 2 the other side). firstSide is the sign of the
         * yaw the first side shot was taken at (null if unknown): the second side has to be the other one.
         *
         * holding: the pose was right a moment ago and is being held. Every limit then gives a little, so that a
         * measurement that wavers about a limit does not stop the count (as on the iPhone, where people found the
         * side shots hard to get).
         *
         * A side shot asks for 24 degrees of turn (20 while holding). It used to ask for 28: of the 28 side photos the
         * iPhone has taken, 13 read less than that here (17-27 degrees) although avatars were made from them, so this
         * phone asked people to turn further than the iPhone does. The iPhone's own limit, 20 in its detector's
         * reading, is about 23 degrees of real turn. In the first capture on the A56 the person turned to 32 and 33
         * degrees by themselves, so that capture says nothing about whether 24 is easier than 28.
         */
        fun advice(step: Int, reading: FaceReading?, available: Boolean, firstSide: Double? = null, holding: Boolean = false): GuideAdvice {
            if (!available) return GuideAdvice.Unavailable
            val r = reading ?: return GuideAdvice.NoFace
            val give = if (holding) 1.0 else 0.0
            if (r.height < 0.26 - 0.02 * give) return GuideAdvice.Adjust("Biraz yaklaşın")
            if (r.height > 0.56 + 0.03 * give) return GuideAdvice.Adjust("Biraz uzaklaşın")
            val edge = 0.04 * give
            if (r.centerX !in (0.25 - edge)..(0.75 + edge) || r.centerY !in (0.35 - edge)..(0.75 + edge)) return GuideAdvice.Adjust("Yüzünüzü ortalayın")
            if (r.pitch > 18 + 5 * give) return GuideAdvice.Adjust("Telefonu göz hizasına kaldırın")
            if (r.pitch < -15 - 5 * give) return GuideAdvice.Adjust("Telefonu biraz indirin")
            if (abs(r.roll) > 15 + 5 * give) return GuideAdvice.Adjust("Başınızı dik tutun")
            if (step == 0) return if (abs(r.yaw) > 8 + 3 * give) GuideAdvice.Adjust("Kameraya düz bakın") else GuideAdvice.Good
            var turned = abs(r.yaw)                         // how far towards the side this step asks for
            if (step == 2 && firstSide != null) {
                turned = -r.yaw * firstSide
                if (turned < -8) return GuideAdvice.Adjust("Öbür yana çevirin")
            }
            if (turned < 24 - 4 * give) return GuideAdvice.Adjust("Biraz daha çevirin")
            if (turned > 50 + 5 * give) return GuideAdvice.Adjust("Biraz geri dönün")
            return GuideAdvice.Good
        }
    }
}
