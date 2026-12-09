package com.emrehan.avatarproto

import android.animation.ValueAnimator
import android.app.AlertDialog
import android.content.Context
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.util.Log
import android.view.Gravity
import android.view.HapticFeedbackConstants
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import org.json.JSONObject
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.concurrent.thread
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.sin

/**
 * What lies over the camera picture: everything outside the circle painted black (a drawing
 * surface cannot be clipped to a circle itself), and round the circle the ring of short lines, in
 * the manner of a phone's own face enrolment. The lines of a part of the ring grow and turn green
 * as that view of the face is taken: top and bottom stand for the front view, the left and right
 * quarters for the head turned to that side of the screen. A second, further view in the same
 * direction (the head turned more) makes that part's lines longer still. (The iPhone app's ScanRing.)
 */
class ScanOverlay(context: Context) : View(context) {
    enum class Part { FRONT, LEFT, RIGHT }

    var level: Map<Part, Int> = emptyMap()          // how far each part is filled: 1 the first view that way, 2 the one beyond it
        set(value) { field = value; invalidate() }
    var holding: Part? = null                       // the part the pose being held right now would fill...
        set(value) { field = value; invalidate() }
    var holdingLevel = 1                            // ...and to which level
        set(value) { field = value; invalidate() }
    var leaning: Map<Part, Double> = emptyMap()     // 0...1: how nearly the head points to a view still to be taken
        set(value) { field = value; invalidate() }
    var finished = false                            // all views taken: the picture dims under a check mark
        set(value) { field = value; invalidate() }
    var diameter = 0f                               // of the circle, pixels
        set(value) { field = value; invalidate() }

    private var progress = 0f                       // how far the hold has come, 0...1
    private var flash = 0f
    private var animator: ValueAnimator? = null

    /** Moves the hold's progress to `value`, quickly but not in a jump. */
    fun setProgress(value: Float) {
        if (value == progress) return
        animator?.cancel()
        animator = ValueAnimator.ofFloat(progress, value).apply {
            duration = 120
            addUpdateListener { progress = it.animatedValue as Float; invalidate() }
            start()
        }
    }

    /** A white blink in the circle: a photo was taken. */
    fun blink() {
        ValueAnimator.ofFloat(0.7f, 0f).apply {
            duration = 350
            addUpdateListener { flash = it.animatedValue as Float; invalidate() }
            start()
        }
    }

