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
import org.json.JSONArray
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.exp

/**
 * The person's own face, followed live by the front camera (the iPhone app's LiveFace.swift and
 * LiveBrows.swift, which use ARKit and, for the brows, MediaPipe; here MediaPipe does all the
 * measuring): the camera's picture, as it is shown in a small preview, is copied many times a
 * second and MediaPipe gives the 52 blendshape values of the face in it and its 478 landmarks.
 * From the landmarks come the head's turn (as in FaceGuide) and how high each brow stands above
 * its own eye (the shared core's avc_brow_heights), which tells the two brows apart better than a
 * tracker's brow values do.
 *
 * As on the iPhone, a face at rest seldom measures 0, so the first second and a half of a session
 * (and any the person asks for, "Nötrle") is taken as the resting face and the avatar counts from
 * there; a calmer second later on puts a rest right that was measured on a face not at rest; the
 * brows' resting heights are found from the session itself (avc_resting_value).
 *
 * The values are named for the picture as it is shown: "Left" is the eye on the right of the
 * picture. The avatar faces the person, so its left is on the right of the screen too, and the
 * values go to the avatar under the same names: whatever happens on one side of the small picture
 * happens on the same side of the avatar, like a reflection. The brows' heights follow the same
 * naming, since they come from the same landmarks.
 */
class LiveFace(private val context: Context, video: Boolean = true) : SurfaceHolder.Callback {
    /**
     * One measurement. yaw: degrees, positive when the face is turned towards the right of the picture as shown.
     * rest: the values of the resting face in the order of names (null until measured); restStamp goes up when it changes.
     * browRise: how far each half of each brow is above where it rests (the order of Native.browHeights), or null
     * while the brows' resting heights are not known yet. brows: the four heights as measured in this picture.
     */
    class Frame(val names: Array<String>, val values: FloatArray, val yaw: Float, val stamp: Int,
                val rest: FloatArray?, val restStamp: Int, val browRise: FloatArray?, val brows: FloatArray?)

    companion object {
        const val WIDTH = 480
        const val HEIGHT = 640

        // The same tables as the iPhone's LiveFace (measured there against ARKit's own face mesh; MediaPipe's values
        // are meant to mean the same, which has not been measured). Names in ARKit's spelling; the core reads both.
        /** How much further the tracker's meaning of a brow value moves the skin than the avatar's shape does. */
        val avatarGains = mapOf("browInnerUp" to 1.95f, "browOuterUp_L" to 1.46f, "browOuterUp_R" to 1.46f, "browDown_L" to 1.46f, "browDown_R" to 1.46f)
        /** mouthClose per unit of a value whose avatar shape parts the lips further than the tracker means. */
        val avatarLipSeal = mapOf("mouthFunnel" to 0.11f, "noseSneer_L" to 0.08f, "noseSneer_R" to 0.08f, "mouthRollUpper" to 0.17f, "jawForward" to 0.04f)
        /** The most mouthClose that may add up to: about 1.5 mm of lips. */
        const val avatarLipSealMost = 0.04f
    }

    private val landmarker: FaceLandmarker? = runCatching {
        FaceLandmarker.createFromOptions(context, FaceLandmarker.FaceLandmarkerOptions.builder()
            .setBaseOptions(BaseOptions.builder().setModelAssetPath("face_landmarker.task").build())
            // Following the face from one picture to the next is faster and steadier than finding it anew each time.
            .setRunningMode(if (video) RunningMode.VIDEO else RunningMode.IMAGE).setNumFaces(1).setOutputFaceBlendshapes(true)
            .setMinFaceDetectionConfidence(0.4f).setMinFacePresenceConfidence(0.4f).setMinTrackingConfidence(0.4f).build())
    }.getOrNull()
    private val isVideo = video
    private val camera = FrontCamera(context)
    private val thread = HandlerThread("live-face").apply { start() }
    private val worker = Handler(thread.looper)
    private val main = Handler(Looper.getMainLooper())
    private val picture = Bitmap.createBitmap(WIDTH, HEIGHT, Bitmap.Config.ARGB_8888)
    private var preview: SurfaceView? = null
    private var onState: ((Boolean, String?) -> Unit)? = null
    @Volatile private var running = false
    private var opened = false
    private var stamp = 0
    private var lastLog = 0L
    private var tracking = false
    private var clock = 0L

