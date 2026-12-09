package com.emrehan.avatarproto

import android.content.Context
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Outline
import android.graphics.Paint
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.Gravity
import android.view.HapticFeedbackConstants
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.ViewOutlineProvider
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.TextView
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import java.io.File
import kotlin.concurrent.thread

/**
 * From photos to avatar (the iPhone app's ProcessingScreen.swift): what is being done, how far
 * along it is, and what went wrong if it did. The work is the same as before: upright photos,
 * face landmarks, skin mask and (when the normal model is on the phone) surface normals here in
 * Kotlin, then fit, texture and avatar files in the shared C++ code, then the avatar's small
 * picture. The avatar goes into the session's own folder, <session>/avatar.
 */
class ProcessingScreen(
    context: Context,
    private val session: File,
    private val shared: File,
    private val res: String,
    private val normalModel: File?,
    private val useDepth: Boolean,
    private val onDone: (File) -> Unit,
    private val onRetake: () -> Unit,
    private val onClose: () -> Unit,
) : LinearLayout(context) {

    private class Step(val running: String, val finished: String, val expected: Double) {
        var seconds: Double? = null         // set when the step is over
    }

    private val photos = (session.listFiles { f -> f.name.endsWith(".jpg", ignoreCase = true) } ?: emptyArray()).sortedBy { it.name }
    private val steps = listOf(
        Step("Fotoğraflar inceleniyor", "Fotoğraflar incelendi", maxOf(photos.size, 1) * (if (normalModel != null) 3.7 else 0.6)),
        // 4.2 s is what three photos took on the Galaxy A56; baking goes by the photo, and with more than three the
        // texture is taken from further round the face and blended in two bands (half as much again on the iPhone).
        Step("Yüz şekli ve cilt dokusu oluşturuluyor", "Yüz şekli ve cilt dokusu oluşturuldu",
            4.2 * maxOf(photos.size, 2) / 3 * (if (photos.size > 3) 1.5 else 1.0)),
        Step("Avatar hazırlanıyor", "Avatar hazır", 0.6),
    )
    private var current = 0
    private var photoIndex = 0
    private var began = System.nanoTime()
    private var stepBegan = began
    private var total = 0.0
    private var failure: Triple<String, String, String>? = null     // title, body, detail
    /** The session already had an avatar when this screen opened: it is being made again from the same photos. */
    private val again = File(session, "avatar/avatar.job").exists()
    private var finished = false
    private var closed = false

    private val title = Ui.label(context, "", 22f, bold = true)
    private val subtitle = Ui.label(context, "", 15f, Ui.secondary(context)).apply { setLineSpacing(0f, 1.2f) }
    private val bar = Bar(context)
    private val elapsed = Ui.label(context, "", 13f, Ui.secondary(context))
    private val remaining = Ui.label(context, "", 13f, Ui.secondary(context))
    private val list = LinearLayout(context).apply { orientation = VERTICAL }
    private val footer = LinearLayout(context).apply { orientation = VERTICAL }
    private val ticker = Handler(Looper.getMainLooper())

    private class Bar(context: Context) : View(context) {
        var fraction = 0f
            set(value) { field = value; invalidate() }
        private val track = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.subtle(context) }
        private val fill = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.text(context) }

        override fun onDraw(canvas: Canvas) {
            val r = height / 2f
            canvas.drawRoundRect(0f, 0f, width.toFloat(), height.toFloat(), r, r, track)
            if (fraction > 0) canvas.drawRoundRect(0f, 0f, maxOf(width * fraction, height.toFloat()), height.toFloat(), r, r, fill)
        }
    }

    init {
        orientation = VERTICAL
        setBackgroundColor(Ui.background(context))
        keepScreenOn = true
        val gutter = Ui.dp(context, 20)
        setPadding(gutter, Ui.dp(context, 28), gutter, Ui.dp(context, 16))

        addView(title)
        addView(subtitle, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 6) })
        addView(LinearLayout(context).apply {
            for (photo in photos.take(5)) addView(thumbnail(photo), LayoutParams(0, MATCH_PARENT, 1f).apply { marginEnd = Ui.dp(context, 8) })
        }, LayoutParams(MATCH_PARENT, Ui.dp(context, 150)).apply { topMargin = Ui.dp(context, 20) })
        addView(bar, LayoutParams(MATCH_PARENT, Ui.dp(context, 5)).apply { topMargin = Ui.dp(context, 24) })
        addView(FrameLayout(context).apply {
            addView(elapsed, FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.START))
            addView(remaining, FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.END))
        }, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 6) })
        addView(list, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 14) })
        addView(View(context), LayoutParams(1, 0, 1f))
        addView(footer, LayoutParams(MATCH_PARENT, WRAP_CONTENT))

        Log.i("AvatarProto", "PROCESS ${session.name}: ${if (again) "again, from the same photos" else "first time"}")
        run()
        ticker.post(object : Runnable {
            override fun run() {
                if (closed) return
                refresh()
                ticker.postDelayed(this, 100)
            }
        })
    }

    fun close() {
        closed = true
        ticker.removeCallbacksAndMessages(null)
    }

    private fun thumbnail(photo: File) = ImageView(context).apply {
        scaleType = ImageView.ScaleType.CENTER_CROP
        setBackgroundColor(Ui.subtle(context))
        clipToOutline = true
        outlineProvider = object : ViewOutlineProvider() {
            override fun getOutline(view: View, outline: Outline) = outline.setRoundRect(0, 0, view.width, view.height, Ui.dp(context, 12).toFloat())
        }
        thread {
            var bitmap = BitmapFactory.decodeFile(photo.path, BitmapFactory.Options().apply { inSampleSize = 8 }) ?: return@thread
            val turn = when (runCatching { android.media.ExifInterface(photo.path).getAttributeInt(android.media.ExifInterface.TAG_ORIENTATION, 1) }.getOrDefault(1)) {
                6 -> 90f; 3 -> 180f; 8 -> 270f; else -> 0f
            }
            if (turn != 0f) bitmap = android.graphics.Bitmap.createBitmap(bitmap, 0, 0, bitmap.width, bitmap.height, android.graphics.Matrix().apply { postRotate(turn) }, true)
            post { setImageBitmap(bitmap) }
        }
    }

    /** Moves on to step `index` (the one before is over). Main thread. */
    private fun enter(index: Int) {
        val now = System.nanoTime()
        steps[current].seconds = (now - stepBegan) / 1e9
        current = index
        stepBegan = now
        refresh()
    }

    private fun run() {
        failure = null
        finished = false
        current = 0
        photoIndex = 0
        steps.forEach { it.seconds = null }
        began = System.nanoTime()
        stepBegan = began
        refresh()
        thread {
            var outcome: Triple<String, String, String>? = null
            var avatar: File? = null
            try {
                val input = File(shared, "capture_input.pack")
                val prepared = CapturePipeline.prepare(context, session, input, useDepth, normalModel) { index, _ -> post { photoIndex = index } }
                for (stage in prepared.stages) Log.i("AvatarProto", "PROCESS %s: %.2f s".format(stage.name, stage.seconds))
                post { enter(1) }
                val folder = File(session, "avatar").apply { mkdirs() }
                val report = Native.avatarFromCapture("$res/template_ict.pack", input.absolutePath, res, folder.absolutePath, File(shared, "device_fit.pack").absolutePath)
                Log.i("AvatarProto", "PROCESS çekirdek: $report")
                if (report.startsWith("error:")) throw IllegalStateException(report.removePrefix("error:").trim())
                post { enter(2) }
                AvatarLibrary.writeThumbnail(folder, res, sheetFile = File(shared, "device_render.png"))        // not fatal if it cannot be drawn
                avatar = folder
                Log.i("AvatarProto", "PROCESS toplam %.2f s (%d çekim, derinlik %s, normaller %s)".format((System.nanoTime() - began) / 1e9, prepared.shots,
                    if (prepared.withDepth) "var" else "yok", if (prepared.withNormals) "var" else "yok"))
                Log.i("AvatarProto", "PROCESS done")
            } catch (e: Throwable) {
                val detail = e.message ?: e.toString()
                Log.i("AvatarProto", "PROCESS error: $detail")
                outcome = when {
                    "yüz bulunamadı" in detail -> Triple("Yüz bulunamadı", "Fotoğraflardan birinde yüzünüz seçilemedi. Işığın yüzünüze düştüğünden emin olup yeniden çekin.", detail)
                    "çekim yok" in detail -> Triple("Fotoğraf eksik", "Bu çekimde kullanılabilir fotoğraf yok. Çekimi yeniden yapın.", detail)
                    else -> Triple("Avatar oluşturulamadı", "Bir adım tamamlanamadı. Yeniden deneyebilir ya da çekimi yenileyebilirsiniz.", detail)
                }
            }
            post {
                if (closed) return@post
                val now = System.nanoTime()
                total = (now - began) / 1e9
                val made = avatar
                if (made != null) {
                    steps[current].seconds = (now - stepBegan) / 1e9
                    finished = true
                    performHapticFeedback(HapticFeedbackConstants.CONFIRM)
                    refresh()
                    postDelayed({ if (!closed) onDone(made) }, 700)
                } else {
                    failure = outcome
                    performHapticFeedback(HapticFeedbackConstants.REJECT)
                    refresh()
                }
            }
        }
    }

    private fun refresh() {
        val now = System.nanoTime()
        val failed = failure
        title.text = failed?.first ?: if (finished) "Avatarınız hazır" else if (again) "Avatarınız yeniden oluşturuluyor" else "Avatarınız oluşturuluyor"
        subtitle.text = failed?.second ?: if (finished) "${Ui.seconds(total)} sürdü." else if (again) "Aynı fotoğraflardan, bu telefonda. Bitince eskisinin yerini alır." else "Her şey bu telefonda yapılıyor; fotoğraflarınız telefondan çıkmaz."

        val running = failed == null && !finished
        val all = steps.sumOf { it.expected }
        val before = steps.take(current).sumOf { it.expected }
        val inStep = (now - stepBegan) / 1e9
        bar.fraction = if (finished) 1f else minOf((before + minOf(inStep, steps[current].expected * 0.95)) / all, 0.99).toFloat()
        bar.visibility = if (failed == null) View.VISIBLE else View.GONE
        elapsed.text = if (failed != null) "" else Ui.seconds(if (running) (now - began) / 1e9 else total)
        val left = maxOf(steps[current].expected - inStep, 0.0) + steps.drop(current + 1).sumOf { it.expected }
        remaining.text = if (!running) "" else if (left > 0.5) "yaklaşık ${Math.ceil(left).toInt()} sn kaldı" else "Az kaldı…"

        // The list of steps is rebuilt only when what it shows changes.
        val signature = if (failed != null) "failed" else steps.joinToString { "${it.seconds != null}" } + current + photoIndex + finished
        if (list.tag != signature) {
            list.tag = signature
            list.removeAllViews()
            footer.removeAllViews()
            if (failed != null) {
                list.addView(Ui.label(context, "Bu çekimden avatar çıkarılamadı", 15f, Ui.caution, bold = true))
                if (failed.third.isNotEmpty()) list.addView(Ui.label(context, failed.third, 12f, Ui.secondary(context)).apply {
                    typeface = android.graphics.Typeface.MONOSPACE
                    setPadding(0, Ui.dp(context, 10), 0, 0)
                })
                footer.addView(Ui.primaryButton(context, "Yeniden çek", Icon.Kind.CAMERA).apply { setOnClickListener { onRetake() } }, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
                footer.addView(Ui.secondaryButton(context, "Aynı fotoğraflarla yeniden dene").apply { setOnClickListener { run() } },
                    LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
                footer.addView(Ui.label(context, "Ana ekrana dön", 16f, Ui.text(context)).apply {
                    gravity = Gravity.CENTER
                    setPadding(0, Ui.dp(context, 14), 0, Ui.dp(context, 6))
                    setOnClickListener { onClose() }
                }, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
            } else {
                for ((index, step) in steps.withIndex()) list.addView(row(index, step))
            }
        }
    }

    private fun row(index: Int, step: Step) = LinearLayout(context).apply {
        gravity = Gravity.CENTER_VERTICAL
        setPadding(0, Ui.dp(context, 9), 0, Ui.dp(context, 9))
        val over = step.seconds != null
        val active = !over && index == current && !finished
        val mark: View = when {
            over -> View(context).apply { background = Icon(Icon.Kind.CHECK, Ui.good) }
            active -> ProgressBar(context)
            else -> View(context).apply { background = Ui.rounded(0, Ui.dp(context, 11).toFloat(), Ui.secondary(context), Ui.dp(context, 1.5f)) }
        }
        addView(mark, LayoutParams(Ui.dp(context, 20), Ui.dp(context, 20)))
        val words = when {
            over -> step.finished
            active && index == 0 && photos.size > 1 -> "${step.running} (${minOf(photoIndex + 1, photos.size)}/${photos.size})"
            else -> step.running
        }
        addView(Ui.label(context, words, 16f, if (over || active) Ui.text(context) else Ui.secondary(context), bold = active).apply { setPadding(Ui.dp(context, 12), 0, 0, 0) },
            LayoutParams(0, WRAP_CONTENT, 1f))
        step.seconds?.let { addView(Ui.label(context, Ui.seconds(it), 13f, Ui.secondary(context))) }
    }
}
