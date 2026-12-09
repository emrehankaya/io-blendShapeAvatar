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
 * about 1-2 degrees of yaw for the front shots, 16-40 for the nearer side shots, face height 0.28-0.54.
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
            .setRunningMode(RunningMode.IMAGE).setNumFaces(1).setOutputFacialTransformationMatrixes(true)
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
        val result = landmarker?.detect(BitmapImageBuilder(bitmap).build()) ?: return null
        val found = result.faceLandmarks()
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
        // The turn is taken from the pose the landmarker works out for the face, as on the iPhone (TurnMeter): the
        // face's forward axis in the picture's axes (x to its right, z towards the camera) is the third column of
        // the matrix, which is stored a column after another. On saved photos that reading stays within 4 degrees
        // of where the camera stood round the head, further views included. The turn used to be read from how much
        // deeper one outer eye corner lies than the other (still the fallback when there is no pose).
        val pose = result.facialTransformationMatrixes().orElse(null)?.firstOrNull()?.takeIf { it.size == 16 }
        val yaw = if (pose != null) Math.toDegrees(atan2(pose[8].toDouble(), pose[10].toDouble()))
                  else Math.toDegrees(atan2((b.z() - a.z()) * w, (b.x() - a.x()) * w))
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
         * had stopped, and are sharp. The yaw was then read from the eye corners' depth; the pose's turn, read
         * since, steps a little less from one picture to the next (median 0.30 to 0.43 degrees against 0.39 to
         * 0.55 on the 328 saved pictures of two mirror recordings of this phone).
         */
        fun steady(a: FaceReading, b: FaceReading) =
            abs(a.yaw - b.yaw) < 4 && abs(a.pitch - b.pitch) < 4 && abs(a.roll - b.roll) < 4 && abs(a.height - b.height) < 0.03 &&
                abs(a.centerX - b.centerX) < 0.04 && abs(a.centerY - b.centerY) < 0.04

        /** The five views of a capture, in the order they are taken (the iPhone app's CaptureStep). */
        const val FRONT = 0
        const val SIDE = 1              // the head turned to one side: seen from about 28 degrees
        const val SIDE_FAR = 2          // further to that side, from 45 or more: the ear shows
        const val OTHER_SIDE = 3
        const val OTHER_SIDE_FAR = 4
        const val VIEWS = 5

        fun isFar(step: Int) = step == SIDE_FAR || step == OTHER_SIDE_FAR

        /**
         * The advice for a view, by the iPhone app's rules (FaceGuide.swift). firstSide is the sign of the turn the
         * first side shot was taken at (null if unknown): the views after it have to be on that side, then on the
         * opposite one. Which side comes first is not checked.
         *
         * frontYaw: the turn read when the front photo was taken (a face that looks straight at the phone reads as
         * one to three degrees); turns are counted from there.
         * nearTurn: the turn read at the nearer shot of the side being taken now; the further shot has to be clearly
         * beyond that, or the two photos would show the same.
         * holding: the pose was right a moment ago and is being held. Every limit then gives a little, so that a
         * measurement that wavers about a limit does not stop the count.
         *
         * The nearer side view asks for 25 to 38 degrees of turn, the further one for 45 to 62 (and at least 8 beyond
         * the nearer shot). Until 9 December a capture here had three views and the side one asked for 24 to 50 in
         * the turn read from the eye corners' depth, which reads 0.87 to 1.23 times what the landmarks' pose reads
         * (43 saved side photos) and read 56 and 59 for the two saved further views, which the pose reads as 45 and 49.
         *
         * The face's place is the mean of its landmarks, which moves towards the side the face points to: on saved
         * photos up to 0.22 off the middle in the nearer side views, 0.29 and 0.31 in the two further ones.
         */
        fun advice(step: Int, reading: FaceReading?, available: Boolean, firstSide: Double? = null, frontYaw: Double = 0.0,
                   nearTurn: Double? = null, holding: Boolean = false): GuideAdvice {
            if (!available) return GuideAdvice.Unavailable
            val r = reading ?: return GuideAdvice.NoFace
            val far = isFar(step)
            val give = if (holding) 1.0 else 0.0
            if (r.height < 0.26 - 0.02 * give) return GuideAdvice.Adjust("Biraz yaklaşın")
            if (r.height > 0.56 + 0.03 * give) return GuideAdvice.Adjust("Biraz uzaklaşın")
            val edge = 0.04 * give
            val across = (if (far) 0.12 else if (step != FRONT) 0.20 else 0.25) - edge
            if (r.centerX !in across..(1 - across) || r.centerY !in (0.35 - edge)..(0.75 + edge)) return GuideAdvice.Adjust("Yüzünüzü ortalayın")
            if (r.pitch > 18 + 5 * give) return GuideAdvice.Adjust("Telefonu göz hizasına kaldırın")
            if (r.pitch < -15 - 5 * give) return GuideAdvice.Adjust("Telefonu biraz indirin")
            // The line through the eye corners tilts in the picture when a turned head is seen from a little above or
            // below: in the first capture of five views the far view on one side read 11 to 16 degrees for a head
            // held upright (the other side -6 to -9), so the side views are given more room.
            if (abs(r.roll) > (if (far) 25 else if (step != FRONT) 20 else 15) + 5 * give) return GuideAdvice.Adjust("Başınızı dik tutun")
            if (step == FRONT) return if (abs(r.yaw) > 8 + 3 * give) GuideAdvice.Adjust("Kameraya düz bakın") else GuideAdvice.Good
            val yaw = r.yaw - frontYaw
            var turned = abs(yaw)                           // how far towards the side this view asks for
            if (firstSide != null) {
                if (step == SIDE_FAR) turned = yaw * firstSide
                if (step == OTHER_SIDE || step == OTHER_SIDE_FAR) {
                    turned = -yaw * firstSide
                    if (turned < -8) return GuideAdvice.Adjust("Öbür yana çevirin")
                }
            }
            val least = if (far) minOf(maxOf(45.0, (nearTurn ?: 0.0) + 8), 52.0) else 25.0
            if (turned < least - 3 * give) return GuideAdvice.Adjust("Biraz daha çevirin")
            if (turned > (if (far) 62 else 38) + 4 * give) return GuideAdvice.Adjust("Biraz geri dönün")
            return GuideAdvice.Good
        }
    }
}
