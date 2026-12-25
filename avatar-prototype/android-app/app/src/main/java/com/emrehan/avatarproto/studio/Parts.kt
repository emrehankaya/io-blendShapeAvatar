package com.emrehan.avatarproto.studio

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Path
import android.graphics.Rect
import android.graphics.drawable.ClipDrawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.LayerDrawable
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.LinearLayout
import android.widget.PopupWindow
import android.widget.SeekBar
import android.widget.Switch
import android.widget.TextView
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import kotlin.math.roundToInt

// The pieces the cards are made of, as in the Mac and iPhone apps (StudioParts.swift). What a control does is in its tip,
// which a touch on the control's name (marked with an "i") brings up.

/** A titled block of the panel. Cards that show something moving override tick(), called ten times a second while they are on screen. */
open class Card(context: Context, title: String, icon: Icon.Kind) : LinearLayout(context) {
    init {
        orientation = VERTICAL
        val pad = Ui.dp(context, 14)
        setPadding(pad, pad, pad, pad)
        background = Ui.rounded(Ui.card(context), Ui.dp(context, 14).toFloat(), Ui.line(context), Ui.dp(context, 1))
        addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(View(context).apply { background = Icon(icon, Ui.text(context)) }, LayoutParams(Ui.dp(context, 18), Ui.dp(context, 18)))
            addView(Ui.label(context, title, 17f, bold = true), LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginStart = Ui.dp(context, 8) })
        })
    }

    open fun tick() {}

    /** Whether any of the card can be seen right now. */
    fun onScreen() = isShown && getGlobalVisibleRect(Rect())

    /** One more line of the card. */
    protected fun <T : View> line(view: T, gap: Int = 10): T {
        addView(view, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, gap) })
        return view
    }

    protected fun note(text: String = "", size: Float = 12.5f, color: Int = Ui.secondary(context)) =
        Ui.label(context, text, size, color).apply { setLineSpacing(0f, 1.18f) }

    protected fun divider(gap: Int = 12) = addView(View(context).apply { setBackgroundColor(Ui.line(context)) },
        LayoutParams(MATCH_PARENT, Ui.dp(context, 1)).apply { topMargin = Ui.dp(context, gap); bottomMargin = Ui.dp(context, 2) })
}

/** A control's name; with a tip, a small "i" beside it, and a touch brings the tip up. */
class TipLabel(context: Context, text: String, private val tip: String = "", size: Float = 14.5f) : LinearLayout(context) {
    init {
        gravity = Gravity.CENTER_VERTICAL
        addView(Ui.label(context, text, size).apply { maxLines = 1; ellipsize = android.text.TextUtils.TruncateAt.END }, LayoutParams(WRAP_CONTENT, WRAP_CONTENT, 0f))
        if (tip.isNotEmpty()) {
            addView(View(context).apply { background = Icon(Icon.Kind.INFO, Ui.faint(context)) },
                LayoutParams(Ui.dp(context, 12), Ui.dp(context, 12)).apply { marginStart = Ui.dp(context, 5) })
            minimumHeight = Ui.dp(context, 36)
            isClickable = true
            contentDescription = "$text. $tip"
            setOnClickListener { show(this, tip) }
        }
    }

    companion object {
        /** `tip` in a small window beside `anchor`; a touch anywhere takes it away. */
        fun show(anchor: View, tip: String) {
            val context = anchor.context
            val pad = Ui.dp(context, 14)
            val text = Ui.label(context, tip, 14f).apply {
                setLineSpacing(0f, 1.2f)
                setPadding(pad, pad, pad, pad)
                background = Ui.rounded(if (Ui.dark(context)) Color.rgb(44, 44, 46) else Color.WHITE, Ui.dp(context, 14).toFloat(), Ui.line(context), Ui.dp(context, 1))
            }
            val wide = Ui.dp(context, 290)
            text.measure(MeasureSpec.makeMeasureSpec(wide, MeasureSpec.EXACTLY), MeasureSpec.UNSPECIFIED)
            val window = PopupWindow(text, wide, text.measuredHeight, true)
            window.elevation = Ui.dp(context, 10).toFloat()
            text.setOnClickListener { window.dismiss() }
            // Under the name; over it where there is no room under it.
            val at = IntArray(2)
            anchor.getLocationInWindow(at)
            val under = at[1] + anchor.height
            val fits = under + text.measuredHeight <= anchor.rootView.height - Ui.dp(context, 40)
            window.isClippingEnabled = false
            window.showAtLocation(anchor, Gravity.NO_GRAVITY, minOf(at[0], anchor.rootView.width - wide - Ui.dp(context, 8)), if (fits) under else at[1] - text.measuredHeight)
        }
    }
}