    /** The latest measurement, or null while no face is seen. Read from any thread. */
    @Volatile var latest: Frame? = null
        private set

    val available get() = landmarker != null && camera.available
    val previewSize get() = camera.previewSize

    // ---- the resting face (everything below is touched on the worker thread only, unless marked)

    /** True while the resting face is being measured (the person should look at the phone with a relaxed face). */
    @Volatile var measuringRest = false
        private set
    @Volatile private var restWanted = true
    private var rest: FloatArray? = null
    private var restStamp = 0
    private var restBegan = 0.0
    private val restSamples = ArrayList<FloatArray>()
    private val recent = ArrayDeque<Triple<Double, Float, FloatArray>>()       // the last second: time, yaw, values
    private var recentChecked = 0.0
    private var calm = IntArray(0)              // the values that count for "calm": all but the gaze and the lids
    private var restCalm = 0f

    // ---- the brows' heights in the picture
    private var browHeights: FloatArray? = null
    private var browAt = 0.0
    private var browRest: FloatArray? = null
    private var browRestAt = 0.0
    private val browHistory = Array(4) { FloatArray(450) }      // ten a second for 45 seconds, a ring
    private val browHistoryAt = DoubleArray(450)
    private var browCount = 0
    private var browNext = 0
    private val points = FloatArray(478 * 3)
    /** The landmarks of the latest measurement, for a recording. */
    private var lastPoints: FloatArray? = null

    /** Measures the resting face anew over the next second and a half. Any thread. */
    fun measureRest() {
        restWanted = true
        if (tracking) measuringRest = true
        worker.post {
            restSamples.clear()
            browHeights = null
            browRest = null
            browCount = 0
            browNext = 0
        }
    }

    private fun seconds() = System.nanoTime() / 1e9

    private fun middle(samples: List<FloatArray>): FloatArray {
        val width = samples.first().size
        return FloatArray(width) { k -> samples.map { it[k] }.sorted()[samples.size / 2] }
    }

    private fun tookRest(names: Array<String>, values: FloatArray, why: String) {
        rest = values
        restStamp += 1
        restCalm = calm.fold(0f) { sum, k -> sum + values[k] }
        val shown = listOf("jawOpen", "mouthClose", "browDownLeft", "browInnerUp", "browOuterUpLeft", "eyeWideLeft", "mouthLowerDownLeft", "mouthUpperUpLeft")
        Log.i("AvatarProto", "LIVE rest $why: " + shown.mapNotNull { n -> names.indexOf(n).takeIf { it >= 0 }?.let { "%s %.2f".format(n, values[it]) } }.joinToString(", "))
    }

    /** Takes one measurement into the resting face's bookkeeping. */
    private fun followRest(names: Array<String>, values: FloatArray, yaw: Float) {
        val now = seconds()
        if (calm.isEmpty()) calm = names.indices.filter { !names[it].startsWith("eyeLook") && !names[it].startsWith("eyeBlink") &&
            !names[it].startsWith("eyeSquint") && !names[it].startsWith("_") }.toIntArray()
        if (restWanted) {
            // Let the tracker settle for 0.6 s, then take the middle value of each shape over 0.9 s, counting only the
            // moments the face is turned to the phone (after four seconds whatever there is has to do).
            if (restSamples.isEmpty()) {
                measuringRest = true
                restBegan = now
                restSamples.add(values)
                return
            }
            val waited = now - restBegan
            if (waited > 0.6 && (abs(yaw) <= 12 || waited > 3)) restSamples.add(values)
            if ((waited > 1.5 && restSamples.size > 12) || (waited > 4 && restSamples.size > 3)) {
                tookRest(names, middle(restSamples.drop(1)), "measured")
                restWanted = false
                restSamples.clear()
                recent.clear()
                measuringRest = false
            }
        } else if (rest != null) {
            // A rest measured on a face that was not at rest is put right by a calmer second: still (no value moving
            // by more than 0.12), turned to the phone, and its values' sum 0.25 below the rest's.
            recent.addLast(Triple(now, yaw, values))
            while (recent.isNotEmpty() && now - recent.first().first > 1.0) recent.removeFirst()
            if (now - recentChecked >= 0.25 && recent.size >= 12 && now - recent.first().first >= 0.85) {
                recentChecked = now
                if (recent.all { abs(it.second) <= 10 } && calm.all { k ->
                        var low = Float.MAX_VALUE; var high = -Float.MAX_VALUE
                        for (row in recent) { low = minOf(low, row.third[k]); high = maxOf(high, row.third[k]) }
                        high - low <= 0.12f
                    }) {
                    val calmer = middle(recent.map { it.third })
                    if (calm.fold(0f) { sum, k -> sum + calmer[k] } < restCalm - 0.25f) tookRest(names, calmer, "put right by a calmer face")
                }
            }
        }
    }

