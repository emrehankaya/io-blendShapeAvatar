package com.emrehan.avatarproto

import android.content.Context
import android.graphics.Bitmap
import android.net.Uri
import android.os.Build
import android.provider.OpenableColumns
import android.util.Log
import com.emrehan.avatarproto.ui.Ui
import com.google.mediapipe.framework.image.BitmapImageBuilder
import com.google.mediapipe.framework.image.ByteBufferExtractor
import com.google.mediapipe.tasks.core.BaseOptions
import com.google.mediapipe.tasks.vision.core.RunningMode
import com.google.mediapipe.tasks.vision.facelandmarker.FaceLandmarker
import com.google.mediapipe.tasks.vision.imagesegmenter.ImageSegmenter
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.nio.ByteBuffer
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import java.util.concurrent.Executors
import java.util.concurrent.Semaphore
import java.util.concurrent.TimeUnit
import kotlin.math.abs
import kotlin.math.roundToInt

/**
 * What the app keeps beside a session's video (the iPhone app's FilmInfo, the same film.json): where it came from, the lens
 * it was filmed with, and what was filmed when. A session's video and what belongs to it live in <session>/video.
 */
class FilmInfo(val source: String, val file: String, val original: String?, val seconds: Double, val width: Int, val height: Int,
               val focal: Double?, val parts: List<Part>, val device: String = "${Build.MANUFACTURER} ${Build.MODEL}", val created: String = now()) {
    class Part(val name: String, val from: Double, val to: Double)      // seconds in the video

    val filmed get() = source == "camera"
    fun file(session: File) = File(folder(session), file)

    fun save(session: File) {
        val json = JSONObject().put("source", source).put("file", file).put("original", original).put("seconds", seconds).put("width", width).put("height", height)
            .put("focal", focal).put("parts", JSONArray(parts.map { JSONObject().put("name", it.name).put("from", it.from).put("to", it.to) })).put("device", device).put("created", created)
        File(folder(session), "film.json").writeText(json.toString(2))
    }

    companion object {
        val partNames = listOf("on", "yan", "oburYan", "alt", "tepe", "dis")

        fun folder(session: File) = File(session, "video")
        fun poster(session: File) = File(folder(session), "poster.jpg")
        fun newName() = "capture_" + SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(Date())
        private fun now() = SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.US).apply { timeZone = TimeZone.getTimeZone("UTC") }.format(Date())

        fun load(session: File): FilmInfo? = runCatching {
            val o = JSONObject(File(folder(session), "film.json").readText())
            FilmInfo(o.getString("source"), o.getString("file"), o.optString("original").ifEmpty { null }, o.getDouble("seconds"), o.getInt("width"), o.getInt("height"),
                if (o.isNull("focal")) null else o.getDouble("focal"),
                o.getJSONArray("parts").let { a -> List(a.length()) { a.getJSONObject(it).let { p -> Part(p.getString("name"), p.getDouble("from"), p.getDouble("to")) } } },
                o.optString("device"), o.optString("created"))
        }.getOrNull()

        /** Takes a picked video into a new session. Off the main thread; throws with words for the person. */
        fun bring(context: Context, uri: Uri, root: File): File {
            val shown = runCatching {
                context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { if (it.moveToFirst()) it.getString(0) else null }
            }.getOrNull() ?: uri.lastPathSegment ?: "video.mp4"
            return bring(shown, root) { to ->
                (context.contentResolver.openInputStream(uri) ?: throw IllegalStateException("Video açılamadı.")).use { input -> to.outputStream().use { input.copyTo(it, 1 shl 20) } }
            }
        }

        fun bring(name: String, root: File, copy: (File) -> Unit): File {
            val session = File(root, newName())
            folder(session).mkdirs()
            try {
                val ending = name.substringAfterLast('.', "mp4").lowercase(Locale.US).filter { it.isLetterOrDigit() }.ifEmpty { "mp4" }
                val video = File(folder(session), "film.$ending")
                copy(video)
                val reader = VideoReader(video)
                if (reader.seconds < 4) throw IllegalStateException("Video çok kısa: ${reader.seconds.roundToInt()} sn. En az 10 saniyelik bir video seçin.")
                if (reader.seconds > 240) throw IllegalStateException("Video çok uzun: ${Ui.clock(reader.seconds)}. En çok 4 dakikalık bir video seçin.")
                FilmInfo("library", video.name, name, reader.seconds, reader.width, reader.height, null, emptyList()).save(session)
                // Called after its file, as on the Mac, when that is more than a number (the gallery hands over only a number).
                val stem = name.substringBeforeLast('.')
                if (stem.any { it.isLetter() }) File(session, "info.json").writeText(JSONObject().put("name", stem).toString(1))
                reader.picture(minOf(0.5, reader.seconds / 2), 480)?.let { p -> poster(session).outputStream().use { p.compress(Bitmap.CompressFormat.JPEG, 80, it) } }
                return session
            } catch (e: Exception) {
                session.deleteRecursively()
                throw e
            }
        }
    }
}

