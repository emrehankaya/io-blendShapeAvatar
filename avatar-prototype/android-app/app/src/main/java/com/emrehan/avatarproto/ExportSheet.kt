package com.emrehan.avatarproto

import android.app.Dialog
import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Outline
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.net.Uri
import android.os.Build
import android.provider.MediaStore
import android.util.Log
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.ViewOutlineProvider
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.VideoView
import com.emrehan.avatarproto.studio.Scenes
import com.emrehan.avatarproto.studio.SpeechModel
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import java.io.File
import java.util.Locale
import kotlin.concurrent.thread

/**
 * The sheet over the speaking avatar: choose the picture's shape, watch the video being made, then
 * look at it and pass it on (the iPhone app's ExportSheet.swift).
 *
 * The video is drawn off screen by the drawing engine, and one engine draws at a time: onWorking(true)
 * is called before the work starts (the screen takes its avatar away) and onWorking(false) when it
 * is over. start: a shape to begin making at once (for checks from a computer); dumpFrames: frames
 * whose drawn picture is also kept, see VideoExport.run.
 */
class ExportSheet(
    private val context: Context,
    private val shared: File,
    private val avatar: File,
    private val res: String,
    private val shapeNames: Array<String>,
    private val scene: String,
    private val sceneLabel: String,
    private val clipName: String,
    private val wav: File,
    private val look: VideoExport.Look,
    private val mute: Boolean = false,
    start: VideoExport.Shape? = null,
    private val dumpFrames: Set<Int> = emptySet(),
    private val onWorking: (Boolean) -> Unit,
    private val onMade: (File) -> Unit,
    private val onClosed: () -> Unit,
) {
    private enum class Phase { IDLE, WORKING, DONE, FAILED }

    // A window of its own over the whole screen: the sheet lies at its bottom, the rest dims the avatar.
    private val dialog = Dialog(context, android.R.style.Theme_Translucent_NoTitleBar)
    private val title = Ui.label(context, "", 22f, bold = true)
    private val close = Ui.iconButton(context, Icon.Kind.CLOSE, Ui.subtle(context), Ui.secondary(context), 32, "Kapat")
    private val body = FrameLayout(context)
    private var phase = Phase.IDLE
    private var shape = start ?: VideoExport.Shape.PORTRAIT
    private var failure = ""
    private var outcome: VideoExport.Outcome? = null
    private var player: VideoView? = null
    private var clipSeconds = 0.0
    @Volatile private var stop = false
    private var stopReason: String? = null
    private var closed = false

    // The working phase's own views: they change while the video is being made.
    private var ring: Ring? = null
    private var frameLine: android.widget.TextView? = null
    private var remainingLine: android.widget.TextView? = null

    val isWorking: Boolean get() = phase == Phase.WORKING

    init {
        val gutter = Ui.dp(context, 20)
        val root = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            val r = Ui.dp(context, 24).toFloat()
            background = GradientDrawable().apply {
                setColor(Ui.background(context))
                cornerRadii = floatArrayOf(r, r, r, r, 0f, 0f, 0f, 0f)
            }
            setPadding(gutter, gutter, gutter, Ui.dp(context, 16))
            addView(LinearLayout(context).apply {
                gravity = Gravity.CENTER_VERTICAL
                addView(title, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
                addView(close.apply { setOnClickListener { if (!isWorking) dialog.dismiss() } }, LinearLayout.LayoutParams(Ui.dp(context, 32), Ui.dp(context, 32)))
            })
            addView(body, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 20) })
        }
        root.isClickable = true         // a touch on the sheet is not a touch beside it
        val bottom = root.paddingBottom
        val whole = FrameLayout(context).apply {
            setBackgroundColor(Color.argb(115, 0, 0, 0))
            setOnClickListener { if (!isWorking) dialog.dismiss() }
            addView(root, FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT, Gravity.BOTTOM))
            // The sheet runs under the navigation bar; its content keeps clear of it.
            setOnApplyWindowInsetsListener { _, insets ->
                if (Build.VERSION.SDK_INT >= 30) {
                    val bars = insets.getInsets(android.view.WindowInsets.Type.systemBars())
                    root.setPadding(root.paddingLeft, root.paddingTop, root.paddingRight, bottom + bars.bottom)
                }
                insets
            }
        }
        dialog.setContentView(whole)
        dialog.window?.apply {
            setLayout(MATCH_PARENT, MATCH_PARENT)
            if (Build.VERSION.SDK_INT >= 30) setDecorFitsSystemWindows(false)
            statusBarColor = Color.TRANSPARENT
            navigationBarColor = Color.TRANSPARENT
            setWindowAnimations(android.R.style.Animation_InputMethod)      // slides up from the bottom
        }
        dialog.setOnDismissListener {
            closed = true
            player?.stopPlayback()
            onClosed()
        }
        thread {
            val rate = IntArray(1)
            val samples = Native.wavSamples(wav.absolutePath, rate)
            if (samples != null && rate[0] > 0) body.post {
                clipSeconds = samples.size.toDouble() / rate[0]
                if (phase == Phase.IDLE) show()
            }
        }
        show()
        dialog.show()
        if (start != null) begin()
    }

    /** Gives up; the half-written file is removed. reason: shown afterwards when it was not the person's own choice. */
    fun cancel(reason: String? = null) {
        if (!isWorking) return
        stopReason = reason
        stop = true
    }

    fun dismiss() {
        cancel()
        dialog.dismiss()
    }

    private fun begin() {
        if (isWorking) return
        phase = Phase.WORKING
        outcome = null
        stop = false
        stopReason = null
        show()
        onWorking(true)
        val shape = shape
        val began = System.nanoTime()
        thread(name = "video-export") {
            var result: VideoExport.Outcome? = null
            var problem: String? = null
            var cancelled = false
            try {
                val closures = File(wav.parentFile, "$clipName.closures.json")
                val take = SpeechModel.take(res, wav, closures.takeIf { it.exists() }, "", DoubleArray(7))?.rows
                val rate = IntArray(1)
                val samples = Native.wavSamples(wav.absolutePath, rate)
                if (take == null || samples == null) throw VideoExport.Failure("Ses işlenemedi.")
                Scenes.ready(context, scene, res)
                result = VideoExport.run(avatar, res, scene, shapeNames, take, 30.0, samples, rate[0], shape,
                    VideoExport.file(shared, avatar, clipName, scene, shape), look, dumpFrames, VideoExport.checkFolder(shared)) { done, all ->
                    if (done % 3 == 0 || done == all) {
                        val elapsed = (System.nanoTime() - began) / 1e9
                        body.post { note(done, all, elapsed) }
                    }
                    !stop
                }
            } catch (e: VideoExport.Cancelled) {
                cancelled = true
            } catch (e: Exception) {
                problem = e.message ?: "Bilinmeyen hata"
            }
            result?.let {
                Log.i("AvatarProto", "VIDEO %s: %dx%d, %d frames, %.2f s of video in %.2f s (drawing %.2f s, encoding %.2f s), %.1f MB".format(
                    Locale.US, it.file.name, it.width, it.height, it.frames, it.seconds, it.took, it.secondsDrawing, it.secondsEncoding, it.bytes / 1048576.0))
            }
            if (problem != null) Log.i("AvatarProto", "VIDEO error: $problem")
            if (cancelled) Log.i("AvatarProto", "VIDEO cancelled")
            body.post {
                outcome = result
                val reason = stopReason
                phase = when {
                    result != null -> Phase.DONE
                    cancelled && reason == null -> Phase.IDLE
                    else -> Phase.FAILED
                }
                failure = problem ?: reason ?: ""
                result?.let { onMade(it.file) }
                onWorking(false)
                if (!closed) show()
            }
        }
    }

    private fun note(done: Int, all: Int, elapsed: Double) {
        if (!isWorking) return
        ring?.fraction = done.toFloat() / all
        frameLine?.text = "Kare $done / $all"
        val seconds = if (done >= 15) Math.ceil(elapsed / done * (all - done)).toInt() else null
        remainingLine?.text = when {
            seconds == null -> "Bitene kadar uygulamayı açık tutun"
            seconds <= 1 -> "Bitmek üzere"
            else -> "Yaklaşık $seconds sn kaldı · uygulamayı açık tutun"
        }
    }

    /** Puts up what belongs to the phase. */
    private fun show() {
        player?.stopPlayback()
        player = null
        ring = null
        body.removeAllViews()
        title.text = if (phase == Phase.DONE) "Video hazır" else "Video oluştur"
        close.alpha = if (isWorking) 0.4f else 1f
        dialog.setCancelable(!isWorking)
        body.addView(when (phase) {
            Phase.IDLE -> choosing()
            Phase.WORKING -> working()
            Phase.DONE -> finished()
            Phase.FAILED -> failed()
        }, FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
    }

    private fun column() = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }

    private fun rounded(view: View, radiusDp: Int) = view.apply {
        outlineProvider = object : ViewOutlineProvider() {
            override fun getOutline(v: View, outline: Outline) = outline.setRoundRect(0, 0, v.width, v.height, Ui.dp(context, radiusDp).toFloat())
        }
        clipToOutline = true
    }

    // ---- choosing

    private fun choosing() = column().apply {
        // What the video will show: the avatar, the clip, the scene.
        addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            background = Ui.rounded(Ui.subtle(context), Ui.dp(context, 16).toFloat())
            val pad = Ui.dp(context, 12)
            setPadding(pad, pad, pad, pad)
            addView(rounded(ImageView(context).apply {
                scaleType = ImageView.ScaleType.CENTER_CROP
                setBackgroundColor(Ui.subtle(context))
                File(avatar, "thumb.png").takeIf { it.exists() }?.let { setImageBitmap(BitmapFactory.decodeFile(it.absolutePath)) }
            }, 10), LinearLayout.LayoutParams(Ui.dp(context, 52), Ui.dp(context, 64)))
            addView(column().apply {
                addView(Ui.label(context, Ui.clipName(clipName), 17f, bold = true).apply { maxLines = 1 })
                addView(Ui.label(context, (if (clipSeconds > 0) Ui.clock(clipSeconds) + " · " else "") + "$sceneLabel sahnesi" + (look.head?.let { " · baş: " + it.turkish.lowercase(Locale("tr", "TR")) } ?: ""), 13f, Ui.secondary(context))
                    .apply { setPadding(0, Ui.dp(context, 3), 0, 0) })
            }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply { marginStart = Ui.dp(context, 14) })
        })
        addView(Ui.label(context, "Biçim", 15f, bold = true), LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 20) })
        val size = Ui.label(context, "", 13f, Ui.secondary(context))
        val cards = LinearLayout(context)
        fun fill() {
            cards.removeAllViews()
            for ((i, each) in VideoExport.Shape.entries.withIndex()) {
                cards.addView(ShapeCard(context, each, each == shape).apply {
                    setOnClickListener {
                        shape = each
                        fill()
                    }
                }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply { if (i > 0) marginStart = Ui.dp(context, 10) })
            }
            size.text = "${shape.width} × ${shape.height} · 30 kare/sn · sesli, MP4"
        }
        fill()
        addView(cards, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
        addView(size, LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
        addView(Ui.primaryButton(context, "Videoyu oluştur", Icon.Kind.FILM).apply { setOnClickListener { begin() } },
            LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 24) })
    }

    /** A shape to choose: the picture's outline to scale, its name and its ratio. */
    private class ShapeCard(context: Context, private val shape: VideoExport.Shape, private val chosen: Boolean) : LinearLayout(context) {
        init {
            orientation = VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            setPadding(0, Ui.dp(context, 14), 0, Ui.dp(context, 14))
            val ink = Ui.text(context)
            background = Ui.rounded(if (chosen) Ui.subtle(context) else 0, Ui.dp(context, 16).toFloat(),
                Color.argb(if (chosen) 230 else 36, Color.red(ink), Color.green(ink), Color.blue(ink)), Ui.dp(context, if (chosen) 2 else 1))
            isClickable = true
            contentDescription = "${shape.label}, ${shape.ratio}"
            isSelected = chosen
            addView(object : View(context) {
                private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
                override fun onDraw(canvas: Canvas) {
                    val scale = width.toFloat() / maxOf(shape.width, shape.height)
                    val w = shape.width * scale
                    val h = shape.height * scale
                    val box = RectF((width - w) / 2, (height - h) / 2, (width + w) / 2, (height + h) / 2)
                    paint.color = Color.argb(if (chosen) 230 else 36, Color.red(ink), Color.green(ink), Color.blue(ink))
                    canvas.drawRoundRect(box, Ui.dp(context, 5).toFloat(), Ui.dp(context, 5).toFloat(), paint)
                    val side = Ui.dp(context, 14)
                    Icon(Icon.Kind.PERSON, if (chosen) Ui.background(context) else Color.argb(115, Color.red(ink), Color.green(ink), Color.blue(ink))).apply {
                        setBounds((width - side) / 2, (height - side) / 2, (width + side) / 2, (height + side) / 2)
                        draw(canvas)
                    }
                }
            }, LayoutParams(Ui.dp(context, 44), Ui.dp(context, 44)))
            addView(Ui.label(context, shape.label, 15f, bold = true), LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 8) })
            addView(Ui.label(context, shape.ratio, 12f, Ui.secondary(context)), LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 2) })
        }
    }

    // ---- working

    /** How far the video is: a ring that closes, with the percentage inside. */
    private class Ring(context: Context) : View(context) {
        var fraction = 0f
            set(value) { field = value; invalidate() }
        private val track = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; color = Ui.subtle(context) }
        private val arc = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeCap = Paint.Cap.ROUND; color = Ui.text(context) }
        private val number = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            color = Ui.text(context)
            textAlign = Paint.Align.CENTER
            typeface = Typeface.create("sans-serif-medium", Typeface.BOLD)
            textSize = Ui.dp(context, 34).toFloat()
        }

        override fun onDraw(canvas: Canvas) {
            val stroke = Ui.dp(context, 10).toFloat()
            track.strokeWidth = stroke
            arc.strokeWidth = stroke
            val box = RectF(stroke / 2, stroke / 2, width - stroke / 2, height - stroke / 2)
            canvas.drawOval(box, track)
            canvas.drawArc(box, -90f, 360f * maxOf(fraction, 0.004f), false, arc)
            canvas.drawText("%${(fraction * 100).toInt()}", width / 2f, height / 2f - (number.ascent() + number.descent()) / 2, number)
        }
    }

    private fun working() = column().apply {
        gravity = Gravity.CENTER_HORIZONTAL
        val made = Ring(context)
        ring = made
        addView(made, LinearLayout.LayoutParams(Ui.dp(context, 148), Ui.dp(context, 148)).apply { topMargin = Ui.dp(context, 24) })
        frameLine = Ui.label(context, "Hazırlanıyor…", 17f, bold = true)
        addView(frameLine, LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 18) })
        remainingLine = Ui.label(context, "Bitene kadar uygulamayı açık tutun", 13f, Ui.secondary(context))
        addView(remainingLine, LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 4) })
        addView(Ui.secondaryButton(context, "Vazgeç").apply { setOnClickListener { cancel() } },
            LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 40) })
    }

    // ---- finished

    private fun finished() = column().apply {
        val made = outcome ?: return@apply
        // The video, playing over and over, in a box of its own shape.
        val screen = context.resources.displayMetrics
        val most = (screen.heightPixels * 0.36f).toInt()
        val across = screen.widthPixels - Ui.dp(context, 40)
        val height = minOf(most, across * made.height / made.width)
        val width = height * made.width / made.height
        val video = VideoView(context).apply {
            setVideoPath(made.file.absolutePath)
            setOnPreparedListener {
                it.isLooping = true
                if (mute) it.setVolume(0f, 0f)
                start()
            }
        }
        player = video
        addView(rounded(FrameLayout(context).apply {
            setBackgroundColor(Color.BLACK)
            addView(video, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT, Gravity.CENTER))
        }, 20), LinearLayout.LayoutParams(width, height).apply { gravity = Gravity.CENTER_HORIZONTAL })

        addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            val megabytes = "%.1f MB".format(Locale.US, made.bytes / 1048576.0).replace('.', ',')
            val facts = listOf(Ui.clock(made.seconds) to "süre", "${made.width}×${made.height}" to "boyut", megabytes to "dosya", Ui.seconds(made.took) to "hazırlandı")
            for ((i, fact) in facts.withIndex()) {
                if (i > 0) addView(View(context).apply { setBackgroundColor(Ui.subtle(context)) }, LinearLayout.LayoutParams(Ui.dp(context, 1), Ui.dp(context, 28)))
                addView(column().apply {
                    gravity = Gravity.CENTER_HORIZONTAL
                    addView(Ui.label(context, fact.first, 15f, bold = true).apply { maxLines = 1 })
                    addView(Ui.label(context, fact.second, 12f, Ui.secondary(context)).apply { setPadding(0, Ui.dp(context, 2), 0, 0) })
                }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
            }
        }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 16) })

        val note = Ui.label(context, "Video bu telefonda, uygulamanın kendi klasöründe durur. Paylaşmak ya da galeride görmek için aşağıdaki düğmeleri kullanın.",
            13f, Ui.secondary(context)).apply { setLineSpacing(0f, 1.2f) }
        addView(note, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 14) })
        val canSave = Build.VERSION.SDK_INT >= 29
        addView(Ui.primaryButton(context, "Paylaş", Icon.Kind.SHARE).apply {
            alpha = if (canSave) 1f else 0.4f
            setOnClickListener {
                if (share(context, made.file)) note.text = "Videonun bir kopyası galeriye (Movies › Avatar Prototip) kaydedildi."
            }
        }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 14) })
        addView(LinearLayout(context).apply {
            addView(Ui.secondaryButton(context, "Galeriye kaydet", Icon.Kind.SAVE).apply {
                setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 15f)
                maxLines = 1
                alpha = if (canSave) 1f else 0.4f
                setOnClickListener {
                    if (inGallery(context, made.file) != null) {
                        note.text = "Galeriye kaydedildi: Movies › Avatar Prototip › ${made.file.name}"
                        text = "Kaydedildi"
                    }
                }
            }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
            addView(Ui.secondaryButton(context, "Başka biçim").apply {
                setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 15f)
                maxLines = 1
                setOnClickListener {
                    phase = Phase.IDLE
                    outcome = null
                    show()
                }
            }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply { marginStart = Ui.dp(context, 10) })
        }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
    }

    // ---- failed

    private fun failed() = column().apply {
        gravity = Gravity.CENTER_HORIZONTAL
        addView(View(context).apply { background = Icon(Icon.Kind.WARNING, Ui.caution) },
            LinearLayout.LayoutParams(Ui.dp(context, 44), Ui.dp(context, 44)).apply { topMargin = Ui.dp(context, 24) })
        addView(Ui.label(context, "Video oluşturulamadı", 17f, bold = true), LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 14) })
        addView(Ui.label(context, failure, 13f, Ui.secondary(context)).apply { gravity = Gravity.CENTER; setLineSpacing(0f, 1.2f) },
            LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 6) })
        addView(Ui.primaryButton(context, "Yeniden dene", Icon.Kind.RETRY).apply { setOnClickListener { begin() } },
            LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 32) })
        addView(Ui.secondaryButton(context, "Biçim seçimine dön").apply {
            setOnClickListener {
                phase = Phase.IDLE
                show()
            }
        }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
    }

    companion object {
        private val saved = HashMap<String, Uri>()          // the videos' copies among the phone's videos, by file

        /**
         * The finished video's copy among the phone's own videos (Movies/Avatar Prototip), made the first time it is
         * asked for: other apps can be handed that copy, the app's own folder is closed to them. Null when it could
         * not be made (and on Android 9, where this needs a permission the app does not ask for).
         */
        private fun inGallery(context: Context, file: File): Uri? {
            saved[file.path + file.lastModified()]?.let { return it }
            if (Build.VERSION.SDK_INT < 29) return null
            val resolver = context.contentResolver
            val uri = resolver.insert(MediaStore.Video.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY), ContentValues().apply {
                put(MediaStore.Video.Media.DISPLAY_NAME, file.name)
                put(MediaStore.Video.Media.MIME_TYPE, "video/mp4")
                put(MediaStore.Video.Media.RELATIVE_PATH, "Movies/Avatar Prototip")
                put(MediaStore.Video.Media.IS_PENDING, 1)
            }) ?: return null
            return try {
                resolver.openOutputStream(uri)?.use { out -> file.inputStream().use { it.copyTo(out) } } ?: throw IllegalStateException("no stream")
                resolver.update(uri, ContentValues().apply { put(MediaStore.Video.Media.IS_PENDING, 0) }, null, null)
                saved[file.path + file.lastModified()] = uri
                uri
            } catch (e: Exception) {
                Log.i("AvatarProto", "VIDEO could not be copied to the gallery: ${e.message}")
                runCatching { resolver.delete(uri, null, null) }
                null
            }
        }

        /** Offers a finished video to the phone's other apps, by way of its copy in the gallery. False when that cannot be made. */
        fun share(context: Context, file: File): Boolean {
            val uri = inGallery(context, file) ?: return false
            context.startActivity(Intent.createChooser(Intent(Intent.ACTION_SEND).apply {
                type = "video/mp4"
                putExtra(Intent.EXTRA_STREAM, uri)
                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
            }, "Avatar videosu"))
            return true
        }
    }
}
