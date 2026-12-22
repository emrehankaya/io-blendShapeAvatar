package com.emrehan.avatarproto.studio

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Typeface
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.LinearLayout
import android.widget.PopupMenu
import android.widget.ProgressBar
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import java.util.Locale

/** What the avatar costs right now, from the system's own figures for the process, and how it is drawn. */
class PerformanceCard(context: Context, private val performance: PerformanceModel, private val speech: SpeechModel) : Card(context, "Performans", Icon.Kind.GAUGE) {
    /** Measurements a second while the live camera follows a face, else null. */
    var liveRate: () -> Double? = { null }
    private val memory = MetricRow(context, "Bellek")
    private val memoryLine = Sparkline(context, Ui.accent)
    private val cpu = MetricRow(context, "İşlemci", "bir çekirdeğin")
    private val fps = MetricRow(context, "Kare hızı")
    private val fpsLine = Sparkline(context, Ui.good)
    private val step = MetricRow(context, "Kare başına işlemci")
    private val gpu = MetricRow(context, "İstekten GPU'nun bitirmesine")
    private val beside = LinearLayout(context).apply { orientation = VERTICAL }
    private val face = MetricRow(context, "Yüz ölçümü")
    private val clip = LinearLayout(context).apply { orientation = VERTICAL }
    private val clipHeading = heading("")
    private val timing = Ui.label(context, "", 14f).apply { fontFeatureSettings = "tnum" }

    init {
        line(heading("UYGULAMA VE ÇİZİCİ"), 12)
        line(memory, 7); line(memoryLine, 6); line(cpu, 7)
        divider()
        line(heading("ÇİZİM"))
        line(fps, 7); line(fpsLine, 6); line(step, 7); line(gpu, 7)
        beside.addView(View(context).apply { setBackgroundColor(Ui.line(context)) }, LayoutParams(MATCH_PARENT, Ui.dp(context, 1)))
        beside.addView(heading("YANINDA ÇALIŞANLAR"), LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 11) })
        beside.addView(face, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 7) })
        line(beside, 12)
        clip.addView(View(context).apply { setBackgroundColor(Ui.line(context)) }, LayoutParams(MATCH_PARENT, Ui.dp(context, 1)))
        clip.addView(clipHeading, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 11) })
        clip.addView(timing, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 7) })
        line(clip, 12)
        line(note("Android'in bu uygulama için tuttuğu değerler: bellek uygulamaya sayılan toplam (PSS, grafik belleği dahil), işlemci bir çekirdeğin yüzdesi. Saniyede bir güncellenir.", 11.5f), 12)
        show()
    }

    private fun heading(text: String) = Ui.label(context, text, 11.5f, Ui.secondary(context), bold = true).apply { maxLines = 1 }

    fun show() {
        memory.show(PerformanceModel.megabytes(performance.megabytes))
        memoryLine.values = performance.memoryHistory
        cpu.show("%.0f%%".format(Locale.US, performance.cpu))
        val drawn = performance.frames
        fps.show("%.0f kare/sn".format(Locale.US, drawn.fps), if (drawn.fps >= 30 || drawn.fps == 0.0) Ui.text(context) else Ui.warn)
        fpsLine.values = performance.fpsHistory
        step.show("%.1f ms".format(Locale.US, drawn.stepMs))
        gpu.show(if (drawn.gpuMs > 0) "%.1f ms".format(Locale.US, drawn.gpuMs) else "—")
        val rate = liveRate()
        beside.visibility = if (rate == null) View.GONE else View.VISIBLE
        if (rate != null) face.show("%.0f /sn".format(Locale.US, rate))
        val last = speech.lastTiming
        clip.visibility = if (last == null) View.GONE else View.VISIBLE
        val turkish = Locale("tr", "TR")
        clipHeading.text = "SON KONUŞMA KLİBİ (${speech.network.title.uppercase(turkish)}, ${SpeechModel.ENGINE.uppercase(turkish)})"
        timing.text = last ?: ""
    }
}

/** The speech: which network turns sound into the face's movement, and the clips to play. */
class SpeechCard(context: Context, private val speech: SpeechModel, openFile: () -> Unit) : Card(context, "Konuşma", Icon.Kind.SOUND) {
    private val words = note()
    private val rows = LinearLayout(context).apply { orientation = VERTICAL }
    private val timing = Ui.label(context, "", 11.5f, Ui.secondary(context))
    private val problem = note("", 13f, Ui.bad)
    private var shown = ""

