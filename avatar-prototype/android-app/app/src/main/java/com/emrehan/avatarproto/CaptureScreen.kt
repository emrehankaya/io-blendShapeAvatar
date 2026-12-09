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
 * the manner of a phone's own face enrolment (the iPhone app's ScanRing). The ring has a gate for
 * each view (the front at the top, the sides at the left and the right) and a dot that shows where
 * the head points: at the top for a face that looks straight at the phone, moving round the ring as
 * the head turns, and standing in the middle of a side gate when the head is turned by the target
 * (FaceGuide.TARGET_TURN). The gates of the views that can be taken now are lit; a gate fills with
 * green from its middle outwards while the pose is held and its photos are taken, and stays green,
 * with a check mark, once they are in. Arrows inside the circle show which way to turn. So the
 * person never has to judge an angle: they bring the dot to the gate.
 */
class ScanOverlay(context: Context) : View(context) {
    enum class Part { FRONT, LEFT, RIGHT }

    var done: Set<Part> = emptySet()                // views already taken
        set(value) { field = value; invalidate() }
    var wanted: Set<Part> = emptySet()              // views that can be taken now: their gates are lit
        set(value) { field = value; invalidate() }
    var holding: Part? = null                       // the gate that is filling right now
        set(value) { field = value; invalidate() }
    var hints: Set<Part> = emptySet()               // the sides arrows point to
        set(value) { if (field != value) { field = value; invalidate() } }
    var finished = false                            // all views taken: the picture dims under a check mark
        set(value) { field = value; invalidate() }
    var diameter = 0f                               // of the circle, pixels
        set(value) { field = value; invalidate() }

    private var progress = 0f                       // how full the gate is, 0...1
    private var marker: Float? = null               // where the head points: degrees round the ring from the top, clockwise
    private var flash = 0f
    private var animator: ValueAnimator? = null
    private var markerAnimator: ValueAnimator? = null

    /** Moves the gate's filling to `value` over `millis`, not in a jump. */
    fun setProgress(value: Float, millis: Long = 120) {
        if (value == progress) return
        animator?.cancel()
        animator = ValueAnimator.ofFloat(progress, value).apply {
            duration = millis
            interpolator = android.view.animation.LinearInterpolator()
            addUpdateListener { progress = it.animatedValue as Float; invalidate() }
            start()
        }
    }

