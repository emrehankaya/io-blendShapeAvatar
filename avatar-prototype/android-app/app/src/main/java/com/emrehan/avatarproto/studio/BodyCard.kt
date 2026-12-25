package com.emrehan.avatarproto.studio

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.LinearLayout
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import java.util.Locale
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.sin

/**
 * The body moved joint by joint, as the face is by its blendshapes: a figure to pick a part on, that part's weights under
 * it, a few poses to start from, and what he does by himself (the Mac and iPhone apps' BodyCard.swift; there is no walking on
 * the phones, where the camera goes round him instead).
 */
class BodyCard(context: Context, private val studio: StudioModel) : Card(context, "Beden", Icon.Kind.BODY) {
    private var part = BodyPart.RIGHT_ARM
    private var together = false
    private var digit: Digit? = Digit.INDEX             // the finger picked on the hand; none: the wrist

    private val views = line(Segments(context, BodyView.entries.map { it.label }, studio.bodyView.ordinal) { studio.bodyView = BodyView.entries[it] }, 12)
    private val without = line(note("Yalnız kafa çiziliyor. Bir görünüm seçince kafa, varsayılan bedenin üzerinde gelir."))
    private val all = line(column())

    private val figure = BodyFigure(context) { part = it; pick() }
    private val title = Ui.label(context, "", 18f, bold = true)
    private val resetPart = SmallButton(context, "Bu bölümü sıfırla", Icon.Kind.RETRY) { reset(names(part)) }
    private val resetAll = SmallButton(context, "Hepsini sıfırla", Icon.Kind.BODY) { studio.body = emptyMap(); pick() }
    private val joints = column()
    private var handFigure: HandFigure? = null
    private var resetDigit: SmallButton? = null
    private val poseTiles = ArrayList<Pair<Tile, () -> Boolean>>()       // a tile, and whether he stands or holds his hand so
    private val handTiles = ArrayList<Pair<Tile, () -> Boolean>>()

