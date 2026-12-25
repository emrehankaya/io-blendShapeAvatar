package com.emrehan.avatarproto.studio

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Outline
import android.graphics.Paint
import android.graphics.drawable.ClipDrawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.LayerDrawable
import android.view.Gravity
import android.view.HapticFeedbackConstants
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.ViewOutlineProvider
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.SeekBar
import com.emrehan.avatarproto.ui.Ui

/**
 * The feelings over the avatar itself, in one box with the playing sound: the five faces a finger's reach from the picture
 * they change, and how strongly the chosen one shows (the iPhone app's MoodStrip.swift). It comes up when a sound plays;
 * while none does it is behind the face's button (SpeakingScreen).
 */
@SuppressLint("ViewConstructor")
class MoodStrip(context: Context, private val studio: StudioModel) : LinearLayout(context) {
    private val faces = Mood.entries.map { Face(context, it) }
    private val strength = LinearLayout(context)
    private val name = Ui.label(context, "", 12.5f, Color.WHITE, bold = true)
    private val bar = SeekBar(context)
    private val number = Ui.label(context, "", 12.5f, Color.WHITE).apply { gravity = Gravity.END; fontFeatureSettings = "tnum" }
    private var tinted: Mood? = null

    init {
        orientation = VERTICAL
        strength.gravity = Gravity.CENTER_VERTICAL
        strength.setPadding(Ui.dp(context, 8), 0, Ui.dp(context, 8), 0)
        strength.addView(name.apply { maxLines = 1 }, LayoutParams(Ui.dp(context, 58), WRAP_CONTENT))
        bar.max = 100
        bar.background = null
        bar.splitTrack = false
        bar.contentDescription = "Şiddet"
        bar.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(bar: SeekBar, progress: Int, fromUser: Boolean) {
                if (fromUser) studio.feeling = studio.feeling.copy(intensity = progress / 100.0)
            }
            override fun onStartTrackingTouch(bar: SeekBar) {}
            override fun onStopTrackingTouch(bar: SeekBar) {}
        })
        strength.addView(bar, LayoutParams(0, WRAP_CONTENT, 1f))
        strength.addView(number, LayoutParams(Ui.dp(context, 42), WRAP_CONTENT))
        // Over the faces, not under them: it comes and goes with the feeling, and the faces must stay under the finger.
        addView(strength, LayoutParams(MATCH_PARENT, Ui.dp(context, 32)))
        addView(LinearLayout(context).apply { for (face in faces) addView(face, LayoutParams(0, Ui.dp(context, 46), 1f)) }, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        show()
    }

    /** The feeling as it is now, wherever it was set. */
    fun show() {
        val shown = studio.feeling.shown
        for (face in faces) face.show(face.mood == shown, shown == null)
        strength.visibility = if (shown == null || shown == Mood.NEUTRAL) GONE else VISIBLE
        if (shown == null) return
        name.text = shown.turkish
        val percent = Math.round(studio.feeling.intensity * 100).toInt()
        number.text = "%$percent"
        if (tinted != shown) {
            tinted = shown
            val r = Ui.dp(context, 2).toFloat()
            bar.progressDrawable = LayerDrawable(arrayOf(Ui.rounded(Color.argb(70, 255, 255, 255), r), ClipDrawable(Ui.rounded(shown.tint, r), Gravity.START, ClipDrawable.HORIZONTAL))).apply {
                setId(0, android.R.id.background)
                setId(1, android.R.id.progress)
                for (k in 0..1) { setLayerHeight(k, Ui.dp(context, 4)); setLayerGravity(k, Gravity.CENTER_VERTICAL or Gravity.FILL_HORIZONTAL) }
            }
            bar.thumb = GradientDrawable().apply { shape = GradientDrawable.OVAL; setColor(Color.WHITE); setSize(Ui.dp(context, 18), Ui.dp(context, 18)) }
            bar.thumbOffset = Ui.dp(context, 9)
            bar.setPadding(Ui.dp(context, 11), Ui.dp(context, 7), Ui.dp(context, 11), Ui.dp(context, 7))
            bar.progress = if (percent == 0) 1 else 0       // (a new drawable starts empty: set the level again)
        }
        bar.progress = percent
    }

    /** One feeling: its face, ringed when it is the one shown. The whole of its share of the row takes the touch. */
    private inner class Face(context: Context, val mood: Mood) : FrameLayout(context) {
        private val ring = View(context)

        init {
            val side = Ui.dp(context, 40)
            addView(MoodFace(context, mood), LayoutParams(Ui.dp(context, 34), Ui.dp(context, 34), Gravity.CENTER))
            addView(ring, LayoutParams(side, side, Gravity.CENTER))
            isClickable = true
            contentDescription = mood.turkish
            setOnClickListener {
                performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK)
                studio.pickQuickly(mood)
            }
        }

        fun show(on: Boolean, none: Boolean) {
            ring.background = if (on) Ui.rounded(0, Ui.dp(context, 20).toFloat(), Color.WHITE, Ui.dp(context, 2.5f)) else null
            alpha = if (on || none) 1f else 0.72f
            isSelected = on
        }
    }
}

/** The sound's line: how much of it has been heard, each part in the colour of the feeling it was heard with; pale: how much of a stream has arrived. */
class MoodLine(context: Context) : View(context) {
    private var marks = emptyList<MoodMark>()
    private var position = 0.0
    private var arrived = 0.0
    private var length = 1.0
    private val paint = Paint()

    init {
        clipToOutline = true
        outlineProvider = object : ViewOutlineProvider() {
            override fun getOutline(view: View, outline: Outline) = outline.setRoundRect(0, 0, view.width, view.height, view.height / 2f)
        }
    }

    fun show(marks: List<MoodMark>, position: Double, arrived: Double, length: Double) {
        this.marks = marks; this.position = position; this.arrived = arrived; this.length = maxOf(length, 0.01)
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        fun part(from: Double, to: Double, color: Int) {
            paint.color = color
            canvas.drawRect((from / length * width).toFloat(), 0f, (minOf(to, length) / length * width).toFloat(), height.toFloat(), paint)
        }
        part(0.0, length, Color.argb(56, 255, 255, 255))
        if (arrived > 0) part(0.0, arrived, Color.argb(60, 255, 255, 255))
        for ((k, mark) in marks.withIndex()) {
            val end = minOf(marks.getOrNull(k + 1)?.seconds ?: position, position)
            if (end > mark.seconds) part(mark.seconds, end, mark.mood?.tint ?: Color.WHITE)
        }
    }
}