    /** Moves the dot to `degrees` (null: no face, no dot), gliding between two measurements. */
    fun setMarker(degrees: Float?) {
        val from = marker
        markerAnimator?.cancel()
        if (degrees == null || from == null) {
            marker = degrees
            invalidate()
            return
        }
        markerAnimator = ValueAnimator.ofFloat(from, degrees).apply {
            duration = 140
            interpolator = android.view.animation.LinearInterpolator()
            addUpdateListener { marker = it.animatedValue as Float; invalidate() }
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
    private val arrow = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND; strokeJoin = Paint.Join.ROUND }
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val path = Path()
    private val short = Ui.dp(context, 10f).toFloat()
    private val gate = Ui.dp(context, 17f).toFloat()
    private val long = Ui.dp(context, 26f).toFloat()
    private val gap = Ui.dp(context, 12f).toFloat()
    private val badge = Ui.dp(context, 10f).toFloat()       // the radius of a taken view's check mark
    private val check = Icon(Icon.Kind.CHECK, Ui.good)
    private val badgeCheck = Icon(Icon.Kind.CHECK, Color.rgb(8, 34, 26))

    /** The gate a line stands in, and how far it is from that gate's middle (0 middle ... 1 edge); null between the gates. */
    private fun place(degrees: Double): Pair<Part, Double>? {
        for (part in Part.values()) {
            val off = abs((degrees - middle(part) + 540) % 360 - 180)
            if (off <= GATE_HALF) return part to off / GATE_HALF
        }
        return null
    }

    override fun onDraw(canvas: Canvas) {
        val cx = width / 2f
        val cy = height / 2f
        val radius = diameter / 2
        fun x(degrees: Double, r: Float) = cx + cos(Math.toRadians(degrees - 90)).toFloat() * r
        fun y(degrees: Double, r: Float) = cy + sin(Math.toRadians(degrees - 90)).toFloat() * r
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
        // Arrows inside the circle, towards the sides the head may turn to; their light runs outwards.
        if (hints.isNotEmpty() && !finished) {
            val time = System.nanoTime() / 1e9
            val w = Ui.dp(context, 9f).toFloat()
            val h = Ui.dp(context, 13f).toFloat()
            arrow.strokeWidth = Ui.dp(context, 4f).toFloat()
            for (part in hints) {
                if (part == Part.FRONT) continue
                val sign = if (part == Part.RIGHT) 1f else -1f
                for (i in 0 until 3) {
                    val glow = 0.5 + 0.5 * sin(2 * Math.PI * (time / 1.1 - i * 0.16))
                    arrow.color = Color.argb((255 * (0.15 + 0.85 * glow)).toInt(), 255, 255, 255)
                    val ax = cx + sign * (radius - Ui.dp(context, 58f) + i * Ui.dp(context, 14f))
                    path.reset()
                    path.fillType = Path.FillType.WINDING
                    path.moveTo(ax - sign * w / 2, cy - h)
                    path.lineTo(ax + sign * w / 2, cy)
                    path.lineTo(ax - sign * w / 2, cy + h)
                    canvas.drawPath(path, arrow)
                }
            }
            postInvalidateOnAnimation()
        }
        for (index in 0 until COUNT) {
            val degrees = index * 360.0 / COUNT             // clockwise from the top
            var length = short
            var color = Color.argb(41, 255, 255, 255)
            var width = Ui.dp(context, 2.5f).toFloat()
            place(degrees)?.let { (part, fromMiddle) ->
                if (part in done || (holding == part && fromMiddle <= progress)) {
                    length = long                           // taken, or reached by the filling spreading out from the middle
                    color = Ui.good
                    width = Ui.dp(context, 3.5f).toFloat()
                } else if (part in wanted) {                // a gate to bring the dot to
                    length = gate
                    color = Color.argb(235, 255, 255, 255)
                    width = Ui.dp(context, 3f).toFloat()
                } else {                                    // a gate whose turn has not come
                    color = Color.argb(82, 255, 255, 255)
                }
            }
            line.color = color
            line.strokeWidth = width
            canvas.drawLine(x(degrees, radius + gap), y(degrees, radius + gap), x(degrees, radius + gap + length), y(degrees, radius + gap + length), line)
        }
        for (part in done) {
            val bx = x(middle(part), radius + gap + long + badge + Ui.dp(context, 4f))
            val by = y(middle(part), radius + gap + long + badge + Ui.dp(context, 4f))
            fill.color = Ui.good
            canvas.drawCircle(bx, by, badge, fill)
            val s = (badge * 0.62f).toInt()
            badgeCheck.setBounds((bx - s).toInt(), (by - s).toInt(), (bx + s).toInt(), (by + s).toInt())
            badgeCheck.draw(canvas)
        }
        marker?.takeIf { !finished }?.let { degrees ->
            // The dot rides on the gates' lines, with a dark rim so that it shows on white lines too.
            val mx = x(degrees.toDouble(), radius + gap + gate / 2)
            val my = y(degrees.toDouble(), radius + gap + gate / 2)
            fill.color = Color.argb(140, 0, 0, 0)
            canvas.drawCircle(mx, my, Ui.dp(context, 12f).toFloat(), fill)
            fill.color = if (holding != null) Ui.good else Color.WHITE
            canvas.drawCircle(mx, my, Ui.dp(context, 9f).toFloat(), fill)
        }
    }

    companion object {
        private const val COUNT = 72
        /** How much of the ring a gate takes to each side of its middle, in degrees: what FaceGuide.GATE_TURN is on the ring. */
        const val GATE_HALF = FaceGuide.GATE_TURN * 90 / FaceGuide.TARGET_TURN
        /** The middle of a view's gate, in degrees round the ring from the top, clockwise. */
        fun middle(part: Part) = when (part) { Part.FRONT -> 0.0; Part.RIGHT -> 90.0; Part.LEFT -> 270.0 }
        /** Where the dot stands for a head turned by `turn` degrees (positive towards the right of the screen). */
        fun marker(turn: Double) = (turn * 90 / FaceGuide.TARGET_TURN).coerceIn(-150.0, 150.0).toFloat()
    }
}

/**
 * Guided capture with the front camera, in the manner of a phone's face enrolment (the iPhone
 * app's CaptureScreen.swift): the camera picture in a circle, a ring of lines round it
 * (ScanOverlay). Three views are taken: front first, then the head turned to one side, then to the
 * other. At each, a few photos are taken one after the other and the best is kept (PhotoMeter).
 * The ring has a gate for each view and a dot for where the head points; the person brings the dot
 * to a lit gate, the gate fills with green while they stay there and while the photos are taken,
 * and is full when the last of them is in. Arrows over the picture show which way to turn. Someone
 * who comes to rest short of the gate or past it is not sent back and forth: after SETTLE_SECONDS
 * the photo is taken where they are, if it can be used from there. "Elle çek" takes it by hand at
 * any time. After the third view the person confirms or starts over.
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
    private var restUntil = 0L
    private var stillSince = 0L                 // since when the face has not moved, wherever it is; 0: it moves
    private var settled = false                 // it has not moved for SETTLE_SECONDS
    private var shooting: ScanOverlay.Part? = null      // the gate whose photos are being taken right now

    // Room round the circle for the ring's lines and a taken view's check mark.
    private val diameter = minOf(resources.displayMetrics.widthPixels - 2 * Ui.dp(context, 72), Ui.dp(context, 320))
    private val preview = SurfaceView(context)
    private val overlay = ScanOverlay(context).apply { diameter = this@CaptureScreen.diameter.toFloat() }
    private val title = Ui.label(context, "", 22f, Color.WHITE, bold = true).apply { gravity = Gravity.CENTER }
    private val detail = Ui.label(context, "", 16f, Color.argb(166, 255, 255, 255)).apply { gravity = Gravity.CENTER; setLineSpacing(0f, 1.2f) }
    private val controls = FrameLayout(context)

    private val taken get() = shots.size
    private val done get() = taken >= VIEWS
    private val step get() = minOf(taken, VIEWS - 1)
    private val advice get() = FaceGuide.advice(step, reading, guide.available && ready, firstSide, frontYaw, holdBegan != 0L, settled)
    private var lastRight = 0L                  // when the pose was last right and still

    /** The side of the ring a yaw points to: positive yaw is the face turned to the right of the screen. */
    private fun side(sign: Double) = if (sign > 0) ScanOverlay.Part.RIGHT else ScanOverlay.Part.LEFT

