package com.emrehan.avatarproto

import android.animation.ValueAnimator
import android.app.AlertDialog
import android.content.Context
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.view.Gravity
import android.view.HapticFeedbackConstants
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.FrameLayout
import android.widget.LinearLayout
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import java.io.File
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.roundToInt
import kotlin.math.sin

/**
 * What lies over the camera picture: everything outside the circle painted black (a drawing surface cannot be clipped to a
 * circle itself), and round the circle the ring of short lines, in the manner of a phone's own face enrolment (the iPhone
 * app's ScanRing). Each line stands for something that is to be filmed. The upper half are the head's turns: at the top the
 * head that looks straight at the phone, at the left and the right the head turned that way; a line turns green once the
 * head has been filmed at its angle, and a dot shows where the head points now, so the person paints the ring by turning. The
 * lower half fills from the bottom outwards: first while the phone is lowered, then while the teeth show. Arrows inside the
 * circle point the way to go. When the ring is green all round, all is filmed.
 */
class ScanOverlay(context: Context) : View(context) {
    enum class Way { LEFT, RIGHT, UP, DOWN }

    var part = FilmState.FRONT
        set(value) { if (field != value) { field = value; invalidate() } }
    var filming = false
        set(value) { if (field != value) { field = value; invalidate() } }
    var turned = BooleanArray(FilmState.TURNS)
        set(value) { if (!field.contentEquals(value)) { field = value; invalidate() } }
    var ways: Set<Way> = emptySet()
        set(value) { if (field != value) { field = value; invalidate() } }
    var poster: android.graphics.Bitmap? = null         // the finished film: its picture dims under a check mark
        set(value) { field = value; invalidate() }
    var covered = false                                 // no camera picture: the circle is grey
        set(value) { if (field != value) { field = value; invalidate() } }
    var diameter = 0f                                   // of the circle, pixels
        set(value) { field = value; invalidate() }

    private var progress = 0f
    private var marker: Float? = null                   // where the head points: degrees round the ring from the top, clockwise
    private var progressAnimator: ValueAnimator? = null
    private var markerAnimator: ValueAnimator? = null

    private fun glide(from: Float, to: Float, step: (Float) -> Unit) = ValueAnimator.ofFloat(from, to).apply {
        duration = 130
        interpolator = android.view.animation.LinearInterpolator()
        addUpdateListener { step(it.animatedValue as Float); invalidate() }
        start()
    }

    fun setProgress(value: Float) {
        if (value == progress) return
        progressAnimator?.cancel()
        if (value < progress) { progress = value; invalidate() } else progressAnimator = glide(progress, value) { progress = it }
    }

    /** Moves the dot to `degrees` (null: no dot), gliding between two measurements. */
    fun setMarker(degrees: Float?) {
        val from = marker
        markerAnimator?.cancel()
        if (degrees == null || from == null) { marker = degrees; invalidate() } else markerAnimator = glide(from, degrees) { marker = it }
    }

