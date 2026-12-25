package com.emrehan.avatarproto.studio

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.LinearLayout
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui

private fun percent(value: Double) = "${Math.round(value * 100)}%"

/**
 * The feeling on the avatar's face and its idle life (the shared controller's mood layer): five faces to pick from, how
 * strongly the feeling shows, the waiting as it plays, and a switch to see the avatar without any of it. The Mac and
 * iPhone apps' MoodCard.swift.
 */
class MoodCard(context: Context, private val studio: StudioModel) : Card(context, "Duygu", Icon.Kind.MASKS) {
    private val mood get() = studio.feeling.mood
    private val alive get() = studio.feeling.alive
    private val tiles = LinearLayout(context)
    private val dot = View(context)
    private val name = Ui.label(context, "", 15f, bold = true)
    private val words = note()
    private val sliders: List<SliderRow>
    private val idle = IdleSection(context, studio.inputs)
    private val life: ToggleRow

    init {
        line(tiles, 12)
        line(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(dot, LayoutParams(Ui.dp(context, 8), Ui.dp(context, 8)))
            addView(name, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginStart = Ui.dp(context, 7) })
        }, 12)
        line(words, 5)
        sliders = listOf(
            line(SliderRow(context, "Şiddet", 0.0, 1.0, studio.feeling.intensity, ::percent,
                "İfadenin ne kadar güçlü olacağı. Canlılık (nefes, bakışlar) her şiddette sürer.") { studio.feeling = studio.feeling.copy(intensity = it) }, 6),
            line(SliderRow(context, "Geçiş süresi", 0.25, 3.0, studio.feeling.pace, { "%.2f×".format(java.util.Locale.US, it) },
                "Bir duygudan ötekine geçişin ne kadar sürdüğü. 1×: şaşkınlıkta kaşlar 0,7 sn, üzüntüde ağız 3 sn; 2×: iki katı. Bir sonraki değişimde geçerli olur. Avatarın üstündeki şeritten seçilen duygu bu sürenin yarısında gelir.") { studio.feeling = studio.feeling.copy(pace = it) }, 0),
            line(SliderRow(context, "Gürültü", 0.0, 2.0, studio.feeling.noise, ::percent,
                "Geçişin ne kadar düzensiz olduğu: yüzün her bölümü ve her şekil kendi gecikmesi ve hızıyla gelir, yolda duraksar ve dalgalanır, bir yan biraz geride kalır; vardıktan sonra ifade de daha çok kıpırdar. %0: pürüzsüz ve sıralı.") {
                studio.feeling = studio.feeling.copy(noise = it) }, 0),
        )
        line(idle, 6)
        life = line(ToggleRow(context, "Bekleme ve duygu", "Kapalı: yüz yalnız konuşma ve göz kırpmayla oynar, baş durur (önceki davranış). Açık: seçilen duygu ve bekleme eklenir: bakışlar, doğal göz kırpma, yüzün küçük anları ve baş hareketi. Konuşurken bakış size döner, baş konuşmanın hareketine geçer; çene ve dudakları konuşma yönetir.",
            alive) { studio.feeling = studio.feeling.copy(alive = it) }, 8)
        show()
    }

    /** The feeling as it is now, wherever it was set. */
    fun show() {
        tiles.removeAllViews()
        for ((i, m) in Mood.entries.withIndex()) {
            tiles.addView(MoodTile(context, m, alive && m == mood).apply {
                setOnClickListener { studio.feeling = studio.feeling.copy(mood = m, alive = true, quick = false) }
            }, LayoutParams(0, WRAP_CONTENT, 1f).apply { if (i > 0) marginStart = Ui.dp(context, 6) })
        }
        dot.background = Ui.rounded(if (alive) mood.tint else Ui.faint(context), Ui.dp(context, 4).toFloat())
        name.text = if (alive) "${mood.title} · ${mood.turkish}" else "Kapalı"
        words.text = if (alive) mood.note else "Yalnız konuşma ve göz kırpma; yüz konuşmadığında hareketsiz durur."
        sliders.forEachIndexed { i, row -> row.isEnabled = alive && (i > 0 || mood != Mood.NEUTRAL) }
        sliders[0].value = studio.feeling.intensity
        life.isOn = alive
        if (idle.mood != mood) idle.mood = mood
        idle.visibility = if (alive) View.VISIBLE else View.GONE
    }

    private var ticks = 0
    override fun tick() {
        if (alive && ticks++ % 2 == 0) idle.tick()
    }

    /** One feeling to pick: a small drawn face in the feeling's colour and its name. */
    private class MoodTile(context: Context, mood: Mood, chosen: Boolean) : LinearLayout(context) {
        init {
            orientation = VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            setPadding(0, Ui.dp(context, 9), 0, Ui.dp(context, 9))
            val r = Ui.dp(context, 10).toFloat()
            background = Ui.rounded(if (chosen) Ui.tint(mood.tint, 0.22f) else 0, r, if (chosen) mood.tint else Ui.line(context), Ui.dp(context, if (chosen) 1.5f else 1f))
            foreground = Ui.pressable(0, r, Ui.dark(context))
            isClickable = true
            isSelected = chosen
            contentDescription = "${mood.title} (${mood.turkish})"
            addView(MoodFace(context, mood), LayoutParams(Ui.dp(context, 32), Ui.dp(context, 32)))
            addView(Ui.label(context, mood.title, 11.5f, bold = chosen).apply { maxLines = 1 }, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 6) })
        }
    }
}