    init {
        all.addView(LinearLayout(context).apply {
            addView(figure)
            addView(column().apply {
                addView(title)
                addView(note("Oynatmak istediğiniz yeri şekilden seçin. Her eklemin yüzdeki blendshape'ler gibi kendi değeri var; 0 rahat duruş."), below(6))
                addView(ToggleRow(context, "İki yan birlikte", "Açık: kol, el ve bacakta verilen değer iki yana birden gider.", together) { together = it; pick() }, below(2))
                addView(resetPart, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 2) })
                addView(resetAll, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 6) })
            }, LayoutParams(0, WRAP_CONTENT, 1f).apply { marginStart = Ui.dp(context, 14) })
        })
        all.addView(rule(), ruled())
        all.addView(joints, below(6))
        all.addView(rule(), ruled())
        all.addView(TipLabel(context, "Örnek duruşlar", "Değerleri bir duruşa getirir; sonra her eklemi ayrıca oynatabilirsiniz."), below(4))
        grid(all, 3, BodyGuide.samples.map { p ->
            Tile(context, p.title, FigureGlyph(p.key)) { studio.body = p.weights; pick() }.also { poseTiles += it to { studio.body.filterValues { v -> v != 0.0 } == p.weights } }
        })
        all.addView(rule(), ruled())
        all.addView(TipLabel(context, "Hareketler", "Yürüyüş, durma ve konuşma gerçek insanların kaydından, jestler Blender'da elle; hepsi aynı eklem değerleriyle oynar, kartta verdiğiniz değerler üstüne eklenir. Kayıtlar bedene uyarlandı. Yürüyüş: 100STYLE Dataset, Ian Mason (CC BY 4.0). Durma ve konuşma: BEAT, Haiyang Liu ve diğerleri (Apache 2.0)."), below(4))
        grid(all, 3, BodyGuide.gestures(context.filesDir.absolutePath).map { g ->
            Tile(context, g.title, gestureGlyph(g.key)) { studio.bodyMotion = studio.bodyMotion.let { it.copy(gesture = g.index, gestures = it.gestures + 1) } }
                .apply { contentDescription = "${g.title}. ${g.tip}" }
        })
        all.addView(ToggleRow(context, "Canlı dursun", "Dururken nefes alır, ağırlığını bir bacağından ötekine verir, etrafına bakar, parmakları kıpırdar. Kapalı: kıpırdamadan durur.",
            studio.bodyMotion.alive) { on -> studio.bodyMotion = studio.bodyMotion.copy(alive = on) }, below(8))
        all.addView(ToggleRow(context, "Konuşurken ellerini kullansın", "Ses çalarken elleri ve gövdesi söze eşlik eder.",
            studio.bodyMotion.handsTalk) { on -> studio.bodyMotion = studio.bodyMotion.copy(handsTalk = on) }, below(0))
        pick()
        show()
    }

    /** The view chosen elsewhere (a place opens with his whole body) into the card. */
    fun show() {
        views.pick(studio.bodyView.ordinal)
        val on = studio.bodyView != BodyView.OFF
        without.visibility = if (on) View.GONE else View.VISIBLE
        all.visibility = if (on) View.VISIBLE else View.GONE
    }

    // ---- laying out

    private fun column() = LinearLayout(context).apply { orientation = VERTICAL }
    private fun below(gap: Int) = LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, gap) }
    private fun rule() = View(context).apply { setBackgroundColor(Ui.line(context)) }
    private fun ruled() = LayoutParams(MATCH_PARENT, Ui.dp(context, 1)).apply { topMargin = Ui.dp(context, 12); bottomMargin = Ui.dp(context, 2) }

    private fun grid(into: LinearLayout, columns: Int, tiles: List<View>) {
        for (row in tiles.chunked(columns)) into.addView(LinearLayout(context).apply {
            for (k in 0 until columns) addView(row.getOrNull(k) ?: View(context), LayoutParams(0, WRAP_CONTENT, 1f).apply { if (k > 0) marginStart = Ui.dp(context, 6) })
        }, below(6))
    }

    /** Another part, finger or pose: its sliders, as the weights are now. */
    private fun pick() {
        title.text = if (together) part.pairTitle else part.title
        joints.removeAllViews()
        handTiles.clear()
        handFigure = null
        resetDigit = null
        if (part.isHand) hand() else for (c in BodyGuide.controls(part)) joints.addView(row(c))
        state()
    }

    /** A hand: its fingers picked on a drawing, the one picked moved joint by joint, and ways to hold it. */
    private fun hand() {
        val chosen = digit
        joints.addView(LinearLayout(context).apply {
            handFigure = HandFigure(context, part == BodyPart.LEFT_HAND) { digit = it; pick() }.also { addView(it) }
            addView(column().apply {
                addView(Ui.label(context, chosen?.title ?: "Bilek ve avuç", 15f, bold = true))
                addView(note("Her parmak tek başına oynar. Çizimden bir parmak, bilek için avucu seçin."), below(6))
                if (chosen != null) resetDigit = SmallButton(context, "Bu parmağı bırak", Icon.Kind.RETRY) { reset(digitNames(chosen)) }
                    .also { addView(it, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) }) }
            }, LayoutParams(0, WRAP_CONTENT, 1f).apply { marginStart = Ui.dp(context, 14) })
        }, below(4))
        for (c in chosen?.let { BodyGuide.digit(it) } ?: BodyGuide.palm) joints.addView(row(c))
        joints.addView(TipLabel(context, "Elin duruşu", "Beş parmağı bir duruşa getirir; sonra her parmağı ayrıca oynatabilirsiniz. Kolun yeri değişmez."), below(4))
        grid(joints, 4, BodyGuide.hands.map { p ->
            Tile(context, p.title, handGlyph(p.key)) { hold(p.weights) }.also { handTiles += it to { held() == p.weights } }
        })
    }

    private fun row(c: BodyGuide.Control) = SliderRow(context, c.label, c.from, 1.0, studio.body[c.name + (part.side ?: "")] ?: 0.0,
        { "%.2f".format(Locale.US, if (abs(it) < REST) 0.0 else it) }, c.tip + "\n" + c.name + (part.side ?: "")) { value ->
        // Near its middle a slider rests at 0: by hand it stopped a hair beside it.
        val rests = abs(value) < REST
        studio.body = sides(c.name).fold(studio.body) { all, full -> if (rests) all - full else all + (full to value) }
        state()
    }

    // ---- the weights

    private fun sides(name: String): List<String> {
        val side = part.side ?: return listOf(name)
        return if (together) listOf(name + "Left", name + "Right") else listOf(name + side)
    }

    private fun names(of: BodyPart) = BodyGuide.controls(of).flatMap { sides(it.name) }
    private fun digitNames(d: Digit) = BodyGuide.digit(d).flatMap { sides(it.name) }
    private fun resting(names: List<String>) = names.all { (studio.body[it] ?: 0.0) == 0.0 }

    private fun reset(names: List<String>) { studio.body = studio.body - names.toSet(); pick() }

    /** How the fingers of the hand picked are held now, without the side. */
    private fun held(): Map<String, Double> =
        BodyGuide.fingerNames.mapNotNull { n -> studio.body[n + (part.side ?: "")]?.takeIf { it != 0.0 }?.let { n to it } }.toMap()

    private fun hold(weights: Map<String, Double>) {
        var now = studio.body
        for (name in BodyGuide.fingerNames) for (full in sides(name)) now = weights[name]?.let { now + (full to it) } ?: (now - full)
        studio.body = now
        pick()
    }

    /** What the drawings, the buttons and the tiles say of the weights. */
    private fun state() {
        val moved = BodyPart.entries.filter { p -> BodyGuide.controls(p).any { abs(studio.body[it.name + (p.side ?: "")] ?: 0.0) > 0.004 } }.toSet()
        figure.show(part, together, moved)
        resetPart.isEnabled = !resting(names(part))
        resetAll.isEnabled = moved.isNotEmpty()
        handFigure?.show(digit) { d -> BodyGuide.closed(d) { studio.body[it + (part.side ?: "")] ?: 0.0 } }
        resetDigit?.isEnabled = digit?.let { !resting(digitNames(it)) } ?: false
        for ((tile, on) in poseTiles + handTiles) tile.picked = on()
    }

    private companion object { const val REST = 0.025 }
}

