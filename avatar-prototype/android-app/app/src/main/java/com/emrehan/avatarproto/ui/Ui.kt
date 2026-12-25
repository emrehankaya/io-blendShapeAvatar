package com.emrehan.avatarproto.ui

import android.content.Context
import android.content.res.ColorStateList
import android.content.res.Configuration
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.ColorFilter
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PixelFormat
import android.graphics.RectF
import android.graphics.Typeface
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.widget.TextView
import java.text.SimpleDateFormat
import java.util.Calendar
import java.util.Date
import java.util.Locale

/**
 * The shared look of the app's screens (the same as the iPhone app's Theme.swift): colours that
 * follow the phone's light or dark setting, the two button styles, chips, a handful of icons
 * drawn here (the app has no image resources), and small formatting helpers.
 */
object Ui {
    val good = Color.rgb(92, 201, 166)          // "this is right" during capture
    val caution = Color.rgb(250, 199, 117)
    // The cards' colours, as in the Mac and iPhone apps.
    val accent = Color.rgb(64, 158, 242)
    val warn = Color.rgb(245, 168, 56)
    val bad = Color.rgb(224, 70, 66)

    fun dark(context: Context) =
        context.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES

    fun background(context: Context) = if (dark(context)) Color.BLACK else Color.WHITE
    fun text(context: Context) = if (dark(context)) Color.WHITE else Color.rgb(17, 17, 17)
    fun secondary(context: Context) = if (dark(context)) Color.rgb(154, 154, 154) else Color.rgb(107, 107, 107)
    /** A faint fill for secondary buttons, rows and chips. */
    fun subtle(context: Context) = if (dark(context)) Color.argb(36, 255, 255, 255) else Color.argb(15, 0, 0, 0)

    /** A card of the avatar's screen, and the line round it. */
    fun card(context: Context) = if (dark(context)) Color.rgb(28, 28, 30) else Color.rgb(244, 244, 247)
    fun line(context: Context) = if (dark(context)) Color.argb(40, 255, 255, 255) else Color.argb(26, 0, 0, 0)
    /** Text that matters least: hints, axis marks. */
    fun faint(context: Context) = if (dark(context)) Color.rgb(116, 116, 118) else Color.rgb(142, 142, 147)
    /** `color` at `share` of its strength. */
    fun tint(color: Int, share: Float) = Color.argb((share * 255).toInt(), Color.red(color), Color.green(color), Color.blue(color))

    fun dp(context: Context, value: Float): Int = (value * context.resources.displayMetrics.density + 0.5f).toInt()
    fun dp(context: Context, value: Int): Int = dp(context, value.toFloat())

    fun rounded(color: Int, radius: Float, strokeColor: Int = 0, strokeWidth: Int = 0) = GradientDrawable().apply {
        setColor(color)
        cornerRadius = radius
        if (strokeWidth > 0) setStroke(strokeWidth, strokeColor)
    }

    /** A filled, rounded background that shows a touch. */
    fun pressable(color: Int, radius: Float, onDark: Boolean): Drawable =
        RippleDrawable(ColorStateList.valueOf(if (onDark) Color.argb(60, 255, 255, 255) else Color.argb(40, 0, 0, 0)), rounded(color, radius), rounded(Color.WHITE, radius))