/** A face drawn in a few strokes: brows, eyes and mouth as the feeling sets them. */
class MoodFace(context: Context, private val mood: Mood) : View(context) {
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val ink = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.argb(184, 0, 0, 0) }
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = ink.color; style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND; strokeJoin = Paint.Join.ROUND
    }

    override fun onDraw(canvas: Canvas) {
        val s = minOf(width, height).toFloat()
        val ox = (width - s) / 2
        val oy = (height - s) / 2
        fun x(u: Float) = ox + u * s
        fun y(v: Float) = oy + v * s
        fill.shader = LinearGradient(0f, oy, 0f, oy + s, Ui.tint(mood.tint, 0.95f), Ui.tint(mood.tint, 0.7f), Shader.TileMode.CLAMP)
        canvas.drawCircle(x(0.5f), y(0.5f), 0.48f * s, fill)
        stroke.strokeWidth = maxOf(s * 0.075f, 1.2f)
        // Brows: the heights of the inner and the outer end.
        val brows = when (mood) {
            Mood.NEUTRAL -> null
            Mood.HAPPY -> 0.25f to 0.23f
            Mood.SAD -> 0.20f to 0.30f
            Mood.ANGRY -> 0.32f to 0.22f
            Mood.SURPRISED -> 0.15f to 0.17f
        }
        for (side in floatArrayOf(-1f, 1f)) {
            if (brows != null) canvas.drawLine(x(0.5f + side * 0.09f), y(brows.first), x(0.5f + side * 0.29f), y(brows.second), stroke)
            val cx = x(0.5f + side * 0.18f)
            val cy = y(0.42f)
            when (mood) {
                Mood.HAPPY -> canvas.drawPath(Path().apply { moveTo(cx - 0.07f * s, cy + 0.02f * s); quadTo(cx, cy - 0.07f * s, cx + 0.07f * s, cy + 0.02f * s) }, stroke)
                Mood.SURPRISED -> canvas.drawOval(RectF(cx - 0.06f * s, cy - 0.07f * s, cx + 0.06f * s, cy + 0.07f * s), ink)
                else -> canvas.drawCircle(cx, cy, 0.045f * s, ink)
            }
        }
        if (mood == Mood.SURPRISED) return canvas.drawOval(RectF(x(0.42f), y(0.62f), x(0.58f), y(0.81f)), ink)
        val (wide, bend, at) = when (mood) {
            Mood.HAPPY -> Triple(0.22f, 0.14f, 0.66f)
            Mood.SAD -> Triple(0.18f, -0.10f, 0.76f)
            Mood.ANGRY -> Triple(0.16f, -0.03f, 0.73f)
            else -> Triple(0.17f, 0f, 0.70f)
        }
        canvas.drawPath(Path().apply { moveTo(x(0.5f - wide), y(at)); quadTo(x(0.5f), y(at + 2 * bend), x(0.5f + wide), y(at)) }, stroke)
    }
}