/** One pose or movement to pick: a small drawing and its name. */
@SuppressLint("ViewConstructor")
private class Tile(context: Context, title: String, private val glyph: Glyph, onClick: () -> Unit) : LinearLayout(context) {
    private val name = Ui.label(context, title, 11.5f)
    private val picture = object : View(context) {
        override fun onDraw(canvas: Canvas) = glyph.draw(canvas, width.toFloat(), height.toFloat(), if (picked) Ui.accent else Ui.secondary(context))
    }
    var picked = false
        set(value) {
            if (field == value && background != null) return
            field = value
            val r = Ui.dp(context, 9).toFloat()
            background = Ui.rounded(if (value) Ui.tint(Ui.accent, 0.18f) else 0, r, if (value) Ui.accent else Ui.tint(Ui.secondary(context), 0.3f), Ui.dp(context, if (value) 1.5f else 1f))
            isSelected = value
            picture.invalidate()
        }

    init {
        orientation = VERTICAL
        gravity = Gravity.CENTER_HORIZONTAL
        setPadding(Ui.dp(context, 2), Ui.dp(context, 8), Ui.dp(context, 2), Ui.dp(context, 8))
        addView(picture, LayoutParams(Ui.dp(context, 28), Ui.dp(context, 28)))
        addView(name.apply { maxLines = 1; gravity = Gravity.CENTER }, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 5) })
        foreground = Ui.pressable(0, Ui.dp(context, 9).toFloat(), Ui.dark(context))
        isClickable = true
        contentDescription = title
        setOnClickListener { onClick() }
        picked = false
    }
}

// ---- the tiles' drawings

private fun interface Glyph { fun draw(canvas: Canvas, width: Float, height: Float, color: Int) }

private fun gestureGlyph(key: String): Glyph = when (key) {
    "salla" -> HandGlyph(emptyMap(), waves = true)
    "goster" -> HandGlyph(pose("bir"))
    "say" -> HandGlyph(pose("uc"))
    "begen" -> handGlyph("begen")
    "tamam" -> handGlyph("tamam")
    "alkis" -> HandGlyph(emptyMap(), claps = true)
    "parmaklar" -> HandGlyph(mapOf("littleClose" to 0.75, "ringClose" to 0.5, "middleClose" to 0.25))
    else -> FigureGlyph(key)
}

/** The hand held in one of the card's ways. */
private fun handGlyph(key: String) = HandGlyph(pose(key), turn = if (key == "begen") -48f else 0f, ring = key == "tamam")

private fun pose(key: String) = BodyGuide.hands.first { it.key == key }.weights

/** Where each finger starts, how long it is and how it leans, for the person's right hand, its palm to us, on a 118 x 132 field. */
private class Finger(val digit: Digit, val x: Float, val y: Float, val length: Float, val width: Float, val tilt: Float)
private val FINGERS = listOf(Finger(Digit.LITTLE, 28f, 73f, 40f, 13f, -16f), Finger(Digit.RING, 43f, 67f, 52f, 14f, -6f), Finger(Digit.MIDDLE, 59f, 65f, 58f, 14f, 1f),
    Finger(Digit.INDEX, 75f, 68f, 52f, 14f, 8f), Finger(Digit.THUMB, 84f, 101f, 46f, 16f, 48f))