/** One slider of a card: its name at a fixed width, the slider taking what is left, the value at a fixed width on the right. */
class SliderRow(
    context: Context,
    label: String,
    private val from: Double,
    private var to: Double,
    value: Double,
    private val shown: (Double) -> String,
    tip: String = "",
    private val onSlide: (Double) -> Unit,
) : LinearLayout(context) {
    private val number = Ui.label(context, "", 13.5f, Ui.secondary(context)).apply {
        gravity = Gravity.END or Gravity.CENTER_VERTICAL
        maxLines = 1
        fontFeatureSettings = "tnum"
    }
    private val bar = SeekBar(context)
    private var current = value
    var value: Double
        get() = current
        set(v) {                        // from outside: shown, not reported
            current = v.coerceIn(from, to)
            bar.progress = ((current - from) / (to - from) * STEPS).roundToInt()
            number.text = shown(current)
        }

    init {
        gravity = Gravity.CENTER_VERTICAL
        minimumHeight = Ui.dp(context, 36)
        bar.max = STEPS
        bar.splitTrack = false
        bar.contentDescription = label
        bar.setPadding(Ui.dp(context, 12), Ui.dp(context, 8), Ui.dp(context, 12), Ui.dp(context, 8))
        bar.background = null
        tint(Ui.accent)
        this.value = value
        bar.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(bar: SeekBar, progress: Int, fromUser: Boolean) {
                if (!fromUser) return
                current = from + (to - from) * progress / STEPS
                number.text = shown(current)
                onSlide(current)
            }
            override fun onStartTrackingTouch(bar: SeekBar) { parent?.requestDisallowInterceptTouchEvent(true) }
            override fun onStopTrackingTouch(bar: SeekBar) {}
        })
        addView(TipLabel(context, label, tip), LayoutParams(Ui.dp(context, 112), WRAP_CONTENT))
        addView(bar, LayoutParams(0, WRAP_CONTENT, 1f))
        addView(number, LayoutParams(Ui.dp(context, 60), WRAP_CONTENT))
    }

    /** Another end of the range; the value stays, within it. */
    fun upTo(most: Double) {
        if (most == to) return
        to = most
        value = current
    }

    /** The colour of the slider's filled part. */
    fun tint(color: Int) {
        val r = Ui.dp(context, 2).toFloat()
        val high = Ui.dp(context, 4)
        bar.progressDrawable = LayerDrawable(arrayOf(Ui.rounded(Ui.tint(Ui.text(context), 0.14f), r),
            ClipDrawable(Ui.rounded(color, r), Gravity.START, ClipDrawable.HORIZONTAL))).apply {
            setId(0, android.R.id.background)
            setId(1, android.R.id.progress)
            for (k in 0..1) { setLayerHeight(k, high); setLayerGravity(k, Gravity.CENTER_VERTICAL or Gravity.FILL_HORIZONTAL) }
            level = bar.progress * 10000 / STEPS
        }
        bar.thumb = GradientDrawable().apply {
            shape = GradientDrawable.OVAL
            setColor(Color.WHITE)
            setStroke(Ui.dp(context, 1), Color.argb(40, 0, 0, 0))
            setSize(Ui.dp(context, 20), Ui.dp(context, 20))
        }
        bar.thumbOffset = Ui.dp(context, 10)
        bar.setPadding(Ui.dp(context, 12), Ui.dp(context, 8), Ui.dp(context, 12), Ui.dp(context, 8))
        // (a new drawable starts empty: set the level again)
        val at = bar.progress
        bar.progress = if (at == 0) 1 else 0
        bar.progress = at
    }

    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        bar.isEnabled = enabled
        bar.alpha = if (enabled) 1f else 0.4f
        number.alpha = if (enabled) 1f else 0.4f
    }

    private companion object { const val STEPS = 1000 }
}