/** The waiting as it plays: where the two-minute round is, what the avatar does now, and the round's plan on a strip. */
private class IdleSection(context: Context, private val inputs: FaceInputs) : LinearLayout(context) {
    var mood = Mood.NEUTRAL
        set(value) { field = value; glass.background = Icon(Icon.Kind.HOURGLASS, value.tint); strip.tint = value.tint; tick() }
    private val glass = View(context)
    private val round = Ui.label(context, "", 12.5f, Ui.secondary(context))
    private val clock = Ui.label(context, "", 12.5f).apply { fontFeatureSettings = "tnum" }
    private val now = Ui.label(context, "", 12.5f, Ui.secondary(context)).apply { minLines = 1; maxLines = 2; setLineSpacing(0f, 1.15f) }
    private val strip = IdleStrip(context)

    init {
        orientation = VERTICAL
        val pad = Ui.dp(context, 11)
        setPadding(pad, pad, pad, pad)
        background = Ui.rounded(Ui.tint(Ui.text(context), 0.04f), Ui.dp(context, 11).toFloat(), Ui.line(context), Ui.dp(context, 1))
        addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(glass, LayoutParams(Ui.dp(context, 14), Ui.dp(context, 14)))
            addView(TipLabel(context, "Bekleme", "Avatar sizi bekleyen biri gibi davranır: çoğu zaman size bakar; ara sıra yana, uzağa, aşağı ya da yukarı bakar. Önce gözler gider, baş arkasından gelir. Düzensiz aralıklarla göz kırpar; arada gülümser, kaşlarını kaldırır, dudaklarını bastırır ya da ıslatır, iç çeker, yutkunur. Baş hafifçe salınır, nefesle oynar, yarım dakikada bir duruşunu değiştirir. Her tur 2 dakikadır ve her tur başkadır."),
                LayoutParams(0, WRAP_CONTENT, 1f).apply { marginStart = Ui.dp(context, 6) })
            addView(round)
            addView(clock, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginStart = Ui.dp(context, 8) })
        })
        addView(now, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        addView(strip, LayoutParams(MATCH_PARENT, Ui.dp(context, 62)).apply { topMargin = Ui.dp(context, 8) })
        // What the strip's colours mean.
        val items = listOf("Yana" to IdleKind.GLANCE, "Uzağa" to IdleKind.AWAY, "Aşağı" to IdleKind.DOWN, "Yukarı" to IdleKind.UP, "Gülümseme" to IdleKind.SMILE,
            "Kaş/göz" to IdleKind.BROWS, "Dudak" to IdleKind.PRESS, "İç çekme" to IdleKind.SIGH, "Duruş" to IdleKind.POSTURE)
        for (row in items.chunked(5)) addView(LinearLayout(context).apply {
            for (k in 0 until 5) {
                val item = row.getOrNull(k)
                addView(LinearLayout(context).apply {
                    gravity = Gravity.CENTER_VERTICAL
                    if (item != null) {
                        addView(View(context).apply { background = Ui.rounded(item.second.color, Ui.dp(context, 2).toFloat()) }, LayoutParams(Ui.dp(context, 9), Ui.dp(context, 6)))
                        addView(Ui.label(context, item.first, 10f, Ui.secondary(context)).apply { maxLines = 1 }, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginStart = Ui.dp(context, 4) })
                    }
                }, LayoutParams(0, WRAP_CONTENT, if (k == 4) 1.25f else 1f))
            }
        }, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 6) })
    }

    fun tick() {
        val at = inputs.idleClock
        val beats = inputs.idlePlan?.takeIf { it.mood == mood.ordinal }?.beats ?: emptyList()
        round.text = at?.let { "Tur ${it.round + 1}" } ?: ""
        clock.text = at?.let { "${Ui.clock(it.seconds)} / 2:00" } ?: ""
        now.text = if (inputs.talking) "Konuşuyor: bakış size döndü, baş konuşmanın hareketinde." else doing(beats, (at?.seconds ?: 0.0).toFloat())
        strip.show(beats, at?.seconds?.toFloat())
    }

    /** What the round has the avatar do at `at`: where it looks, and the face's moments under way. */
    private fun doing(beats: List<IdleBeat>, at: Float): String {
        val under = beats.filter { it.start <= at && at < it.start + it.length }.mapNotNull { IdleKind.of(it.kind) }
        return (listOf(under.firstOrNull { it.lane == 0 }?.doing(mood) ?: "Size bakıyor") + under.filter { it.lane != 0 }.map { it.doing(mood) }).joinToString(" · ")
    }
}