    init {
        line(Segments(context, SpeechModel.Network.entries.map { it.title }, speech.network.ordinal) { speech.stop(); speech.network = SpeechModel.Network.entries[it] }, 12)
        line(words, 8)
        line(rows, 8)
        line(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(SmallButton(context, "Ses dosyası aç…", Icon.Kind.FOLDER) { openFile() })
            addView(View(context), LayoutParams(0, 1, 1f))
            addView(timing)
        })
        line(ToggleRow(context, "Parça parça gelsin (akış)", "Ses, bir ses servisinden gelir gibi onda bir saniyelik parçalarla verilir; avatar gerisi yoldayken konuşmaya başlar. Yeni ağla çalışır.", speech.streamed) { speech.streamed = it }, 4)
        line(problem, 6)
        show()
    }

    fun show() {
        words.text = "${speech.network.note} · ${SpeechModel.ENGINE_NOTE}"
        timing.text = speech.lastTiming ?: ""
        problem.text = speech.problem ?: ""
        problem.visibility = if (speech.problem == null) View.GONE else View.VISIBLE
        val state = "${speech.clips.map { it.id }} ${speech.playing?.id} ${speech.preparing?.id}"
        if (state == shown) return
        shown = state
        rows.removeAllViews()
        for (clip in speech.clips) rows.addView(row(clip), LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 2) })
    }

    private fun row(clip: SpeechModel.Clip) = LinearLayout(context).apply {
        val playing = speech.playing?.id == clip.id
        gravity = Gravity.CENTER_VERTICAL
        minimumHeight = Ui.dp(context, 42)
        setPadding(Ui.dp(context, 8), 0, Ui.dp(context, 8), 0)
        background = Ui.pressable(if (playing) Ui.tint(Ui.accent, 0.15f) else 0, Ui.dp(context, 9).toFloat(), Ui.dark(context))
        val mark = if (speech.preparing?.id == clip.id) ProgressBar(context) else View(context).apply {
            val tint = if (playing) Ui.warn else Ui.accent
            background = android.graphics.drawable.LayerDrawable(arrayOf(Ui.rounded(tint, Ui.dp(context, 11).toFloat()),
                Icon(if (playing) Icon.Kind.STOP else Icon.Kind.PLAY, android.graphics.Color.WHITE))).apply { val i = Ui.dp(context, 6.5f); setLayerInset(1, i, i, i, i) }
        }
        addView(mark, LayoutParams(Ui.dp(context, 22), Ui.dp(context, 22)))
        addView(Ui.label(context, clip.id, 14.5f).apply { maxLines = 1; ellipsize = android.text.TextUtils.TruncateAt.MIDDLE }, LayoutParams(0, WRAP_CONTENT, 1f).apply { marginStart = Ui.dp(context, 10) })
        addView(Ui.label(context, Ui.clock(clip.seconds), 12.5f, Ui.secondary(context)).apply { fontFeatureSettings = "tnum" })
        contentDescription = clip.id + if (playing) ", çalıyor" else ""
        setOnClickListener { if (playing) speech.stop() else speech.play(clip) }
    }
}

/** The weights the avatar is drawn with, the strongest first; below them, shapes to set by hand. */
class WeightsCard(context: Context, private val studio: StudioModel, private val names: Array<String>) : Card(context, "Blendshape'ler", Icon.Kind.TOOLS) {
    private val bars = Bars()
    private var open = false
    private val count = Ui.label(context, "", 12f, bold = true)
    private val arrow = View(context)
    private val hand = LinearLayout(context).apply { orientation = VERTICAL }
    private val list = LinearLayout(context).apply { orientation = VERTICAL }

