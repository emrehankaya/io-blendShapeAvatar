package com.emrehan.avatarproto

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.text.TextUtils
import android.text.TextPaint
import android.view.View
import com.emrehan.avatarproto.ui.Ui
import java.util.Locale

/**
 * What can be laid over the avatar to show how its face is being driven, and the view that draws it
 * (the iPhone app's FaceOverlay.swift). The avatar's view feeds it once per picture, from its
 * drawing thread, with the weights the face has right now and where each blendshape's point is in
 * the picture.
 */
class FaceOverlayView(context: Context, private val names: Array<String>) : View(context) {
    enum class Kind {
        NONE,
        /** A dot where each blendshape acts on the face; the ones at work are named, with their values. */
        POINTS,
        /** Every blendshape's value, as a table of bars. */
        VALUES,
    }

    var kind = Kind.NONE
        set(value) {
            field = value
            visibility = if (value == Kind.NONE) GONE else VISIBLE
            invalidate()
        }
    /** Where the callouts may start, below what the screen puts on top of the avatar (top bar, camera picture); pixels. */
    var topLeft = 0f
    var topRight = 0f

    private val lock = Any()
    private var fedValues = FloatArray(0)       // written by the drawing thread
    private var fedAnchors = FloatArray(0)
    private var values = FloatArray(0)          // what is drawn
    private var anchors = FloatArray(0)
    private var skipped = 0
    private val shortNames = names.map { short(it) }
    private val d = context.resources.displayMetrics.density
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.FILL }
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE }
    private val nameText = TextPaint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL) }
    private val numberText = TextPaint(Paint.ANTI_ALIAS_FLAG).apply { fontFeatureSettings = "tnum" }      // digits of one width
    private val box = RectF()

    init {
        visibility = GONE
        isClickable = false
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
    }

    /** From the avatar's drawing thread: the face as it was just drawn. The arrays are copied. */
    fun feed(weights: FloatArray, where: FloatArray) {
        if (kind == Kind.NONE) return
        synchronized(lock) {
            if (fedValues.size != weights.size) fedValues = FloatArray(weights.size)
            if (fedAnchors.size != where.size) fedAnchors = FloatArray(where.size)
            weights.copyInto(fedValues)
            where.copyInto(fedAnchors)
        }
        // The dots must stay on the face, so they are drawn for every picture; the table need not be.
        skipped += 1
        if (kind == Kind.POINTS || skipped >= 3) {
            skipped = 0
            postInvalidateOnAnimation()
        }
    }

    override fun onDraw(canvas: Canvas) {
        synchronized(lock) {
            if (values.size != fedValues.size) values = FloatArray(fedValues.size)
            if (anchors.size != fedAnchors.size) anchors = FloatArray(fedAnchors.size)
            fedValues.copyInto(values)
            fedAnchors.copyInto(anchors)
        }
        if (values.isEmpty()) return
        when (kind) {
            Kind.NONE -> {}
            Kind.POINTS -> drawPoints(canvas)
            Kind.VALUES -> drawValues(canvas)
        }
    }

    private fun number(value: Float) = "%.2f".format(Locale.US, value)

    // ---- points

    private class Callout(val shape: Int, val x: Float, val y: Float, var at: Float)

    private fun drawPoints(canvas: Canvas) {
        val count = minOf(values.size, anchors.size / 3, names.size)
        val w = width.toFloat()
        val h = height.toFloat()
        val seen = (0 until count).filter { anchors[3 * it + 2] > 0.5f }
        // Resting shapes: small pale dots. Shapes at work: larger, in the accent colour, growing with the value.
        for (k in seen) {
            if (values[k] >= 0.03f) continue
            val x = anchors[3 * k] * w
            val y = anchors[3 * k + 1] * h
            fill.color = Color.argb(204, 255, 255, 255)
            canvas.drawCircle(x, y, 2.25f * d, fill)
            stroke.color = Color.argb(89, 0, 0, 0)       // so that they show on pale skin too
            stroke.strokeWidth = 0.75f * d
            canvas.drawCircle(x, y, 2.25f * d, stroke)
        }
        for (k in seen) {
            val value = values[k].coerceAtMost(1f)
            if (value < 0.03f) continue
            val x = anchors[3 * k] * w
            val y = anchors[3 * k + 1] * h
            val radius = (3 + 6 * value) * d
            fill.color = Color.argb(((0.35f + 0.5f * value) * 255).toInt(), Color.red(Ui.good), Color.green(Ui.good), Color.blue(Ui.good))
            canvas.drawCircle(x, y, radius, fill)
            stroke.color = Color.argb(230, 255, 255, 255)
            stroke.strokeWidth = d
            canvas.drawCircle(x, y, radius, stroke)
        }

        // The shapes at work get a name and a number at the nearer edge of the picture, joined to their dot by a line.
        val active = seen.filter { values[it] >= 0.08f }.sortedByDescending { values[it] }.take(16)
        val rowHeight = 19 * d
        nameText.textSize = 10 * d
        nameText.color = Color.WHITE
        numberText.textSize = 10 * d
        numberText.color = Ui.good
        for (leftSide in listOf(true, false)) {
            val column = active.filter { (anchors[3 * it] * w < w / 2) == leftSide }
                .map { Callout(it, anchors[3 * it] * w, anchors[3 * it + 1] * h, anchors[3 * it + 1] * h) }
                .sortedBy { it.at }
            if (column.isEmpty()) continue
            // Keep the labels apart and inside the space they may use: push down from the top, then up from the bottom.
            val top = if (leftSide) topLeft else topRight
            val bottom = h - 40 * d
            for (i in column.indices) column[i].at = maxOf(column[i].at, if (i == 0) top else column[i - 1].at + rowHeight)
            for (i in column.indices.reversed()) column[i].at = minOf(column[i].at, if (i == column.size - 1) bottom else column[i + 1].at - rowHeight)
            for (callout in column) {
                val name = shortNames[callout.shape]
                val value = number(values[callout.shape])
                val nameWidth = nameText.measureText(name)
                val numberWidth = numberText.measureText(value)
                val wide = nameWidth + 6 * d + numberWidth + 12 * d
                val high = 16 * d
                val left = if (leftSide) 8 * d else w - 8 * d - wide
                box.set(left, callout.at - high / 2, left + wide, callout.at + high / 2)
                stroke.color = Color.argb(140, 255, 255, 255)
                stroke.strokeWidth = 0.75f * d
                canvas.drawLine(if (leftSide) box.right else box.left, box.centerY(), callout.x, callout.y, stroke)
                fill.color = Color.argb(153, 0, 0, 0)
                canvas.drawRoundRect(box, 8 * d, 8 * d, fill)
                val baseline = box.centerY() - (nameText.ascent() + nameText.descent()) / 2
                canvas.drawText(name, box.left + 6 * d, baseline, nameText)
                canvas.drawText(value, box.right - 6 * d - numberWidth, baseline, numberText)
            }
        }
    }

    // ---- values

    private fun drawValues(canvas: Canvas) {
        val count = minOf(values.size, names.size)
        val columns = 2
        val rows = (count + columns - 1) / columns
        val top = maxOf(topLeft, topRight)
        val available = height - 34 * d - top           // below everything the screen puts on top
        val rowHeight = minOf(15 * d, available / rows)
        box.set(8 * d, top, width - 8 * d, top + rowHeight * rows + 12 * d)
        fill.color = Color.argb(140, 0, 0, 0)
        canvas.drawRoundRect(box, 14 * d, 14 * d, fill)
        val panelLeft = box.left
        val panelTop = box.top
        val columnWidth = (box.width() - 16 * d) / columns
        val size = minOf(10 * d, rowHeight - 4 * d)
        nameText.textSize = size
        numberText.textSize = size
        val numberWidth = 26 * d
        val barWidth = 44 * d
        for (k in 0 until count) {
            val value = values[k].coerceIn(0f, 1f)
            val working = value >= 0.08f
            val x = panelLeft + 8 * d + (k / rows) * columnWidth
            val y = panelTop + 6 * d + (k % rows) * rowHeight
            val colour = if (working) Color.WHITE else Color.argb(140, 255, 255, 255)
            nameText.color = colour
            val baseline = y + rowHeight / 2 - (nameText.ascent() + nameText.descent()) / 2
            val name = TextUtils.ellipsize(shortNames[k], nameText, columnWidth - barWidth - numberWidth - 14 * d, TextUtils.TruncateAt.END).toString()
            canvas.drawText(name, x, baseline, nameText)
            val barLeft = x + columnWidth - barWidth - numberWidth - 8 * d
            box.set(barLeft, y + rowHeight / 2 - 2.5f * d, barLeft + barWidth, y + rowHeight / 2 + 2.5f * d)
            fill.color = Color.argb(41, 255, 255, 255)
            canvas.drawRoundRect(box, 2.5f * d, 2.5f * d, fill)
            if (value > 0.005f) {
                box.right = barLeft + maxOf(barWidth * value, 3 * d)
                fill.color = if (working) Ui.good else Color.argb(128, 255, 255, 255)
                canvas.drawRoundRect(box, 2.5f * d, 2.5f * d, fill)
            }
            numberText.color = if (working) Ui.good else colour
            canvas.drawText(number(values[k]), x + columnWidth - numberWidth - 4 * d, baseline, numberText)
        }
    }

    companion object {
        /**
         * "mouthLowerDownRight" -> "mouthLowerDown R": the side as one letter, to keep the labels narrow.
         * Not for "mouthLeft" or "jawRight", where the word is the direction of the movement, not a side of the face.
         */
        fun short(name: String): String {
            for ((side, letter) in listOf("Left" to " L", "Right" to " R", "_L" to " L", "_R" to " R")) {
                if (!name.endsWith(side)) continue
                val stem = name.dropLast(side.length)
                return if (stem == "mouth" || stem == "jaw") name else stem + letter
            }
            return name
        }
    }
}