/** The round on three lanes (looks, face, head) over two minutes, the half minutes marked, and the moment shown. */
private class IdleStrip(context: Context) : View(context) {
    var tint = Color.GRAY
        set(value) { field = value; invalidate() }
    private var beats = emptyList<IdleBeat>()
    private var seconds: Float? = null
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val words = Paint(Paint.ANTI_ALIAS_FLAG).apply { textSize = Ui.dp(context, 9.5f).toFloat(); color = Ui.secondary(context); typeface = Typeface.SANS_SERIF }
    private val box = RectF()

    fun show(beats: List<IdleBeat>, seconds: Float?) {
        this.beats = beats
        this.seconds = seconds
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        fun d(v: Float) = Ui.dp(context, v).toFloat()
        val label = d(38f)
        val wide = width - label
        val lane = (height - d(12f)) / 3
        fun x(t: Float) = label + t / 120f * wide
        words.textAlign = Paint.Align.LEFT
        for ((k, name) in listOf("Bakış", "Yüz", "Baş").withIndex()) {
            canvas.drawText(name, 0f, k * lane + lane / 2 - (words.ascent() + words.descent()) / 2, words)
            paint.color = Ui.tint(Ui.text(context), 0.06f)
            box.set(label, k * lane + d(1.5f), width.toFloat(), (k + 1) * lane - d(1.5f))
            canvas.drawRoundRect(box, d(3f), d(3f), paint)
        }
        words.textAlign = Paint.Align.CENTER
        for ((k, mark) in listOf("0:30", "1:00", "1:30").withIndex()) {
            val at = x((k + 1) * 30f)
            paint.color = Ui.tint(Ui.secondary(context), 0.3f)
            canvas.drawRect(at, 0f, at + d(1f), 3 * lane, paint)
            canvas.drawText(mark, at, height - words.descent(), words)
        }
        for (beat in beats) {
            val kind = IdleKind.of(beat.kind) ?: continue
            if (kind.color == 0) continue
            paint.color = Ui.tint(kind.color, 0.9f)
            box.set(x(beat.start), kind.lane * lane + d(3.5f), x(beat.start) + maxOf(beat.length / 120f * wide, d(2.5f)), (kind.lane + 1) * lane - d(3.5f))
            canvas.drawRoundRect(box, d(2f), d(2f), paint)
        }
        seconds?.let {
            paint.color = tint
            canvas.drawRect(x(it) - d(1f), 0f, x(it) + d(1f), 3 * lane, paint)
            canvas.drawCircle(x(it), d(2f), d(3.5f), paint)
        }
    }
}

/** How the head moves while the avatar talks: four styles from calm to super excited, how much of it, and a switch for a still head. */
class HeadMotionCard(context: Context, private val studio: StudioModel) : Card(context, "Konuşurken baş", Icon.Kind.HEAD) {
    private var chosen = studio.headStyle ?: HeadStyle.HAPPY
    private val tiles = LinearLayout(context)
    private val dot = View(context)
    private val name = Ui.label(context, "", 15f, bold = true)
    private val words = note()
    private val amount: SliderRow
    private val switch: ToggleRow