    /** The gate of the view being taken now. */
    private fun stepPart() = when (step) {
        FaceGuide.FRONT -> ScanOverlay.Part.FRONT
        FaceGuide.SIDE -> side((reading?.yaw ?: -1.0) - frontYaw)
        else -> side(-(firstSide ?: -1.0))
    }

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
        // As tall as the camera picture, and at least the ring with a taken view's check mark above and below it.
        addView(scanner, LayoutParams(MATCH_PARENT, maxOf(diameter * 4 / 3, diameter + 2 * Ui.dp(context, 66))))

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
        // Standing still, wherever: after SETTLE_SECONDS of it the photo is taken there, if it can be used from there.
        val still = free && fresh != null && before != null && FaceGuide.steady(fresh, before)
        if (!still) stillSince = 0L else if (stillSince == 0L) stillSince = now
        settled = stillSince != 0L && now - stillSince >= SETTLE_SECONDS * 1e9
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
        // The first side shot settles which side that was; the last one is then the other side.
        if (view == FaceGuide.SIDE && firstSide == null) reading?.yaw?.takeIf { abs(it - frontYaw) > 8 }?.let { firstSide = if (it > frontYaw) 1.0 else -1.0 }
        // The preview is shown as a mirror on phones, so the right of the screen is the person's right.
        val first = if ((firstSide ?: -1.0) > 0) "sag" else "sol"
        val second = if (first == "sag") "sol" else "sag"
        val label = when (view) {                       // file names as the iPhone's: 01_on, 02_sol, 03_sag
            FaceGuide.FRONT -> "on"
            FaceGuide.SIDE -> first
            else -> second
        }
        val name = "%02d_%s".format(taken + 1, label)
        shooting = stepPart()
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
                shooting = null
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
                    shooting = null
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
        val turn = reading?.let { it.yaw - frontYaw }       // positive towards the right of the screen
        val secondPart = side(-(firstSide ?: -1.0))
        overlay.finished = done
        // Views already taken, as parts of the ring.
        overlay.done = when {
            taken >= 3 -> ScanOverlay.Part.values().toSet()
            taken == 2 -> setOf(ScanOverlay.Part.FRONT, side(firstSide ?: -1.0))
            taken == 1 -> setOf(ScanOverlay.Part.FRONT)
            else -> emptySet()
        }
        // The views that can be taken now: their gates are lit.
        val wantedParts = when {
            done || problem != null -> emptySet()
            step == FaceGuide.FRONT -> setOf(ScanOverlay.Part.FRONT)
            step == FaceGuide.SIDE -> setOf(ScanOverlay.Part.LEFT, ScanOverlay.Part.RIGHT)
            else -> setOf(secondPart)
        }
        overlay.wanted = wantedParts
        // The gate that is filling: the one the pose is being held in, or the one whose photos are being taken.
        overlay.holding = when {
            capturing && shooting != null -> shooting
            done || held <= 0f -> null
            else -> stepPart()
        }
        overlay.setMarker(if (done) null else turn?.let { ScanOverlay.marker(it) })
        // Arrows, until the head has begun to turn.
        overlay.hints = if (step != FaceGuide.FRONT && !capturing && ready && turn != null && abs(turn) < 18) wantedParts else emptySet()
        // Holding the pose fills the first part of the gate; the rest fills as the photos of the pose are taken, so
        // that the gate is full, and green for good, only when the last of them is in. (A gate that was full when
        // the hold ended was taken for "done" on the iPhone, and the person turned back during the photos.)
        if (capturing && shooting != null) {
            overlay.setProgress(HOLD_SHARE + (1 - HOLD_SHARE) * minOf((burstTaken + 1) / (BURST + 0.5f), 1f), 400)     // a photo takes about that long here
        } else {
            overlay.setProgress(HOLD_SHARE * held)
        }