private val PALM = RectF(20f, 67f, 86f, 129f)

/** A hand held as the weights say, drawn small. */
private class HandGlyph(weights: Map<String, Double>, private val waves: Boolean = false, private val claps: Boolean = false, private val turn: Float = 0f,
                        private val ring: Boolean = false) : Glyph {      // ring: the thumb and the index finger make one
    private val closed = Digit.entries.associateWith { d -> BodyGuide.closed(d) { weights[it] ?: 0.0 } }

    override fun draw(canvas: Canvas, width: Float, height: Float, color: Int) {
        val fill = Paint(Paint.ANTI_ALIAS_FLAG).apply { this.color = color }
        val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { this.color = color; style = Paint.Style.STROKE; strokeWidth = 7f; strokeCap = Paint.Cap.ROUND }
        canvas.save()
        canvas.scale(height / 132, height / 132)
        canvas.translate((width / height * 132 - 118) / 2, 0f)
        if (waves) canvas.rotate(-12f, 59f, 98f)
        if (turn != 0f) canvas.rotate(turn, 59f, 84f)
        canvas.drawRoundRect(PALM, 17f, 17f, fill)
        if (ring) canvas.drawCircle(92f, 62f, 17f, Paint(line).apply { strokeWidth = 12f })
        for (f in FINGERS) {
            if (ring && (f.digit == Digit.INDEX || f.digit == Digit.THUMB)) continue
            val long = f.length * (1 - 0.78f * closed.getValue(f.digit))
            canvas.save()
            canvas.rotate(f.tilt, f.x, f.y)
            canvas.drawRoundRect(f.x - f.width / 2 + 1, f.y - long, f.x + f.width / 2 - 1, f.y + 6, f.width / 2, f.width / 2, fill)
            canvas.restore()
        }
        if (waves) for (r in floatArrayOf(66f, 80f)) canvas.drawArc(RectF(53 - r, 80 - r, 53 + r, 80 + r), 158f, 26f, false, line)
        if (claps) for ((a, b) in listOf(-14f to -34f, 4f to -46f, 22f to -34f)) {
            val x = 104f; val y = 44f
            canvas.drawLine(x + a * 0.35f, y + b * 0.35f, x + a, y + b * 0.95f, line)
        }
        canvas.restore()
    }
}

/** A person in a few strokes, standing as the pose does. */
private class FigureGlyph(private val key: String) : Glyph {
    override fun draw(canvas: Canvas, width: Float, height: Float, color: Int) {
        val s = minOf(width, height)
        val fill = Paint(Paint.ANTI_ALIAS_FLAG).apply { this.color = color }
        val line = Paint(fill).apply { style = Paint.Style.STROKE; strokeWidth = s * 0.09f; strokeCap = Paint.Cap.ROUND; strokeJoin = Paint.Join.ROUND }
        fun x(u: Float) = (width - s) / 2 + u * s
        fun y(v: Float) = (height - s) / 2 + v * s
        fun way(vararg p: Float) = canvas.drawPath(Path().apply {
            moveTo(x(p[0]), y(p[1]))
            for (k in 2 until p.size step 2) lineTo(x(p[k]), y(p[k + 1]))
        }, line)
        fun head(u: Float, v: Float, r: Float = 0.1f) = canvas.drawCircle(x(u), y(v), r * s, fill)
        when (key) {
            "ac" -> { head(0.5f, 0.12f); way(0.5f, 0.3f, 0.5f, 0.6f); way(0.06f, 0.26f, 0.5f, 0.32f, 0.94f, 0.26f); way(0.36f, 0.95f, 0.5f, 0.6f, 0.64f, 0.95f) }
            "comel" -> { head(0.44f, 0.24f); way(0.42f, 0.42f, 0.3f, 0.68f, 0.64f, 0.7f, 0.5f, 0.95f, 0.64f, 0.95f); way(0.42f, 0.44f, 0.86f, 0.46f) }
            "adim" -> { head(0.52f, 0.12f); way(0.5f, 0.3f, 0.48f, 0.58f); way(0.24f, 0.5f, 0.5f, 0.32f, 0.72f, 0.48f, 0.84f, 0.38f); way(0.16f, 0.92f, 0.34f, 0.76f, 0.48f, 0.58f, 0.68f, 0.76f, 0.74f, 0.95f) }
            "uzan" -> { head(0.5f, 0.26f); way(0.5f, 0.42f, 0.5f, 0.66f); way(0.26f, 0.04f, 0.32f, 0.36f, 0.5f, 0.44f, 0.68f, 0.36f, 0.74f, 0.04f); way(0.4f, 0.97f, 0.5f, 0.66f, 0.6f, 0.97f) }
            "egil" -> { head(0.8f, 0.4f); way(0.66f, 0.36f, 0.34f, 0.42f, 0.36f, 0.95f); way(0.62f, 0.38f, 0.66f, 0.76f) }
            "tek" -> { head(0.5f, 0.12f); way(0.5f, 0.3f, 0.5f, 0.6f, 0.5f, 0.96f); way(0.08f, 0.38f, 0.5f, 0.32f, 0.92f, 0.38f); way(0.5f, 0.6f, 0.8f, 0.62f, 0.72f, 0.84f) }
            "omuz" -> { head(0.5f, 0.2f, 0.13f); way(0.04f, 0.48f, 0.18f, 0.7f, 0.28f, 0.4f, 0.72f, 0.4f, 0.82f, 0.7f, 0.96f, 0.48f); way(0.5f, 0.44f, 0.5f, 0.92f) }
            else -> {                                   // "dusun": the hand at the chin, and a thought
                head(0.42f, 0.36f, 0.2f)
                way(0.1f, 0.95f, 0.18f, 0.72f, 0.62f, 0.72f, 0.74f, 0.95f)
                way(0.74f, 0.9f, 0.68f, 0.62f, 0.54f, 0.6f)
                canvas.drawCircle(x(0.74f), y(0.24f), 0.045f * s, fill)
                canvas.drawCircle(x(0.88f), y(0.1f), 0.075f * s, fill)
            }
        }
    }
}

