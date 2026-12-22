package com.emrehan.avatarproto

import android.content.Context
import android.graphics.Bitmap
import android.util.Log
import com.google.mediapipe.framework.image.BitmapImageBuilder
import com.google.mediapipe.framework.image.ByteBufferExtractor
import com.google.mediapipe.tasks.vision.core.RunningMode
import com.google.mediapipe.tasks.vision.imagesegmenter.ImageSegmenter
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.nio.ByteBuffer
import java.util.Locale
import java.util.concurrent.Semaphore
import kotlin.math.abs

/**
 * An avatar from the whole of a session's video (core/include/avatar_core_make.h; README, "3B model telefonda"; the iPhone app's
 * HeadMaker.swift): some fifty of its frames, spread over the head's directions, are read in full with their landmarks and
 * masks, and the shared code finds the camera in each, measures the head's surface and makes the avatar from them, with its hair.
 * The hair's top comes from the frames in which the head is bent down; the landmarks are not needed in those.
 */
object HeadMaker {
    private const val FRAMES = 48
    private const val TOP_FRAMES = 40
    private const val LANES = 3                     // pictures looked at side by side, each lane with its own models
    private const val MOST_SIDE = 1080.0            // a frame's shorter side at most

    /** The steps as they begin; called on the thread that makes. */
    enum class Step { FRAMES, CAMERAS, SURFACE, SHAPE, SKIN, HAIR }

    /** What the shared code calls (native.cpp makerMake). */
    fun interface Progress { fun step(step: Int) }

    /** Of the making: its parts, each with the step it belongs to, and the shared code's report. */
    class Made(val parts: List<Triple<Step, String, Double>>, val report: String)

    private class Ready(val picture: Bitmap, val points: FloatArray?, val masks: List<ByteBuffer>, val maskWidth: Int, val maskHeight: Int, val score: Float, val seconds: Double)

    /** One lane's models, and the best picture so far of the moment it is looking at. */
    private class Tools(context: Context) {
        private val faces = FaceReader(context, false)
        private val segmenter: ImageSegmenter = ImageSegmenter.createFromOptions(context, ImageSegmenter.ImageSegmenterOptions.builder()
            .setBaseOptions(Models.options(context, Models.SEGMENTER).build())
            .setRunningMode(RunningMode.IMAGE).setOutputConfidenceMasks(true).setOutputCategoryMask(false).build())
        private var best: Bitmap? = null
        private var points: FloatArray? = null
        private var score = -1f
        private var seconds = 0.0

        fun close() { faces.close(); segmenter.close(); best?.recycle() }

        /** Takes the picture over. top: of the bent head. */
        fun look(picture: Bitmap, time: Double, top: Boolean) {
            if (top) {
                val sharp = Native.sharpness(picture)
                if (sharp > score) { best?.recycle(); best = picture; points = null; score = sharp; seconds = time } else picture.recycle()
                return
            }
            val look = faces.look(picture)
            val quality = FloatArray(5)
            if (look != null && Native.measurePhoto(VideoFrames.bytes(picture), picture.width, picture.height, 4, look.points, quality) && quality[3] > score) {
                best?.recycle()
                best = picture
                points = look.points
                score = quality[3]
                seconds = time
            } else picture.recycle()
        }

        /** The sharpest picture of the moment, with all the maker asks of it; the next moment begins. */
        fun finish(): Ready? {
            val picture = best ?: return null
            best = null
            val sharpness = score
            score = -1f
            val masks = segmenter.segment(BitmapImageBuilder(picture).build()).confidenceMasks().orElse(null)?.takeIf { it.size > 3 } ?: return null
            fun direct(k: Int) = ByteBufferExtractor.extract(masks[k]).let { from ->
                from.rewind()
                ByteBuffer.allocateDirect(from.remaining()).order(java.nio.ByteOrder.nativeOrder()).also { it.put(from) }
            }
            return Ready(picture, points, listOf(direct(1), direct(2), direct(3)), masks[1].width, masks[1].height, sharpness, seconds)       // hair, skin of the body, of the face
        }
    }