        title.text = when {
            problem != null -> "Kamera kullanılamıyor"
            done -> "Tarama tamamlandı"
            capturing -> "Kıpırdamayın"                 // the photos of a pose take a second or two
            step == FaceGuide.FRONT -> "Kameraya düz bakın"
            step == FaceGuide.SIDE -> "Başınızı yavaşça yana çevirin"
            else -> "Şimdi öbür yana çevirin"
        }
        detail.text = problem ?: when {
            done -> "Avatarınızı şimdi oluşturabilirsiniz"
            captureError != null -> captureError
            !ready -> "Kamera hazırlanıyor…"
            // A few photos are taken at each pose and the best is kept: the head stays still until the last one.
            capturing -> if (burstTaken < BURST) "Fotoğraf çekiliyor · ${minOf(burstTaken + 1, BURST)} / $BURST" else "En iyi kare seçiliyor"
            // The advice that only repeats the title gives way to what the dot is for.
            else -> advice.text.let { if (it == title.text.toString()) "Nokta parlak çizgilere gelince fotoğraf çekilir" else it }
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
                    addView(Ui.label(context, if (guide.available) "Beyaz noktayı parlak çizgilere getirip durun; fotoğraf kendiliğinden çekilir" else "Bu telefonda canlı ölçüm yok", 12f, Color.argb(128, 255, 255, 255)).apply {
                        gravity = Gravity.CENTER
                        setPadding(Ui.dp(context, 12), Ui.dp(context, 8), Ui.dp(context, 12), 0)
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
                stillSince = 0L
                settled = false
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
        const val HOLD_SECONDS_SIDE = 0.5
        const val SETTLE_SECONDS = 1.2      // how long the head has to stand still, wherever it is, to count as settled there (FaceGuide.advice)
        const val HOLD_SHARE = 0.25f        // how much of a gate holding the pose fills; the photos fill the rest
        const val GRACE_NANOS = 350_000_000L
    }
}