    init {
        line(bars, 12)
        divider()
        line(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = Ui.dp(context, 40)
            isClickable = true
            background = Ui.pressable(0, Ui.dp(context, 8).toFloat(), Ui.dark(context))
            addView(View(context).apply { background = Icon(Icon.Kind.HAND, Ui.text(context)) }, LayoutParams(Ui.dp(context, 18), Ui.dp(context, 18)))
            addView(Ui.label(context, "Elle dene", 15f, bold = true), LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginStart = Ui.dp(context, 8) })
            addView(count.apply {
                setPadding(Ui.dp(context, 7), Ui.dp(context, 2), Ui.dp(context, 7), Ui.dp(context, 2))
                background = Ui.rounded(Ui.tint(Ui.warn, 0.25f), Ui.dp(context, 9).toFloat())
            }, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginStart = Ui.dp(context, 8) })
            addView(View(context), LayoutParams(0, 1, 1f))
            addView(arrow, LayoutParams(Ui.dp(context, 14), Ui.dp(context, 14)))
            setOnClickListener { open = !open; show() }
        }, 4)
        hand.addView(note("Bir blendshape seçip değer verin: avatar onu konuşmanın, canlı yüzün ve göz kırpmanın yerine bu değerle çizer."))
        val add: SmallButton = SmallButton(context, "Blendshape ekle", Icon.Kind.PLUS) {}
        add.setOnClickListener { choose(add) }
        hand.addView(add, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
        hand.addView(list, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
        line(hand, 4)
        show()
    }

    override fun tick() = bars.invalidate()

    /** One submenu a part of the face: all the shapes in one list would run off the screen. */
    private fun choose(anchor: View) {
        val menu = PopupMenu(context, anchor)
        for ((title, prefix) in ShapeGuide.groups) {
            val group = menu.menu.addSubMenu(title)
            for ((k, name) in names.withIndex()) if (name.startsWith(prefix)) group.add(0, k + 1, k, name).isEnabled = k !in studio.manual.order
        }
        menu.setOnMenuItemClickListener { item ->
            if (item.itemId > 0) { studio.manual = studio.manual.with(item.itemId - 1, 1f); show() }
            true
        }
        menu.show()
    }

    private fun show() {
        val manual = studio.manual
        count.text = "${manual.order.size}"
        count.visibility = if (manual.order.isEmpty()) View.GONE else View.VISIBLE
        arrow.background = Icon(if (open) Icon.Kind.UP else Icon.Kind.DOWN, Ui.secondary(context))
        hand.visibility = if (open) View.VISIBLE else View.GONE
        list.removeAllViews()
        if (manual.order.isEmpty()) return list.addView(note("Henüz blendshape eklenmedi.", color = Ui.faint(context)))
        for (k in manual.order) list.addView(row(k), LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { bottomMargin = Ui.dp(context, 8) })
        list.addView(ToggleRow(context, "Yalnız bunlar çizilsin", "Açık: öteki bütün ağırlıklar 0; konuşma, canlı yüz ve göz kırpma durur, şekil tek başına görünür. Kapalı: seçilenler, gelen ağırlıkların yerine geçer; geri kalan yüz oynamaya devam eder.",
            manual.only) { studio.manual = studio.manual.only(it) })
        list.addView(ButtonRow(context, SmallButton(context, "Hepsi 0") { studio.manual = studio.manual.all(0f); show() },
            SmallButton(context, "Hepsi 1") { studio.manual = studio.manual.all(1f); show() },
            SmallButton(context, "Temizle", ink = Ui.bad) { studio.manual = ManualShapes(); show() }), LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 6) })
    }

    private fun row(k: Int) = LinearLayout(context).apply {
        orientation = VERTICAL
        val pad = Ui.dp(context, 10)
        setPadding(pad, Ui.dp(context, 4), pad, pad)
        background = Ui.rounded(Ui.tint(Ui.text(context), 0.05f), Ui.dp(context, 10).toFloat())
        addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(Ui.label(context, names[k], 13f).apply { typeface = Typeface.MONOSPACE; maxLines = 1 }, LayoutParams(0, WRAP_CONTENT, 1f))
            addView(Ui.iconButton(context, Icon.Kind.CLOSE, 0, Ui.secondary(context), 36, "Kaldır").apply { setOnClickListener { studio.manual = studio.manual.without(k); show() } },
                LayoutParams(Ui.dp(context, 36), Ui.dp(context, 36)))
        })
        addView(SliderRow(context, "Değer", 0.0, 1.0, (studio.manual.values[k] ?: 0f).toDouble(), { "%.2f".format(Locale.US, it) }) { studio.manual = studio.manual.with(k, it.toFloat()) })
        val word = ShapeGuide.word(names[k])
        if (word.isNotEmpty()) addView(note(word, 12f))
    }

    /** The nine strongest shapes, each with a bar and its value; the ones set by hand in another colour. */
    private inner class Bars : View(context) {
        private val words = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Typeface.MONOSPACE; textSize = Ui.dp(context, 12.5f).toFloat() }
        private val figures = Paint(Paint.ANTI_ALIAS_FLAG).apply { textSize = Ui.dp(context, 12f).toFloat(); textAlign = Paint.Align.RIGHT; fontFeatureSettings = "tnum" }
        private val back = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.tint(Ui.text(context), 0.1f) }
        private val fill = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.accent }
        private val rowHeight = Ui.dp(context, 20).toFloat()

        override fun onMeasure(widthSpec: Int, heightSpec: Int) = setMeasuredDimension(MeasureSpec.getSize(widthSpec), (rowHeight * 9).toInt())

        override fun onDraw(canvas: Canvas) {
            val w = studio.inputs.lastWeights
            val top = w.indices.filter { it < names.size }.sortedByDescending { w[it] }.take(9)
            val from = Ui.dp(context, 156).toFloat()
            val to = width - Ui.dp(context, 42).toFloat()
            val r = Ui.dp(context, 3).toFloat()
            for ((i, k) in top.withIndex()) {
                val middle = (i + 0.5f) * rowHeight
                words.color = if (k in studio.manual.order) Ui.warn else Ui.text(context)
                canvas.drawText(names[k], 0f, middle - (words.ascent() + words.descent()) / 2, words)
                canvas.drawRoundRect(from, middle - r, to, middle + r, r, r, back)
                val share = w[k].coerceIn(0f, 1f)
                if (share > 0.005f) canvas.drawRoundRect(from, middle - r, from + maxOf((to - from) * share, 2 * r), middle + r, r, r, fill)
                figures.color = Ui.secondary(context)
                canvas.drawText("%.2f".format(Locale.US, w[k]), width.toFloat(), middle - (figures.ascent() + figures.descent()) / 2, figures)
            }
        }
    }
}