// ---- the two drawings that are picked on

/** A field of 118 dp by so many on which a part is picked by a touch. */
@SuppressLint("ViewConstructor")
private abstract class PickView(context: Context, private val high: Int) : View(context) {
    protected val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    protected val unit = context.resources.displayMetrics.density

    override fun onMeasure(widthSpec: Int, heightSpec: Int) = setMeasuredDimension(Ui.dp(context, 118), Ui.dp(context, high))

    /** A touch at so many dp. */
    protected abstract fun touched(x: Float, y: Float)

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (event.actionMasked == MotionEvent.ACTION_UP) touched(event.x / unit, event.y / unit)       // (a scroll takes the touch away before)
        return true
    }

    /** How far (x, y) is outside a box turned by `tilt` degrees about (cx, cy); 0 inside. */
    protected fun outside(x: Float, y: Float, box: RectF, tilt: Float, cx: Float, cy: Float): Float {
        val a = Math.toRadians(-tilt.toDouble())
        val u = cx + (x - cx) * cos(a).toFloat() - (y - cy) * sin(a).toFloat()
        val v = cy + (x - cx) * sin(a).toFloat() + (y - cy) * cos(a).toFloat()
        return maxOf(box.left - u, u - box.right, box.top - v, v - box.bottom, 0f)
    }

    protected fun plain(share: Float) = Ui.tint(if (Ui.dark(context)) Color.WHITE else Color.BLACK, share)
}

/** The hand picked, its palm to us and the fingers up; a finger that is closed is drawn shorter. A touch picks a finger, or the palm for the wrist. */
@SuppressLint("ViewConstructor")
private class HandFigure(context: Context, private val left: Boolean, private val onPick: (Digit?) -> Unit) : PickView(context, 132) {
    private var picked: Digit? = null
    private var closed: (Digit) -> Float = { 0f }

    init { contentDescription = "El: oynatılacak parmağı seçin" }

    fun show(picked: Digit?, closed: (Digit) -> Float) { this.picked = picked; this.closed = closed; invalidate() }

    override fun onDraw(canvas: Canvas) {
        canvas.scale(unit, unit)
        if (left) canvas.scale(-1f, 1f, 59f, 0f)
        paint.color = if (picked == null) Ui.accent else plain(0.16f)
        canvas.drawRoundRect(PALM, 17f, 17f, paint)
        for (f in FINGERS) {
            val shut = closed(f.digit)
            canvas.save()
            canvas.rotate(f.tilt, f.x, f.y)
            paint.color = if (picked == f.digit) Ui.accent else plain(0.26f)
            canvas.drawRoundRect(f.x - f.width / 2, f.y - f.length * (1 - 0.55f * shut), f.x + f.width / 2, f.y, f.width / 2, f.width / 2, paint)
            if (shut > 0.02f) { paint.color = Ui.warn; canvas.drawCircle(f.x, f.y - 8, 3f, paint) }
            canvas.restore()
        }
    }