/** MediaPipe's face landmarks in upright pictures. following: of one film, one after the other (faster and steadier). */
class FaceReader(context: Context, private val following: Boolean) {
    /** face: Native.readFace's values; points: 478 x 2, pixels; eyes: eyeLookDown, eyeLookUp and eyeBlink, each the mean of both eyes'. eyes and jawOpen: null while following. */
    class Look(val face: FloatArray, val points: FloatArray, val eyes: FloatArray?, val jawOpen: Float?)

    private var clock = 0L
    private val landmarker = FaceLandmarker.createFromOptions(context, FaceLandmarker.FaceLandmarkerOptions.builder()
        .setBaseOptions(Models.options(context, Models.FACE).build())
        .setRunningMode(if (following) RunningMode.VIDEO else RunningMode.IMAGE).setNumFaces(1).setOutputFacialTransformationMatrixes(true)
        .setOutputFaceBlendshapes(!following)       // of the frames an avatar is made from: where the eyes look, how far the jaw is open
        .setMinFaceDetectionConfidence(0.3f).setMinFacePresenceConfidence(0.3f).setMinTrackingConfidence(0.3f).build())

    /** null when the picture shows no face. */
    fun look(picture: Bitmap): Look? {
        val image = BitmapImageBuilder(picture).build()
        clock += 100                    // the landmarker only wants its pictures' times to go up
        val result = if (following) landmarker.detectForVideo(image, clock) else landmarker.detect(image)
        val found = result.faceLandmarks().firstOrNull()?.takeIf { it.size == POINTS } ?: return null
        val raw = FloatArray(POINTS * 3) { i -> found[i / 3].let { if (i % 3 == 0) it.x() else if (i % 3 == 1) it.y() else it.z() } }
        val face = FloatArray(7)
        if (!Native.readFace(raw, result.facialTransformationMatrixes().orElse(null)?.firstOrNull(), picture.width, picture.height, face)) return null
        val shapes = result.faceBlendshapes().orElse(null)?.firstOrNull()?.associate { it.categoryName() to it.score() }
        return Look(face, FloatArray(POINTS * 2) { i -> if (i % 2 == 0) found[i / 2].x() * picture.width else found[i / 2].y() * picture.height },
            shapes?.let { of -> FloatArray(3) { k -> listOf("eyeLookDown", "eyeLookUp", "eyeBlink")[k].let { ((of[it + "Left"] ?: 0f) + (of[it + "Right"] ?: 0f)) / 2 } } }, shapes?.get("jawOpen"))
    }

    fun close() = landmarker.close()

    private companion object { const val POINTS = 478 }
}

/**
 * From a session's video to the photos its avatar is made from (the iPhone app's VideoFrames.swift): the sharpest frames that
 * show the face from the front and from about 35 degrees on each side, upright, with the lens they were filmed with. They
 * are written into the session as the camera screen of earlier versions wrote its photos (01_on.jpg with 01_on.json, ...),
 * and the rest of the making goes on from them.
 */