    fun label(context: Context, text: String, sizeSp: Float, color: Int = text(context), bold: Boolean = false) = TextView(context).apply {
        this.text = text
        setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp)
        setTextColor(color)
        if (bold) typeface = Typeface.create("sans-serif-medium", Typeface.BOLD)
        includeFontPadding = false
    }

    /** The main action of a screen: filled. `onDark` is for screens that are black in both themes. */
    fun primaryButton(context: Context, text: String, icon: Icon.Kind? = null, onDark: Boolean = dark(context)) = button(context, text, icon,
        fill = if (onDark) Color.WHITE else Color.rgb(17, 17, 17), ink = if (onDark) Color.BLACK else Color.WHITE, onDark = !onDark)

    /** Everything else: faintly filled. */
    fun secondaryButton(context: Context, text: String, icon: Icon.Kind? = null, onDark: Boolean = dark(context)) = button(context, text, icon,
        fill = if (onDark) Color.argb(36, 255, 255, 255) else Color.argb(15, 0, 0, 0), ink = if (onDark) Color.WHITE else Color.rgb(17, 17, 17), onDark = onDark)

    private fun button(context: Context, text: String, icon: Icon.Kind?, fill: Int, ink: Int, onDark: Boolean) = TextView(context).apply {
        this.text = text
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 17f)
        setTextColor(ink)
        typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL)
        gravity = Gravity.CENTER
        minHeight = dp(context, 52)
        setPadding(dp(context, 16), 0, dp(context, 16), 0)
        background = pressable(fill, dp(context, 16).toFloat(), onDark)
        isClickable = true
        if (icon != null) {
            // The icon sits right before the text, both centred together.
            val drawable = Icon(icon, ink).apply { setBounds(0, 0, dp(context, 20), dp(context, 20)) }
            val spaced = android.text.SpannableString("  $text")
            spaced.setSpan(android.text.style.ImageSpan(drawable, android.text.style.ImageSpan.ALIGN_CENTER), 0, 1, 0)
            this.text = spaced
        }
    }

    /** A small rounded label or button (scene chips, "Ses seç"). */
    fun chip(context: Context, text: String, fill: Int, ink: Int, icon: Icon.Kind? = null, heightDp: Int = 36) = TextView(context).apply {
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f)
        setTextColor(ink)
        typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL)
        gravity = Gravity.CENTER
        minHeight = dp(context, heightDp)
        setPadding(dp(context, 14), 0, dp(context, 14), 0)
        background = pressable(fill, dp(context, heightDp) / 2f, Color.luminance(ink) > 0.5f)
        maxLines = 1
        if (icon != null) {
            val drawable = Icon(icon, ink).apply { setBounds(0, 0, dp(context, 18), dp(context, 18)) }
            val spaced = android.text.SpannableString("  $text")
            spaced.setSpan(android.text.style.ImageSpan(drawable, android.text.style.ImageSpan.ALIGN_CENTER), 0, 1, 0)
            this.text = spaced
        } else {
            this.text = text
        }
    }

    /** A round button with only an icon. */
    fun iconButton(context: Context, kind: Icon.Kind, fill: Int, ink: Int, sizeDp: Int = 40, description: String) = View(context).apply {
        val inset = dp(context, sizeDp) / 4
        background = android.graphics.drawable.LayerDrawable(arrayOf(pressable(fill, dp(context, sizeDp) / 2f, Color.luminance(ink) > 0.5f), Icon(kind, ink))).apply {
            setLayerInset(1, inset, inset, inset, inset)
        }
        isClickable = true
        contentDescription = description
    }

    /** `text` with an icon before it, both centred. */
    fun withIcon(context: Context, text: String, icon: Icon.Kind, ink: Int, sizeDp: Int): CharSequence {
        val drawable = Icon(icon, ink).apply { setBounds(0, 0, dp(context, sizeDp), dp(context, sizeDp)) }
        return android.text.SpannableString("  $text").apply {
            setSpan(android.text.style.ImageSpan(drawable, android.text.style.ImageSpan.ALIGN_CENTER), 0, 1, 0)
        }
    }

    // ---- formatting, as on the iPhone

    private val turkish = Locale("tr", "TR")

    /** "Bugün 10:10", "Dün 18:47", "3 Aralık 18:47". */
    fun day(date: Date): String {
        val time = SimpleDateFormat("HH:mm", turkish).format(date)
        val then = Calendar.getInstance().apply { this.time = date }
        val today = Calendar.getInstance()
        fun same(a: Calendar, b: Calendar) = a.get(Calendar.YEAR) == b.get(Calendar.YEAR) && a.get(Calendar.DAY_OF_YEAR) == b.get(Calendar.DAY_OF_YEAR)
        if (same(then, today)) return "Bugün $time"
        if (same(then, (today.clone() as Calendar).apply { add(Calendar.DAY_OF_YEAR, -1) })) return "Dün $time"
        return SimpleDateFormat("d MMMM HH:mm", turkish).format(date)
    }

    /** "0:03". */
    fun clock(seconds: Double): String {
        val s = seconds.toInt().coerceAtLeast(0)
        return "${s / 60}:" + "%02d".format(s % 60)
    }

    /** "0,8 sn". */
    fun seconds(value: Double) = "%.1f sn".format(Locale.US, value).replace('.', ',')

    /** "3,4 sn", "42 sn", "2 dk 13 sn". */
    fun duration(value: Double): String {
        if (value < 9.95) return seconds(maxOf(value, 0.0))
        val s = Math.round(value).toInt()
        return if (s < 60) "$s sn" else "${s / 60} dk " + "%02d sn".format(s % 60)
    }

    /** "24.947", as Turkish writes it. */
    fun count(value: Int) = java.text.NumberFormat.getIntegerInstance(turkish).format(value)

    /** A clip's file name as something to read: "01_Chirp3-HD-Leda" -> "Chirp3 HD Leda". */
    fun clipName(raw: String): String {
        val name = raw.dropWhile { it.isDigit() || it == '_' || it == '-' }.replace('_', ' ').replace('-', ' ')
        return name.ifEmpty { raw }
    }
}