    /** The brows' heights of this measurement into their bookkeeping; returns how far each is above its rest, or null. */
    private fun followBrows(found: FloatArray, frontal: Boolean): FloatArray? {
        val now = seconds()
        val last = browHeights
        browHeights = if (last != null && now - browAt < 0.35) {
            // The points tremble by a few thousandths from one picture to the next; follow them with a lag of 0.06 s.
            val k = (1 - exp(-(now - browAt) / 0.06)).toFloat()
            FloatArray(4) { last[it] + k * (found[it] - last[it]) }
        } else found.copyOf()
        browAt = now
        val latestAt = if (browCount > 0) browHistoryAt[(browNext + 449) % 450] else 0.0
        if (frontal && now - latestAt >= 0.1) {
            for (k in 0 until 4) browHistory[k][browNext] = found[k]
            browHistoryAt[browNext] = now
            browNext = (browNext + 1) % 450
            browCount = minOf(browCount + 1, 450)
        }
        if (browCount >= 10 && (browRest == null || now - browRestAt >= 1)) {
            // Where each brow has been most often in the last 45 seconds, raises left out; half of the way there each second.
            val fresh = FloatArray(4) { k ->
                val kept = FloatArray(browCount)
                var n = 0
                for (i in 0 until browCount) if (now - browHistoryAt[i] <= 45) kept[n++] = browHistory[k][i]
                Native.restingValue(kept, n)
            }
            val old = browRest
            browRest = if (old == null) fresh else FloatArray(4) { old[it] + 0.5f * (fresh[it] - old[it]) }
            browRestAt = now
        }
        val heights = browHeights ?: return null
        val resting = browRest ?: return null
        return FloatArray(4) { heights[it] - resting[it] }
    }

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
            val again = { worker.postDelayed(this, maxOf(4L, 33L - (System.nanoTime() - began) / 1_000_000)); Unit }
            if (!view.holder.surface.isValid) return again()
            try {
                PixelCopy.request(view, picture, { result ->
                    if (!running) return@request
                    val measuredAt = System.nanoTime()
                    val frame = if (result == PixelCopy.SUCCESS) measure(picture) else null
                    latest = frame
                    record(frame)
                    val now = System.nanoTime()
                    if (now - lastLog > 1_000_000_000L) {       // once a second, for checking from a computer
                        lastLog = now
                        Log.i("AvatarProto", frame?.let { describe(it) + ", %.0f ms".format((now - measuredAt) / 1e6) } ?: "LIVE no face")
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

    /**
     * The face in an upright picture: its blendshape values, how far the head is turned, and what follows from them
     * for the resting face and the brows; null when there is none.
     */
    fun measure(bitmap: Bitmap): Frame? {
        val image = BitmapImageBuilder(bitmap).build()
        clock += 33                             // the landmarker only wants its pictures' times to go up
        val result = (if (isVideo) landmarker?.detectForVideo(image, clock) else landmarker?.detect(image)) ?: return null
        val face = result.faceLandmarks().firstOrNull() ?: return null
        val shapes = result.faceBlendshapes().orElse(null)?.firstOrNull() ?: return null
        if (face.size < 264) return null
        // Outer eye corners: x is a fraction of the picture's width, z is depth on the same scale.
        val a = face[33]
        val b = face[263]
        val yaw = Math.toDegrees(atan2((b.z() - a.z()).toDouble(), (b.x() - a.x()).toDouble())).toFloat()
        val names = Array(shapes.size) { shapes[it].categoryName() }
        val values = FloatArray(shapes.size) { shapes[it].score() }
        followRest(names, values, yaw)
        var rise: FloatArray? = null
        var found: FloatArray? = null
        if (face.size == 478) {
            // x, y and z in pixels (MediaPipe gives z in the picture's widths).
            for (i in 0 until 478) {
                points[3 * i] = face[i].x() * bitmap.width
                points[3 * i + 1] = face[i].y() * bitmap.height
                points[3 * i + 2] = face[i].z() * bitmap.width
            }
            lastPoints = points
            val heights = FloatArray(4)
            if (Native.browHeights(points, heights)) {
                found = heights
                rise = followBrows(heights, abs(yaw) <= 12)
            }
        }
        stamp += 1
        return Frame(names, values, yaw, stamp, rest, restStamp, rise, found)
    }

    fun describe(frame: Frame): String {
        fun value(name: String) = frame.names.indexOf(name).let { if (it >= 0) frame.values[it] else 0f }
        return "LIVE jawOpen %.2f eyeBlinkLeft %.2f eyeBlinkRight %.2f mouthSmileLeft %.2f yaw %.0f, brows in the picture (L outer, inner, R outer, inner) %s".format(
            value("jawOpen"), value("eyeBlinkLeft"), value("eyeBlinkRight"), value("mouthSmileLeft"), frame.yaw,
            frame.browRise?.joinToString(" ") { "%+.3f".format(it) } ?: "-")
    }

    // ---- recording: what the tracker measures, what the avatar is given and, a few times a second, the landmarks
    // and the camera's picture (small), kept until the recording is stopped and then written to <app folder>/Kayitlar.
    // For finding out why the avatar does not do what the face does (the same files as the iPhone's recordings).

    private class Take {
        val began = System.nanoTime()
        var names: Array<String> = emptyArray()
        val raw = ArrayList<Float>()            // per measurement: seconds, yaw, then one value per name
        val avatar = ArrayList<Float>()         // per picture drawn: seconds, then the avatar's weights
        var avatarWidth = 0
        val brows = ArrayList<Float>()          // per measurement with brows: seconds, four heights, four resting heights
        val points = ArrayList<Float>()         // per kept set of landmarks: seconds, then x y z of 478 points (pixels of the 480 x 640 picture)
        val pictures = ArrayList<Pair<Float, ByteArray>>()
        var measurements = 0
        fun seconds() = ((System.nanoTime() - began) / 1e9).toFloat()
    }

    @Volatile private var take: Take? = null
    val recording get() = take != null
    val recordedSeconds get() = take?.seconds()?.toDouble() ?: 0.0
    /** The folder, length and number of measurements of the last recording that was saved. */
    @Volatile var lastRecording: Triple<File, Double, Int>? = null
        private set

    fun startRecording() {
        if (take == null) take = Take()
    }

    /** The avatar's weights for the picture being drawn (from the thread that draws it), while recording. */
    fun noteAvatar(weights: FloatArray) {
        val t = take ?: return
        synchronized(t) {
            t.avatarWidth = weights.size
            t.avatar.add(t.seconds())
            for (w in weights) t.avatar.add(w)
        }
    }

    private fun record(frame: Frame?) {
        val t = take ?: return
        if (frame != null) synchronized(t) {
            if (t.names.isEmpty()) t.names = frame.names
            val at = t.seconds()
            t.raw.add(at); t.raw.add(frame.yaw)
            for (v in frame.values) t.raw.add(v)
            val heights = browHeights
            if (heights != null) {
                t.brows.add(at)
                for (h in heights) t.brows.add(h)
                for (k in 0 until 4) t.brows.add(browRest?.get(k) ?: 0f)
            }
            if (t.measurements % 3 == 0) lastPoints?.let { p -> t.points.add(at); for (v in p) t.points.add(v) }
            if (t.measurements % 5 == 0) {      // the camera's picture about five times a second, to see what the face really did
                val jpeg = ByteArrayOutputStream()
                picture.compress(Bitmap.CompressFormat.JPEG, 80, jpeg)
                t.pictures.add(at to jpeg.toByteArray())
            }
            t.measurements += 1
        }
        if (t.seconds() > 60) stopRecording()   // a recording is a minute at most
    }

    /** Ends the recording and writes it: meta.json (names and sizes), files of 32-bit floats and the pictures. Any thread. */
    fun stopRecording(): File? {
        val t = take ?: return null
        take = null
        synchronized(t) {
            if (t.measurements == 0) {
                Log.i("AvatarProto", "LIVE recording: nothing was measured, nothing saved")
                return null
            }
            val root = context.getExternalFilesDir(null) ?: context.filesDir
            val folder = File(File(root, "Kayitlar"), "canli_" + SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(Date()))
            return try {
                File(folder, "pictures").mkdirs()
                val seconds = t.raw[(t.measurements - 1) * (t.names.size + 2)].toDouble()
                fun rows(count: Int, columns: Int) = if (columns > 0) count / columns else 0
                val meta = JSONObject()
                    .put("tracker", "MediaPipe").put("names", JSONArray(t.names)).put("seconds", seconds)
                    .put("rest", JSONArray((rest ?: FloatArray(0)).map { it.toDouble() }))
                    .put("raw", JSONObject().put("file", "raw.f32").put("rows", t.measurements).put("columns", t.names.size + 2)
                        .put("layout", "seconds, yaw, then one value per name"))
                    .put("avatar", JSONObject().put("file", "avatar.f32").put("rows", rows(t.avatar.size, t.avatarWidth + 1)).put("columns", t.avatarWidth + 1)
                        .put("layout", "seconds, then one weight per avatar blendshape (blendshapes.txt)"))
                    .put("brows", JSONObject().put("file", "brows.f32").put("rows", t.brows.size / 9).put("columns", 9)
                        .put("layout", "seconds, then the heights in the picture of the left brow (outer half, inner half) and right brow (outer, inner) as MediaPipe names the sides, of the distance between the eyes, then the same four at rest (0 until known)"))
                    .put("points", JSONObject().put("file", "points.f32").put("rows", t.points.size / (478 * 3 + 1)).put("columns", 478 * 3 + 1)
                        .put("layout", "seconds, then x y z of MediaPipe's 478 face points in pixels of the picture"))
                    .put("pictures", JSONObject().put("folder", "pictures").put("seconds", JSONArray(t.pictures.map { it.first.toDouble() }))
                        .put("layout", "p_0000.jpg ...: the picture the tracker was given (as shown on the screen, upright), $WIDTH x $HEIGHT"))
                File(folder, "meta.json").writeText(meta.toString(1))
                for ((name, values) in listOf("raw.f32" to t.raw, "avatar.f32" to t.avatar, "brows.f32" to t.brows, "points.f32" to t.points)) {
                    val bytes = ByteBuffer.allocate(values.size * 4).order(ByteOrder.LITTLE_ENDIAN)
                    for (v in values) bytes.putFloat(v)
                    File(folder, name).writeBytes(bytes.array())
                }
                t.pictures.forEachIndexed { i, p -> File(File(folder, "pictures"), "p_%04d.jpg".format(i)).writeBytes(p.second) }
                lastRecording = Triple(folder, seconds, t.measurements)
                Log.i("AvatarProto", "LIVE recorded %d measurements over %.1f s to Kayitlar/%s".format(t.measurements, seconds, folder.name))
                folder
            } catch (e: Exception) {
                Log.i("AvatarProto", "LIVE recording could not be saved: ${e.message}")
                null
            }
        }
    }

    /** Stops measuring and releases the camera. */
    fun close() {
        stopRecording()
        running = false
        latest = null
        measuringRest = false
        preview?.holder?.removeCallback(this)
        camera.close()
        worker.removeCallbacksAndMessages(null)
        worker.post {
            landmarker?.close()
            thread.quitSafely()
        }
    }
}
