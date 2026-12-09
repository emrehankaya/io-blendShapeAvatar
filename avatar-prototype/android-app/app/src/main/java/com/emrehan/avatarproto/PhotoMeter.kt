package com.emrehan.avatarproto

import android.content.Context
import android.media.ExifInterface
import com.google.mediapipe.framework.image.BitmapImageBuilder
import com.google.mediapipe.tasks.core.BaseOptions
import com.google.mediapipe.tasks.vision.core.RunningMode
import com.google.mediapipe.tasks.vision.facelandmarker.FaceLandmarker
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.nio.ByteBuffer

/** What a photo scored (core/include/avatar_core_quality.h says what each number means). */
class PhotoMeasure(val sharpness: Float, val eyesOpen: Float, val mouthOpen: Float, val score: Float, val faceWidth: Int)

/**
 * Measures a photo as it will be used: upright and at the size the pipeline works on, with the face
 * landmarks found in it, by the shared code's avc_measure_photo. The capture takes a few photos at
 * each pose and keeps the one that scores highest. Not for the main thread: a photo takes a moment.
 */
class PhotoMeter(context: Context) {
    private val landmarker = FaceLandmarker.createFromOptions(context, FaceLandmarker.FaceLandmarkerOptions.builder()
        .setBaseOptions(BaseOptions.builder().setModelAssetPath("face_landmarker.task").build())
        .setRunningMode(RunningMode.IMAGE).setNumFaces(1)
        .setMinFaceDetectionConfidence(0.3f).setMinFacePresenceConfidence(0.3f).build())

    /** null when the photo cannot be read or no face is found in it. */
    fun measure(file: File): PhotoMeasure? {
        val bitmap = try {
            val orientation = ExifInterface(file.path).getAttributeInt(ExifInterface.TAG_ORIENTATION, ExifInterface.ORIENTATION_NORMAL)
            CapturePipeline.upright(file, CapturePipeline.turnsFor(orientation)).bitmap
        } catch (e: Exception) {
            return null
        }
        try {
            val width = bitmap.width
            val height = bitmap.height
            val found = landmarker.detect(BitmapImageBuilder(bitmap).build()).faceLandmarks()
            if (found.isEmpty() || found[0].size < LANDMARKS) return null
            val points = FloatArray(LANDMARKS * 2) { i -> if (i % 2 == 0) found[0][i / 2].x() * width else found[0][i / 2].y() * height }
            // The pixel values exactly as stored, as the pipeline hands them to the shared code.
            val pixels = ByteBuffer.allocate(width * height * 4)
            bitmap.copyPixelsToBuffer(pixels)
            val out = FloatArray(5)
            if (!Native.measurePhoto(pixels.array(), width, height, 4, points, out)) return null
            return PhotoMeasure(out[0], out[1], out[2], out[3], out[4].toInt())
        } catch (e: Exception) {
            return null
        } finally {
            bitmap.recycle()
        }
    }

    fun close() = landmarker.close()

    companion object {
        private const val LANDMARKS = 478

        /** Which candidate to keep: the highest score, the earliest among equals; the first when no face was found in any. */
        fun best(measures: List<PhotoMeasure?>): Int {
            var best = 0
            for ((i, m) in measures.withIndex()) {
                if (m == null) continue
                val leader = measures[best]
                if (leader == null || m.score > leader.score) best = i
            }
            return best
        }

        /** Adds one pose's record to the session's quality.json (the same file the iPhone app writes). */
        fun record(folder: File, shot: String, kept: Int, measures: List<PhotoMeasure?>, seconds: Double) {
            val file = File(folder, "quality.json")
            val shots = try { JSONObject(file.readText()).getJSONArray("shots") } catch (e: Exception) { JSONArray() }
            val others = JSONArray()
            for (i in 0 until shots.length()) if (shots.getJSONObject(i).optString("shot") != shot) others.put(shots.getJSONObject(i))
            others.put(JSONObject().put("shot", shot).put("kept", kept).put("seconds", seconds).put("candidates", JSONArray().apply {
                for (m in measures) {
                    put(if (m == null) JSONObject.NULL else JSONObject().put("sharpness", m.sharpness.toDouble()).put("eyesOpen", m.eyesOpen.toDouble())
                        .put("mouthOpen", m.mouthOpen.toDouble()).put("score", m.score.toDouble()).put("faceWidth", m.faceWidth))
                }
            }))
            file.writeText(JSONObject().put("shots", others).toString(2))
        }
    }
}