/** A switch with its name before it. */
class ToggleRow(context: Context, label: String, tip: String = "", on: Boolean, private val onSwitch: (Boolean) -> Unit) : LinearLayout(context) {
    private val switch = Switch(context)
    private var quiet = false
    var isOn: Boolean
        get() = switch.isChecked
        set(value) {                    // from outside: shown, not reported
            quiet = true
            switch.isChecked = value
            quiet = false
        }

    init {
        gravity = Gravity.CENTER_VERTICAL
        minimumHeight = Ui.dp(context, 40)
        addView(TipLabel(context, label, tip), LayoutParams(0, WRAP_CONTENT, 1f))
        // Drawn here: the system's own track is pale however it is tinted.
        val high = Ui.dp(context, 28)
        fun track(color: Int) = Ui.rounded(color, high / 2f).apply { setSize(Ui.dp(context, 48), high) }
        switch.trackDrawable = android.graphics.drawable.StateListDrawable().apply {
            addState(intArrayOf(android.R.attr.state_checked), track(Ui.accent))
            addState(intArrayOf(), track(Ui.tint(Ui.text(context), 0.2f)))
        }
        switch.thumbDrawable = android.graphics.drawable.InsetDrawable(GradientDrawable().apply {
            shape = GradientDrawable.OVAL
            setColor(Color.WHITE)
            setSize(Ui.dp(context, 22), Ui.dp(context, 22))
        }, Ui.dp(context, 3))
        switch.switchMinWidth = Ui.dp(context, 48)
        switch.background = null
        switch.contentDescription = label
        isOn = on
        switch.setOnCheckedChangeListener { _, checked -> if (!quiet) onSwitch(checked) }
        addView(switch)
    }

    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        switch.isEnabled = enabled
        alpha = if (enabled) 1f else 0.4f
    }
}

/** One of a few to choose, side by side. */
class Segments(context: Context, private val items: List<String>, private var chosen: Int, private val onPick: (Int) -> Unit) : LinearLayout(context) {
    init {
        val pad = Ui.dp(context, 3)
        setPadding(pad, pad, pad, pad)
        background = Ui.rounded(Ui.tint(Ui.text(context), 0.08f), Ui.dp(context, 11).toFloat())
        fill()
    }

    fun pick(index: Int) {
        if (chosen == index) return
        chosen = index
        fill()
    }

    private fun fill() {
        removeAllViews()
        for ((i, item) in items.withIndex()) {
            val on = i == chosen
            addView(Ui.label(context, item, 14f, bold = on).apply {
                gravity = Gravity.CENTER
                maxLines = 1
                minHeight = Ui.dp(context, 34)
                setPadding(Ui.dp(context, 4), 0, Ui.dp(context, 4), 0)
                background = if (on) Ui.rounded(if (Ui.dark(context)) Color.rgb(99, 99, 102) else Color.WHITE, Ui.dp(context, 9).toFloat(), Ui.line(context), Ui.dp(context, 1)) else null
                isSelected = on
                isClickable = true
                setOnClickListener { pick(i); onPick(i) }
            }, LayoutParams(0, WRAP_CONTENT, 1f))
        }
    }
}

/** A card's small button. */
class SmallButton(context: Context, text: String, icon: Icon.Kind? = null, ink: Int = Ui.accent, onClick: () -> Unit) : TextView(context) {
    private val ink = ink
    init {
        textSize = 14f
        setTextColor(ink)
        typeface = android.graphics.Typeface.create("sans-serif-medium", android.graphics.Typeface.NORMAL)
        gravity = Gravity.CENTER
        maxLines = 1
        minHeight = Ui.dp(context, 36)
        setPadding(Ui.dp(context, 12), 0, Ui.dp(context, 12), 0)
        background = Ui.pressable(Ui.tint(ink, 0.13f), Ui.dp(context, 10).toFloat(), Ui.dark(context))
        isClickable = true
        includeFontPadding = false
        set(text, icon)
        setOnClickListener { onClick() }
    }