    private val mask = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.BLACK }
    private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND }
    private val arrow = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND; strokeJoin = Paint.Join.ROUND }
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val picture = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
    private val path = Path()
    private val short = Ui.dp(context, 10f).toFloat()
    private val gate = Ui.dp(context, 17f).toFloat()
    private val long = Ui.dp(context, 24f).toFloat()
    private val gap = Ui.dp(context, 12f).toFloat()
    private val check = Icon(Icon.Kind.CHECK, Ui.good)
    private val slash = Icon(Icon.Kind.CLOSE, Color.argb(150, 255, 255, 255))

    private enum class Look { DONE, WANTED, WAITING }

    /** degrees: -180 ..< 180 from the top. */
    private fun look(degrees: Double): Look {
        if (part >= FilmState.DONE) return Look.DONE
        if (abs(degrees) <= 90.1) {
            if (part == FilmState.FRONT) return if (abs(degrees) >= 13) Look.WAITING else if (filming && progress > 0 && abs(degrees) <= 13 * progress) Look.DONE else Look.WANTED
            // The preview is a mirror: the person's own left, the picture's right, is on the left.
            val k = (-degrees / 5).roundToInt() + turned.size / 2
            if (turned.getOrElse(k) { false }) return Look.DONE
            return if (part <= FilmState.OTHER_SIDE) Look.WANTED else Look.WAITING
        }
        val up = 180 - abs(degrees)                     // from the bottom, 0 ... 90
        val place = ((up - 0.001) / BOTTOM).toInt().coerceIn(0, 2)
        val own = intArrayOf(FilmState.BELOW, FilmState.TOP, FilmState.TEETH)[place]
        return if (part > own) Look.DONE else if (part < own) Look.WAITING else if (progress > 0 && up - place * BOTTOM <= BOTTOM * progress) Look.DONE else Look.WANTED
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
        val shown = poster
        if (shown != null || covered) {
            fill.color = Color.rgb(28, 28, 28)
            canvas.drawCircle(cx, cy, radius, fill)
            if (shown != null) {
                canvas.save()
                path.reset()
                path.addCircle(cx, cy, radius, Path.Direction.CW)
                canvas.clipPath(path)
                val h = diameter * shown.height / shown.width
                canvas.drawBitmap(shown, null, android.graphics.RectF(cx - radius, cy - h / 2, cx + radius, cy + h / 2), picture)
                canvas.restore()
                fill.color = Color.argb(110, 0, 0, 0)
                canvas.drawCircle(cx, cy, radius, fill)
            }
            val s = (radius * if (shown != null) 0.36f else 0.2f).toInt()
            (if (shown != null) check else slash).apply { setBounds((cx - s).toInt(), (cy - s).toInt(), (cx + s).toInt(), (cy + s).toInt()) }.draw(canvas)
        }
        if (ways.isNotEmpty()) {
            val time = System.nanoTime() / 1e9
            val w = Ui.dp(context, 9f).toFloat()
            val h = Ui.dp(context, 13f).toFloat()
            arrow.strokeWidth = Ui.dp(context, 4f).toFloat()
            for (way in ways) {
                canvas.save()
                canvas.rotate(when (way) { Way.RIGHT -> 0f; Way.DOWN -> 90f; Way.LEFT -> 180f; Way.UP -> 270f }, cx, cy)
                for (i in 0 until 3) {
                    val glow = 0.5 + 0.5 * sin(2 * Math.PI * (time / 1.1 - i * 0.16))
                    arrow.color = Color.argb((255 * (0.15 + 0.85 * glow)).toInt(), 255, 255, 255)
                    val ax = cx + radius - Ui.dp(context, 58f) + i * Ui.dp(context, 14f)
                    path.reset()
                    path.fillType = Path.FillType.WINDING
                    path.moveTo(ax - w / 2, cy - h)
                    path.lineTo(ax + w / 2, cy)
                    path.lineTo(ax - w / 2, cy + h)
                    canvas.drawPath(path, arrow)
                }
                canvas.restore()
            }
            postInvalidateOnAnimation()
        }
        for (index in 0 until COUNT) {
            val degrees = (index * 360.0 / COUNT).let { if (it >= 180) it - 360 else it }           // clockwise from the top
            val length = when (look(degrees)) {
                Look.DONE -> { line.color = Ui.good; line.strokeWidth = Ui.dp(context, 3.5f).toFloat(); long }
                Look.WANTED -> { line.color = Color.argb(235, 255, 255, 255); line.strokeWidth = Ui.dp(context, 3f).toFloat(); gate }
                Look.WAITING -> { line.color = Color.argb(56, 255, 255, 255); line.strokeWidth = Ui.dp(context, 2.5f).toFloat(); short }
            }
            canvas.drawLine(x(degrees, radius + gap), y(degrees, radius + gap), x(degrees, radius + gap + length), y(degrees, radius + gap + length), line)
        }
        marker?.let { degrees ->
            // The dot rides on the lines, with a dark rim so that it shows on white lines too.
            val mx = x(degrees.toDouble(), radius + gap + gate / 2)
            val my = y(degrees.toDouble(), radius + gap + gate / 2)
            fill.color = Color.argb(140, 0, 0, 0)
            canvas.drawCircle(mx, my, Ui.dp(context, 12f).toFloat(), fill)
            fill.color = Color.WHITE
            canvas.drawCircle(mx, my, Ui.dp(context, 9f).toFloat(), fill)
        }
    }

    companion object {
        private const val COUNT = 72
        private const val BOTTOM = 30.0         // the lowered phone's lines: this far to each side of the bottom, then as far the bent head's and the teeth's
        /** Where a turn stands on the ring. */
        fun place(turn: Float) = (-turn * 90 / FilmState.REACH).coerceIn(-100f, 100f)
    }
}

/**
 * Films the person for their avatar (FilmCamera, the shared guide; the iPhone app's CaptureScreen.swift): the camera picture
 * in a circle with the ring of what is to be filmed round it, what to do now under it. The person starts the filming; it
 * ends by itself when all is filmed. onFinish gets the session's folder.
 *
 * standIn: a stored video in the camera's place; goAlone: start and go on without a touch (both for checks from a computer).
 */
