package com.emrehan.avatarproto

import android.app.AlertDialog
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import java.io.File
import kotlin.concurrent.thread

/**
 * The avatar, full screen, with the scene on top and the voice underneath (the iPhone app's
 * SpeakingScreen.swift). A clip's weights come from the shared C++ code (mel spectrogram, the
 * lip-sync network, jaw gain, smoothing, M/B/P closures when <clip>.closures.json lies next to
 * the .wav); the frame shown follows the sound. With "Parça parça gelsin (akış)" on, the clip is
 * handed over in pieces as a voice service would send it, and the avatar starts speaking while
 * the rest is still on its way (SpeechStream.kt).
 *
 * clips: speech clips by name. autoplay: a clip to speak as soon as the screen opens (for checks
 * from a computer); volume 0 plays it silently; dump, when not empty, receives the take as a pack
 * for tools/compare_speech.py. streamed: the clip arrives in pieces; stall: sending stops for a
 * second and a half, three seconds in (a bad connection). shared: the app's folder (videos go to
 * its Videolar). video: opens the video sheet and starts making one of that shape; videoFrames:
 * frames of it whose drawn picture is also kept (VideoExport.run). overlay, clay: the filters the
 * screen opens with (what is laid over the face; the head without its photographs).
 */
class SpeakingScreen(
    context: Context,
    private val avatar: File,
    private val res: String,
    private val shapeNames: Array<String>,
    private val clips: Map<String, File>,
    private val go: Navigator,
    autoplay: String? = null,
    private val volume: Float = 1f,
    private val dump: String = "",
    startMirror: Boolean = false,
    private var streamed: Boolean = false,
    private val stall: Boolean = false,
    private val shared: File = avatar,
    video: VideoExport.Shape? = null,
    private val videoFrames: Set<Int> = emptySet(),
    private var overlay: FaceOverlayView.Kind = FaceOverlayView.Kind.NONE,
    private var clay: Boolean = false,
    private val mirrorPictures: String? = null,     // the mirror follows the stored pictures in <shared>/<this> and leaves the camera shut
    private val cameraTest: String? = null,         // with mirrorPictures: the camera runs as well, unlooked at (LiveFace.runCamera)
    private val quality: String = "",               // job lines for a lighter drawing ("msaa 1\nshadowtype pcf")
) : LinearLayout(context) {
    private val scenes = listOf("ev" to "Ev", "ofis" to "Ofis", "dis" to "Dış mekân", "studyo" to "Stüdyo")
    private var scene = "ev"
    private var clip: String? = autoplay ?: clips.keys.firstOrNull()
    private var prepared: String? = null
    private var frames: Array<FloatArray>? = null
    private var playback: SpeechPlayback? = null
    private var stream: StreamPlayback? = null          // the clip that is arriving in pieces right now
    private var streamer: ClipStreamer? = null
    private val overlayView = FaceOverlayView(context, shapeNames)
    private val filterSlot = FrameLayout(context)       // the filters' button, under the scenes
    private var insetTop = 0
    private var exportSheet: ExportSheet? = null         // the video sheet, while it is up
    private var exporting = false                       // a video is being drawn off screen: the avatar on screen has made way for it
    private val still = android.widget.ImageView(context).apply {
        scaleType = android.widget.ImageView.ScaleType.CENTER_CROP
        setColorFilter(Color.argb(115, 0, 0, 0), android.graphics.PorterDuff.Mode.SRC_ATOP)
        visibility = View.GONE
    }
    private var streamLength = 0.0                      // of the clip being streamed (the stand-in for a network knows it; a real stream would not)
    private var busy = false
    private var problem: String? = null
    private var detail = ""
    private var closed = false

    private val stage = FrameLayout(context)
    private var avatarView: AvatarView? = null
    private val sceneRow = LinearLayout(context)
    private val title = Ui.label(context, "", 17f, bold = true).apply { maxLines = 1 }
    private val streamBadge = Ui.label(context, "Akış", 11f, bold = true).apply {
        background = Ui.rounded(Ui.subtle(context), Ui.dp(context, 10).toFloat())
        setPadding(Ui.dp(context, 7), Ui.dp(context, 2), Ui.dp(context, 7), Ui.dp(context, 2))
    }
    private val status = Ui.label(context, "", 13f, Ui.secondary(context)).apply { maxLines = 2 }
    private val time = Ui.label(context, "", 13f, Ui.secondary(context))
    private val bar = Bar(context)
    private val play = Ui.iconButton(context, Icon.Kind.PLAY, Ui.text(context), Ui.background(context), 64, "Konuştur")
    private val ticker = Handler(Looper.getMainLooper())
    private lateinit var topBar: LinearLayout
    private lateinit var panel: LinearLayout

    // The mirror: the avatar does what the person's own face does, live.
    private var mirror = false
    private var liveFace: LiveFace? = null
    private var tracking = false
    private var mirrorProblem: String? = null
    // The camera takes graphics power from the drawing (on a Galaxy A56 the same avatar is drawn at under a third of
    // the rate while the camera runs, whatever the camera is asked for). When the mirror's drawing stays under 28
    // pictures a second it is drawn lighter (no MSAA, plain shadows) until the mirror is left.
    private var lighter = false
    private var slowSeconds = 0
    private var paceSeen = 0
    private val modeRow = LinearLayout(context)
    private val voiceControls = LinearLayout(context).apply { orientation = VERTICAL }
    private val mirrorControls = LinearLayout(context).apply { orientation = VERTICAL }
    private val mirrorTitle = Ui.label(context, "", 17f, bold = true)
    private val mirrorDetail = Ui.label(context, "", 13f, Ui.secondary(context)).apply { setLineSpacing(0f, 1.2f) }
    private val selfView = FrameLayout(context)         // the small camera picture under the back button
    private val restButton = Ui.chip(context, "Nötrle", Ui.subtle(context), Ui.text(context), Icon.Kind.TARGET, 44)
    private val recordButton = Ui.chip(context, "Hareketi kaydet", Ui.subtle(context), Ui.text(context), Icon.Kind.RECORD, 44)
    private var shownMode = ""                          // what showMode last drew, so that the ticker redraws only on a change

    /** The avatar runs under the status bar and the panel under the navigation bar; their contents keep clear of them. */
    fun setInsets(top: Int, bottom: Int) {
        insetTop = top
        (filterSlot.layoutParams as FrameLayout.LayoutParams).setMargins(0, top + Ui.dp(context, 60), Ui.dp(context, 16), 0)
        placeOverlay()
        (selfView.layoutParams as FrameLayout.LayoutParams).setMargins(Ui.dp(context, 16), top + Ui.dp(context, 64), 0, 0)
        topBar.setPadding(topBar.paddingLeft, Ui.dp(context, 8) + top, topBar.paddingRight, 0)
        panel.setPadding(panel.paddingLeft, panel.paddingTop, panel.paddingRight, Ui.dp(context, 14) + bottom)
    }

    /** A thin progress line: how much has been heard (dark) and, for a streamed clip, how much has arrived (pale). */
    private class Bar(context: Context) : View(context) {
        var fraction = 0f
            set(value) { field = value; invalidate() }
        var arrived = 0f
            set(value) { field = value; invalidate() }
        private val track = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.subtle(context) }
        private val pale = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.text(context); alpha = 70 }
        private val fill = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Ui.text(context) }

        override fun onDraw(canvas: Canvas) {
            val r = height / 2f
            canvas.drawRoundRect(0f, 0f, width.toFloat(), height.toFloat(), r, r, track)
            if (arrived > 0) canvas.drawRoundRect(0f, 0f, maxOf(width * arrived, height.toFloat()), height.toFloat(), r, r, pale)
            if (fraction > 0) canvas.drawRoundRect(0f, 0f, maxOf(width * fraction, height.toFloat()), height.toFloat(), r, r, fill)
        }
    }

    init {
        orientation = VERTICAL
        setBackgroundColor(Color.BLACK)
        keepScreenOn = true

        // The avatar with the back button and the scenes on top of it.
        val top = LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            setPadding(Ui.dp(context, 16), Ui.dp(context, 8), Ui.dp(context, 16), 0)
            addView(Ui.iconButton(context, Icon.Kind.BACK, Color.argb(120, 0, 0, 0), Color.WHITE, 40, "Geri").apply { setOnClickListener { go.home() } },
                LayoutParams(Ui.dp(context, 40), Ui.dp(context, 40)))
            addView(Ui.iconButton(context, Icon.Kind.CAMERA, Color.argb(120, 0, 0, 0), Color.WHITE, 40, "Yeni çekim").apply { setOnClickListener { go.capture() } },
                LayoutParams(Ui.dp(context, 40), Ui.dp(context, 40)).apply { marginStart = Ui.dp(context, 8) })
            addView(View(context), LayoutParams(0, 1, 1f))
            addView(sceneRow)
        }
        topBar = top
        stage.addView(still, 0, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
        stage.addView(overlayView, 1, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
        stage.addView(filterSlot, FrameLayout.LayoutParams(Ui.dp(context, 40), Ui.dp(context, 40), Gravity.TOP or Gravity.END))
        showFilters()
        stage.addView(top, FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT, Gravity.TOP))
        addView(stage, LayoutParams(MATCH_PARENT, 0, 1f))
        showAvatar()

        // The voice: which clip, how far along, and the buttons.
        val gutter = Ui.dp(context, 20)
        panel = LinearLayout(context).apply {
            orientation = VERTICAL
            val r = Ui.dp(context, 24).toFloat()
            background = android.graphics.drawable.GradientDrawable().apply {
                setColor(Ui.background(context))
                cornerRadii = floatArrayOf(r, r, r, r, 0f, 0f, 0f, 0f)
            }
            setPadding(gutter, Ui.dp(context, 18), gutter, Ui.dp(context, 14))
            // Voice or mirror.
            addView(modeRow.apply { background = Ui.rounded(Ui.subtle(context), Ui.dp(context, 20).toFloat()) },
                LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { bottomMargin = Ui.dp(context, 14) })
            voiceControls.addView(LinearLayout(context).apply {
                addView(LinearLayout(context).apply {
                    orientation = VERTICAL
                    addView(LinearLayout(context).apply {
                        gravity = Gravity.CENTER_VERTICAL
                        addView(title, LayoutParams(WRAP_CONTENT, WRAP_CONTENT, 0f))
                        addView(streamBadge, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginStart = Ui.dp(context, 8) })
                    })
                    addView(status.apply { setPadding(0, Ui.dp(context, 3), 0, 0) })
                }, LayoutParams(0, WRAP_CONTENT, 1f))
                addView(time)
            })
            voiceControls.addView(bar, LayoutParams(MATCH_PARENT, Ui.dp(context, 4)).apply { topMargin = Ui.dp(context, 10) })
            voiceControls.addView(FrameLayout(context).apply {
                addView(Ui.chip(context, "Ses seç", Ui.subtle(context), Ui.text(context), Icon.Kind.SOUND, 44).apply { setOnClickListener { chooseClip() } },
                    FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.START or Gravity.CENTER_VERTICAL))
                addView(play.apply { setOnClickListener { toggle() } }, FrameLayout.LayoutParams(Ui.dp(context, 64), Ui.dp(context, 64), Gravity.CENTER))
                addView(Ui.chip(context, "Video", Ui.subtle(context), Ui.text(context), Icon.Kind.FILM, 44).apply { setOnClickListener { openExport() } },
                    FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.END or Gravity.CENTER_VERTICAL))
            }, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 14) })
            addView(voiceControls)
            // The mirror: the lines say whether the face is being followed; "Nötrle" takes the face as it is now for
            // the resting face, the second button records what the tracker and the avatar do (for finding faults).
            mirrorControls.addView(mirrorTitle)
            mirrorControls.addView(mirrorDetail, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 4) })
            mirrorControls.addView(LinearLayout(context).apply {
                addView(restButton.apply { setOnClickListener { liveFace?.measureRest(); showMode() } }, LayoutParams(0, WRAP_CONTENT, 1f))
                addView(recordButton.apply {
                    setOnClickListener {
                        val face = liveFace ?: return@setOnClickListener
                        if (face.recording) face.stopRecording() else face.startRecording()
                        showMode()
                    }
                }, LayoutParams(0, WRAP_CONTENT, 1.4f).apply { marginStart = Ui.dp(context, 8) })
            }, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 14) })
            addView(mirrorControls)
        }
        stage.addView(selfView, FrameLayout.LayoutParams(Ui.dp(context, 84), Ui.dp(context, 112), Gravity.TOP or Gravity.START))
        selfView.visibility = View.GONE
        addView(panel, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = -Ui.dp(context, 24) })

        refresh()
        ticker.post(object : Runnable {
            override fun run() {
                if (closed) return
                refresh()
                if (mirror) showMode()          // the resting face's measuring and a recording's length change by themselves
                if (mirror) watchPace()
                ticker.postDelayed(this, 100)
            }
        })
        if (video != null) post { openExport(video) }
        else if (autoplay != null) { if (streamed) startStream(autoplay) else speak(autoplay) }
        showMode()
        if (startMirror) setMirror(true)
    }

    /** The callouts of the filters keep below what the screen puts on top of the avatar (the bars, the camera's small picture). */
    private fun placeOverlay() {
        overlayView.topLeft = (insetTop + Ui.dp(context, if (mirror) 186 else 64)).toFloat()
        overlayView.topRight = (insetTop + Ui.dp(context, 112)).toFloat()
        overlayView.invalidate()
    }

    /** The filters' button (white while a filter is on) and what the avatar's view hands to the overlay. */
    private fun showFilters() {
        val active = overlay != FaceOverlayView.Kind.NONE || clay
        filterSlot.removeAllViews()
        filterSlot.addView(Ui.iconButton(context, Icon.Kind.LAYERS, if (active) Color.WHITE else Color.argb(120, 0, 0, 0),
            if (active) Color.BLACK else Color.WHITE, 40, "Filtreler").apply { setOnClickListener { chooseFilters(it) } },
            FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
        overlayView.kind = overlay
        val shown = overlayView
        avatarView?.onDrawn = if (overlay != FaceOverlayView.Kind.NONE) { weights, anchors -> shown.feed(weights, anchors) } else null
    }

    /** Filters: what to lay over the avatar, or how to draw it, to see how its face is being driven. */
    private fun chooseFilters(anchor: View) {
        val menu = android.widget.PopupMenu(context, anchor, Gravity.END)
        menu.menu.add(0, 1, 0, "Blendshape noktaları").setCheckable(true).isChecked = overlay == FaceOverlayView.Kind.POINTS
        menu.menu.add(0, 2, 1, "Tüm değerler").setCheckable(true).isChecked = overlay == FaceOverlayView.Kind.VALUES
        menu.menu.add(1, 3, 2, "Yalnız şekil (fotoğrafsız)").setCheckable(true).isChecked = clay
        menu.setOnMenuItemClickListener { item ->
            when (item.itemId) {
                1 -> overlay = if (overlay == FaceOverlayView.Kind.POINTS) FaceOverlayView.Kind.NONE else FaceOverlayView.Kind.POINTS
                2 -> overlay = if (overlay == FaceOverlayView.Kind.VALUES) FaceOverlayView.Kind.NONE else FaceOverlayView.Kind.VALUES
                3 -> {
                    clay = !clay
                    showAvatar()
                }
            }
            showFilters()
            true
        }
        menu.show()
    }

    /** The app is leaving the screen: drawing off screen is not allowed then, and the camera is let go. */
    fun paused() {
        exportSheet?.cancel("Uygulama arka plana alındığı için video yarıda kaldı.")
        if (mirror) setMirror(false)
    }

    /** The video sheet for the chosen clip and scene. start: a shape to begin making at once. */
    private fun openExport(start: VideoExport.Shape? = null) {
        val name = clip ?: return
        val wav = clips[name] ?: return
        if (busy || mirror || exportSheet != null) return
        stopSpeech()
        refresh()
        exportSheet = ExportSheet(context, shared, avatar, res, shapeNames, scene, scenes.first { it.first == scene }.second, name, wav,
            mute = volume == 0f, start = start, dumpFrames = videoFrames, onWorking = { setExporting(it) }, onClosed = { exportSheet = null })
    }

    /**
     * A video is being drawn off screen (true) or that is over (false): one drawing engine draws at a time, so the
     * avatar on screen makes way and its still picture stands in.
     */
    private fun setExporting(on: Boolean) {
        exporting = on
        if (on) {
            avatarView?.let {
                stage.removeView(it)
                it.shutdown()
            }
            avatarView = null
            File(avatar, "thumb.png").takeIf { it.exists() }?.let { still.setImageBitmap(android.graphics.BitmapFactory.decodeFile(it.absolutePath)) }
            still.visibility = View.VISIBLE
        } else {
            still.visibility = View.GONE
            if (!closed) showAvatar()
        }
    }

    /** The camera permission was given after the mirror asked for it. */
    fun cameraGranted() {
        if (mirror) startMirror()
    }

    /** Switches between the voice (false) and the mirror (true): they do not run together. */
    private fun setMirror(on: Boolean) {
        if (mirror == on) return
        mirror = on
        if (on) {
            stopSpeech()
            if (mirrorPictures != null || context.checkSelfPermission(android.Manifest.permission.CAMERA) == android.content.pm.PackageManager.PERMISSION_GRANTED) {
                startMirror()
            } else {
                mirrorProblem = "Canlı ayna için kamera izni gerekir"
                (context as? android.app.Activity)?.requestPermissions(arrayOf(android.Manifest.permission.CAMERA), 2)
            }
        } else {
            stopMirror()
        }
        showMode()
    }

    private fun startMirror() {
        stopMirror()
        mirrorProblem = null
        val face = LiveFace(context)
        liveFace = face
        val follow = { seen: Boolean, problem: String? ->
            tracking = seen
            if (problem != null) mirrorProblem = problem
            showMode()
        }
        selfView.removeAllViews()
        if (mirrorPictures != null) {
            face.startFromPictures(File(shared, mirrorPictures), follow)
            if (cameraTest != null) {
                val preview = if (cameraTest == "pictures") null else android.view.SurfaceView(context).apply { setZOrderMediaOverlay(true) }
                if (preview != null) {
                    selfView.addView(preview, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
                    selfView.visibility = View.VISIBLE
                }
                face.runCamera(cameraTest, preview)
            }
        } else {
            // The small picture of what the camera sees; it lies over the avatar's own drawing surface.
            val preview = android.view.SurfaceView(context).apply { setZOrderMediaOverlay(true) }
            selfView.addView(preview, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
            selfView.visibility = View.VISIBLE
            face.start(preview, follow)
        }
        avatarView?.live = { face.latest }
        avatarView?.onLiveWeights = { face.noteAvatar(it) }
        showMode()
    }

    /** Once a second of mirror: is the avatar being drawn often enough with the camera on? (see `lighter`) */
    private fun watchPace() {
        val face = liveFace ?: return
        if (lighter || exporting || face.paceStamp == paceSeen) return
        paceSeen = face.paceStamp
        slowSeconds = if (paceSeen > 2 && face.drawnPerSecond < 28f) slowSeconds + 1 else 0     // the first seconds are the camera starting
        if (slowSeconds < 2) return
        Log.i("AvatarProto", "LIVE the avatar is drawn %.0f times a second with the camera on: drawn lighter from here on".format(face.drawnPerSecond))
        lighter = true
        showAvatar()
    }

    private fun stopMirror() {
        slowSeconds = 0
        paceSeen = 0
        if (lighter) {
            lighter = false
            if (!closed) showAvatar()
        }
        avatarView?.live = null
        avatarView?.onLiveWeights = null
        liveFace?.close()
        liveFace = null
        tracking = false
        selfView.removeAllViews()
        selfView.visibility = View.GONE
    }

    /** Brings the mode switch and the panel under it up to date. */
    private fun showMode() {
        val face = liveFace
        val measuring = face?.measuringRest == true
        val recording = face?.recording == true
        val state = "$mirror $tracking $mirrorProblem $measuring $recording ${if (recording) face?.recordedSeconds?.toInt() else face?.lastRecording?.first?.name}"
        if (state == shownMode) return
        shownMode = state
        placeOverlay()
        modeRow.removeAllViews()
        for ((name, on) in listOf("Ses" to false, "Canlı" to true)) {
            val chosen = mirror == on
            modeRow.addView(Ui.chip(context, name, if (chosen) Ui.text(context) else 0, if (chosen) Ui.background(context) else Ui.text(context), heightDp = 40).apply {
                setOnClickListener { setMirror(on) }
            }, LayoutParams(0, WRAP_CONTENT, 1f))
        }
        voiceControls.visibility = if (mirror) View.GONE else View.VISIBLE
        mirrorControls.visibility = if (mirror) View.VISIBLE else View.GONE
        mirrorTitle.text = mirrorProblem ?: if (measuring) "Rahat bir yüzle bakın…" else if (tracking) "Yüzünüz izleniyor" else "Yüzünüzü kameraya gösterin"
        mirrorTitle.setTextColor(if (mirrorProblem != null) Ui.caution else Ui.text(context))
        val last = face?.lastRecording
        mirrorDetail.text = when {
            mirrorProblem != null -> "Canlı ayna şu an kullanılamıyor."
            measuring -> "Dinlenen yüzünüz ölçülüyor (1–2 sn); avatar bunu sıfır sayacak."
            recording -> "Hareketiniz ve küçük kamera görüntüleri kaydediliyor (${face?.recordedSeconds?.toInt() ?: 0} sn); bitirmek için \"Kaydı bitir\"e dokunun."
            last != null -> "Kayıt saklandı: ${last.first.name} (${Ui.seconds(last.second)}, ${last.third} ölçüm). Yalnızca bu telefonda durur."
            else -> "Avatar, yüz ifadenizi aynadaki gibi izler. Yüzünüz rahatken avatar rahat durmuyorsa \"Nötrle\"ye basın."
        }
        restButton.alpha = if (mirrorProblem != null || !tracking || measuring) 0.4f else 1f
        restButton.isEnabled = mirrorProblem == null && tracking && !measuring
        recordButton.text = if (recording) "Kaydı bitir" else "Hareketi kaydet"
        recordButton.alpha = if (mirrorProblem != null || face == null) 0.4f else 1f
        selfView.foreground = Ui.rounded(0, 0f, if (tracking) Ui.good else android.graphics.Color.argb(128, 255, 255, 255), Ui.dp(context, 2))
    }

    /** Stops the sound and the drawing; call when the screen is left. */
    fun close() {
        closed = true
        ticker.removeCallbacksAndMessages(null)
        stopMirror()
        stopSpeech()
        exportSheet?.dismiss()
        playback?.release()
        playback = null
        avatarView?.shutdown()
        avatarView = null
    }

    /** (Re)builds the drawing for the chosen scene; the take and the sound carry over. */
    private fun showAvatar() {
        if (exporting) return
        avatarView?.let {
            stage.removeView(it)
            it.shutdown()
        }
        val voice = playback
        val view = AvatarView(context, avatar.absolutePath, res, scene, frames, shapeNames, quality = listOf(quality, if (clay) "clay 1" else "", if (lighter) "msaa 1\nshadowtype pcf" else "").filter { it.isNotEmpty() }.joinToString("\n"),
            force = true, clock = { voice?.seconds() })
        avatarView = view
        if (overlay != FaceOverlayView.Kind.NONE) {
            val shown = overlayView
            view.onDrawn = { weights, anchors -> shown.feed(weights, anchors) }
        }
        liveFace?.let { face ->
            view.live = { face.latest }
            view.onLiveWeights = { face.noteAvatar(it) }
        }
        stream?.let { view.setStream(it) }
        stage.addView(view, 0, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
        sceneRow.removeAllViews()
        for ((key, name) in scenes) {
            val chosen = key == scene
            sceneRow.addView(Ui.chip(context, name, if (chosen) Color.WHITE else Color.argb(120, 0, 0, 0), if (chosen) Color.BLACK else Color.WHITE).apply {
                setOnClickListener {
                    if (scene != key) {
                        scene = key
                        showAvatar()
                    }
                }
            }, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginStart = Ui.dp(context, 6) })
        }
    }

    /** The big button: prepare and play the chosen clip, pause it, pick it up again, or play it once more. */
    private fun toggle() {
        val name = clip ?: return
        if (busy) return
        if (streamed) {
            if (stream?.isActive == true) stopSpeech() else startStream(name)
            return refresh()
        }
        val voice = playback
        if (voice != null && prepared == name) {
            when {
                voice.isPaused -> voice.resume()
                voice.isPlaying -> voice.pause()
                else -> voice.play()
            }
            refresh()
        } else {
            speak(name)
        }
    }

    /** The clips to choose from and, under them, whether the clip should arrive in pieces. */
    private fun chooseClip() {
        if (busy) return
        val names = clips.keys.toList()
        if (names.isEmpty()) return
        val pad = Ui.dp(context, 24)
        val list = LinearLayout(context).apply {
            orientation = VERTICAL
            setPadding(0, Ui.dp(context, 8), 0, Ui.dp(context, 8))
        }
        val dialog = AlertDialog.Builder(context).setTitle("Ses seçin").setView(android.widget.ScrollView(context).apply { addView(list) })
            .setNegativeButton("Kapat", null).create()
        for (name in names) {
            val chosen = name == clip
            list.addView(LinearLayout(context).apply {
                gravity = Gravity.CENTER_VERTICAL
                minimumHeight = Ui.dp(context, 48)
                setPadding(pad, 0, pad, 0)
                background = Ui.pressable(0, 0f, Ui.dark(context))
                addView(Ui.label(context, Ui.clipName(name), 16f, bold = chosen), LayoutParams(0, WRAP_CONTENT, 1f))
                if (chosen) addView(View(context).apply { background = Icon(Icon.Kind.CHECK, Ui.text(context)) }, LayoutParams(Ui.dp(context, 18), Ui.dp(context, 18)))
                setOnClickListener {
                    dialog.dismiss()
                    clip = name
                    if (streamed) startStream(name) else speak(name)
                }
            })
        }
        list.addView(View(context).apply { setBackgroundColor(Ui.subtle(context)) },
            LayoutParams(MATCH_PARENT, Ui.dp(context, 1)).apply { topMargin = Ui.dp(context, 8); bottomMargin = Ui.dp(context, 8) })
        list.addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            setPadding(pad, Ui.dp(context, 6), pad, Ui.dp(context, 6))
            addView(LinearLayout(context).apply {
                orientation = VERTICAL
                addView(Ui.label(context, "Parça parça gelsin (akış)", 16f))
                addView(Ui.label(context, "Ses, bir ses hizmetinden geliyormuş gibi parçalar hâlinde verilir; avatar tamamını beklemeden konuşur.", 13f, Ui.secondary(context))
                    .apply { setPadding(0, Ui.dp(context, 2), 0, 0) })
            }, LayoutParams(0, WRAP_CONTENT, 1f))
            addView(android.widget.Switch(context).apply {
                isChecked = streamed
                setOnCheckedChangeListener { _, on ->
                    if (streamed != on) {
                        stopSpeech()
                        streamed = on
                        refresh()
                    }
                }
            }, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginStart = Ui.dp(context, 12) })
        })
        dialog.show()
    }

    /** Silences whatever is speaking: a clip that is playing, a clip that is arriving in pieces. */
    private fun stopSpeech() {
        playback?.stop()
        streamer?.cancel()
        streamer = null
        val was = stream
        stream = null
        was?.stop()
        if (was != null) avatarView?.setStream(null)
    }

    /** The clip as a stream: pieces of a tenth of a second, a little faster than they are heard. */
    private fun startStream(name: String) {
        val wav = clips[name]
        if (wav == null) {
            problem = "'$name' adında bir ses yok"
            return refresh()
        }
        stopSpeech()
        busy = true
        problem = null
        clip = name
        refresh()
        thread {
            val rate = IntArray(1)
            val samples = Native.wavSamples(wav.absolutePath, rate)
            val source = samples?.let { runCatching { SpeechStream(res, rate[0].toDouble(), shapeNames, File(wav.parentFile, "$name.closures.json")) }.getOrNull() }
            post {
                busy = false
                if (closed || samples == null || source == null || !streamed || mirror) {
                    source?.close()
                    if (!closed && (samples == null || source == null)) {
                        problem = "Ses akışı başlatılamadı"
                        Log.i("AvatarProto", "STREAM error: $name could not be started (see the lines above)")
                        refresh()
                    }
                    return@post
                }
                val player = StreamPlayback(rate[0], source.fps, source.width, volume)
                player.onEnd = {
                    post {
                        if (stream === player) {
                            stream = null
                            streamer = null
                            avatarView?.setStream(null)
                            refresh()
                        }
                    }
                }
                val sender = ClipStreamer()
                streamLength = samples.size.toDouble() / rate[0]
                stream = player
                streamer = sender
                avatarView?.setStream(player)
                Log.i("AvatarProto", "STREAM %s: %.2f s of sound in pieces; frames trail the sound by %.2f s".format(name, streamLength, source.lookahead))
                sender.start(samples, rate[0], source, player, stallAt = if (stall) 3.0 else null)
                refresh()
            }
        }
    }

    /** Works the clip's weights out in the background, then plays it. */
    private fun speak(name: String) {
        val wav = clips[name]
        if (wav == null) {
            problem = "'$name' adında bir ses yok"
            return refresh()
        }
        playback?.stop()
        busy = true
        problem = null
        clip = name
        refresh()
        thread {
            val closures = File(wav.parentFile, "$name.closures.json")
            val info = DoubleArray(7)
            val started = System.nanoTime()
            val flat = Native.speechFromWav("$res/speech_model.pack", wav.absolutePath, if (closures.exists()) closures.absolutePath else "",
                "$res/blendshapes.txt", "$res/rig.txt", "$res/speech_model.txt", dump, info)
            val rate = IntArray(1)
            val samples = flat?.let { Native.wavSamples(wav.absolutePath, rate) }
            post {
                busy = false
                if (closed) return@post
                if (flat == null || samples == null) {
                    problem = "Ses işlenemedi"
                    Log.i("AvatarProto", "SPEECH error: $name could not be prepared (see the lines above)")
                    return@post refresh()
                }
                val count = info[0].toInt()
                val width = info[1].toInt()
                Log.i("AvatarProto", "SPEECH %s: %.2f s ses, %d kare, çene kazancı %.3f, %d kapanma; mel %.0f ms, model %.0f ms, toplam %.0f ms".format(
                    name, info[6], count, info[2], info[3].toInt(), info[4] * 1000, info[5] * 1000, (System.nanoTime() - started) / 1e6))
                val take = Array(count) { f -> flat.copyOfRange(f * width, (f + 1) * width) }
                playback?.release()
                val voice = SpeechPlayback(samples, rate[0], volume)
                playback = voice
                frames = take
                prepared = name
                detail = if (info[3] > 0) "${info[3].toInt()} dudak kapanması işaretli" else "Dudak kapanması verisi yok"
                avatarView?.setSpeech(take) { voice.seconds() }
                voice.play()
                refresh()
            }
        }
    }

    /** Brings the texts, the progress line and the button up to date. */
    private fun refresh() {
        val voice = playback
        val arriving = if (streamed) stream else null
        val length = if (streamed) (if (arriving == null) 0.0 else streamLength) else voice?.duration ?: 0.0
        val at = if (streamed) arriving?.position ?: 0.0 else voice?.seconds() ?: 0.0
        title.text = clip?.let { Ui.clipName(it) } ?: "Ses yok"
        streamBadge.visibility = if (streamed) View.VISIBLE else View.GONE
        status.text = problem ?: when {
            busy -> "Ses işleniyor…"
            streamed -> {
                val after = arriving?.startedAfter
                when {
                    arriving == null -> "Oynatınca ses parça parça gelir, avatar beklemeden konuşur"
                    after == null -> "İlk parçalar bekleniyor…"
                    arriving.isWaiting -> "Ses bekleniyor…"
                    else -> "İlk ses, ilk parçadan ${Ui.seconds(after)} sonra" + (if (arriving.waits > 0) " · ${arriving.waits} kez ses beklendi" else "")
                }
            }
            voice == null -> "Oynat düğmesine basın"
            else -> detail
        }
        status.setTextColor(if (problem != null) Ui.caution else Ui.secondary(context))
        time.text = if (length > 0) "${Ui.clock(at)} / ${Ui.clock(length)}" else ""
        bar.fraction = if (length > 0) (at / length).toFloat().coerceIn(0f, 1f) else 0f
        bar.arrived = if (arriving != null && length > 0) (arriving.arrivedSeconds / length).toFloat().coerceIn(0f, 1f) else 0f
        val playing = if (streamed) arriving?.isActive == true else voice != null && voice.isPlaying
        play.alpha = if (busy || clip == null) 0.4f else 1f
        val want = if (!playing) Icon.Kind.PLAY else if (streamed) Icon.Kind.STOP else Icon.Kind.PAUSE
        if (play.tag != want) {
            play.tag = want
            val size = Ui.dp(context, 64)
            play.background = android.graphics.drawable.LayerDrawable(arrayOf(
                Ui.pressable(Ui.text(context), size / 2f, !Ui.dark(context)), Icon(want, Ui.background(context)))).apply {
                val inset = (size * 0.32f).toInt()
                setLayerInset(1, inset, inset, inset, inset)
            }
            play.contentDescription = if (!playing) "Konuştur" else if (streamed) "Durdur" else "Duraklat"
        }
    }
}
