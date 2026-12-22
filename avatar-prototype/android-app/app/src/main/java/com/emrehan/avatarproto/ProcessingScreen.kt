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
 * From the video (or the photos of an older capture) to the avatar (the iPhone app's ProcessingScreen.swift): what is being done, how far
 * along it is, and what went wrong if it did. A video is looked through (VideoFrames) and the avatar made from frames all round
 * the head (HeadMaker). A photographed session, or a video that is not enough for that, goes the older way: upright photos,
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

    private val film = FilmInfo.load(session)
    private fun photosNow() = (session.listFiles { f -> f.name.endsWith(".jpg", ignoreCase = true) } ?: emptyArray()).sortedBy { it.name }
    private var photos = photosNow()
    private val expectedPhotos = if (film != null) 3 else photos.size
    /** The video's step comes first, in a session that has one. */
    private val first = if (film != null) 1 else 0
    private var steps = if (film != null) videoSteps(film) else photoSteps()

    private fun videoSteps(film: FilmInfo) = listOf(
        Step("Video inceleniyor", "Video incelendi", 3 + 0.35 * film.seconds),
        Step("Kareler hazırlanıyor", "Kareler hazırlandı", 26.0),
        Step("Kameranın yolu bulunuyor", "Kameranın yolu bulundu", 18.0),
        Step("Başın yüzeyi ölçülüyor", "Başın yüzeyi ölçüldü", 28.0),
        Step("Yüz şekli oturtuluyor", "Yüz şekli oturtuldu", 3.0),
        Step("Cilt dokusu hazırlanıyor", "Cilt dokusu hazırlandı", 14.0),
        Step("Saç hazırlanıyor", "Saç hazırlandı", 35.0),
    )

    private fun photoSteps() = listOfNotNull(
        film?.let { Step("Video inceleniyor", "Video incelendi", 3 + 0.35 * it.seconds) },
        Step(if (film != null) "Kareler inceleniyor" else "Fotoğraflar inceleniyor", if (film != null) "Kareler incelendi" else "Fotoğraflar incelendi", maxOf(expectedPhotos, 1) * (if (normalModel != null) 3.7 else 0.6)),
        // 4.2 s is what three photos took on the Galaxy A56; baking goes by the photo, and with more than three the
        // texture is taken from further round the face and blended in two bands (half as much again on the iPhone).
        Step("Yüz şekli ve cilt dokusu oluşturuluyor", "Yüz şekli ve cilt dokusu oluşturuldu",
            4.2 * maxOf(expectedPhotos, 2) / 3 * (if (expectedPhotos > 3) 1.5 else 1.0)),
        Step("Avatar hazırlanıyor", "Avatar hazır", 0.6),
    )
    private var current = 0
    private var photoIndex = 0
    @Volatile private var videoShare = 0.0                              // how much of the video has been gone through
    @Volatile private var stages = emptyList<Pair<String, Double>>()    // what preparing the photos took, part by part
    @Volatile private var core = ""                                     // the shared code's own report of its parts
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
    private val pictures = LinearLayout(context)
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
        addView(pictures, LayoutParams(MATCH_PARENT, Ui.dp(context, 150)).apply { topMargin = Ui.dp(context, 20) })
        addView(bar, LayoutParams(MATCH_PARENT, Ui.dp(context, 5)).apply { topMargin = Ui.dp(context, 24) })
        addView(FrameLayout(context).apply {
            addView(elapsed, FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.START))
            addView(remaining, FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.END))
        }, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 6) })
        addView(list, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 14) })
        addView(View(context), LayoutParams(1, 0, 1f))
        addView(footer, LayoutParams(MATCH_PARENT, WRAP_CONTENT))

        Log.i("AvatarProto", "PROCESS ${session.name}: ${if (again) "again, from the same capture" else "first time"}")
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

    private fun showPictures(files: List<File>) {
        pictures.removeAllViews()
        for (file in files.take(5)) pictures.addView(thumbnail(file), LayoutParams(0, MATCH_PARENT, 1f).apply { marginEnd = Ui.dp(context, 8) })
        // One picture alone keeps the width it would have among three.
        if (files.size == 1) pictures.addView(View(context), LayoutParams(0, 1, 2f))
    }

    private fun thumbnail(photo: File) = ImageView(context).apply {
        scaleType = ImageView.ScaleType.CENTER_CROP
        setBackgroundColor(Ui.subtle(context))
        clipToOutline = true
        outlineProvider = object : ViewOutlineProvider() {
            override fun getOutline(view: View, outline: Outline) = outline.setRoundRect(0, 0, view.width, view.height, Ui.dp(context, 12).toFloat())
        }
        thread {
            var bitmap = BitmapFactory.decodeFile(photo.path, BitmapFactory.Options().apply { inSampleSize = if (photo.length() < 200_000) 1 else if (film != null) 3 else 8 }) ?: return@thread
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
        if (index <= current) return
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
        videoShare = 0.0
        steps = if (film != null) videoSteps(film) else photoSteps()
        showPictures(if (film != null) listOf(FilmInfo.poster(session)) else photos)
        steps.forEach { it.seconds = null }
        began = System.nanoTime()
        stepBegan = began
        refresh()
        thread {
            var outcome: Triple<String, String, String>? = null
            var avatar: File? = null
            var tasks: List<MakingTimings.Task>? = null
            run making@{ try {
                var video = emptyList<Pair<String, Double>>()
                val folder = File(session, "avatar").apply { mkdirs() }
                if (film != null) {
                    val looked = VideoFrames.look(context, session) { videoShare = it }
                    try {
                        val made = HeadMaker.make(context, session, film, looked, res, folder) { step -> post { enter(1 + step.ordinal) } }
                        for (stage in looked.report.stages) Log.i("AvatarProto", "PROCESS %s: %.2f s".format(stage.first, stage.second))
                        for (part in made.parts) Log.i("AvatarProto", "PROCESS %s: %.2f s".format(part.second, part.third))
                        AvatarLibrary.writeThumbnail(folder, res, sheetFile = File(shared, "device_render.png"))        // not fatal if it cannot be drawn
                        tasks = looked.report.stages.map { MakingTimings.Task(1, "VideoFrames", it.first, it.second, true) } + made.parts.map { MakingTimings.Task(2 + it.first.ordinal, "HeadMaker", it.second, it.third, true) }
                        avatar = folder
                        Log.i("AvatarProto", "PROCESS toplam %.2f s".format((System.nanoTime() - began) / 1e9))
                        Log.i("AvatarProto", "PROCESS done")
                        return@making
                    } catch (e: Exception) {
                        Log.i("AvatarProto", "HEAD not from the whole video (${e.message}); from three frames instead")
                    }
                    post { steps = photoSteps(); current = 0; refresh() }
                    val report = VideoFrames.choose(context, session, res, looked)
                    Log.i("AvatarProto", "FILM $report")
                    for ((name, seconds) in report.stages) Log.i("AvatarProto", "PROCESS %s: %.2f s".format(name, seconds))
                    video = report.stages
                    post { photos = photosNow(); showPictures(photos); enter(1) }
                }
                val input = File(shared, "capture_input.pack")
                val prepared = CapturePipeline.prepare(context, session, input, useDepth, normalModel) { index, _ -> post { photoIndex = index } }
                for (stage in prepared.stages) Log.i("AvatarProto", "PROCESS %s: %.2f s".format(stage.name, stage.seconds))
                post { enter(first + 1) }
                val report = Native.avatarFromCapture("$res/template_ict.pack", input.absolutePath, res, folder.absolutePath, File(shared, "device_fit.pack").absolutePath)
                Log.i("AvatarProto", "PROCESS çekirdek: $report")
                if (report.startsWith("error:")) throw IllegalStateException(report.removePrefix("error:").trim())
                post { enter(first + 2) }
                stages = video + prepared.stages.map { it.name to it.seconds }
                core = report
                AvatarLibrary.writeThumbnail(folder, res, sheetFile = File(shared, "device_render.png"))        // not fatal if it cannot be drawn
                avatar = folder
                Log.i("AvatarProto", "PROCESS toplam %.2f s (%d çekim, derinlik %s, normaller %s)".format((System.nanoTime() - began) / 1e9, prepared.shots,
                    if (prepared.withDepth) "var" else "yok", if (prepared.withNormals) "var" else "yok"))
                Log.i("AvatarProto", "PROCESS done")
            } catch (e: Throwable) {
                val detail = e.message ?: e.toString()
                Log.i("AvatarProto", "PROCESS error: $detail")
                outcome = when {
                    "çözücüsü yanıt vermiyor" in detail -> Triple("Telefon videoyu açamıyor", "Telefonun video çözücüsü yanıt vermiyor. Telefonu yeniden başlatıp aynı videoyla yeniden deneyin.", detail)
                    film != null && "yan görünüm" in detail -> Triple("Yandan görünüm yok", "Videoda başınız yeterince yana dönmüyor. Başınızı iki yana da kulaklarınız görünene kadar çevirerek yeniden çekin.", detail)
                    film != null && "yüz bulunamadı" in detail -> Triple("Yüz bulunamadı", "Videoda yüzünüz önden seçilemedi. Işığın yüzünüze düştüğünden emin olup yeniden çekin.", detail)
                    "yüz bulunamadı" in detail -> Triple("Yüz bulunamadı", "Fotoğraflardan birinde yüzünüz seçilemedi. Işığın yüzünüze düştüğünden emin olup yeniden çekin.", detail)
                    "çekim yok" in detail -> Triple("Fotoğraf eksik", "Bu çekimde kullanılabilir fotoğraf yok. Çekimi yeniden yapın.", detail)
                    else -> Triple("Avatar oluşturulamadı", "Bir adım tamamlanamadı. Yeniden deneyebilir ya da çekimi yenileyebilirsiniz.", detail)
                }
            } }
            post {
                if (closed) return@post
                val now = System.nanoTime()
                total = (now - began) / 1e9
                val made = avatar
                if (made != null) {
                    steps[current].seconds = (now - stepBegan) / 1e9
                    finished = true
                    val whole = tasks
                    if (whole != null) MakingTimings(total, true, steps.mapIndexed { i, s -> MakingTimings.Step(i + 1, s.finished, s.seconds) }, whole).save(session)
                    else MakingTimings.of(total, steps.map { it.finished to (it.seconds ?: 0.0) }, stages, core, video = film != null).save(session)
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
        subtitle.text = failed?.second ?: if (finished) "${Ui.seconds(total)} sürdü." else if (again) "Aynı ${if (film != null) "videodan" else "fotoğraflardan"}, bu telefonda. Bitince eskisinin yerini alır." else "Her şey bu telefonda yapılıyor; ${if (film != null) "videonuz" else "fotoğraflarınız"} telefondan çıkmaz."

        val running = failed == null && !finished
        val all = steps.sumOf { it.expected }
        val before = steps.take(current).sumOf { it.expected }
        val inStep = (now - stepBegan) / 1e9
        val inVideo = film != null && current == 0
        bar.fraction = if (finished) 1f else minOf((before + minOf(if (inVideo) videoShare * steps[current].expected else inStep, steps[current].expected * 0.95)) / all, 0.99).toFloat()
        bar.visibility = if (failed == null) View.VISIBLE else View.GONE
        elapsed.text = if (failed != null) "" else Ui.seconds(if (running) (now - began) / 1e9 else total)
        // The video's step goes by how much of it is done and how long that took.
        val left = (if (inVideo && videoShare > 0.08) inStep * (1 - videoShare) / videoShare else maxOf(steps[current].expected - inStep, 0.0)) + steps.drop(current + 1).sumOf { it.expected }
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
                footer.addView(Ui.primaryButton(context, "Yeni video", Icon.Kind.FILM).apply { setOnClickListener { onRetake() } }, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
                footer.addView(Ui.secondaryButton(context, if (film != null) "Aynı videoyla yeniden dene" else "Aynı fotoğraflarla yeniden dene").apply { setOnClickListener { run() } },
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
            active && index == first && photos.size > 1 -> "${step.running} (${minOf(photoIndex + 1, photos.size)}/${photos.size})"
            else -> step.running
        }
        addView(Ui.label(context, words, 16f, if (over || active) Ui.text(context) else Ui.secondary(context), bold = active).apply { setPadding(Ui.dp(context, 12), 0, 0, 0) },
            LayoutParams(0, WRAP_CONTENT, 1f))
        step.seconds?.let { addView(Ui.label(context, Ui.seconds(it), 13f, Ui.secondary(context))) }
    }
}
