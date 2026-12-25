package com.emrehan.avatarproto

import android.app.Dialog
import android.content.Context
import android.graphics.BitmapFactory
import android.graphics.Color
import android.graphics.Outline
import android.graphics.drawable.GradientDrawable
import android.os.Build
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.ViewOutlineProvider
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import com.emrehan.avatarproto.studio.SmallButton
import com.emrehan.avatarproto.studio.copyText
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import java.util.Locale
import kotlin.concurrent.thread

/**
 * What there is to know about an avatar: from what it was made, how large it is, and how long making it took (the Mac
 * app's details window, the iPhone app's AvatarDetailsSheet.swift). A sheet of its own over the screen.
 */
class DetailsSheet(private val context: Context, entry: AvatarLibrary.Entry) {
    private val dialog = Dialog(context, android.R.style.Theme_Translucent_NoTitleBar)

    init {
        val gutter = Ui.dp(context, 20)
        val timings = MakingTimings.load(entry.folder)
        val size = Ui.label(context, "ölçülüyor…", 15f)
        val column = column().apply {
            setPadding(gutter, 0, gutter, gutter)
            addView(LinearLayout(context).apply {
                gravity = Gravity.CENTER_VERTICAL
                addView(ImageView(context).apply {
                    scaleType = ImageView.ScaleType.CENTER_CROP
                    setBackgroundColor(Ui.subtle(context))
                    entry.picture?.let { setImageBitmap(BitmapFactory.decodeFile(it.path, BitmapFactory.Options().apply { inSampleSize = if (entry.thumbnail == null) 8 else 1 })) }
                    clipToOutline = true
                    outlineProvider = object : ViewOutlineProvider() {
                        override fun getOutline(view: View, outline: Outline) = outline.setRoundRect(0, 0, view.width, view.height, Ui.dp(context, 14).toFloat())
                    }
                }, LinearLayout.LayoutParams(Ui.dp(context, 72), Ui.dp(context, 90)))
                addView(column().apply {
                    addView(Ui.label(context, entry.title, 21f, bold = true).apply { maxLines = 2 })
                    addView(Ui.label(context, entry.summary, 14.5f, Ui.secondary(context)).apply { setPadding(0, Ui.dp(context, 5), 0, 0) })
                }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply { marginStart = Ui.dp(context, 14) })
            })
            addView(block().apply {
                row("Kaynak", Ui.label(context, if (entry.ready) "Uygulamayla geldi" else if (entry.fromMac) "Mac'te videodan" else entry.film?.let { if (it.filmed) "Bu telefonda çekilen video" else it.original ?: "Galerideki video" } ?: "Bu telefonda çekilen fotoğraflar", 15f))
                entry.film?.let { row("Video", Ui.label(context, "${Ui.clock(it.seconds)} · ${it.width} × ${it.height}", 15f)) }
                row("Klasör", Ui.label(context, entry.folder.name, 15f))
                row("Diskte", size, last = true)
            }, below(20))
            addView(LinearLayout(context).apply {
                gravity = Gravity.CENTER_VERTICAL
                addView(View(context).apply { background = Icon(Icon.Kind.STOPWATCH, Ui.text(context)) }, LinearLayout.LayoutParams(Ui.dp(context, 18), Ui.dp(context, 18)))
                addView(Ui.label(context, "Üretim süreleri", 17f, bold = true), LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply { marginStart = Ui.dp(context, 8) })
                timings?.let { addView(Ui.label(context, Ui.duration(it.seconds), 17f, bold = true)) }
            }, below(24))
            if (timings == null) {
                addView(Ui.label(context, if (entry.ready) "Bu avatar uygulamayla hazır geldi, üretim süreleri yok." else "Bu avatarın süreleri yok: süreler kaydedilmeye başlamadan önce yapılmış. Yeniden oluşturulursa kaydedilir.", 14.5f, Ui.secondary(context))
                    .apply { setLineSpacing(0f, 1.2f) }, below(10))
            } else {
                addView(block().apply { setPadding(Ui.dp(context, 14), Ui.dp(context, 12), Ui.dp(context, 14), Ui.dp(context, 12)); table(timings) }, below(10))
                lateinit var copy: SmallButton
                copy = SmallButton(context, "Süreleri kopyala", Icon.Kind.COPY) { copyText(context, timings.text(entry.title)); copy.set("Kopyalandı", Icon.Kind.CHECK) }
                addView(copy, LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 12) })
            }
        }
        val sheet = column().apply {
            val r = Ui.dp(context, 24).toFloat()
            background = GradientDrawable().apply { setColor(Ui.background(context)); cornerRadii = floatArrayOf(r, r, r, r, 0f, 0f, 0f, 0f) }
            isClickable = true                          // a touch on the sheet is not a touch beside it
            addView(LinearLayout(context).apply {
                gravity = Gravity.CENTER_VERTICAL
                setPadding(gutter, gutter, gutter, Ui.dp(context, 14))
                addView(Ui.label(context, "Ayrıntılar", 22f, bold = true), LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
                addView(Ui.iconButton(context, Icon.Kind.CLOSE, Ui.subtle(context), Ui.secondary(context), 32, "Kapat").apply { setOnClickListener { dialog.dismiss() } },
                    LinearLayout.LayoutParams(Ui.dp(context, 32), Ui.dp(context, 32)))
            })
            addView(ScrollView(context).apply { addView(column) }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        }
        dialog.setContentView(object : FrameLayout(context) {
            override fun onMeasure(widthSpec: Int, heightSpec: Int) {           // at most nine tenths of the screen, the rest scrolls
                sheet.layoutParams.height = WRAP_CONTENT
                super.onMeasure(widthSpec, heightSpec)
                val most = measuredHeight * 9 / 10
                if (sheet.measuredHeight > most) { sheet.layoutParams.height = most; super.onMeasure(widthSpec, heightSpec) }
            }
        }.apply {
            setBackgroundColor(Color.argb(115, 0, 0, 0))
            setOnClickListener { dialog.dismiss() }
            addView(sheet, FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT, Gravity.BOTTOM))
            setOnApplyWindowInsetsListener { _, insets ->
                if (Build.VERSION.SDK_INT >= 30) column.setPadding(gutter, 0, gutter, gutter + insets.getInsets(android.view.WindowInsets.Type.systemBars()).bottom)
                insets
            }
        })
        dialog.window?.apply {
            setLayout(MATCH_PARENT, MATCH_PARENT)
            if (Build.VERSION.SDK_INT >= 30) setDecorFitsSystemWindows(false)
            statusBarColor = Color.TRANSPARENT
            navigationBarColor = Color.TRANSPARENT
            setWindowAnimations(android.R.style.Animation_InputMethod)          // slides up from the bottom
        }
        dialog.show()
        thread {
            val bytes = entry.folder.walkTopDown().filter { it.isFile }.sumOf { it.length() }
            size.post { size.text = "%.1f MB".format(Locale("tr", "TR"), bytes / 1e6) }
        }
    }

    private fun column() = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }
    private fun below(gap: Int) = LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, gap) }
    private fun block() = column().apply {
        setPadding(Ui.dp(context, 14), 0, Ui.dp(context, 14), 0)
        background = Ui.rounded(Ui.tint(Ui.text(context), 0.05f), Ui.dp(context, 16).toFloat())
    }

    private fun LinearLayout.row(what: String, value: android.widget.TextView, last: Boolean = false) {
        addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = Ui.dp(context, 44)
            addView(Ui.label(context, what, 15f, Ui.secondary(context)))
            addView(value.apply { gravity = Gravity.END; maxLines = 1; ellipsize = android.text.TextUtils.TruncateAt.MIDDLE }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply { marginStart = Ui.dp(context, 12) })
        })
        if (!last) addView(View(context).apply { setBackgroundColor(Ui.line(context)) }, LinearLayout.LayoutParams(MATCH_PARENT, Ui.dp(context, 1)))
    }

    private fun LinearLayout.table(timings: MakingTimings) {
        for (step in timings.steps) {
            line(step.what, step.seconds, 15f, true, if (step === timings.steps.first()) 0 else 10)
            for (task in timings.tasks.filter { it.step == step.step }) line(task.what + if (task.ok) "" else " (olmadı)", task.seconds, 13.5f, false, 6)
        }
    }

    private fun LinearLayout.line(what: String, seconds: Double?, size: Float, bold: Boolean, gap: Int) = addView(LinearLayout(context).apply {
        gravity = Gravity.CENTER_VERTICAL
        val ink = if (bold) Ui.text(context) else Ui.secondary(context)
        addView(Ui.label(context, what, size, ink, bold).apply { if (!bold) setPadding(Ui.dp(context, 12), 0, 0, 0) }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
        addView(Ui.label(context, seconds?.let(Ui::duration) ?: "–", size, ink, bold).apply { fontFeatureSettings = "tnum" })
    }, below(gap))
}