    init {
        line(tiles, 12)
        line(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(dot, LayoutParams(Ui.dp(context, 8), Ui.dp(context, 8)))
            addView(name, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginStart = Ui.dp(context, 7) })
        }, 12)
        line(words, 5)
        line(note("Ses dosyasıyla konuşurken bu tarzda; susunca baş Duygu kartındaki bekleme hareketine döner.", 11.5f, Ui.faint(context)), 5)
        amount = line(SliderRow(context, "Hareket", 0.25, 1.5, studio.inputs.headMotionAmount.toDouble(), ::percent,
            "Seçilen tarzın ne kadarı oynasın: %100 tarzın kendisi.") { studio.inputs.headMotionAmount = it.toFloat() }, 6)
        switch = line(ToggleRow(context, "Konuşurken başını oynatsın", "Kapalı: baş konuşurken bu tarzda oynamaz (bekleme hareketi açıksa o sürer).", studio.headStyle != null) {
            studio.headStyle = if (it) chosen else null
            show()
        }, 2)
        show()
    }

    private fun show() {
        val style = studio.headStyle
        tiles.removeAllViews()
        for ((i, s) in HeadStyle.entries.withIndex()) {
            tiles.addView(StyleTile(context, s, s == style).apply { setOnClickListener { chosen = s; studio.headStyle = s; show() } },
                LayoutParams(0, MATCH_PARENT, 1f).apply { if (i > 0) marginStart = Ui.dp(context, 6) })
        }
        dot.background = Ui.rounded(style?.tint ?: Ui.faint(context), Ui.dp(context, 4).toFloat())
        name.text = style?.let { "${it.title} · ${it.turkish}" } ?: "Kapalı"
        words.text = style?.note ?: "Baş konuşurken de sabit kalır; yalnız elle verilen açılar ve canlı kamera oynatır."
        amount.isEnabled = style != null
        switch.isOn = style != null
    }

    /** One style to pick: its symbol, how lively it is (one to four bars) and its name. */
    private class StyleTile(context: Context, style: HeadStyle, picked: Boolean) : LinearLayout(context) {
        init {
            orientation = VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            setPadding(Ui.dp(context, 2), Ui.dp(context, 10), Ui.dp(context, 2), Ui.dp(context, 9))
            val r = Ui.dp(context, 10).toFloat()
            background = Ui.rounded(if (picked) Ui.tint(style.tint, 0.2f) else 0, r, if (picked) style.tint else Ui.line(context), Ui.dp(context, if (picked) 1.5f else 1f))
            foreground = Ui.pressable(0, r, Ui.dark(context))
            isClickable = true
            isSelected = picked
            contentDescription = "${style.title} (${style.turkish})"
            addView(View(context).apply { background = Icon(style.icon, if (picked) style.tint else Ui.secondary(context)) }, LayoutParams(Ui.dp(context, 20), Ui.dp(context, 20)))
            addView(LinearLayout(context).apply {
                gravity = Gravity.BOTTOM
                for (k in 1..4) addView(View(context).apply {
                    background = Ui.rounded(if (k <= style.level) Ui.tint(style.tint, if (picked) 1f else 0.55f) else Ui.tint(Ui.secondary(context), 0.2f), Ui.dp(context, 1).toFloat())
                }, LayoutParams(Ui.dp(context, 5), Ui.dp(context, 3 + 2 * k)).apply { if (k > 1) marginStart = Ui.dp(context, 2) })
            }, LayoutParams(WRAP_CONTENT, Ui.dp(context, 11)).apply { topMargin = Ui.dp(context, 6) })
            addView(Ui.label(context, style.title, 11.5f, bold = picked).apply { maxLines = 1 }, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 6) })
        }
    }
}
