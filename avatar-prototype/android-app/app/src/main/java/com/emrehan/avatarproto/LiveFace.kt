package com.emrehan.avatarproto

import android.content.Context
import android.graphics.Bitmap
import android.media.Image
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
 * From the landmarks come the head's turn (from the eye corners' depth) and how high each brow stands above
 * its own eye (the shared core's avc_brow_heights), which tells the two brows apart better than a
 * tracker's brow values do.
 *
 * As on the iPhone, a face at rest seldom measures 0, so the first second and a half of a session
 * (and any the person asks for, "Nötrle") is taken as the resting face and the avatar counts from
 * there; a calmer second later on puts a rest right that was measured on a face not at rest; the
 * brows' resting heights are found from the session itself (avc_resting_value).
 *
 * The lips' rounding is helped from the landmarks too: MediaPipe's mouthFunnel never rises and its mouthPucker
 * falls short for the light rounding of speech, while rounded lips are narrower than resting ones and the points
 * show that (the core's avc_lip_rounding, where the measurements are). The avatar is given the larger of the
 * tracker's own value and what the mouth's width says.
 *
 * The values are named for the picture as it is shown: "Left" is the eye on the right of the
 * picture. The avatar faces the person, so its left is on the right of the screen too, and the
 * values go to the avatar under the same names: whatever happens on one side of the small picture
 * happens on the same side of the avatar, like a reflection. The brows' heights follow the same
 * naming, since they come from the same landmarks.
 */
class LiveFace(private val context: Context, video: Boolean = true, gpu: Boolean = false) : SurfaceHolder.Callback {
    /**
     * One measurement. yaw: degrees, positive when the face is turned towards the right of the picture as shown.
     * head: the head's pose in the picture as the avatar's renderer takes it (yaw to the picture's right, pitch down,
     * roll towards the picture's left; degrees), and restHead the same on the resting face: the avatar turns its head
     * by the difference, since the phone need not be straight in front of the face.
     * rest: the values of the resting face in the order of names (null until measured); restStamp goes up when it changes.
     * browRise: how far each half of each brow is above where it rests (the order of Native.browHeights), or null
     * while the brows' resting heights are not known yet. brows: the four heights as measured in this picture.
     * values holds mouthPucker and mouthFunnel as the avatar is to have them: the larger of the tracker's own and
     * what the mouth's width says. mouth: the mouth's width and the lips' opening in this picture (of the distance
     * between the outer eye corners), the width on the resting face (0 until known), and the tracker's own
     * mouthPucker and mouthFunnel; null when the picture did not give them.
     */
    class Frame(val names: Array<String>, val values: FloatArray, val yaw: Float, val stamp: Int,
                val rest: FloatArray?, val restStamp: Int, val browRise: FloatArray?, val brows: FloatArray?, val mouth: FloatArray? = null,
                val head: FloatArray = FloatArray(3), val restHead: FloatArray = FloatArray(3))

    companion object {
        const val WIDTH = 480
        const val HEIGHT = 640

        // The same tables as the iPhone's LiveFace (measured there against ARKit's own face mesh; MediaPipe's values
        // are meant to mean the same, which has not been measured). Names in ARKit's spelling; the core reads both.
        /** How much further the tracker's meaning of a brow value moves the skin than the avatar's shape does. */
        val avatarGains = mapOf("browInnerUp" to 1.95f, "browOuterUp_L" to 1.46f, "browOuterUp_R" to 1.46f, "browDown_L" to 1.46f, "browDown_R" to 1.46f)
        /**
         * The lids, which are MediaPipe's own matter: it reports an eye that is shut as 0.5 to 0.8, never as 1 (two
         * recordings on the Galaxy A56, 7 Dec 2026: 0.51 to 0.83 for a blink, 0.55 to 0.65 for a wink), so without a
         * gain the avatar's eyes only half shut. The gain is such that LID_SHUT shuts the avatar's eye whatever the
         * eye's resting value is: 2.4 for eyes that rest at 0.18, 4.4 for a person looking down at the phone, whose
         * lids rest at 0.38 (a fixed 2.4 left that person's wink at 0.58). The core stops a lid at shut. Against how
         * far the lids were apart in the recordings' own landmarks, the avatar's lids are then 0.06 to 0.12 off on
         * average, and shut whenever the person's were. Empty until the resting face is known: the rest would count.
         */
        const val LID_SHUT = 0.52f
        /**
         * The head's pose from the landmarks (x, y, z in pixels): yaw, pitch, roll in degrees, as the Mac app measures it
         * (tools/live_face_helper.py head_pose). The frame of the face's landmarks: across, from the outer corner of one
         * eye to the other's; up, from the chin to the top of the forehead; R = Ry(yaw) Rx(pitch) Rz(roll), as the renderer has it.
         */
        fun headPose(p: FloatArray): FloatArray {
            // x to the picture's right, y up, z towards the viewer.
            fun away(to: Int, from: Int) = doubleArrayOf((p[3 * to] - p[3 * from]).toDouble(), -(p[3 * to + 1] - p[3 * from + 1]).toDouble(), -(p[3 * to + 2] - p[3 * from + 2]).toDouble())
            fun unit(v: DoubleArray) = Math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]).coerceAtLeast(1e-6).let { n -> DoubleArray(3) { v[it] / n } }
            val a = unit(away(263, 33))
            val up = away(10, 152)
            val forward = unit(doubleArrayOf(a[1] * up[2] - a[2] * up[1], a[2] * up[0] - a[0] * up[2], a[0] * up[1] - a[1] * up[0]))
            val yaw = atan2(forward[0], forward[2])
            val pitch = Math.asin((-forward[1]).coerceIn(-1.0, 1.0))
            // Undo yaw and pitch; what is left of `across` is the roll.
            val cy = Math.cos(yaw); val sy = Math.sin(yaw); val cp = Math.cos(pitch); val sp = Math.sin(pitch)
            val x = cy * a[0] - sy * a[2]
            val z = sy * a[0] + cy * a[2]
            return floatArrayOf(Math.toDegrees(yaw).toFloat(), Math.toDegrees(pitch).toFloat(), Math.toDegrees(atan2(cp * a[1] + sp * z, x)).toFloat())
        }

        fun lidGains(names: Array<String>, rest: FloatArray?): Map<String, Float> {
            if (rest == null) return emptyMap()
            return listOf("eyeBlinkLeft", "eyeBlinkRight").associateWith { name ->
                val resting = names.indexOf(name).let { if (it >= 0 && it < rest.size) rest[it] else 0f }.coerceIn(0f, 0.6f)   // the core takes a rest above 0.6 as 0.6
                ((1 - resting) / maxOf(LID_SHUT - resting, 0.12f)).coerceAtMost(4.5f)
            }
        }
        /** mouthClose per unit of a value whose avatar shape parts the lips further than the tracker means. */
        val avatarLipSeal = mapOf("mouthFunnel" to 0.11f, "noseSneer_L" to 0.08f, "noseSneer_R" to 0.08f, "mouthRollUpper" to 0.17f, "jawForward" to 0.04f)
        /** The most mouthClose that may add up to: about 1.5 mm of lips. */
        const val avatarLipSealMost = 0.04f
    }

    private val landmarker: FaceLandmarker? = runCatching {
        FaceLandmarker.createFromOptions(context, FaceLandmarker.FaceLandmarkerOptions.builder()
            // gpu: the models run on the graphics chip, which the avatar's drawing also needs (for trying; see MainActivity's --es track).
            .setBaseOptions(Models.options(context, Models.FACE)
                .setDelegate(if (gpu) com.google.mediapipe.tasks.core.Delegate.GPU else com.google.mediapipe.tasks.core.Delegate.CPU).build())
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
    private var measuredCount = 0
    /** How many pictures of the avatar were drawn a second over the last second of following; paceStamp goes up with every such second. */
    @Volatile var drawnPerSecond = 0f
        private set
    @Volatile var paceStamp = 0
        private set
    private val drawnCount = java.util.concurrent.atomic.AtomicInteger()
    private var tracking = false
    private var clock = 0L

    /** The latest measurement, or null while no face is seen. Read from any thread. */
    @Volatile var latest: Frame? = null
        private set

    val available get() = landmarker != null && camera.available
    /** The size of the surface the small preview is shown on. */
    val previewSize get() = camera.liveSize ?: camera.previewSize

    // ---- the resting face (everything below is touched on the worker thread only, unless marked)

    /** True while the resting face is being measured (the person should look at the phone with a relaxed face). */
    @Volatile var measuringRest = false
        private set
    @Volatile private var restWanted = true
    private var rest: FloatArray? = null
    private var restStamp = 0
    private var restBegan = 0.0
    private val restSamples = ArrayList<FloatArray>()
    private val restHeads = ArrayList<FloatArray>()                            // the head's pose in the same pictures
    private var restHead = FloatArray(3)
    /** Measurements a second, over the last second. */
    @Volatile var rate = 0.0
        private set
    /** What went wrong, or null. */
    @Volatile var problem: String? = null
        private set
    /** A face is being followed. */
    val isTracking get() = latest != null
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

    // ---- the mouth's width in the picture, for the lips' rounding
    private var mouthNow: FloatArray? = null     // the width and the lips' opening, following the points with a short lag
    private var mouthAt = 0.0
    private var mouthRest = 0f                   // the width on the resting face; 0 until known
    private var mouthRestAt = 0.0
    private val restWidths = ArrayList<Float>()  // the widths of the pictures the resting face is being measured on
    private val mouthHistory = FloatArray(450)   // the widths of the quiet mouth, ten a second for 45 seconds, a ring
    private val mouthHistoryAt = DoubleArray(450)
    private var mouthCount = 0
    private var mouthNext = 0
    private var quiet = IntArray(0)              // the values that have to be at rest for the mouth to count as quiet
    /** For running a recording's pictures faster than they were taken (MainActivity's mirrortest): the time, in seconds, instead of the clock's. */
    @Volatile var testClock: Double? = null

    /** Measures the resting face anew over the next second and a half. Any thread. */
    fun measureRest() {
        restWanted = true
        if (tracking) measuringRest = true
        worker.post {
            restSamples.clear()
            restWidths.clear()
            browHeights = null
            browRest = null
            browCount = 0
            browNext = 0
            mouthNow = null
            mouthCount = 0
            mouthNext = 0
        }
    }

    private fun seconds() = testClock ?: (System.nanoTime() / 1e9)

    private fun middle(samples: List<FloatArray>): FloatArray {
        val width = samples.first().size
        return FloatArray(width) { k -> samples.map { it[k] }.sorted()[samples.size / 2] }
    }

    private fun tookRest(names: Array<String>, values: FloatArray, why: String, widths: List<Float> = emptyList()) {
        rest = values
        restStamp += 1
        widths.filter { it > 0f }.sorted().let { known ->
            if (known.isNotEmpty()) {
                mouthRest = known[known.size / 2]
                mouthRestAt = seconds()
                mouthCount = 0                  // what the mouth did before this rest no longer counts
                mouthNext = 0
            }
        }
        restCalm = calm.fold(0f) { sum, k -> sum + values[k] }
        val shown = listOf("jawOpen", "mouthClose", "browDownLeft", "browInnerUp", "browOuterUpLeft", "eyeWideLeft", "mouthLowerDownLeft", "mouthUpperUpLeft")
        Log.i("AvatarProto", "LIVE rest $why: " + shown.mapNotNull { n -> names.indexOf(n).takeIf { it >= 0 }?.let { "%s %.2f".format(n, values[it]) } }.joinToString(", "))
    }

    /** Takes one measurement into the resting face's bookkeeping. width: the mouth's width in this picture, 0 when not known. */
    private fun followRest(names: Array<String>, values: FloatArray, yaw: Float, width: Float, head: FloatArray) {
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
                restHeads.clear()
                restHeads.add(head)
                restWidths.clear()
                restWidths.add(width)
                return
            }
            val waited = now - restBegan
            if (waited > 0.6 && (abs(yaw) <= 12 || waited > 3)) {
                restSamples.add(values)
                restHeads.add(head)
                restWidths.add(width)
            }
            if ((waited > 1.5 && restSamples.size > 12) || (waited > 4 && restSamples.size > 3)) {
                restHead = middle(restHeads.drop(1))       // (a rest put right later leaves the head where it was: it would jump)
                tookRest(names, middle(restSamples.drop(1)), "measured", restWidths.drop(1))
                restWanted = false
                restSamples.clear()
                restWidths.clear()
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
     * The mouth's width and the lips' opening of this measurement into their bookkeeping. The width on the resting
     * face is first the one the resting face was measured with; after that it follows where the width has mostly
     * been, of late, while the tracker's own values called the mouth quiet (half of the way there each second), so
     * that a rest measured on a smile, or a phone held nearer the chin later on, does not leave the avatar with
     * rounded lips for good. Returns the two, following the points with a short lag.
     */
    private fun followMouth(found: FloatArray, names: Array<String>, values: FloatArray, yaw: Float): FloatArray {
        val now = seconds()
        val last = mouthNow
        val smooth = if (last != null && now - mouthAt < 0.35) {
            // The points tremble by about a hundredth of the width from one picture to the next; follow them with a lag of 0.06 s.
            val k = (1 - exp(-(now - mouthAt) / 0.06)).toFloat()
            FloatArray(2) { last[it] + k * (found[it] - last[it]) }
        } else found.copyOf()
        mouthNow = smooth
        mouthAt = now
        val resting = rest
        if (restWanted || resting == null || mouthRest <= 0f) return smooth
        if (quiet.isEmpty()) quiet = listOf("jawOpen", "mouthPucker", "mouthFunnel", "mouthLeft", "mouthRight", "mouthSmileLeft", "mouthSmileRight",
            "mouthStretchLeft", "mouthStretchRight").map { names.indexOf(it) }.filter { it >= 0 }.toIntArray()
        val latestAt = if (mouthCount > 0) mouthHistoryAt[(mouthNext + 449) % 450] else 0.0
        if (abs(yaw) <= 20 && now - latestAt >= 0.1 && quiet.all { it < values.size && it < resting.size && values[it] - resting[it] < 0.1f }) {
            mouthHistory[mouthNext] = found[0]
            mouthHistoryAt[mouthNext] = now
            mouthNext = (mouthNext + 1) % 450
            mouthCount = minOf(mouthCount + 1, 450)
        }
        if (mouthCount >= 10 && now - mouthRestAt >= 1) {
            val kept = ArrayList<Float>(mouthCount)
            for (i in 0 until mouthCount) if (now - mouthHistoryAt[i] <= 45) kept.add(mouthHistory[i])
            if (kept.size >= 10) {
                kept.sort()
                mouthRest += 0.5f * (kept[kept.size / 2] - mouthRest)
            }
            mouthRestAt = now
        }
        return smooth
    }

    /**
     * Starts the camera on `view` (a small preview the person sees) and the measuring.
     * onState, on the main thread: whether a face is being followed, and what went wrong if something did.
     */
    fun start(view: SurfaceView, onState: (Boolean, String?) -> Unit) {
        this.onState = { seen, why -> if (why != null) problem = why; onState(seen, why) }
        if (!available) return this.onState!!(false, "Bu telefonda canlı yüz izleme kullanılamıyor")
        preview = view
        view.holder.setFixedSize(previewSize.width, previewSize.height)
        view.holder.addCallback(this)
    }

    /**
     * The mirror without the camera, for trying it from a computer: the pictures of a recording (the .jpg files in
     * `folder`, of WIDTH x HEIGHT) stand in for the camera's, thirty a second, round and round. Nothing is shown of them.
     */
    fun startFromPictures(folder: File, onState: (Boolean, String?) -> Unit) {
        this.onState = onState
        worker.post {
            val stored = (folder.listFiles { f -> f.name.endsWith(".jpg", ignoreCase = true) } ?: emptyArray()).sortedBy { it.name }
                .mapNotNull { android.graphics.BitmapFactory.decodeFile(it.path) }.filter { it.width == WIDTH && it.height == HEIGHT }
            if (stored.isEmpty()) {
                Log.i("AvatarProto", "LIVE error: no pictures of ${WIDTH}x$HEIGHT in ${folder.path}")
                main.post { onState(false, "Kayıtlı görüntü bulunamadı") }
                return@post
            }
            Log.i("AvatarProto", "LIVE camera: none, ${stored.size} stored pictures from ${folder.name} instead")
            running = true
            val canvas = android.graphics.Canvas(picture)
            var next = 0
            worker.post(object : Runnable {
                override fun run() {
                    if (!running) return
                    val began = System.nanoTime()
                    canvas.drawBitmap(stored[next++ % stored.size], 0f, 0f, null)
                    measured(true, began)
                    worker.postDelayed(this, maxOf(1L, 33L - (System.nanoTime() - began) / 1_000_000))
                }
            })
        }
    }

    /**
     * For finding out what the camera costs the avatar's drawing, with startFromPictures doing the measuring: the
     * camera runs too, and its pictures are thrown away unlooked at. way: "both" (the preview on `view` and the
     * pictures), "pictures" (no preview), "preview" (no pictures), "both15" (both, 15 a second).
     */
    fun runCamera(way: String, view: SurfaceView?) {
        val size = camera.liveSize ?: return Unit.also { Log.i("AvatarProto", "CAMERATEST error: no small pictures on this camera") }
        val drop: ((Image) -> Unit)? = if (way == "preview") null else { image -> image.close() }
        val rate = if (way.endsWith("15")) 15 else 30
        val open = { surface: android.view.Surface? ->
            camera.openLive(surface, worker, drop, rate) { error -> Log.i("AvatarProto", "CAMERATEST $way: " + (error ?: "the camera is running")) }
        }
        if (view == null || way == "pictures") return open(null)
        view.holder.setFixedSize(size.width, size.height)
        view.holder.addCallback(object : SurfaceHolder.Callback {
            var begun = false
            override fun surfaceCreated(holder: SurfaceHolder) {}
            override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
                if (begun || width != size.width || height != size.height) return
                begun = true
                open(holder.surface)
            }
            override fun surfaceDestroyed(holder: SurfaceHolder) {}
        })
    }

    override fun surfaceCreated(holder: SurfaceHolder) {}

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        if (opened || width != previewSize.width || height != previewSize.height) return
        opened = true
        val direct = camera.liveSize != null
        val ready: (String?) -> Unit = { error ->
            if (error != null) {
                Log.i("AvatarProto", "LIVE error: $error")
                onState?.invoke(false, "Kamera açılamadı")
            } else {
                Log.i("AvatarProto", "LIVE camera: " + if (direct) "pictures of ${previewSize.width}x${previewSize.height} straight from the sensor (turned ${camera.sensorTurn})"
                    else "pictures copied from the preview (${previewSize.width}x${previewSize.height})")
                running = true
                if (!direct) worker.post(step)
            }
        }
        // The camera's own small pictures where it has them; otherwise the preview is copied from the screen (slow).
        if (direct) camera.openLive(holder.surface, worker, { took(it) }, onReady = ready) else camera.openPreview(holder.surface, ready)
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
                    measured(result == PixelCopy.SUCCESS, System.nanoTime())
                    again()
                }, worker)
            } catch (e: Exception) {
                again()
            }
        }
    }

    /** `picture` holds a new picture (ok) or could not be filled: measures it and passes the result on. began: when the work on it started. */
    private fun measured(ok: Boolean, began: Long) {
        val measuredAt = System.nanoTime()
        val frame = if (ok) measure(picture) else null
        latest = frame
        record(frame)
        val now = System.nanoTime()
        measuredCount += 1
        if (now - lastLog > 1_000_000_000L) {       // once a second, for checking from a computer
            val seconds = (now - lastLog) / 1e9
            val drawn = drawnCount.getAndSet(0) / seconds
            val pace = if (lastLog != 0L) ", %.0f measurements and %.0f pictures of the avatar a second".format(measuredCount / seconds, drawn) else ""
            if (lastLog != 0L) {
                drawnPerSecond = drawn.toFloat()
                rate = measuredCount / seconds
                paceStamp += 1
            }
            lastLog = now
            measuredCount = 0
            Log.i("AvatarProto", (frame?.let { describe(it) } ?: "LIVE no face") + ", %.0f ms to get the picture, %.0f ms to measure it".format((measuredAt - began) / 1e6, (now - measuredAt) / 1e6) + pace)
        }
        if ((frame != null) != tracking) {
            tracking = frame != null
            val seen = tracking
            main.post { onState?.invoke(seen, null) }
        }
    }

    // The sensor's picture as plain arrays, and the upright picture's pixels (reused; the worker thread only).
    private var lumaBytes = ByteArray(0)
    private var blueBytes = ByteArray(0)
    private var redBytes = ByteArray(0)
    private val pixels = IntArray(WIDTH * HEIGHT)

    /**
     * A picture straight from the sensor: turned upright and mirrored into `picture`, so that it is the picture the
     * preview shows (and the one that used to be copied from the screen), then measured. Closes the image.
     */
    private fun took(image: Image) {
        val began = System.nanoTime()
        var ok = false
        try {
            if (running) ok = upright(image)
        } catch (e: Exception) {
            Log.i("AvatarProto", "LIVE error: the camera's picture could not be read: ${e.message}")
        } finally {
            image.close()
        }
        if (running) measured(ok, began)
    }

    /** Fills `picture` from a YUV image of HEIGHT x WIDTH (a sensor mounted a quarter turn from the screen); false if it is not that. */
    private fun upright(image: Image): Boolean {
        val w = image.width
        val h = image.height
        val turn = camera.sensorTurn
        if (w != HEIGHT || h != WIDTH || (turn != 90 && turn != 270)) return false
        fun bytes(plane: Image.Plane, into: ByteArray): ByteArray {
            val buffer = plane.buffer
            val out = if (into.size == buffer.remaining()) into else ByteArray(buffer.remaining())
            buffer.get(out)
            return out
        }
        val planes = image.planes
        lumaBytes = bytes(planes[0], lumaBytes); blueBytes = bytes(planes[1], blueBytes); redBytes = bytes(planes[2], redBytes)
        val luma = lumaBytes; val blue = blueBytes; val red = redBytes
        val lumaRow = planes[0].rowStride
        val chromaRow = planes[1].rowStride; val chromaStep = planes[1].pixelStride
        val redRow = planes[2].rowStride; val redStep = planes[2].pixelStride
        // Upright: the sensor's picture turned `turn` degrees clockwise. Mirrored: left and right swapped, as a
        // front camera's preview is shown. Together, for the picture's point (x, y): turned 270, the sensor's
        // (w - 1 - y, h - 1 - x); turned 90, the sensor's (y, x).
        var at = 0
        for (y in 0 until HEIGHT) {
            val sx = if (turn == 270) w - 1 - y else y
            val cx = sx shr 1
            for (x in 0 until WIDTH) {
                val sy = if (turn == 270) h - 1 - x else x
                val cy = sy shr 1
                val l = luma[sy * lumaRow + sx].toInt() and 0xff
                val u = (blue[cy * chromaRow + cx * chromaStep].toInt() and 0xff) - 128
                val v = (red[cy * redRow + cx * redStep].toInt() and 0xff) - 128
                val r = (l + ((359 * v) shr 8)).coerceIn(0, 255)
                val g = (l - ((88 * u + 183 * v) shr 8)).coerceIn(0, 255)
                val b = (l + ((454 * u) shr 8)).coerceIn(0, 255)
                pixels[at++] = (0xff shl 24) or (r shl 16) or (g shl 8) or b
            }
        }
        picture.setPixels(pixels, 0, WIDTH, 0, 0, WIDTH, HEIGHT)
        return true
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
        var measured: FloatArray? = null
        if (face.size == 478) {
            // x, y and z in pixels (MediaPipe gives z in the picture's widths).
            for (i in 0 until 478) {
                points[3 * i] = face[i].x() * bitmap.width
                points[3 * i + 1] = face[i].y() * bitmap.height
                points[3 * i + 2] = face[i].z() * bitmap.width
            }
            lastPoints = points
            measured = FloatArray(2).takeIf { Native.mouthMeasure(points, it) }
        }
        val head = if (face.size == 478) headPose(points) else floatArrayOf(yaw, 0f, 0f)
        followRest(names, values, yaw, measured?.get(0) ?: 0f, head)
        // The lips' rounding: the larger of what the tracker says and what the mouth's width says. The resting face
        // and the recording's "mouth" rows keep the tracker's own values.
        var given = values
        var mouth: FloatArray? = null
        if (measured != null) {
            val now = followMouth(measured, names, values, yaw)
            val pucker = names.indexOf("mouthPucker")
            val funnel = names.indexOf("mouthFunnel")
            mouth = floatArrayOf(now[0], now[1], mouthRest, if (pucker >= 0) values[pucker] else 0f, if (funnel >= 0) values[funnel] else 0f)
            if (mouthRest > 0f && pucker >= 0 && funnel >= 0) {
                fun value(name: String) = names.indexOf(name).let { if (it >= 0) values[it] else 0f }
                val rounding = FloatArray(2)
                Native.lipRounding(now[0], now[1], mouthRest, value("mouthLeft"), value("mouthRight"), values[pucker], rounding)
                if (rounding[0] > values[pucker] || rounding[1] > values[funnel]) {
                    given = values.copyOf()
                    given[pucker] = maxOf(values[pucker], rounding[0])
                    given[funnel] = maxOf(values[funnel], rounding[1])
                }
            }
        }
        var rise: FloatArray? = null
        var found: FloatArray? = null
        if (face.size == 478) {
            val heights = FloatArray(4)
            if (Native.browHeights(points, heights)) {
                found = heights
                rise = followBrows(heights, abs(yaw) <= 12)
            }
        }
        stamp += 1
        return Frame(names, given, yaw, stamp, rest, restStamp, rise, found, mouth, head, restHead)
    }

    fun describe(frame: Frame): String {
        fun value(name: String) = frame.names.indexOf(name).let { if (it >= 0) frame.values[it] else 0f }
        // The mouth: its width against the resting width, then pucker and funnel as the tracker gave them and as the avatar gets them.
        val mouth = frame.mouth?.let { m ->
            ", mouth width %.3f (rest %.3f) open %.3f, pucker %.2f -> %.2f, funnel %.2f -> %.2f".format(m[0], m[2], m[1], m[3], value("mouthPucker"), m[4], value("mouthFunnel"))
        } ?: ""
        return "LIVE jawOpen %.2f eyeBlinkLeft %.2f eyeBlinkRight %.2f mouthSmileLeft %.2f yaw %.0f, head %.0f %.0f %.0f (rest %.0f %.0f %.0f), brows in the picture (L outer, inner, R outer, inner) %s".format(
            value("jawOpen"), value("eyeBlinkLeft"), value("eyeBlinkRight"), value("mouthSmileLeft"), frame.yaw, frame.head[0], frame.head[1], frame.head[2],
            frame.restHead[0], frame.restHead[1], frame.restHead[2],
            frame.browRise?.joinToString(" ") { "%+.3f".format(it) } ?: "-") + mouth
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
        val mouth = ArrayList<Float>()          // per measurement with a mouth: seconds, width, opening, resting width, the tracker's own pucker and funnel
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

    /** The avatar's weights for the picture being drawn (from the thread that draws it): counted, and kept while recording. */
    fun noteAvatar(weights: FloatArray) {
        drawnCount.incrementAndGet()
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
            frame.mouth?.let { m -> t.mouth.add(at); for (v in m) t.mouth.add(v) }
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
                        .put("layout", "seconds, yaw, then one value per name (mouthPucker and mouthFunnel as given to the avatar: the larger of the tracker's own, which mouth.f32 keeps, and what the mouth's width says)"))
                    .put("mouth", JSONObject().put("file", "mouth.f32").put("rows", t.mouth.size / 6).put("columns", 6)
                        .put("layout", "seconds, then the mouth's width and the lips' opening in the picture, of the distance between the outer eye corners, the width on the resting face (0 until known), and the tracker's own mouthPucker and mouthFunnel"))
                    .put("avatar", JSONObject().put("file", "avatar.f32").put("rows", rows(t.avatar.size, t.avatarWidth + 1)).put("columns", t.avatarWidth + 1)
                        .put("layout", "seconds, then one weight per avatar blendshape (blendshapes.txt)"))
                    .put("brows", JSONObject().put("file", "brows.f32").put("rows", t.brows.size / 9).put("columns", 9)
                        .put("layout", "seconds, then the heights in the picture of the left brow (outer half, inner half) and right brow (outer, inner) as MediaPipe names the sides, of the distance between the eyes, then the same four at rest (0 until known)"))
                    .put("points", JSONObject().put("file", "points.f32").put("rows", t.points.size / (478 * 3 + 1)).put("columns", 478 * 3 + 1)
                        .put("layout", "seconds, then x y z of MediaPipe's 478 face points in pixels of the picture"))
                    .put("pictures", JSONObject().put("folder", "pictures").put("seconds", JSONArray(t.pictures.map { it.first.toDouble() }))
                        .put("layout", "p_0000.jpg ...: the picture the tracker was given (as shown on the screen, upright), $WIDTH x $HEIGHT"))
                File(folder, "meta.json").writeText(meta.toString(1))
                for ((name, values) in listOf("raw.f32" to t.raw, "avatar.f32" to t.avatar, "brows.f32" to t.brows, "mouth.f32" to t.mouth, "points.f32" to t.points)) {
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