/** The few icons the screens need, drawn as simple shapes in one colour. */
class Icon(private val kind: Kind, color: Int) : Drawable() {
    enum class Kind { PLAY, PAUSE, CAMERA, BACK, MORE, TOOLS, CHECK, SOUND, SPARK, TARGET, RECORD, STOP, FILM, WAVES, LAYERS, CLOSE, SHARE, SAVE, RETRY, WARNING, PERSON,
        MASKS, HEAD, BULB, GAUGE, SUN, LEAF, BOLT, FLAME, HOURGLASS, HAND, FOLDER, INFO, EXPAND, SHRINK, COPY, PLUS, FACE, STOPWATCH, UP, DOWN, HANDLE, BODY }

    private val fill = Paint(Paint.ANTI_ALIAS_FLAG).apply { this.color = color; style = Paint.Style.FILL }
    private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { this.color = color; style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND; strokeJoin = Paint.Join.ROUND }

    override fun draw(canvas: Canvas) {
        val b = bounds
        val s = minOf(b.width(), b.height()).toFloat()
        val x = b.left + (b.width() - s) / 2
        val y = b.top + (b.height() - s) / 2
        fun px(u: Float) = x + u * s
        fun py(v: Float) = y + v * s
        line.strokeWidth = s * 0.1f
        when (kind) {
            Kind.PLAY -> canvas.drawPath(Path().apply { moveTo(px(0.22f), py(0.12f)); lineTo(px(0.88f), py(0.5f)); lineTo(px(0.22f), py(0.88f)); close() }, fill)
            Kind.PAUSE -> {
                canvas.drawRoundRect(RectF(px(0.18f), py(0.12f), px(0.42f), py(0.88f)), s * 0.06f, s * 0.06f, fill)
                canvas.drawRoundRect(RectF(px(0.58f), py(0.12f), px(0.82f), py(0.88f)), s * 0.06f, s * 0.06f, fill)
            }
            Kind.CAMERA -> {
                canvas.drawRoundRect(RectF(px(0.06f), py(0.26f), px(0.94f), py(0.86f)), s * 0.12f, s * 0.12f, line)
                canvas.drawPath(Path().apply { moveTo(px(0.32f), py(0.26f)); lineTo(px(0.4f), py(0.13f)); lineTo(px(0.6f), py(0.13f)); lineTo(px(0.68f), py(0.26f)) }, line)
                canvas.drawCircle(px(0.5f), py(0.56f), s * 0.16f, line)
            }
            Kind.BACK -> canvas.drawPath(Path().apply { moveTo(px(0.62f), py(0.14f)); lineTo(px(0.28f), py(0.5f)); lineTo(px(0.62f), py(0.86f)) }, line.apply { strokeWidth = s * 0.14f })
            Kind.HANDLE -> for (v in floatArrayOf(0.28f, 0.5f, 0.72f)) canvas.drawLine(px(0.1f), py(v), px(0.9f), py(v), line)
            Kind.MORE -> for (u in floatArrayOf(0.16f, 0.5f, 0.84f)) canvas.drawCircle(px(u), py(0.5f), s * 0.1f, fill)
            Kind.TOOLS -> {       // three sliders
                for ((v, knob) in listOf(0.2f to 0.68f, 0.5f to 0.3f, 0.8f to 0.58f)) {
                    canvas.drawLine(px(0.08f), py(v), px(0.92f), py(v), line)
                    canvas.drawCircle(px(knob), py(v), s * 0.11f, fill)
                }
            }
            Kind.CHECK -> canvas.drawPath(Path().apply { moveTo(px(0.14f), py(0.54f)); lineTo(px(0.4f), py(0.8f)); lineTo(px(0.88f), py(0.22f)) }, line.apply { strokeWidth = s * 0.13f })
            Kind.SOUND -> for ((u, h) in listOf(0.14f to 0.2f, 0.32f to 0.42f, 0.5f to 0.3f, 0.68f to 0.46f, 0.86f to 0.16f)) canvas.drawLine(px(u), py(0.5f - h), px(u), py(0.5f + h), line)
            Kind.TARGET -> {      // a dot in a viewfinder
                canvas.drawCircle(px(0.5f), py(0.5f), s * 0.12f, fill)
                for ((u, v) in listOf(0.1f to 0.1f, 0.9f to 0.1f, 0.1f to 0.9f, 0.9f to 0.9f)) {
                    val du = if (u < 0.5f) 0.2f else -0.2f
                    val dv = if (v < 0.5f) 0.2f else -0.2f
                    canvas.drawPath(Path().apply { moveTo(px(u + du), py(v)); lineTo(px(u), py(v)); lineTo(px(u), py(v + dv)) }, line)
                }
            }
            Kind.RECORD -> {
                canvas.drawCircle(px(0.5f), py(0.5f), s * 0.4f, line)
                canvas.drawCircle(px(0.5f), py(0.5f), s * 0.2f, fill)
            }
            Kind.STOP -> canvas.drawRoundRect(RectF(px(0.18f), py(0.18f), px(0.82f), py(0.82f)), s * 0.1f, s * 0.1f, fill)
            Kind.FILM -> {
                canvas.drawRoundRect(RectF(px(0.08f), py(0.18f), px(0.92f), py(0.82f)), s * 0.1f, s * 0.1f, line)
                canvas.drawLine(px(0.3f), py(0.18f), px(0.3f), py(0.82f), line)
                canvas.drawLine(px(0.7f), py(0.18f), px(0.7f), py(0.82f), line)
            }
            Kind.WAVES -> {       // a dot sending waves both ways
                canvas.drawCircle(px(0.5f), py(0.5f), s * 0.1f, fill)
                for ((r, sweep) in listOf(0.24f to 70f, 0.42f to 60f)) {
                    val box = RectF(px(0.5f - r), py(0.5f - r), px(0.5f + r), py(0.5f + r))
                    canvas.drawArc(box, -sweep / 2, sweep, false, line)
                    canvas.drawArc(box, 180 - sweep / 2, sweep, false, line)
                }
            }
            Kind.LAYERS -> for ((v, a) in listOf(0.3f to 255, 0.5f to 170, 0.7f to 110)) {
                val old = line.alpha
                line.alpha = line.alpha * a / 255
                canvas.drawPath(Path().apply { moveTo(px(0.08f), py(v)); lineTo(px(0.5f), py(v - 0.2f)); lineTo(px(0.92f), py(v)); lineTo(px(0.5f), py(v + 0.2f)); close() }, line)
                line.alpha = old
            }
            Kind.CLOSE -> {
                line.strokeWidth = s * 0.13f
                canvas.drawLine(px(0.2f), py(0.2f), px(0.8f), py(0.8f), line)
                canvas.drawLine(px(0.8f), py(0.2f), px(0.2f), py(0.8f), line)
            }
            Kind.SHARE -> {       // an arrow leaving a tray
                canvas.drawPath(Path().apply { moveTo(px(0.2f), py(0.5f)); lineTo(px(0.2f), py(0.9f)); lineTo(px(0.8f), py(0.9f)); lineTo(px(0.8f), py(0.5f)) }, line)
                canvas.drawLine(px(0.5f), py(0.08f), px(0.5f), py(0.62f), line)
                canvas.drawPath(Path().apply { moveTo(px(0.32f), py(0.26f)); lineTo(px(0.5f), py(0.08f)); lineTo(px(0.68f), py(0.26f)) }, line)
            }
            Kind.SAVE -> {        // an arrow into a tray
                canvas.drawPath(Path().apply { moveTo(px(0.14f), py(0.62f)); lineTo(px(0.14f), py(0.9f)); lineTo(px(0.86f), py(0.9f)); lineTo(px(0.86f), py(0.62f)) }, line)
                canvas.drawLine(px(0.5f), py(0.08f), px(0.5f), py(0.64f), line)
                canvas.drawPath(Path().apply { moveTo(px(0.3f), py(0.44f)); lineTo(px(0.5f), py(0.64f)); lineTo(px(0.7f), py(0.44f)) }, line)
            }
            Kind.RETRY -> {
                canvas.drawArc(RectF(px(0.14f), py(0.14f), px(0.86f), py(0.86f)), -50f, 300f, false, line)
                canvas.drawPath(Path().apply { moveTo(px(0.56f), py(0.08f)); lineTo(px(0.74f), py(0.24f)); lineTo(px(0.52f), py(0.34f)) }, line)
            }
            Kind.WARNING -> {
                canvas.drawPath(Path().apply { moveTo(px(0.5f), py(0.1f)); lineTo(px(0.94f), py(0.86f)); lineTo(px(0.06f), py(0.86f)); close() }, line.apply { strokeWidth = s * 0.08f })
                canvas.drawLine(px(0.5f), py(0.38f), px(0.5f), py(0.6f), line)
                canvas.drawCircle(px(0.5f), py(0.73f), s * 0.045f, fill)
            }
            Kind.PERSON -> {
                canvas.drawCircle(px(0.5f), py(0.3f), s * 0.2f, fill)
                canvas.drawPath(Path().apply { moveTo(px(0.12f), py(0.94f)); quadTo(px(0.14f), py(0.56f), px(0.5f), py(0.56f)); quadTo(px(0.86f), py(0.56f), px(0.88f), py(0.94f)); close() }, fill)
            }
            Kind.BODY -> {        // someone standing
                canvas.drawCircle(px(0.5f), py(0.14f), s * 0.11f, fill)
                canvas.drawPath(Path().apply { moveTo(px(0.24f), py(0.56f)); lineTo(px(0.34f), py(0.34f)); lineTo(px(0.66f), py(0.34f)); lineTo(px(0.76f), py(0.56f)) }, line)
                canvas.drawPath(Path().apply { moveTo(px(0.4f), py(0.95f)); lineTo(px(0.42f), py(0.36f)); moveTo(px(0.6f), py(0.95f)); lineTo(px(0.58f), py(0.36f)) }, line)
                canvas.drawLine(px(0.5f), py(0.36f), px(0.5f), py(0.62f), line)
            }
            Kind.MASKS -> {       // a mask smiling over one that does not
                fun mask(u: Float, v: Float, bend: Float) {
                    canvas.drawPath(Path().apply {
                        moveTo(px(u), py(v)); quadTo(px(u + 0.26f), py(v + 0.08f), px(u + 0.52f), py(v))
                        lineTo(px(u + 0.52f), py(v + 0.3f)); quadTo(px(u + 0.48f), py(v + 0.56f), px(u + 0.26f), py(v + 0.62f))
                        quadTo(px(u + 0.04f), py(v + 0.56f), px(u), py(v + 0.3f)); close()
                    }, line)
                    canvas.drawCircle(px(u + 0.16f), py(v + 0.22f), s * 0.035f, fill)
                    canvas.drawCircle(px(u + 0.36f), py(v + 0.22f), s * 0.035f, fill)
                    canvas.drawPath(Path().apply { moveTo(px(u + 0.14f), py(v + 0.4f)); quadTo(px(u + 0.26f), py(v + 0.4f + bend), px(u + 0.38f), py(v + 0.4f)) }, line)
                }
                line.strokeWidth = s * 0.075f
                mask(0.04f, 0.08f, 0.11f)
                canvas.save()
                canvas.clipRect(px(0.62f), py(0f), px(1f), py(1f))
                mask(0.44f, 0.3f, -0.11f)
                canvas.restore()
            }
            Kind.HEAD -> {        // a head, turning
                canvas.drawCircle(px(0.5f), py(0.36f), s * 0.2f, line)
                canvas.drawPath(Path().apply { moveTo(px(0.2f), py(0.92f)); quadTo(px(0.22f), py(0.66f), px(0.5f), py(0.66f)); quadTo(px(0.78f), py(0.66f), px(0.8f), py(0.92f)) }, line)
                canvas.drawArc(RectF(px(0.12f), py(-0.02f), px(0.88f), py(0.74f)), 150f, 55f, false, line)
                canvas.drawArc(RectF(px(0.12f), py(-0.02f), px(0.88f), py(0.74f)), -25f, 55f, false, line)
            }
            Kind.BULB -> {
                canvas.drawPath(Path().apply {
                    moveTo(px(0.36f), py(0.7f)); lineTo(px(0.36f), py(0.62f)); quadTo(px(0.18f), py(0.5f), px(0.2f), py(0.34f))
                    quadTo(px(0.24f), py(0.08f), px(0.5f), py(0.07f)); quadTo(px(0.76f), py(0.08f), px(0.8f), py(0.34f))
                    quadTo(px(0.82f), py(0.5f), px(0.64f), py(0.62f)); lineTo(px(0.64f), py(0.7f)); close()
                }, line)
                canvas.drawLine(px(0.38f), py(0.82f), px(0.62f), py(0.82f), line)
                canvas.drawLine(px(0.44f), py(0.94f), px(0.56f), py(0.94f), line)
            }
            Kind.GAUGE -> {
                canvas.drawArc(RectF(px(0.06f), py(0.12f), px(0.94f), py(1f)), 160f, 220f, false, line)
                canvas.drawLine(px(0.5f), py(0.58f), px(0.7f), py(0.32f), line)
                canvas.drawCircle(px(0.5f), py(0.58f), s * 0.08f, fill)
            }
            Kind.SUN -> {
                canvas.drawCircle(px(0.5f), py(0.5f), s * 0.19f, line)
                for (k in 0 until 8) {
                    val a = Math.PI * k / 4
                    val c = Math.cos(a).toFloat(); val n = Math.sin(a).toFloat()
                    canvas.drawLine(px(0.5f + 0.32f * c), py(0.5f + 0.32f * n), px(0.5f + 0.43f * c), py(0.5f + 0.43f * n), line)
                }
            }
            Kind.LEAF -> {
                canvas.drawPath(Path().apply {
                    moveTo(px(0.2f), py(0.78f)); quadTo(px(0.02f), py(0.2f), px(0.9f), py(0.12f)); quadTo(px(0.92f), py(0.92f), px(0.2f), py(0.78f)); close()
                }, fill)
                canvas.drawLine(px(0.08f), py(0.92f), px(0.24f), py(0.74f), line)
            }
            Kind.BOLT -> canvas.drawPath(Path().apply {
                moveTo(px(0.58f), py(0.04f)); lineTo(px(0.18f), py(0.56f)); lineTo(px(0.46f), py(0.56f)); lineTo(px(0.4f), py(0.96f)); lineTo(px(0.82f), py(0.42f)); lineTo(px(0.54f), py(0.42f)); close()
            }, fill)
            Kind.FLAME -> canvas.drawPath(Path().apply {
                moveTo(px(0.54f), py(0.03f)); quadTo(px(0.58f), py(0.28f), px(0.76f), py(0.42f)); quadTo(px(0.98f), py(0.72f), px(0.68f), py(0.92f))
                quadTo(px(0.74f), py(0.7f), px(0.52f), py(0.54f)); quadTo(px(0.5f), py(0.7f), px(0.38f), py(0.76f)); quadTo(px(0.32f), py(0.84f), px(0.36f), py(0.94f))
                quadTo(px(0.06f), py(0.8f), px(0.18f), py(0.52f)); quadTo(px(0.22f), py(0.42f), px(0.32f), py(0.36f)); quadTo(px(0.54f), py(0.22f), px(0.54f), py(0.03f)); close()
            }, fill)
            Kind.HOURGLASS -> {
                canvas.drawLine(px(0.2f), py(0.08f), px(0.8f), py(0.08f), line)
                canvas.drawLine(px(0.2f), py(0.92f), px(0.8f), py(0.92f), line)
                canvas.drawPath(Path().apply {
                    moveTo(px(0.28f), py(0.08f)); quadTo(px(0.28f), py(0.36f), px(0.5f), py(0.5f)); quadTo(px(0.28f), py(0.64f), px(0.28f), py(0.92f))
                    moveTo(px(0.72f), py(0.08f)); quadTo(px(0.72f), py(0.36f), px(0.5f), py(0.5f)); quadTo(px(0.72f), py(0.64f), px(0.72f), py(0.92f))
                }, line)
                canvas.drawPath(Path().apply { moveTo(px(0.36f), py(0.88f)); quadTo(px(0.5f), py(0.62f), px(0.64f), py(0.88f)); close() }, fill)
            }
            Kind.HAND -> {        // a finger on something
                canvas.drawArc(RectF(px(0.24f), py(0.04f), px(0.64f), py(0.44f)), 170f, 200f, false, line)
                canvas.drawPath(Path().apply {
                    moveTo(px(0.36f), py(0.68f)); lineTo(px(0.36f), py(0.28f)); quadTo(px(0.44f), py(0.16f), px(0.52f), py(0.28f)); lineTo(px(0.52f), py(0.5f))
                    lineTo(px(0.76f), py(0.56f)); quadTo(px(0.86f), py(0.6f), px(0.84f), py(0.7f)); lineTo(px(0.78f), py(0.94f)); lineTo(px(0.44f), py(0.94f)); lineTo(px(0.2f), py(0.7f)); quadTo(px(0.24f), py(0.58f), px(0.36f), py(0.68f)); close()
                }, fill)
            }
            Kind.FOLDER -> canvas.drawPath(Path().apply {
                moveTo(px(0.08f), py(0.2f)); lineTo(px(0.38f), py(0.2f)); lineTo(px(0.48f), py(0.32f)); lineTo(px(0.92f), py(0.32f)); lineTo(px(0.92f), py(0.82f)); lineTo(px(0.08f), py(0.82f)); close()
            }, line)
            Kind.INFO -> {
                line.strokeWidth = s * 0.08f
                canvas.drawCircle(px(0.5f), py(0.5f), s * 0.42f, line)
                canvas.drawCircle(px(0.5f), py(0.3f), s * 0.055f, fill)
                canvas.drawLine(px(0.5f), py(0.46f), px(0.5f), py(0.72f), line)
            }
            Kind.EXPAND -> {      // two arrows apart
                canvas.drawLine(px(0.56f), py(0.44f), px(0.86f), py(0.14f), line)
                canvas.drawPath(Path().apply { moveTo(px(0.6f), py(0.12f)); lineTo(px(0.88f), py(0.12f)); lineTo(px(0.88f), py(0.4f)) }, line)
                canvas.drawLine(px(0.44f), py(0.56f), px(0.14f), py(0.86f), line)
                canvas.drawPath(Path().apply { moveTo(px(0.4f), py(0.88f)); lineTo(px(0.12f), py(0.88f)); lineTo(px(0.12f), py(0.6f)) }, line)
            }
            Kind.SHRINK -> {      // a panel under a picture
                canvas.drawRoundRect(RectF(px(0.12f), py(0.1f), px(0.88f), py(0.9f)), s * 0.1f, s * 0.1f, line)
                canvas.drawRect(RectF(px(0.12f), py(0.56f), px(0.88f), py(0.86f)), fill)
            }
            Kind.COPY -> {
                canvas.drawRoundRect(RectF(px(0.32f), py(0.3f), px(0.88f), py(0.92f)), s * 0.08f, s * 0.08f, line)
                canvas.drawPath(Path().apply { moveTo(px(0.68f), py(0.12f)); lineTo(px(0.12f), py(0.12f)); lineTo(px(0.12f), py(0.72f)) }, line)
            }
            Kind.PLUS -> {
                canvas.drawLine(px(0.5f), py(0.14f), px(0.5f), py(0.86f), line)
                canvas.drawLine(px(0.14f), py(0.5f), px(0.86f), py(0.5f), line)
            }
            Kind.FACE -> {
                canvas.drawCircle(px(0.5f), py(0.5f), s * 0.42f, line)
                canvas.drawCircle(px(0.35f), py(0.42f), s * 0.05f, fill)
                canvas.drawCircle(px(0.65f), py(0.42f), s * 0.05f, fill)
                canvas.drawLine(px(0.36f), py(0.66f), px(0.64f), py(0.66f), line)
            }
            Kind.STOPWATCH -> {
                canvas.drawCircle(px(0.5f), py(0.56f), s * 0.36f, line)
                canvas.drawLine(px(0.5f), py(0.56f), px(0.5f), py(0.36f), line)
                canvas.drawLine(px(0.4f), py(0.07f), px(0.6f), py(0.07f), line)
            }
            Kind.UP -> canvas.drawPath(Path().apply { moveTo(px(0.16f), py(0.66f)); lineTo(px(0.5f), py(0.32f)); lineTo(px(0.84f), py(0.66f)) }, line.apply { strokeWidth = s * 0.14f })
            Kind.DOWN -> canvas.drawPath(Path().apply { moveTo(px(0.16f), py(0.34f)); lineTo(px(0.5f), py(0.68f)); lineTo(px(0.84f), py(0.34f)) }, line.apply { strokeWidth = s * 0.14f })
            Kind.SPARK -> canvas.drawPath(Path().apply {
                moveTo(px(0.5f), py(0.04f)); quadTo(px(0.54f), py(0.46f), px(0.96f), py(0.5f)); quadTo(px(0.54f), py(0.54f), px(0.5f), py(0.96f))
                quadTo(px(0.46f), py(0.54f), px(0.04f), py(0.5f)); quadTo(px(0.46f), py(0.46f), px(0.5f), py(0.04f)); close()
            }, fill)
        }
    }