    /** Not for the main thread. Throws when the video is not enough for it: VideoFrames.choose's three frames may still be. */
    fun make(context: Context, session: File, film: FilmInfo, looked: VideoFrames.Looked, res: String, out: File, step: (Step) -> Unit): Made {
        val parts = ArrayList<Triple<Step, String, Double>>()
        var clock = System.nanoTime()
        step(Step.FRAMES)

        // 1. Which frames. Those filmed for the teeth are not of a resting face.
        val all = looked.frames.map { it.copyOf() }
        for (part in film.parts.filter { it.name == "dis" }) for (f in all) if (f[0] >= part.from - 0.3 && f[0] <= part.to + 0.3) f[1] = 0f
        val round = Native.chooseRound(VideoFrames.flat(all), FRAMES)
        if (round.size < 12) throw IllegalStateException("başın çevresini gören ${round.size} kare var")
        val top = Native.chooseTop(VideoFrames.flat(looked.frames), round, TOP_FRAMES).toSet()
        val order = (round.toList() + top).sorted()
        val picks = order.map { all[it] }
        val above = order.map { it in top }

        // 2. Those frames in full. The maker takes them in the video's order, whichever lane is done first.
        val reader = VideoReader(film.file(session))
        val wide = (reader.width * minOf(1.0, MOST_SIDE / minOf(reader.width, reader.height))).toInt()
        // The session's own three photos, as the older way leaves them: the list, the details and that way itself use them.
        fun cost(f: FloatArray, turn: Float) = abs(f[2] - turn) + 0.5f * abs(f[3] + 4) + if (f[10] < 0.15f) 15f else 0f
        val photos = HashMap<Int, String>()
        for ((label, turn) in listOf("on" to 0f, "sol" to VideoFrames.SIDE_TURN, "sag" to -VideoFrames.SIDE_TURN)) photos.putIfAbsent(picks.indices.filter { !above[it] }.minBy { cost(picks[it], turn) }, label)
        val written = HashMap<String, Triple<File, Int, Int>>()
        val maker = Native.makerCreate((film.focal ?: 0.0) * wide / reader.width)
        try {
            val waiting = HashMap<Int, Ready?>()
            var next = 0
            var added = 0
            var failure: Throwable? = null
            val tools = List(LANES) { Tools(context) }
            val lanes = VideoFrames.lanes(LANES)
            val room = Semaphore(LANES * 3)                 // so many pictures in hand at once
            fun work(lane: Int, what: () -> Unit) = lanes[lane].execute { try { if (failure == null) what() } catch (e: Throwable) { failure = e } }
            fun over(n: Int) = work(n % LANES) {
                val ready = tools[n % LANES].finish()
                val label = photos[n]
                if (ready != null && label != null) {
                    val file = File(FilmInfo.folder(session), "photo_$label.jpg")
                    file.outputStream().use { ready.picture.compress(Bitmap.CompressFormat.JPEG, 95, it) }
                    synchronized(written) { written[label] = Triple(file, ready.picture.width, ready.picture.height) }
                }
                synchronized(waiting) {
                    waiting[n] = ready
                    while (waiting.containsKey(next)) {
                        waiting.remove(next++)?.let {
                            if (Native.makerAdd(maker, it.picture, it.points, it.masks[0], it.masks[1], it.masks[2], it.maskWidth, it.maskHeight, it.score, it.seconds)) added++
                            it.picture.recycle()
                        }
                    }
                }
            }
            VideoFrames.hurry()
            try {
                var at = 0
                // About each moment three or four pictures.
                reader.readParts(picks.map { it[0] - 0.05 to it[0] + 0.05 }, wide, rate = 30.0) { n, shown, time ->
                    while (at < n) over(at++)
                    room.acquire()
                    val picture = shown.copy(Bitmap.Config.ARGB_8888, false)
                    lanes[n % LANES].execute { try { if (failure == null) tools[n % LANES].look(picture, time, above[n]) else picture.recycle() } catch (e: Throwable) { failure = e } finally { room.release() } }
                    failure == null
                }
                while (at < picks.size) over(at++)
            } finally {
                VideoFrames.close(lanes)
                tools.forEach { it.close() }
            }
            waiting.values.forEach { it?.picture?.recycle() }
            failure?.let { throw it }
            parts += Triple(Step.FRAMES, "Kareleri okuma ($added/${picks.size})", (System.nanoTime() - clock) / 1e9)

            // 3. The avatar.
            out.mkdirs()
            val report = DoubleArray(21)
            Native.makerMake(maker, "$res/template_ict.pack", res, out.absolutePath, { step(Step.entries[it + 1]) }, report)?.let { throw IllegalStateException(it) }
            parts += Triple(Step.CAMERAS, "Kameranın yerini bulma (${report[1].toInt()} kare)", report[12])
            parts += Triple(Step.SURFACE, "Başın yüzeyini ölçme (${report[2].toInt()} kare)", report[13])
            parts += Triple(Step.SHAPE, "Yüz şeklini oturtma", report[14])
            parts += Triple(Step.SKIN, "Cilt dokusu (${report[4].toInt()} kare)", report[15])
            parts += Triple(Step.HAIR, if (report[20] > 0) "Saç (tepe için ${report[20].toInt()} kare)" else "Saç", report[16])
            clock = System.nanoTime()

            VideoFrames.clearPhotos(session)
            for ((i, label) in listOf("on", "sol", "sag").withIndex()) {
                val (file, w, h) = written[label] ?: continue
                val base = "%02d_%s".format(i + 1, label)
                file.renameTo(File(session, "$base.jpg"))
                File(session, "$base.json").writeText(JSONObject().put("label", label).put("image", "$base.jpg").put("depthWidth", 0).put("depthHeight", 0)
                    .put("intrinsics", JSONArray(listOf(report[5], report[5], w / 2.0, h / 2.0))).put("referenceWidth", w).put("referenceHeight", h).put("photoWidth", w).put("photoHeight", h)
                    .put("exifOrientation", 1).put("device", film.device).put("timestamp", film.created).toString(2))
            }
            parts += Triple(Step.HAIR, "Kareleri kaydetme", (System.nanoTime() - clock) / 1e9)
            val words = "%d of %d frames placed, %.2f px, focal %.0f; surface from %d, %d vertices; face %.2f mm from it, ears %.2f and %.2f; skin from %d, %.0f%% covered".format(Locale.US,
                report[1].toInt(), report[0].toInt(), report[6], report[5], report[2].toInt(), report[10].toInt(), report[7], report[8], report[9], report[4].toInt(), 100 * report[11]) +
                "; hair %s, %d triangles, %d of %d frames of the bent head placed".format(Locale.US, arrayOf("none", "without a cap", "whole")[report[17].toInt()], report[18].toInt(), report[20].toInt(), report[19].toInt())
            Log.i("AvatarProto", "HEAD $words")
            return Made(parts, words)
        } finally {
            Native.makerFree(maker)
            written.values.forEach { it.first.delete() }          // those not taken into the session
        }
    }
}