    fun set(text: String, icon: Icon.Kind? = null) {
        this.text = if (icon == null) text else Ui.withIcon(context, text, icon, ink, 16)
    }

    override fun setEnabled(enabled: Boolean) {
        super.setEnabled(enabled)
        alpha = if (enabled) 1f else 0.4f
    }
}

/** Views on one line, the space shared out between them (`apart`) or left at the end. */
class ButtonRow(context: Context, vararg buttons: View?, apart: Boolean = false) : LinearLayout(context) {
    init {
        gravity = Gravity.CENTER_VERTICAL
        for ((i, button) in buttons.filterNotNull().withIndex()) {
            if (i > 0 && apart) addView(View(context), LayoutParams(0, 1, 1f))
            addView(button, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { if (i > 0) marginStart = Ui.dp(context, 8) })
        }
    }
}

/** A figure and its name in the performance card. */
class MetricRow(context: Context, label: String, private val detail: String? = null) : LinearLayout(context) {
    private val number = Ui.label(context, "—", 14f, bold = true).apply { fontFeatureSettings = "tnum" }

    init {
        gravity = Gravity.CENTER_VERTICAL
        addView(Ui.label(context, label, 14f, Ui.secondary(context)).apply { maxLines = 1 }, LayoutParams(0, WRAP_CONTENT, 1f))
        if (detail != null) addView(Ui.label(context, detail, 12f, Ui.secondary(context)).apply { setPadding(0, 0, Ui.dp(context, 8), 0) })
        addView(number)
    }

    fun show(value: String, color: Int = Ui.text(context)) {
        number.text = value
        number.setTextColor(color)
    }
}

/** The last minute of one figure as a thin line. */
class Sparkline(context: Context, private val tint: Int) : View(context) {
    var values = emptyList<Float>()
        set(value) { field = value; invalidate() }
    private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeWidth = Ui.dp(context, 1.5f).toFloat(); color = tint }
    private val under = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.tint(tint, 0.15f) }
    private val back = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.tint(Ui.text(context), 0.05f) }

    override fun onMeasure(widthSpec: Int, heightSpec: Int) = setMeasuredDimension(MeasureSpec.getSize(widthSpec), Ui.dp(context, 28))

    override fun onDraw(canvas: Canvas) {
        val w = width.toFloat()
        val h = height.toFloat()
        val r = Ui.dp(context, 5).toFloat()
        canvas.drawRoundRect(0f, 0f, w, h, r, r, back)
        if (values.size < 2) return
        val top = maxOf(values.max(), 1e-6f)
        val low = minOf(values.min(), top * 0.8f)
        val span = maxOf(top - low, top * 0.05f)
        val inset = line.strokeWidth
        fun x(k: Int) = w * k / (values.size - 1)
        fun y(v: Float) = inset + (h - 2 * inset) * (1 - (v - low) / span)
        val path = Path().apply { moveTo(x(0), y(values[0])); for (k in 1 until values.size) lineTo(x(k), y(values[k])) }
        canvas.drawPath(Path(path).apply { lineTo(w, h); lineTo(0f, h); close() }, under)
        canvas.drawPath(path, line)
    }
}

/** A small label over the avatar. */
fun chip(context: Context, text: String, icon: Icon.Kind, ink: Int = Color.WHITE): TextView = Ui.label(context, "", 12.5f, ink).apply {
    typeface = android.graphics.Typeface.create("sans-serif-medium", android.graphics.Typeface.NORMAL)
    this.text = Ui.withIcon(context, text, icon, ink, 13)
    maxLines = 1
    gravity = Gravity.CENTER_VERTICAL
    minHeight = Ui.dp(context, 26)
    setPadding(Ui.dp(context, 9), 0, Ui.dp(context, 10), 0)
    background = Ui.rounded(Color.argb(115, 0, 0, 0), Ui.dp(context, 13).toFloat())
}