class CaptureScreen(context: Context, root: File, private val onFinish: (File) -> Unit, private val onCancel: () -> Unit,
                    standIn: File? = null, private val goAlone: Boolean = false) : LinearLayout(context), SurfaceHolder.Callback {

    private val camera = FilmCamera(context, root, standIn) { refresh() }
    private var opened = false
    private var finished = false                // onFinish has been called: the film is no longer this screen's
    private var lastPart = 0

    // Room round the circle for the ring's lines.
    private val diameter = minOf(resources.displayMetrics.widthPixels - 2 * Ui.dp(context, 58), Ui.dp(context, 340))
    private val preview = SurfaceView(context)
    private val overlay = ScanOverlay(context).apply { diameter = this@CaptureScreen.diameter.toFloat() }
    private val clock = Ui.label(context, "", 15f, Color.WHITE, bold = true).apply {
        background = Ui.rounded(Color.argb(31, 255, 255, 255), Ui.dp(context, 16).toFloat())
        setPadding(Ui.dp(context, 12), Ui.dp(context, 7), Ui.dp(context, 12), Ui.dp(context, 7))
        fontFeatureSettings = "tnum"
    }
    private val marks = LinearLayout(context).apply { gravity = Gravity.CENTER }
    private val title = Ui.label(context, "", 22f, Color.WHITE, bold = true).apply { gravity = Gravity.CENTER }
    private val detail = Ui.label(context, "", 16f, Color.argb(166, 255, 255, 255)).apply { gravity = Gravity.CENTER_HORIZONTAL; setLineSpacing(0f, 1.2f) }
    private val controls = FrameLayout(context)

    init {
        orientation = VERTICAL
        setBackgroundColor(Color.BLACK)
        keepScreenOn = true

        addView(FrameLayout(context).apply {
            addView(Ui.label(context, "Vazgeç", 17f, Color.argb(217, 255, 255, 255)).apply {
                setPadding(Ui.dp(context, 20), Ui.dp(context, 14), Ui.dp(context, 20), Ui.dp(context, 14))
                setOnClickListener { cancel() }
            }, FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.START or Gravity.CENTER_VERTICAL))
            addView(clock, FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.CENTER))
        }, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        addView(View(context), LayoutParams(1, 0, 1f))

        // The camera picture (as tall as the camera makes it) with the circle and the ring over it.
        addView(FrameLayout(context).apply {
            addView(preview, FrameLayout.LayoutParams(diameter, diameter * 16 / 9, Gravity.CENTER))
            addView(this@CaptureScreen.overlay, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
        }, LayoutParams(MATCH_PARENT, diameter + 2 * Ui.dp(context, 42)))

        addView(View(context), LayoutParams(1, 0, 1f))
        addView(marks, LayoutParams(MATCH_PARENT, Ui.dp(context, 4)).apply { bottomMargin = Ui.dp(context, 16) })
        addView(title, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { setMargins(Ui.dp(context, 24), 0, Ui.dp(context, 24), 0) })
        addView(detail, LayoutParams(MATCH_PARENT, Ui.dp(context, 48)).apply { setMargins(Ui.dp(context, 28), Ui.dp(context, 10), Ui.dp(context, 28), 0) })
        addView(View(context), LayoutParams(1, 0, 1f))
        addView(controls, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { setMargins(Ui.dp(context, 20), 0, Ui.dp(context, 20), Ui.dp(context, 16)) })

        if (standIn == null) camera.filmSize?.let { preview.holder.setFixedSize(it.width, it.height) }
        preview.holder.addCallback(this)
        refresh()
    }

    fun cancel() {
        if (camera.phase != FilmCamera.Phase.FILMING && camera.phase != FilmCamera.Phase.DONE) return onCancel()
        AlertDialog.Builder(context).setTitle("Çekimden çıkılsın mı?")
            .setMessage("Bu çekimin videosu silinir.")
            .setPositiveButton("Çık ve sil") { _, _ -> onCancel() }
            .setNegativeButton("Vazgeç", null)
            .show()
    }

    /** Brings the ring, the words and the buttons up to date. */
    private fun refresh() {
        val state = camera.state
        val phase = camera.phase
        val filming = phase == FilmCamera.Phase.FILMING
        val done = phase == FilmCamera.Phase.DONE
        val failed = phase == FilmCamera.Phase.FAILED
        if (filming && state.part > lastPart) performHapticFeedback(HapticFeedbackConstants.CONFIRM)       // felt with the head turned away: this part is filmed
        // The bent head cannot see the screen (the video has no sound).
        if (filming && lastPart == FilmState.TOP && state.part > lastPart) runCatching {
            val tone = android.media.ToneGenerator(android.media.AudioManager.STREAM_MUSIC, 80)
            tone.startTone(android.media.ToneGenerator.TONE_PROP_ACK, 250)
            postDelayed({ tone.release() }, 600)
        }
        lastPart = if (filming) state.part else 0

        overlay.part = if (done) FilmState.DONE else if (filming || phase == FilmCamera.Phase.SAVING) state.part else FilmState.FRONT
        overlay.filming = filming
        overlay.turned = state.turned
        overlay.setProgress(if (filming) state.progress else 0f)
        overlay.setMarker(if (filming && state.part <= FilmState.OTHER_SIDE && state.advice != FilmState.NO_FACE) ScanOverlay.place(state.turn) else null)
        overlay.covered = failed
        if (done && overlay.poster == null) camera.session?.let { overlay.poster = BitmapFactory.decodeFile(FilmInfo.poster(it).path) } else if (!done) overlay.poster = null
        overlay.ways = when {
            !filming -> emptySet()
            state.part == FilmState.SIDE -> if (abs(state.turn) < 15) setOf(ScanOverlay.Way.LEFT, ScanOverlay.Way.RIGHT) else emptySet()
            // The picture's right, when that is the side still to come, is the screen's left.
            state.part == FilmState.OTHER_SIDE -> if (state.turn * -state.side < 15) setOf(if (state.side < 0) ScanOverlay.Way.LEFT else ScanOverlay.Way.RIGHT) else emptySet()
            state.advice == FilmState.LOWER || state.advice == FilmState.BEND -> setOf(ScanOverlay.Way.DOWN)
            state.advice == FilmState.RAISE -> setOf(ScanOverlay.Way.UP)
            else -> emptySet()
        }

        clock.visibility = if (filming) View.VISIBLE else View.INVISIBLE
        clock.text = android.text.SpannableString("●  ${Ui.clock(state.seconds)}").apply { setSpan(android.text.style.ForegroundColorSpan(Color.rgb(255, 69, 58)), 0, 1, 0) }

        // One short bar a part: green once filmed, white for the one being filmed now.
        val now = if (done) FilmState.PARTS else if (filming) state.part else -1
        if (marks.tag != now) {
            marks.tag = now
            marks.removeAllViews()
            for (k in 0 until FilmState.PARTS) marks.addView(View(context).apply {
                background = Ui.rounded(if (k < now) Ui.good else Color.argb(if (k == now) 230 else 56, 255, 255, 255), Ui.dp(context, 2).toFloat())
            }, LayoutParams(Ui.dp(context, if (k == now) 26 else 16), Ui.dp(context, 4)).apply { setMargins(Ui.dp(context, 3), 0, Ui.dp(context, 3), 0) })
            marks.contentDescription = if (now < 0) "Çekim başlamadı" else if (now >= FilmState.PARTS) "Bütün bölümler çekildi" else "Bölüm ${now + 1} / ${FilmState.PARTS}"
        }

        title.text = when (phase) {
            FilmCamera.Phase.FAILED -> "Çekim yapılamıyor"
            FilmCamera.Phase.PREPARING -> "Kamera hazırlanıyor"
            FilmCamera.Phase.FRAMING -> if (state.ready) "Hazırsınız" else "Yüzünüzü yerleştirin"
            FilmCamera.Phase.FILMING -> Native.filmTitle(state.part)
            FilmCamera.Phase.SAVING -> "Video kaydediliyor"
            FilmCamera.Phase.DONE -> "Çekim tamamlandı"
        }
        detail.text = when (phase) {
            FilmCamera.Phase.FAILED -> camera.problem
            FilmCamera.Phase.PREPARING, FilmCamera.Phase.SAVING -> ""
            FilmCamera.Phase.FRAMING -> if (camera.dim) "Işık az: yüzünüzü pencereye ya da lambaya dönün" else if (state.ready) "Başlayınca adım adım yönlendirileceksiniz" else Native.filmWords(state.advice)
            FilmCamera.Phase.FILMING -> Native.filmWords(state.advice)
            FilmCamera.Phase.DONE -> if (state.turned.count { it } * 10 < state.turned.size * 8) "Bazı açılar eksik kaldı; isterseniz baştan çekin" else "Avatarınızı şimdi oluşturabilirsiniz"
        }
        detail.setTextColor(when {
            phase == FilmCamera.Phase.FRAMING && camera.dim || filming && state.advice == FilmState.SLOWER -> Ui.caution
            phase == FilmCamera.Phase.FRAMING && state.ready || filming && (state.advice == FilmState.KEEP || state.advice == FilmState.BENT) -> Ui.good
            else -> Color.argb(if (filming) 191 else 166, 255, 255, 255)
        })

        val wanted = when (phase) {
            FilmCamera.Phase.PREPARING, FilmCamera.Phase.FRAMING -> "start" + state.ready
            FilmCamera.Phase.FILMING -> "film" + state.maySkip + (state.part >= FilmState.BELOW)
            else -> phase.name
        }
        if (controls.tag != wanted) {
            controls.tag = wanted
            controls.removeAllViews()
            controls.addView(when (phase) {
                FilmCamera.Phase.PREPARING, FilmCamera.Phase.FRAMING -> startControls(phase == FilmCamera.Phase.FRAMING && state.ready)
                FilmCamera.Phase.FILMING -> filmingControls(state)
                FilmCamera.Phase.DONE -> doneControls()
                FilmCamera.Phase.FAILED -> column { addView(Ui.secondaryButton(context, "Baştan başla", onDark = true).apply { setOnClickListener { camera.again() } }, LayoutParams(MATCH_PARENT, WRAP_CONTENT)) }
                else -> View(context)
            }, FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT, Gravity.BOTTOM))
        }

        if (goAlone) {
            if (phase == FilmCamera.Phase.FRAMING && state.ready) camera.start()
            if (filming && state.maySkip) camera.skipPart()
            if (done && !finished) { finished = true; postDelayed({ camera.session?.let(onFinish) }, 3000) }
        }
    }

    private fun column(fill: LinearLayout.() -> Unit) = LinearLayout(context).apply {
        orientation = VERTICAL
        gravity = Gravity.CENTER_HORIZONTAL or Gravity.BOTTOM
        minimumHeight = Ui.dp(context, 114)
        fill()
    }

    private fun hint(text: String) = Ui.label(context, text, 12.5f, Color.argb(128, 255, 255, 255)).apply { gravity = Gravity.CENTER; setPadding(0, Ui.dp(context, 10), 0, 0) }

    private fun startControls(ready: Boolean) = column {
        val strength = if (ready) 255 else 90
        addView(View(context).apply {
            background = android.graphics.drawable.LayerDrawable(arrayOf(Ui.rounded(Color.TRANSPARENT, Ui.dp(context, 36).toFloat(), Color.argb(strength, 255, 255, 255), Ui.dp(context, 4)),
                Ui.pressable(Color.argb(strength, 255, 69, 58), Ui.dp(context, 28).toFloat(), true))).apply { Ui.dp(context, 8).let { setLayerInset(1, it, it, it, it) } }
            contentDescription = "Çekimi başlat"
            isEnabled = ready
            if (ready) setOnClickListener { camera.start() }
        }, LayoutParams(Ui.dp(context, 72), Ui.dp(context, 72)))
        addView(hint("Yaklaşık 40 saniye sürer; ses kaydedilmez"))
    }

    private fun filmingControls(state: FilmState) = column {
        addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER
            minimumHeight = Ui.dp(context, 44)
            fun pill(text: String, icon: Icon.Kind, action: () -> Unit) = addView(Ui.chip(context, text, Color.argb(36, 255, 255, 255), Color.WHITE, icon, 44).apply { setOnClickListener { action() } },
                LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { setMargins(Ui.dp(context, 5), 0, Ui.dp(context, 5), 0) })
            if (state.maySkip) pill("Bu bölümü geç", Icon.Kind.PLAY) { camera.skipPart() }
            if (state.part >= FilmState.BELOW) pill("Burada bitir", Icon.Kind.STOP) { camera.finish() }
        })
        addView(hint(if (state.part <= FilmState.OTHER_SIDE) "Başınız döndükçe geçtiğiniz çizgiler yeşile döner" else "Alttaki çizgiler dolunca sonraki bölüme geçilir"))
    }

    private fun doneControls() = column {
        addView(Ui.primaryButton(context, "Avatarı oluştur", Icon.Kind.SPARK, onDark = true).apply { setOnClickListener { camera.session?.let { finished = true; onFinish(it) } } }, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        addView(Ui.secondaryButton(context, "Baştan çek", onDark = true).apply { setOnClickListener { camera.again() } }, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
    }

    override fun surfaceCreated(holder: SurfaceHolder) {}

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        if (opened) return
        opened = true
        camera.open(preview)
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {}

    /** Releases the camera; call when the screen is left. A film that was not taken on to an avatar is deleted. */
    fun close() {
        if (camera.phase == FilmCamera.Phase.DONE && !finished) camera.session?.deleteRecursively()
        camera.close()
    }
}