object VideoFrames {
    const val SIDE_TURN = 35f
    private const val LOOK_WIDTH = 480              // what the whole video is looked through at...
    private const val LOOKS_PER_SECOND = 10.0       // ...and how often
    private const val LENS_FRAMES = 36              // for finding an unknown lens
    private const val LANES = 4                     // pictures looked at side by side; each lane follows the face by itself

    class Report {
        val stages = ArrayList<Pair<String, Double>>()
        var looked = 0
        var withFace = 0
        var focal = 0.0
        var lens = ""                               // where the focal length came from
        val photos = ArrayList<String>()
        override fun toString() = "%d pictures looked at, %d with a face; focal %.0f (%s); %s".format(Locale.US, looked, withFace, focal, lens, photos.joinToString(", "))
    }

    class Kept(val frame: Int, val sharpness: Float, val pixels: ByteArray, val points: FloatArray)

    /** The person is waiting: the phone's fast processor cores, not the thrifty ones. */
    fun hurry() = android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_URGENT_DISPLAY)

    fun bytes(picture: Bitmap) = ByteArray(picture.byteCount).also { picture.copyPixelsToBuffer(ByteBuffer.wrap(it)) }

    fun flat(rows: List<FloatArray>) = FloatArray(rows.size * 12) { rows[it / 12][it % 12] }

    /** The photos an earlier making took from the video. */
    fun clearPhotos(session: File) { session.listFiles { f -> f.isFile && Regex("0\\d_.*\\.(jpg|json)").matches(f.name) }?.forEach { it.delete() } }

    /** What came of looking through the whole video, small. frames: Native.chooseView's; kept: for an unknown lens, the sharpest picture of every direction. */
    class Looked(val report: Report, val frames: List<FloatArray>, val kept: HashMap<Int, Kept>, val small: Pair<Int, Int>)

    /** progress: 0...1. Not for the main thread. Throws with a message for the person when the video cannot be used. */
    fun look(context: Context, session: File, progress: (Double) -> Unit = {}): Looked {
        val film = FilmInfo.load(session) ?: throw IllegalStateException("Çekimin videosu bulunamadı.")
        val report = Report()
        var clock = System.nanoTime()
        fun lap(name: String) {
            val now = System.nanoTime()
            report.stages += name to (now - clock) / 1e9
            clock = now
        }
        val reader = VideoReader(film.file(session))
        val followers = List(LANES) { FaceReader(context, true) }
        val lanes = lanes()
        hurry()
        lap("yüz modeli yükleme")
        try {
            // 1. The whole video, small: where the face is, which way it looks and how sharp it is, ten times a second.
            // For an unknown lens the sharpest picture of every direction that can tell it (avc_film_choose_spread) is kept, too.
            val needsLens = film.focal == null
            val frames = ArrayList<FloatArray>()
            val kept = HashMap<Int, Kept>()
            var small = 0 to 0
            val room = Semaphore(LANES * 2)             // so many pictures in hand at once
            var failure: Throwable? = null
            reader.read(wide = LOOK_WIDTH, rate = LOOKS_PER_SECOND) { shown, time ->
                val frame = FloatArray(12)
                frame[0] = time.toFloat()
                val number = frames.size
                frames += frame
                room.acquire()
                val picture = shown.copy(Bitmap.Config.ARGB_8888, false)
                small = picture.width to picture.height
                lanes[number % LANES].execute {
                    try {
                        followers[number % LANES].look(picture)?.let { look ->
                            val pixels = bytes(picture)
                            val quality = FloatArray(5)
                            if (Native.measurePhoto(pixels, picture.width, picture.height, 4, look.points, quality)) {
                                look.face.copyInto(frame, 2)
                                quality.copyInto(frame, 9, 0, 3)
                                frame[1] = 1f
                                if (needsLens && look.face[1] in -34f..28f && abs(look.face[0]) <= 55) synchronized(kept) {
                                    val cell = (look.face[0] / 5).roundToInt() * 100 + (look.face[1] / 10).roundToInt()
                                    if ((kept[cell]?.sharpness ?: -1f) < quality[0]) kept[cell] = Kept(number, quality[0], pixels, look.points)
                                }
                            }
                        }
                    } catch (e: Throwable) { failure = e } finally { picture.recycle(); room.release() }
                }
                progress(minOf(time / maxOf(reader.seconds, 0.1), 1.0) * 0.98)
                failure == null
            }
            room.acquire(LANES * 2)                     // the last ones are through
            room.release(LANES * 2)
            failure?.let { throw it }
            report.looked = frames.size
            report.withFace = frames.count { it[1] > 0 }
            lap("videoyu tarama (${report.looked} kare)")
            return Looked(report, frames, kept, small)
        } finally {
            close(lanes)
            followers.forEach { it.close() }
        }
    }

    fun lanes(count: Int = LANES) = List(count) { Executors.newSingleThreadExecutor { work -> Thread({ hurry(); work.run() }, "video-lane") } }
    fun close(lanes: List<java.util.concurrent.ExecutorService>) { lanes.forEach { it.shutdown() }; lanes.forEach { it.awaitTermination(30, TimeUnit.SECONDS) } }

    /**
     * The older way, which three frames are enough for: they are written into the session as photos of it, and CapturePipeline goes
     * on from those. What a video gets that HeadMaker can do nothing with.
     */
    fun choose(context: Context, session: File, res: String, looked: Looked): Report {
        val film = FilmInfo.load(session) ?: throw IllegalStateException("Çekimin videosu bulunamadı.")
        val report = looked.report
        val frames = looked.frames
        val kept = looked.kept
        val small = looked.small
        var clock = System.nanoTime()
        fun lap(name: String) {
            val now = System.nanoTime()
            report.stages += name to (now - clock) / 1e9
            clock = now
        }
        val reader = VideoReader(film.file(session))
        val finders = List(LANES) { FaceReader(context, false) }
        val lanes = lanes()
        val room = Semaphore(LANES * 2)
        var failure: Throwable? = null
        hurry()
        try {
            // 2. The lens.
            if (film.focal != null) {
                report.focal = film.focal
                report.lens = "kameradan"
            } else {
                report.focal = 0.92 * maxOf(reader.width, reader.height)        // what a phone's front camera films with, when it cannot be found
                report.lens = "varsayılan"
                val all = flat(frames)
                val order = kept.values.filter { Native.filmSteady(all, it.frame) }.sortedBy { it.frame }
                val chosen = Native.chooseSpread(flat(order.map { frames[it.frame] }), LENS_FRAMES).map { order[it] }
                runCatching { findLens(context, res, chosen, small.first, small.second, lanes) }.onSuccess { (focal, placed) ->
                    report.focal = focal * reader.width / small.first
                    report.lens = "videodan, $placed kareyle"
                }.onFailure { Log.i("AvatarProto", "FILM lens: ${it.message}") }
                kept.clear()
                lap("merceği bulma")
            }

            // 3. The photos: round each of a view's best moments every frame is looked at in full, and the best is kept.
            clearPhotos(session)
            val all = flat(frames)
            var number = 0
            var front = -1.0
            for ((label, turn) in listOf("on" to 0f, "sol" to SIDE_TURN, "sag" to -SIDE_TURN)) {
                val chosen = Native.chooseView(all, turn, front, 2)
                if (chosen.isEmpty()) {
                    if (turn == 0f) throw IllegalStateException("önden: yüz bulunamadı")
                    continue
                }
                if (turn == 0f) front = frames[chosen[0]][0].toDouble()
                var best: Bitmap? = null
                var score = -1f
                var shownCount = 0
                for (k in chosen) {
                    val at = frames[k][0].toDouble()
                    reader.read(at - 0.06, at + 0.06) { shown, _ ->
                        room.acquire()
                        val picture = shown.copy(Bitmap.Config.ARGB_8888, false)
                        val lane = shownCount++ % LANES
                        lanes[lane].execute {
                            var lost: Bitmap? = picture
                            try {
                                finders[lane].look(picture)?.let { look ->
                                    val quality = FloatArray(5)
                                    if (Native.measurePhoto(bytes(picture), picture.width, picture.height, 4, look.points, quality)) synchronized(kept) {
                                        if (quality[3] > score) { score = quality[3]; lost = best; best = picture }
                                    }
                                }
                            } catch (e: Throwable) { failure = e } finally { lost?.recycle(); room.release() }
                        }
                        failure == null
                    }
                }
                room.acquire(LANES * 2)
                room.release(LANES * 2)
                failure?.let { throw it }
                val photo = best ?: continue
                number += 1
                val base = "%02d_%s".format(number, label)
                File(session, "$base.jpg").outputStream().use { photo.compress(Bitmap.CompressFormat.JPEG, 95, it) }
                photo.recycle()
                File(session, "$base.json").writeText(JSONObject().put("label", label).put("image", "$base.jpg").put("depthWidth", 0).put("depthHeight", 0)
                    .put("intrinsics", JSONArray(listOf(report.focal, report.focal, reader.width / 2.0, reader.height / 2.0))).put("intrinsicsSource", report.lens)
                    .put("referenceWidth", reader.width).put("referenceHeight", reader.height).put("photoWidth", reader.width).put("photoHeight", reader.height)
                    .put("exifOrientation", 1).put("device", film.device).put("timestamp", film.created).toString(2))
                report.photos += "%s (%.1f sn, %.0f°)".format(Locale.US, label, frames[chosen[0]][0], frames[chosen[0]][2])
            }
            if (number < 2) throw IllegalStateException("yan görünüm yok")
            lap("en iyi kareleri seçme")
            return report
        } finally {
            close(lanes)
            finders.forEach { it.close() }
        }
    }

    /** The focal length, in pixels of these pictures, from how the skin's detail moves between them, and how many of them told it. */
    private fun findLens(context: Context, res: String, frames: List<Kept>, width: Int, height: Int, lanes: List<java.util.concurrent.ExecutorService>): Pair<Double, Int> {
        if (frames.size < 6) throw IllegalStateException("too few frames")
        val pixels = ByteArray(frames.size * width * height * 4)
        val landmarks = FloatArray(frames.size * 956)
        val inside = ByteArray(frames.size * width * height)            // where the head is, by every lane's own segmenter
        val work = lanes.mapIndexed { lane, runner ->
            runner.submit {
                val segmenter = run {
                    ImageSegmenter.createFromOptions(context, ImageSegmenter.ImageSegmenterOptions.builder()
                        .setBaseOptions(Models.options(context, Models.SEGMENTER).build())
                        .setRunningMode(RunningMode.IMAGE).setOutputConfidenceMasks(true).setOutputCategoryMask(false).build())
                }
                val bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
                try {
                    for (n in lane until frames.size step lanes.size) {
                        frames[n].pixels.copyInto(pixels, n * width * height * 4)
                        frames[n].points.copyInto(landmarks, n * 956)
                        bitmap.copyPixelsFromBuffer(ByteBuffer.wrap(frames[n].pixels))
                        val masks = segmenter.segment(BitmapImageBuilder(bitmap).build()).confidenceMasks().orElse(null)?.takeIf { it.size > 3 } ?: throw IllegalStateException("no mask")
                        fun direct(k: Int) = ByteBufferExtractor.extract(masks[k]).let { from ->
                            from.rewind()
                            if (from.isDirect) from else ByteBuffer.allocateDirect(from.remaining()).also { it.put(from) }
                        }
                        Native.headMask(direct(1), direct(2), direct(3), masks[1].width, masks[1].height, width, height, inside, n * width * height)     // hair, skin of the body, of the face
                    }
                } finally { segmenter.close(); bitmap.recycle() }
            }
        }
        work.forEach { it.get() }
        val out = DoubleArray(2)
        Native.findFocal("$res/template_ict.pack", pixels, inside, landmarks, frames.size, width, height, Runtime.getRuntime().availableProcessors(), out)
            ?.let { throw IllegalStateException(it) }
        return out[0] to out[1].toInt()
    }
}
