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
 * the .wav); the frame shown follows the sound.
 *
 * clips: speech clips by name. autoplay: a clip to speak as soon as the screen opens (for checks
 * from a computer); volume 0 plays it silently; dump, when not empty, receives the take as a pack
 * for tools/compare_speech.py.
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
) : LinearLayout(context) {
    private val scenes = listOf("ev" to "Ev", "ofis" to "Ofis", "dis" to "Dış mekân")
    private var scene = "ev"
    private var clip: String? = autoplay ?: clips.keys.firstOrNull()
    private var prepared: String? = null
    private var frames: Array<FloatArray>? = null
    private var playback: SpeechPlayback? = null
    private var busy = false
    private var problem: String? = null
    private var detail = ""
    private var closed = false

    private val stage = FrameLayout(context)
    private var avatarView: AvatarView? = null
    private val sceneRow = LinearLayout(context)
    private val title = Ui.label(context, "", 17f, bold = true).apply { maxLines = 1 }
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
    private val modeRow = LinearLayout(context)
    private val voiceControls = LinearLayout(context).apply { orientation = VERTICAL }
    private val mirrorControls = LinearLayout(context).apply { orientation = VERTICAL }
    private val mirrorTitle = Ui.label(context, "", 17f, bold = true)
    private val mirrorDetail = Ui.label(context, "", 13f, Ui.secondary(context)).apply { setLineSpacing(0f, 1.2f) }
    private val selfView = FrameLayout(context)         // the small camera picture under the back button

    /** The avatar runs under the status bar and the panel under the navigation bar; their contents keep clear of them. */
    fun setInsets(top: Int, bottom: Int) {
        (selfView.layoutParams as FrameLayout.LayoutParams).setMargins(Ui.dp(context, 16), top + Ui.dp(context, 64), 0, 0)
        topBar.setPadding(topBar.paddingLeft, Ui.dp(context, 8) + top, topBar.paddingRight, 0)
        panel.setPadding(panel.paddingLeft, panel.paddingTop, panel.paddingRight, Ui.dp(context, 14) + bottom)
    }

    /** A thin progress line. */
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
        setBackgroundColor(Color.BLACK)
        keepScreenOn = true

        // The avatar with the back button and the scenes on top of it.
        val top = LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            setPadding(Ui.dp(context, 16), Ui.dp(context, 8), Ui.dp(context, 16), 0)
            addView(Ui.iconButton(context, Icon.Kind.BACK, Color.argb(120, 0, 0, 0), Color.WHITE, 40, "Geri").apply { setOnClickListener { go.home() } },
                LayoutParams(Ui.dp(context, 40), Ui.dp(context, 40)))
            addView(View(context), LayoutParams(0, 1, 1f))
            addView(sceneRow)
        }
        topBar = top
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
                    addView(title)
                    addView(status.apply { setPadding(0, Ui.dp(context, 3), 0, 0) })
                }, LayoutParams(0, WRAP_CONTENT, 1f))
                addView(time)
            })
            voiceControls.addView(bar, LayoutParams(MATCH_PARENT, Ui.dp(context, 4)).apply { topMargin = Ui.dp(context, 10) })
            voiceControls.addView(FrameLayout(context).apply {
                addView(Ui.chip(context, "Ses seç", Ui.subtle(context), Ui.text(context), Icon.Kind.SOUND, 44).apply { setOnClickListener { chooseClip() } },
                    FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.START or Gravity.CENTER_VERTICAL))
                addView(play.apply { setOnClickListener { toggle() } }, FrameLayout.LayoutParams(Ui.dp(context, 64), Ui.dp(context, 64), Gravity.CENTER))
                addView(Ui.chip(context, "Yeni çekim", Ui.subtle(context), Ui.text(context), Icon.Kind.CAMERA, 44).apply { setOnClickListener { go.capture() } },
                    FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.END or Gravity.CENTER_VERTICAL))
            }, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 14) })
            addView(voiceControls)
            // The mirror: nothing to press; the lines say whether the face is being followed.
            mirrorControls.addView(mirrorTitle)
            mirrorControls.addView(mirrorDetail, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 4) })
            mirrorControls.addView(Ui.chip(context, "Yeni çekim", Ui.subtle(context), Ui.text(context), Icon.Kind.CAMERA, 44).apply { setOnClickListener { go.capture() } },
                LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 14) })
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
                ticker.postDelayed(this, 100)
            }
        })
        if (autoplay != null) speak(autoplay)
        showMode()
        if (startMirror) setMirror(true)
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
            playback?.stop()
            if (context.checkSelfPermission(android.Manifest.permission.CAMERA) == android.content.pm.PackageManager.PERMISSION_GRANTED) {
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
        // The small picture of what the camera sees; it lies over the avatar's own drawing surface.
        val preview = android.view.SurfaceView(context).apply { setZOrderMediaOverlay(true) }
        selfView.removeAllViews()
        selfView.addView(preview, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
        selfView.visibility = View.VISIBLE
        face.start(preview) { seen, problem ->
            tracking = seen
            if (problem != null) mirrorProblem = problem
            showMode()
        }
        avatarView?.live = { face.latest }
        showMode()
    }

    private fun stopMirror() {
        avatarView?.live = null
        liveFace?.close()
        liveFace = null
        tracking = false
        selfView.removeAllViews()
        selfView.visibility = View.GONE
    }

    /** Brings the mode switch and the panel under it up to date. */
    private fun showMode() {
        modeRow.removeAllViews()
        for ((name, on) in listOf("Ses" to false, "Canlı" to true)) {
            val chosen = mirror == on
            modeRow.addView(Ui.chip(context, name, if (chosen) Ui.text(context) else 0, if (chosen) Ui.background(context) else Ui.text(context), heightDp = 40).apply {
                setOnClickListener { setMirror(on) }
            }, LayoutParams(0, WRAP_CONTENT, 1f))
        }
        voiceControls.visibility = if (mirror) View.GONE else View.VISIBLE
        mirrorControls.visibility = if (mirror) View.VISIBLE else View.GONE
        mirrorTitle.text = mirrorProblem ?: if (tracking) "Yüzünüz izleniyor" else "Yüzünüzü kameraya gösterin"
        mirrorTitle.setTextColor(if (mirrorProblem != null) Ui.caution else Ui.text(context))
        mirrorDetail.text = if (mirrorProblem != null) "Canlı ayna şu an kullanılamıyor." else "Avatar, yüz ifadenizi ve başınızın dönüşünü aynadaki gibi izler."
        selfView.foreground = Ui.rounded(0, 0f, if (tracking) Ui.good else android.graphics.Color.argb(128, 255, 255, 255), Ui.dp(context, 2))
    }

    /** Stops the sound and the drawing; call when the screen is left. */
    fun close() {
        closed = true
        ticker.removeCallbacksAndMessages(null)
        stopMirror()
        playback?.release()
        playback = null
        avatarView?.shutdown()
        avatarView = null
    }

    /** (Re)builds the drawing for the chosen scene; the take and the sound carry over. */
    private fun showAvatar() {
        avatarView?.let {
            stage.removeView(it)
            it.shutdown()
        }
        val voice = playback
        val view = AvatarView(context, avatar.absolutePath, res, scene, frames, shapeNames, force = true, clock = { voice?.seconds() })
        avatarView = view
        liveFace?.let { face -> view.live = { face.latest } }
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

    private fun chooseClip() {
        if (busy) return
        val names = clips.keys.toTypedArray()
        if (names.isEmpty()) return
        AlertDialog.Builder(context).setTitle("Ses seçin")
            .setSingleChoiceItems(names.map { Ui.clipName(it) }.toTypedArray(), names.indexOf(clip)) { dialog, which ->
                dialog.dismiss()
                clip = names[which]
                speak(names[which])
            }
            .setNegativeButton("Vazgeç", null)
            .show()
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
        val length = voice?.duration ?: 0.0
        val at = voice?.seconds() ?: 0.0
        title.text = clip?.let { Ui.clipName(it) } ?: "Ses yok"
        status.text = problem ?: when {
            busy -> "Ses işleniyor…"
            voice == null -> "Oynat düğmesine basın"
            else -> detail
        }
        status.setTextColor(if (problem != null) Ui.caution else Ui.secondary(context))
        time.text = if (length > 0) "${Ui.clock(at)} / ${Ui.clock(length)}" else ""
        bar.fraction = if (length > 0) (at / length).toFloat().coerceIn(0f, 1f) else 0f
        val playing = voice != null && voice.isPlaying
        play.alpha = if (busy || clip == null) 0.4f else 1f
        val want = if (playing) Icon.Kind.PAUSE else Icon.Kind.PLAY
        if (play.tag != want) {
            play.tag = want
            val size = Ui.dp(context, 64)
            play.background = android.graphics.drawable.LayerDrawable(arrayOf(
                Ui.pressable(Ui.text(context), size / 2f, !Ui.dark(context)), Icon(want, Ui.background(context)))).apply {
                val inset = (size * 0.32f).toInt()
                setLayerInset(1, inset, inset, inset, inset)
            }
            play.contentDescription = if (playing) "Duraklat" else "Konuştur"
        }
    }
}