    private val mask = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.BLACK }
    private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND }
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val path = Path()
    private val short = Ui.dp(context, 12f).toFloat()
    private val long = Ui.dp(context, 24f).toFloat()
    private val far = Ui.dp(context, 36f).toFloat()
    private val lengths = floatArrayOf(short, long, far)
    private val gap = Ui.dp(context, 12f).toFloat()
    private val check = Icon(Icon.Kind.CHECK, Ui.good)

    /** Which part a line belongs to, and how far it is from that part's middle (0 middle ... 1 edge). */
    private fun place(index: Int): Pair<Part, Double> {
        val degrees = index * 360.0 / COUNT             // clockwise from the top
        fun span(middle: Double) = abs((degrees - middle + 540) % 360 - 180) / 45
        if (span(90.0) < 1) return Part.RIGHT to span(90.0)
        if (span(270.0) < 1) return Part.LEFT to span(270.0)
        return Part.FRONT to minOf(span(0.0), span(180.0))
    }

    override fun onDraw(canvas: Canvas) {
        val cx = width / 2f
        val cy = height / 2f
        val radius = diameter / 2
        path.reset()
        path.fillType = Path.FillType.EVEN_ODD
        path.addRect(0f, 0f, width.toFloat(), height.toFloat(), Path.Direction.CW)
        path.addCircle(cx, cy, radius, Path.Direction.CW)
        canvas.drawPath(path, mask)
        if (flash > 0) {
            fill.color = Color.argb((flash * 255).toInt(), 255, 255, 255)
            canvas.drawCircle(cx, cy, radius, fill)
        }
        if (finished) {
            fill.color = Color.argb(115, 0, 0, 0)
            canvas.drawCircle(cx, cy, radius, fill)
            val s = (radius * 0.42f).toInt()
            check.setBounds((cx - s).toInt(), (cy - s).toInt(), (cx + s).toInt(), (cy + s).toInt())
            check.draw(canvas)
        }
        for (index in 0 until COUNT) {
            val (part, fromMiddle) = place(index)
            val reached = minOf(level[part] ?: 0, 2)
            var shown = reached
            if (holding == part && holdingLevel > reached && fromMiddle <= progress) shown = minOf(holdingLevel, 2)   // the hold spreads out from the middle
            var length = lengths[shown]
            var color = if (shown > 0) Ui.good else Color.argb(56, 255, 255, 255)
            val width = Ui.dp(context, if (shown > 0) 3.5f else 2.5f).toFloat()
            val lean = leaning[part]
            if (shown == reached && reached < 2 && lean != null) {      // waking up towards its next view
                length += (lengths[reached + 1] - length) * 0.55f * lean.toFloat()
                if (reached == 0) color = Color.argb((255 * (0.4 + 0.5 * lean)).toInt(), 255, 255, 255)
            }
            val angle = Math.toRadians(index * 360.0 / COUNT - 90)
            val dx = cos(angle).toFloat()
            val dy = sin(angle).toFloat()
            line.color = color
            line.strokeWidth = width
            canvas.drawLine(cx + dx * (radius + gap), cy + dy * (radius + gap), cx + dx * (radius + gap + length), cy + dy * (radius + gap + length), line)
        }
    }

    private companion object { const val COUNT = 72 }
}

/**
 * Guided capture with the front camera, in the manner of a phone's face enrolment (the iPhone
 * app's CaptureScreen.swift): the camera picture in a circle, a ring of lines round it. Five
 * views are taken: front first, the head turned to one side and then further to that side (until
 * the ear shows), and the same on the other side. At each, a few photos are taken one after the
 * other and the best is kept (PhotoMeter). As the head
 * nears a view that is still missing, that part of the ring wakes up; once the pose is right and
 * held still, the part fills with green from its middle outwards, and when it is full the photo is
 * taken by itself. "Elle çek" takes it by hand at any time. After the third view the person
 * confirms or starts over.
 *
 * The shots are saved as before (01_on, 02_sol, 03_sag with the same .json records) in a new
 * folder capture_<date>_<time>, made when the first photo is about to be taken.
 * onFinish gets the session's folder; onCancel is called when the person gives up.
 */