    override fun setAlpha(alpha: Int) { fill.alpha = alpha; line.alpha = alpha }
    override fun setColorFilter(filter: ColorFilter?) { fill.colorFilter = filter; line.colorFilter = filter }
    @Deprecated("Deprecated in Java") override fun getOpacity() = PixelFormat.TRANSLUCENT
    override fun getIntrinsicWidth() = -1
    override fun getIntrinsicHeight() = -1
}

/**
 * Covers the corners of whatever lies under it with `color`, leaving a rounded rectangle (or a
 * circle) open. A SurfaceView (camera, avatar) cannot be clipped to a shape itself, so a mask on
 * top of it gives it its rounded look.
 */
class ShapeMask(context: Context, private val color: Int, private val radius: Float, private val circle: Boolean = false) : View(context) {
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = this@ShapeMask.color }
    private val path = Path()

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        path.reset()
        path.fillType = Path.FillType.EVEN_ODD
        path.addRect(0f, 0f, w.toFloat(), h.toFloat(), Path.Direction.CW)
        if (circle) path.addCircle(w / 2f, h / 2f, minOf(w, h) / 2f, Path.Direction.CW)
        else path.addRoundRect(RectF(0f, 0f, w.toFloat(), h.toFloat()), radius, radius, Path.Direction.CW)
    }

    override fun onDraw(canvas: Canvas) = canvas.drawPath(path, paint)
}