    override fun touched(x: Float, y: Float) {
        val u = if (left) 118 - x else x
        val palm = outside(u, y, PALM, 0f, 0f, 0f)
        val near = FINGERS.map { f -> f to outside(u, y, RectF(f.x - f.width / 2, f.y - f.length, f.x + f.width / 2, f.y), f.tilt, f.x, f.y) }.minBy { it.second }
        if (minOf(palm, near.second) > 12) return
        onPick(if (near.second <= palm) near.first.digit else null)
    }
}

/** A standing figure facing us (the person's left is on the right) whose parts are picked by a touch; a dot marks the parts that are moved. */
@SuppressLint("ViewConstructor")
private class BodyFigure(context: Context, private val onPick: (BodyPart) -> Unit) : PickView(context, 206) {
    private class Shape(val part: BodyPart, val x: Float, val y: Float, w: Float, h: Float, val tilt: Float) {
        val box = RectF(x - w / 2, y - h / 2, x + w / 2, y + h / 2)
        val corner = if (part == BodyPart.TORSO) 13f else minOf(w, h) / 2
    }

    private var picked = BodyPart.RIGHT_ARM
    private var together = false
    private var moved = emptySet<BodyPart>()

    init { contentDescription = "Beden: oynatılacak bölümü seçin" }

    fun show(picked: BodyPart, together: Boolean, moved: Set<BodyPart>) { this.picked = picked; this.together = together; this.moved = moved; invalidate() }

    override fun onDraw(canvas: Canvas) {
        canvas.scale(unit, unit)
        paint.color = plain(0.16f)
        canvas.drawCircle(59f, 21f, 13.5f, paint)
        for (s in SHAPES) {
            val on = s.part == picked || (together && s.part.side != null && s.part.pairTitle == picked.pairTitle)
            canvas.save()
            canvas.rotate(s.tilt, s.x, s.y)
            paint.color = if (on) Ui.accent else plain(0.2f)
            canvas.drawRoundRect(s.box, s.corner, s.corner, paint)
            if (s.part == BodyPart.WHOLE) {             // he moves as a whole: an arrow both ways
                paint.color = if (on) Color.WHITE else Ui.secondary(context)
                paint.strokeWidth = 1.6f
                canvas.drawLine(s.x - 8, s.y, s.x + 8, s.y, paint)
                for (way in floatArrayOf(-1f, 1f)) for (up in floatArrayOf(-1f, 1f)) canvas.drawLine(s.x + way * 8, s.y, s.x + way * 5, s.y + up * 3, paint)
            }
            if (s.part in moved) {
                val x = if (s.part == BodyPart.WHOLE) s.box.right - 7.5f else s.x
                val y = if (s.part == BodyPart.WHOLE) s.y else s.box.top + 7.5f
                paint.color = Color.WHITE
                canvas.drawCircle(x, y, 4.3f, paint)
                paint.color = Ui.warn
                canvas.drawCircle(x, y, 3.3f, paint)
            }
            canvas.restore()
        }
    }

    override fun touched(x: Float, y: Float) {
        val near = SHAPES.map { it to outside(x, y, it.box, it.tilt, it.x, it.y) }.minBy { it.second }
        if (near.second <= 14) onPick(near.first.part)
    }

    private companion object {
        val SHAPES = listOf(
            Shape(BodyPart.WHOLE, 59f, 196f, 92f, 15f, 0f),
            Shape(BodyPart.RIGHT_LEG, 48f, 145f, 19f, 88f, 3f), Shape(BodyPart.LEFT_LEG, 70f, 145f, 19f, 88f, -3f),
            Shape(BodyPart.RIGHT_ARM, 26f, 72f, 15f, 58f, 12f), Shape(BodyPart.LEFT_ARM, 92f, 72f, 15f, 58f, -12f),
            Shape(BodyPart.RIGHT_HAND, 17f, 113f, 16f, 20f, 10f), Shape(BodyPart.LEFT_HAND, 101f, 113f, 16f, 20f, -10f),
            Shape(BodyPart.TORSO, 59f, 71f, 42f, 62f, 0f),
        )
    }
}