class CaptureScreen(context: Context, private val root: File, private val onFinish: (File) -> Unit, private val onCancel: () -> Unit,
                    logGuide: Boolean = false, private val keepBurst: Boolean = false) :
    LinearLayout(context), SurfaceHolder.Callback {

    private val camera = FrontCamera(context)
    private val guide = FaceGuide(context, logGuide)
    private var folder = newFolder()
    private val shots = ArrayList<String>()
    private var ready = false
    private var capturing = false
    private var burstTaken = 0                  // how many photos of the present pose have arrived
    private var meter: PhotoMeter? = null       // made on the first pose, off the main thread
    private var problem: String? = if (camera.available) null else "Bu telefonda ön kamera bulunamadı"
    private var captureError: String? = null

    private var reading: FaceReading? = null
    private var previous: FaceReading? = null
    private var holdBegan = 0L
    private var held = 0f
    private var firstSide: Double? = null       // sign of the yaw at the first side shot
    private var frontYaw = 0.0                  // what was read as the turn at the front shot; turns count from there
    private var nearTurn: Double? = null        // how far the head was read as turned at the nearer shot of the present side
    private var restUntil = 0L

    private val diameter = minOf(resources.displayMetrics.widthPixels - 2 * Ui.dp(context, 52), Ui.dp(context, 320))
    private val preview = SurfaceView(context)
    private val overlay = ScanOverlay(context).apply { diameter = this@CaptureScreen.diameter.toFloat() }
    private val title = Ui.label(context, "", 22f, Color.WHITE, bold = true).apply { gravity = Gravity.CENTER }
    private val detail = Ui.label(context, "", 16f, Color.argb(166, 255, 255, 255)).apply { gravity = Gravity.CENTER; setLineSpacing(0f, 1.2f) }
    private val controls = FrameLayout(context)

    private val taken get() = shots.size
    private val done get() = taken >= VIEWS
    private val step get() = minOf(taken, VIEWS - 1)
    private val advice get() = FaceGuide.advice(step, reading, guide.available && ready, firstSide, frontYaw, nearTurn, holdBegan != 0L)
    private var lastRight = 0L                  // when the pose was last right and still

    /** The side of the ring a yaw points to: positive yaw is the face turned to the right of the screen. */
    private fun side(sign: Double) = if (sign > 0) ScanOverlay.Part.RIGHT else ScanOverlay.Part.LEFT

    init {
        orientation = VERTICAL
        setBackgroundColor(Color.BLACK)
        keepScreenOn = true

        addView(Ui.label(context, "Vazgeç", 17f, Color.argb(217, 255, 255, 255)).apply {
            setPadding(Ui.dp(context, 20), Ui.dp(context, 14), Ui.dp(context, 20), Ui.dp(context, 14))
            setOnClickListener { cancel() }
        }, LayoutParams(WRAP_CONTENT, WRAP_CONTENT))
        addView(View(context), LayoutParams(1, 0, 1f))

        // The camera picture (as tall as the camera makes it) with the circle and the ring over it.
        val scanner = FrameLayout(context)
        scanner.addView(preview, FrameLayout.LayoutParams(diameter, diameter * 4 / 3, Gravity.CENTER))
        scanner.addView(overlay, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
        addView(scanner, LayoutParams(MATCH_PARENT, diameter * 4 / 3))

        addView(View(context), LayoutParams(1, 0, 1f))
        addView(title, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { setMargins(Ui.dp(context, 32), 0, Ui.dp(context, 32), 0) })
        addView(detail, LayoutParams(MATCH_PARENT, Ui.dp(context, 52)).apply { setMargins(Ui.dp(context, 32), Ui.dp(context, 8), Ui.dp(context, 32), 0) })
        addView(View(context), LayoutParams(1, 0, 1f))
        addView(controls, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { setMargins(Ui.dp(context, 20), 0, Ui.dp(context, 20), Ui.dp(context, 16)) })

        if (camera.available) {
            preview.holder.setFixedSize(camera.previewSize.width, camera.previewSize.height)
            preview.holder.addCallback(this)
        }
        refresh()
    }

    private fun newFolder() = File(root, "capture_" + SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(Date()))

    /** Called for every measurement (about eight a second): counts how long the right pose has been held still. */
    private fun follow(fresh: FaceReading?) {
        val before = previous
        previous = fresh
        reading = fresh
        val now = System.nanoTime()
        val free = !done && ready && !capturing && now >= restUntil
        if (free && advice is GuideAdvice.Good && fresh != null && before != null && FaceGuide.steady(fresh, before)) {
            lastRight = now
            if (holdBegan == 0L) {
                holdBegan = now
                performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK)       // felt with the head turned away: "stay like this"
            }
            // The side views are harder to hold, and the person cannot watch the screen as well with the head turned.
            held = minOf((now - holdBegan) / ((if (taken == 0) HOLD_SECONDS else HOLD_SECONDS_SIDE) * 1e9), 1.0).toFloat()
            if (held >= 1f) shoot()
        } else if (!free || holdBegan == 0L || now - lastRight > GRACE_NANOS) {
            // One odd measurement in the middle of a hold does not start the count over; a pose that stays wrong does.
            holdBegan = 0L
            held = 0f
        }
        refresh()
    }

    private fun shoot() {
        if (done || !ready || capturing) return
        val view = step
        // The front shot settles what counts as straight ahead (a few degrees at most are believed).
        if (view == FaceGuide.FRONT) frontYaw = (reading?.yaw ?: 0.0).coerceIn(-8.0, 8.0)
        // The first side shot settles which side that was; the later ones are then that side again, and the other.
        if (view == FaceGuide.SIDE && firstSide == null) reading?.yaw?.takeIf { abs(it - frontYaw) > 8 }?.let { firstSide = if (it > frontYaw) 1.0 else -1.0 }
        if (view == FaceGuide.SIDE || view == FaceGuide.OTHER_SIDE) nearTurn = reading?.let { abs(it.yaw - frontYaw) }
        // The preview is shown as a mirror on phones, so the right of the screen is the person's right.
        val first = if ((firstSide ?: -1.0) > 0) "sag" else "sol"
        val second = if (first == "sag") "sol" else "sag"
        val label = when (view) {                       // file names as the iPhone's: 01_on, 02_sol, 03_sol2, 04_sag, 05_sag2
            FaceGuide.FRONT -> "on"
            FaceGuide.SIDE -> first
            FaceGuide.SIDE_FAR -> first + "2"
            FaceGuide.OTHER_SIDE -> second
            else -> second + "2"
        }
        val name = "%02d_%s".format(taken + 1, label)
        capturing = true
        captureError = null
        holdBegan = 0L
        restUntil = System.nanoTime() + 1_200_000_000L      // time to see the part fill and start turning
        folder.mkdirs()
        Log.i("AvatarProto", "CAPTURE taking $name")
        burstTaken = 0
        val began = System.nanoTime()
        val session = folder
        // A few photos of the pose, one after the other; the one that scores highest is kept (PhotoMeter).
        camera.captureBurst(session, name, BURST, { arrived -> burstTaken = arrived; refresh() }) { files, error ->
            if (files.isEmpty()) {
                capturing = false
                captureError = "Fotoğraf çekilemedi, yeniden deneyin"
                Log.i("AvatarProto", "CAPTURE error: $error")
                refresh()
                return@captureBurst
            }
            val seconds = (System.nanoTime() - began) / 1e9
            thread(name = "photo-quality") {
                val info = try { keepBest(session, name, label, files, seconds) } catch (e: Exception) { Log.i("AvatarProto", "CAPTURE error: $e"); null }
                post {
                    capturing = false
                    if (info != null) {
                        shots += name
                        held = 0f
                        performHapticFeedback(HapticFeedbackConstants.CONFIRM)
                        overlay.blink()
                        Log.i("AvatarProto", "CAPTURE saved $name.jpg (${info.getInt("photoWidth")}x${info.getInt("photoHeight")})")
                    } else {
                        captureError = "Fotoğraf kaydedilemedi, yeniden deneyin"
                    }
                    refresh()
                }
            }
        }
        refresh()
    }

    /**
     * Measures the pose's photos, makes the best the session's shot `name` (with its record) and notes all of them
     * in quality.json. The others are deleted, unless the screen was asked to keep them (keepBurst): then they stay
     * in the session's "adaylar" folder. Not for the main thread.
     */
    private fun keepBest(session: File, name: String, label: String, files: List<File>, seconds: Double): JSONObject {
        val started = System.nanoTime()
        val measurer = meter ?: PhotoMeter(context).also { meter = it }
        val measures = files.map { measurer.measure(it) }
        val kept = PhotoMeter.best(measures)
        val photo = File(session, "$name.jpg")
        if (!files[kept].renameTo(photo)) throw IllegalStateException("${photo.name} yazılamadı")
        val info = camera.describe(photo, label)
        File(session, "$name.json").writeText(info.toString(2))
        PhotoMeter.record(session, name, kept, measures, seconds)
        if (!keepBurst) {
            files.forEachIndexed { i, file -> if (i != kept) file.delete() }
            File(session, "adaylar").let { if (it.list()?.isEmpty() == true) it.delete() }
        }
        Log.i("AvatarProto", "BURST %s: %d photos in %.2f s, scores %s, kept number %d (chosen in %.2f s)".format(Locale.US, name, files.size, seconds,
            measures.joinToString(", ") { m -> m?.let { "%.2f".format(Locale.US, it.score) } ?: "no face" }, kept, (System.nanoTime() - started) / 1e9))
        return info
    }

    private fun cancel() {
        if (taken == 0) return onCancel()
        AlertDialog.Builder(context).setTitle("Çekimden çıkılsın mı?")
            .setMessage("Bu çekimde çekilen $taken fotoğraf silinir.")
            .setPositiveButton("Çık ve sil") { _, _ ->
                folder.deleteRecursively()
                onCancel()
            }
            .setNegativeButton("Devam et", null)
            .show()
    }

    /** Brings the ring, the texts and the buttons up to date. */
    private fun refresh() {
        val advice = advice
        val yaw = reading?.let { it.yaw - frontYaw }
        fun toward(sign: Double) = yaw?.let { (it * sign / 25).coerceIn(0.0, 1.0) } ?: 0.0
        fun beyond(sign: Double) = yaw?.let { ((it * sign - 25) / 20).coerceIn(0.0, 1.0) } ?: 0.0
        val first = firstSide ?: -1.0
        val firstPart = side(first)
        val secondPart = side(-first)
        overlay.finished = done
        // Views already taken, as how far each part of the ring is filled.
        overlay.level = buildMap {
            if (taken >= 1) put(ScanOverlay.Part.FRONT, 1)
            if (taken >= 2) put(firstPart, 1)
            if (taken >= 3) put(firstPart, 2)
            if (taken >= 4) put(secondPart, 1)
            if (taken >= 5) put(secondPart, 2)
        }
        // What the present pose would fill.
        overlay.holding = when {
            done || held <= 0f -> null
            step == FaceGuide.FRONT -> ScanOverlay.Part.FRONT
            step == FaceGuide.SIDE -> side(yaw ?: -1.0)
            step == FaceGuide.SIDE_FAR -> firstPart
            else -> secondPart
        }
        overlay.holdingLevel = if (FaceGuide.isFar(step)) 2 else 1
        // How nearly the head points to each view that is still to be taken (for waking that part of the ring).
        overlay.leaning = when {
            done -> emptyMap()
            step == FaceGuide.FRONT -> mapOf(ScanOverlay.Part.FRONT to (reading?.let { 1 - minOf(abs(it.yaw) / 20, 1.0) } ?: 0.0))
            step == FaceGuide.SIDE -> mapOf(ScanOverlay.Part.RIGHT to toward(1.0), ScanOverlay.Part.LEFT to toward(-1.0))
            step == FaceGuide.SIDE_FAR -> mapOf(firstPart to beyond(first))
            step == FaceGuide.OTHER_SIDE -> mapOf(secondPart to toward(-first))
            else -> mapOf(secondPart to beyond(-first))
        }
        overlay.setProgress(held)

        title.text = when {
            problem != null -> "Kamera kullanılamıyor"
            done -> "Tarama tamamlandı"
            step == FaceGuide.FRONT -> "Kameraya düz bakın"
            step == FaceGuide.SIDE -> "Başınızı yavaşça yana çevirin"
            step == FaceGuide.OTHER_SIDE -> "Şimdi öbür yana çevirin"
            else -> "Aynı yöne, kulağınız görünene dek çevirin"
        }
        detail.text = problem ?: when {
            done -> "Avatarınızı şimdi oluşturabilirsiniz"
            captureError != null -> captureError
            !ready -> "Kamera hazırlanıyor…"
            // A few photos are taken at each pose and the best is kept: the head stays still until the last one.
            capturing -> if (burstTaken < BURST) "Kıpırdamayın · ${minOf(burstTaken + 1, BURST)} / $BURST" else "En iyi kare seçiliyor"
            else -> advice.text
        }
        detail.setTextColor(when {
            problem != null || done || !ready -> Color.argb(166, 255, 255, 255)
            captureError != null -> Ui.caution
            capturing -> Ui.good
            advice is GuideAdvice.Good -> Ui.good
            else -> Color.argb(166, 255, 255, 255)
        })

        val wanted = if (done) "done" else if (problem != null) "none" else "shoot"
        if (controls.tag != wanted) {
            controls.tag = wanted
            controls.removeAllViews()
            when (wanted) {
                "done" -> controls.addView(finishedControls())
                "shoot" -> controls.addView(LinearLayout(context).apply {
                    orientation = VERTICAL
                    gravity = Gravity.CENTER_HORIZONTAL
                    addView(Ui.chip(context, "Elle çek", Color.argb(if (guide.available) 31 else 61, 255, 255, 255), Color.WHITE, Icon.Kind.CAMERA, 44).apply { setOnClickListener { shoot() } },
                        LayoutParams(WRAP_CONTENT, WRAP_CONTENT))
                    addView(Ui.label(context, if (guide.available) "Poz uygun olunca telefon hafifçe titrer; öylece durun, fotoğraf kendiliğinden çekilir" else "Bu telefonda canlı ölçüm yok", 12f, Color.argb(128, 255, 255, 255)).apply {
                        setPadding(0, Ui.dp(context, 8), 0, 0)
                    }, LayoutParams(WRAP_CONTENT, WRAP_CONTENT))
                })
            }
        }
    }

    private fun finishedControls() = LinearLayout(context).apply {
        orientation = VERTICAL
        gravity = Gravity.CENTER_HORIZONTAL
        addView(LinearLayout(context).apply {
            layoutParams = LayoutParams(WRAP_CONTENT, WRAP_CONTENT)
            for (name in shots.take(VIEWS)) addView(ImageView(context).apply {
                scaleType = ImageView.ScaleType.CENTER_CROP
                setBackgroundColor(Color.argb(40, 255, 255, 255))
                val file = File(folder, "$name.jpg")
                kotlin.concurrent.thread {
                    val bitmap = BitmapFactory.decodeFile(file.path, BitmapFactory.Options().apply { inSampleSize = 8 })
                    post { setImageBitmap(bitmap) }
                }
            }, LayoutParams(Ui.dp(context, 54), Ui.dp(context, 72)).apply { setMargins(Ui.dp(context, 4), 0, Ui.dp(context, 4), 0) })
        })
        addView(Ui.primaryButton(context, "Avatarı oluştur", Icon.Kind.SPARK, onDark = true).apply { setOnClickListener { onFinish(folder) } },
            LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 12) })
        addView(Ui.secondaryButton(context, "Baştan çek", onDark = true).apply {
            setOnClickListener {
                folder.deleteRecursively()
                folder = newFolder()
                shots.clear()
                firstSide = null
                frontYaw = 0.0
                nearTurn = null
                held = 0f
                refresh()
            }
        }, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
    }

    override fun surfaceCreated(holder: SurfaceHolder) {}

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        if (ready || width != camera.previewSize.width || height != camera.previewSize.height) return
        camera.open(holder.surface) { error ->
            ready = error == null
            problem = error
            Log.i("AvatarProto", "CAPTURE " + (error ?: "Hazır (fotoğraf ${camera.photoSize.width}×${camera.photoSize.height})"))
            if (ready) guide.start(preview) { follow(it) }
            refresh()
        }
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        ready = false
        guide.stop()
    }

    /** Releases the camera; call when the screen is left. An unfinished capture with no photo leaves nothing behind. */
    fun close() {
        ready = false
        guide.close()
        camera.close()
        if (!capturing) meter?.close()          // while a pose is being chosen the meter is still at work; it goes with the screen then
        meter = null
    }

    private companion object {
        const val VIEWS = FaceGuide.VIEWS
        const val BURST = 3                 // photos taken at each pose; the one that scores highest is kept
        const val HOLD_SECONDS = 0.9
        const val HOLD_SECONDS_SIDE = 0.7
        const val GRACE_NANOS = 350_000_000L
    }
}
