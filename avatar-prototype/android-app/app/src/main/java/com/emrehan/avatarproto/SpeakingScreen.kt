package com.emrehan.avatarproto

import android.annotation.SuppressLint
import android.app.Activity
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import com.emrehan.avatarproto.studio.BodyCard
import com.emrehan.avatarproto.studio.BodyView
import com.emrehan.avatarproto.studio.ButtonRow
import com.emrehan.avatarproto.studio.Card
import com.emrehan.avatarproto.studio.HeadCard
import com.emrehan.avatarproto.studio.HeadMotionCard
import com.emrehan.avatarproto.studio.LightCard
import com.emrehan.avatarproto.studio.MeshPanel
import com.emrehan.avatarproto.studio.MeshView
import com.emrehan.avatarproto.studio.Mood
import com.emrehan.avatarproto.studio.MoodCard
import com.emrehan.avatarproto.studio.MoodLine
import com.emrehan.avatarproto.studio.MoodStrip
import com.emrehan.avatarproto.studio.PerformanceCard
import com.emrehan.avatarproto.studio.PerformanceModel
import com.emrehan.avatarproto.studio.SceneCard
import com.emrehan.avatarproto.studio.SmallButton
import com.emrehan.avatarproto.studio.SpeechCard
import com.emrehan.avatarproto.studio.SpeechModel
import com.emrehan.avatarproto.studio.StudioModel
import com.emrehan.avatarproto.studio.ToggleRow
import com.emrehan.avatarproto.studio.WeightsCard
import com.emrehan.avatarproto.studio.chip
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import java.io.File
import kotlin.concurrent.thread

/**
 * One avatar and everything there is to set on it: the Mac app's screen, laid out for the phone as on the iPhone
 * (SpeakingScreen.swift). The avatar is drawn live on top, with the camera, the mesh and the playing sound over it;
 * underneath are the Mac's ten cards, the speech first (studio/), and a strip of their names to jump from one to another.
 *
 * options: what the screen opens with, for checks from a computer (MainActivity).
 */
class SpeakingScreen(
    context: Context,
    private val avatar: File,
    private val res: String,
    private val shapeNames: Array<String>,
    private val shared: File,
    private val go: Navigator,
    private val options: Options = Options(),
) : LinearLayout(context) {

    /**
     * autoplay: a clip to speak at once (volume 0: silently; dump, when not empty: receives the take as a pack for
     * tools/compare_speech.py; streamed: it arrives in pieces; stall: sending stops for a second and a half, three
     * seconds in). card: the card to go to. wide: the avatar on the whole screen. mirror: the camera is opened, or with
     * mirrorPictures the face in the stored pictures of <shared>/<that> is followed and the camera stays shut, unless
     * cameraTest runs it as well, unlooked at (LiveFace.runCamera). video: a video of that shape is made;
     * videoFrames: frames of it whose drawn picture is also kept (VideoExport.run). overlay, clay: the filters.
     * quality: job lines for a lighter drawing.
     */
    class Options(
        val autoplay: String? = null, val volume: Float = 1f, val dump: String = "", val streamed: Boolean = false, val stall: Boolean = false,
        val card: String? = null, val wide: Boolean = false, val mirror: Boolean = false, val mirrorPictures: String? = null, val cameraTest: String? = null,
        val video: VideoExport.Shape? = null, val videoFrames: Set<Int> = emptySet(), val overlay: FaceOverlayView.Kind = FaceOverlayView.Kind.NONE,
        val clay: Boolean = false, val quality: String = "",
        /** scene, body: opened in instead of the usual; orbit: "<yaw>,<pitch>,<nearer>", the camera led there as with the fingers two seconds in, or "round": round him, on and on. */
        /** moodAt: feelings chosen on the strip so many seconds after the screen has opened. */
        val moodAt: List<Pair<Double, Mood>> = emptyList(),
        val scene: String? = null, val body: BodyView? = null, val orbit: String? = null,
    )

    private val studio = StudioModel(context, options.scene, options.body)
    private val speech = SpeechModel(studio.inputs, res, shapeNames, listOf(File(shared, "Sesler"), shared, File(res)), options.volume, options.dump, options.stall)
        .apply { streamed = options.streamed }
    private val performance = PerformanceModel(studio.inputs)
    private val ticker = Handler(Looper.getMainLooper())
    private var closed = false

    // ---- the avatar and what lies over it
    private val stage = FrameLayout(context)
    private var avatarView: AvatarView? = null
    private val overlayView = FaceOverlayView(context, shapeNames)
    private var overlay = options.overlay
    private var clay = options.clay
    private val still = ImageView(context).apply {
        scaleType = ImageView.ScaleType.CENTER_CROP
        setColorFilter(Color.argb(115, 0, 0, 0), android.graphics.PorterDuff.Mode.SRC_ATOP)
        visibility = View.GONE
    }
    private val topBar = LinearLayout(context)
    private val chips = LinearLayout(context)
    private var chipsShown = ""
    private val corner = LinearLayout(context)          // the camera's small picture and the resting face's button
    private val recording = Ui.label(context, "", 14f, Color.WHITE, bold = true)
    private val bottomBar = LinearLayout(context)
    private val playback = LinearLayout(context)
    private val pause = View(context)
    private val progress = MoodLine(context)
    /** The feelings and the playing sound in one box; the feelings open as a sound begins and close as it ends. */
    private val box = LinearLayout(context)
    private val moods = MoodStrip(context, studio)
    private val moodSlot = FrameLayout(context)
    private val room = View(context)
    private var moodsOpen = false
    private var begun = 0
    private val clock = Ui.label(context, "", 12.5f, Color.WHITE).apply { fontFeatureSettings = "tnum" }
    private val mesh = MeshPanel(context, studio, shapeNames.size)
    private val kept = context.getSharedPreferences("studio", Context.MODE_PRIVATE)
    /** How the camera is led, shown until it has been tried. */
    private val hint = Ui.label(context, "", 12.5f, Color.WHITE)
    private val loading = LinearLayout(context)         // over the last picture while a place is loaded
    private val loadingWords = Ui.label(context, "", 14.5f, Color.WHITE)
    private val problem = Ui.label(context, "", 13f, Color.argb(204, 255, 255, 255))
    private val meshSlot = FrameLayout(context).apply { addView(mesh) }     // (the mesh's panel shows and hides itself)
    private val filterSlot = FrameLayout(context)
    private val cameraButton = Ui.label(context, "", 14f, Color.WHITE, bold = true)
    private val wideSlot = FrameLayout(context)
    private val restButton: TextView = Ui.label(context, "", 13f, Color.WHITE, bold = true).apply {
        text = Ui.withIcon(context, "Dinlenme yüzü", Icon.Kind.FACE, Color.WHITE, 15)
        gravity = Gravity.CENTER
        minHeight = Ui.dp(context, 36)
        setPadding(Ui.dp(context, 12), 0, Ui.dp(context, 13), 0)
        background = Ui.pressable(Color.argb(128, 0, 0, 0), Ui.dp(context, 18).toFloat(), true)
        contentDescription = "Dinlenme yüzü: yüzünüzü gevşek tutun, ağzınız kapalı telefona bakın; avatar bu hali sıfır sayar."
        setOnClickListener { liveFace?.measureRest(); showCorner() }
    }
    private var wide = options.wide
    private var insetTop = 0
    private var insetBottom = 0

    // ---- the cards
    private val panel = LinearLayout(context)
    private val strip = LinearLayout(context)
    private val stripScroll = HorizontalScrollView(context)
    private val column = LinearLayout(context)
    private val scroll = CardScroll()
    private val cards: List<Triple<String, Pair<String, Icon.Kind>, Card>>
    private val moodCard = MoodCard(context, studio)
    private val sceneCard = SceneCard(context, studio)
    private val bodyCard = BodyCard(context, studio)
    private val lightCard = LightCard(context, studio)
    private val performanceCard = PerformanceCard(context, performance, speech)
    private val speechCard = SpeechCard(context, speech) { pickSound() }
    private var card = 0
    private var held = false                            // the chosen card stays chosen until the panel is scrolled by hand

    // ---- the video
    private var exportSheet: ExportSheet? = null
    private var exporting = false                       // a video is being drawn off screen: the avatar on screen has made way for it
    private var videoHead = true
    private var lastVideo: File? = null
    private val exportCard = ExportCard()

    // ---- the person's face, followed live
    private var liveFace: LiveFace? = null
    private var cameraWanted = false                    // the button was pressed; the permission may still be asked for
    private var cameraProblem: String? = null
    private var cornerShown = ""
    private val preview = FrameLayout(context)
    // The camera takes graphics power from the drawing (on a Galaxy A56 the same avatar is drawn at under a third of
    // the rate while the camera runs, whatever the camera is asked for). When the drawing stays under 28 pictures a
    // second meanwhile it is drawn lighter (no MSAA, plain shadows) until the camera is closed.
    private var lighter = false
    private var slowSeconds = 0
    private var paceSeen = 0

    init {
        orientation = VERTICAL
        setBackgroundColor(Color.BLACK)
        keepScreenOn = true
        cards = listOf(
            // The speech first, what one comes here for; then the Mac app's order.
            Triple("speech", "Konuşma" to Icon.Kind.SOUND, speechCard),
            Triple("mood", "Duygu" to Icon.Kind.MASKS, moodCard),
            Triple("headMotion", "Konuşurken baş" to Icon.Kind.HEAD, HeadMotionCard(context, studio)),
            Triple("scene", "Sahne" to Icon.Kind.BULB, sceneCard),
            Triple("body", "Beden" to Icon.Kind.BODY, bodyCard),
            Triple("performance", "Performans" to Icon.Kind.GAUGE, performanceCard),
            Triple("light", "Işık" to Icon.Kind.SUN, lightCard),
            Triple("head", "Baş ve boyun" to Icon.Kind.PERSON, HeadCard(context, studio)),
            Triple("weights", "Blendshape'ler" to Icon.Kind.TOOLS, WeightsCard(context, studio, shapeNames)),
            Triple("export", "Dışa aktar" to Icon.Kind.SHARE, exportCard),
        )
        buildStage()
        buildPanel()
        performanceCard.liveRate = { liveFace?.rate }
        performance.onChange = { if (performanceCard.onScreen()) performanceCard.show() }
        studio.onFeeling = {
            if (speech.playing != null && studio.moodMarks.lastOrNull()?.mood != studio.feeling.shown) studio.markMood(speech.position)
            moodCard.show(); moods.show(); showMoods()
        }
        speech.onChange = { speechCard.show(); performanceCard.show(); exportCard.show(); showChips(); showPlayback() }
        studio.onLight = { lightCard.show() }
        studio.onChange = { showLook(); showChips(); mesh.show(); exportCard.show(); sceneCard.show(); bodyCard.show() }
        showAvatar()
        showChips()
        showPlayback()
        performance.start()
        ticker.post(object : Runnable {
            override fun run() {
                if (closed) return
                tick()
                ticker.postDelayed(this, 100)
            }
        })
        options.card?.let { name -> cards.indexOfFirst { it.first == name }.takeIf { it >= 0 }?.let { at -> postDelayed({ goTo(at, false) }, 400) } }
        if (options.video != null) post { options.autoplay?.let { speech.choose(it) }; openExport(options.video) }
        else options.autoplay?.let { speech.play(it) }
        if (options.mirror) openCamera()
        for ((after, mood) in options.moodAt) postDelayed({ if (!closed) studio.pickQuickly(mood) }, (after * 1000).toLong())
        options.orbit?.let { way -> postDelayed({ lead(way) }, 2000) }
    }

    /** The camera led without a finger (Options.orbit). */
    private fun lead(way: String) {
        val orbit = studio.inputs.orbit
        val to = way.split(',').mapNotNull { it.toDoubleOrNull() }
        if (to.size == 3) { orbit.pinch(to[2]); orbit.drag(-to[0] / 220, to[1] / 130); orbit.release(0.0, 0.0) }
        if (way == "round") ticker.post(object : Runnable {
            override fun run() { if (!closed) { orbit.drag(0.004, 0.0); ticker.postDelayed(this, 16) } }
        })
    }

    /** The scene, the body and the distance as the cards have them, to the avatar's view. */
    private fun showLook() { avatarView?.show(studio.scene, studio.framing, studio.bodyView, quality()) }

    private fun tick() {
        speech.tick()
        showPlayback()
        for ((_, _, each) in cards) if (each.onScreen()) each.tick()
        if (liveFace != null) { showCorner(); showChips(); watchPace() }
    }

    // ---- building

    private fun round(icon: Icon.Kind, name: String, onClick: (View) -> Unit) =
        Ui.iconButton(context, icon, Color.argb(120, 0, 0, 0), Color.WHITE, 40, name).apply { setOnClickListener(onClick) }

    private fun buildStage() {
        val side = Ui.dp(context, 14)
        val size = Ui.dp(context, 40)
        stage.addView(still, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
        stage.addView(overlayView, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))

        val over = LinearLayout(context).apply { orientation = VERTICAL }
        topBar.gravity = Gravity.CENTER_VERTICAL
        topBar.setPadding(side, 0, side, 0)
        topBar.addView(round(Icon.Kind.BACK, "Geri") { go.home() }, LayoutParams(size, size))
        topBar.addView(round(Icon.Kind.FILM, "Yeni avatar") { go.newAvatar() }, LayoutParams(size, size).apply { marginStart = Ui.dp(context, 8) })
        topBar.addView(filterSlot, LayoutParams(size, size).apply { marginStart = Ui.dp(context, 8) })
        topBar.addView(View(context), LayoutParams(0, 1, 1f))
        cameraButton.apply {
            gravity = Gravity.CENTER
            maxLines = 1
            minHeight = Ui.dp(context, 38)
            setPadding(Ui.dp(context, 14), 0, Ui.dp(context, 15), 0)
            isClickable = true
            setOnClickListener { if (cameraWanted) closeCamera() else openCamera() }
        }
        topBar.addView(cameraButton)
        over.addView(topBar, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        chips.setPadding(side, 0, side, 0)
        over.addView(HorizontalScrollView(context).apply { isHorizontalScrollBarEnabled = false; addView(chips) },
            LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 8) })
        over.addView(FrameLayout(context).apply {
            setPadding(side, 0, side, 0)
            recording.apply {
                gravity = Gravity.CENTER
                minHeight = Ui.dp(context, 36)
                setPadding(Ui.dp(context, 14), 0, Ui.dp(context, 14), 0)
                background = Ui.rounded(Color.argb(150, 0, 0, 0), Ui.dp(context, 18).toFloat())
                visibility = View.GONE
                setOnClickListener { liveFace?.stopRecording(); showCorner() }
            }
            addView(recording, FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.START or Gravity.TOP))
            corner.orientation = VERTICAL
            corner.gravity = Gravity.END
            addView(corner, FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.END or Gravity.TOP))
        }, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 8) })
        stage.addView(over, FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT, Gravity.TOP))

        // The playing sound, the mesh, and the avatar on the whole screen.
        bottomBar.orientation = VERTICAL
        bottomBar.setPadding(side, 0, side, Ui.dp(context, 12))
        hint.apply {
            text = Ui.withIcon(context, "Sürükleyip çevirin · iki parmakla yaklaşın · çift dokunup sıfırlayın", Icon.Kind.HAND, Color.WHITE, 14)
            maxLines = 1
            setAutoSizeTextTypeUniformWithConfiguration(9, 13, 1, android.util.TypedValue.COMPLEX_UNIT_SP)
            gravity = Gravity.CENTER
            setPadding(Ui.dp(context, 12), 0, Ui.dp(context, 12), 0)
            background = Ui.rounded(Color.argb(128, 0, 0, 0), Ui.dp(context, 16).toFloat())
            visibility = if (kept.getBoolean("cameraLed", false)) View.GONE else View.VISIBLE
        }
        bottomBar.addView(hint, LayoutParams(MATCH_PARENT, Ui.dp(context, 32)).apply { bottomMargin = Ui.dp(context, 8) })
        playback.apply {
            gravity = Gravity.CENTER_VERTICAL
            minimumHeight = Ui.dp(context, 36)
            setPadding(0, 0, Ui.dp(context, 8), 0)
            addView(pause.apply { setOnClickListener { speech.togglePause() } }, LayoutParams(Ui.dp(context, 34), Ui.dp(context, 34)))
            addView(View(context).apply {
                background = symbol(Icon.Kind.STOP)
                contentDescription = "Durdur"
                setOnClickListener { speech.stop() }
            }, LayoutParams(Ui.dp(context, 34), Ui.dp(context, 34)))
            addView(progress, LayoutParams(0, Ui.dp(context, 6), 1f).apply { marginStart = Ui.dp(context, 8); marginEnd = Ui.dp(context, 12) })
            addView(clock)
        }
        box.apply {
            orientation = VERTICAL
            setPadding(Ui.dp(context, 6), Ui.dp(context, 4), Ui.dp(context, 6), Ui.dp(context, 4))
            background = Ui.rounded(Color.argb(145, 0, 0, 0), Ui.dp(context, 22).toFloat())
            isClickable = true                          // (a touch beside a face does not turn the camera)
            addView(moods, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
            addView(playback, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        }
        bottomBar.addView(LinearLayout(context).apply {
            gravity = Gravity.BOTTOM
            addView(box, LayoutParams(0, WRAP_CONTENT, 1f))
            addView(meshSlot, LayoutParams(WRAP_CONTENT, WRAP_CONTENT))
            addView(room, LayoutParams(0, 1, 1f))
            addView(LinearLayout(context).apply {
                orientation = VERTICAL
                addView(moodSlot, LayoutParams(size, size).apply { bottomMargin = Ui.dp(context, 8) })
                addView(wideSlot, LayoutParams(size, size))
            }, LayoutParams(size, WRAP_CONTENT).apply { marginStart = Ui.dp(context, 8) })
        }, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        stage.addView(bottomBar, FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT, Gravity.BOTTOM))
        loading.apply {
            gravity = Gravity.CENTER
            setPadding(Ui.dp(context, 18), 0, Ui.dp(context, 20), 0)
            background = Ui.rounded(Color.argb(190, 20, 20, 22), Ui.dp(context, 24).toFloat())
            addView(android.widget.ProgressBar(context).apply { indeterminateTintList = android.content.res.ColorStateList.valueOf(Color.WHITE) },
                LayoutParams(Ui.dp(context, 20), Ui.dp(context, 20)).apply { marginEnd = Ui.dp(context, 10) })
            addView(loadingWords)
            visibility = View.GONE
        }
        stage.addView(loading, FrameLayout.LayoutParams(WRAP_CONTENT, Ui.dp(context, 48), Gravity.CENTER))
        problem.gravity = Gravity.CENTER
        problem.visibility = View.GONE
        stage.addView(problem, FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT, Gravity.CENTER).apply { setMargins(Ui.dp(context, 24), 0, Ui.dp(context, 24), 0) })
        addView(stage, LayoutParams(MATCH_PARENT, 0, 1f))
        // The mesh's table keeps below the buttons at the top.
        stage.addOnLayoutChangeListener { _, _, top, _, bottom, _, _, _, _ ->
            val most = maxOf(bottom - top - topBar.bottom - Ui.dp(context, 8) - Ui.dp(context, 36 + 38 + 8 + 12) - if (wide) insetBottom else 0, Ui.dp(context, 80))
            stage.post { mesh.most = most }
        }
        showFilters()
        showCameraButton()
        showWide()
        showMoods()
    }

    private fun symbol(kind: Icon.Kind) = android.graphics.drawable.InsetDrawable(Icon(kind, Color.WHITE), Ui.dp(context, 9))

    private fun buildPanel() {
        panel.orientation = VERTICAL
        panel.setBackgroundColor(Ui.background(context))
        strip.setPadding(Ui.dp(context, 14), Ui.dp(context, 9), Ui.dp(context, 14), Ui.dp(context, 9))
        stripScroll.isHorizontalScrollBarEnabled = false
        stripScroll.addView(strip)
        panel.addView(stripScroll, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        panel.addView(View(context).apply { setBackgroundColor(Ui.line(context)) }, LayoutParams(MATCH_PARENT, Ui.dp(context, 1)))
        column.orientation = VERTICAL
        for ((_, _, each) in cards) column.addView(each, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { bottomMargin = Ui.dp(context, 12) })
        scroll.addView(column)
        // A card above that grows (the light card when the scene's light is known, the performance card when a clip was
        // played) does not push what is being looked at away: the panel scrolls along.
        val tops = IntArray(cards.size)
        column.addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ ->
            val moved = cards[card].third.top - tops[card]
            for ((i, each) in cards.withIndex()) tops[i] = each.third.top
            if (moved != 0 && scroll.scrollY > 0) scroll.post { scroll.scrollBy(0, moved) }
        }
        panel.addView(scroll, LayoutParams(MATCH_PARENT, 0, 1f))
        addView(panel, LayoutParams(MATCH_PARENT, context.resources.displayMetrics.heightPixels / 2))
        showStrip()
    }

    /** The avatar runs under the status bar and the panel under the navigation bar; their contents keep clear of them. */
    fun setInsets(top: Int, bottom: Int) {
        insetTop = top
        insetBottom = bottom
        topBar.setPadding(topBar.paddingLeft, top + Ui.dp(context, 8), topBar.paddingRight, 0)
        val side = Ui.dp(context, 14)
        column.setPadding(side, Ui.dp(context, 12), side, bottom)
        panel.layoutParams = LayoutParams(MATCH_PARENT, (rootView.height.takeIf { it > 0 } ?: context.resources.displayMetrics.heightPixels) / 2)
        showWide()
        placeOverlay()
    }

    // ---- the cards' strip

    /** The cards' scrolling: which card is on top is marked in the strip. */
    private inner class CardScroll : ScrollView(context) {
        init { isVerticalScrollBarEnabled = false }

        override fun onInterceptTouchEvent(event: MotionEvent): Boolean {
            if (event.actionMasked == MotionEvent.ACTION_DOWN) held = false
            return super.onInterceptTouchEvent(event)
        }

        override fun onScrollChanged(l: Int, t: Int, oldl: Int, oldt: Int) {
            super.onScrollChanged(l, t, oldl, oldt)
            if (held) return
            val line = t + Ui.dp(context, 60)
            val at = cards.indexOfLast { it.third.top <= line }.coerceAtLeast(0)
            if (at != card) { card = at; showStrip() }
        }
    }

    private fun goTo(at: Int, smooth: Boolean = true) {
        card = at
        held = true
        showStrip()
        val y = cards[at].third.top - Ui.dp(context, 12)
        if (smooth) scroll.smoothScrollTo(0, y) else scroll.scrollTo(0, y)
    }

    private fun showStrip() {
        strip.removeAllViews()
        for ((i, each) in cards.withIndex()) {
            val on = i == card
            val ink = if (on) Ui.background(context) else Ui.text(context)
            strip.addView(Ui.label(context, "", 13.5f, ink, bold = on).apply {
                text = Ui.withIcon(context, each.second.first, each.second.second, ink, 15)
                gravity = Gravity.CENTER
                maxLines = 1
                minHeight = Ui.dp(context, 36)
                setPadding(Ui.dp(context, 12), 0, Ui.dp(context, 13), 0)
                background = Ui.pressable(if (on) Ui.text(context) else Ui.tint(Ui.text(context), 0.07f), Ui.dp(context, 18).toFloat(), Ui.dark(context) != on)
                isSelected = on
                isClickable = true
                setOnClickListener { goTo(i) }
            }, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { if (i > 0) marginStart = Ui.dp(context, 6) })
        }
        stripScroll.post {
            val chosen = strip.getChildAt(card) ?: return@post
            stripScroll.smoothScrollTo(chosen.left - (stripScroll.width - chosen.width) / 2, 0)
        }
    }

    // ---- the avatar

    private fun quality() = listOf(options.quality, if (clay) "clay 1" else "", if (lighter) "msaa 1\nshadowtype pcf" else "").filter { it.isNotEmpty() }.joinToString("\n")

    private fun showAvatar() {
        if (exporting || closed) return
        val view = AvatarView(context, avatar.absolutePath, res, studio.scene, studio.inputs, shapeNames, studio.framing, quality(), body = studio.bodyView)
        view.onLighting = { scene, own -> if (!closed && scene == studio.scene) studio.sceneLoaded(own) }
        view.onMesh = { studio.meshParts = it }
        view.leadable = true
        view.onLed = {
            if (hint.visibility == View.VISIBLE) { hint.visibility = View.GONE; kept.edit().putBoolean("cameraLed", true).apply() }
        }
        view.onLoading = { place ->
            if (place != null) { loadingWords.text = "$place yükleniyor…"; problem.visibility = View.GONE }
            loading.visibility = if (place != null) View.VISIBLE else View.GONE
        }
        view.onProblem = { why -> problem.text = "Avatar çizilemedi\n$why"; problem.visibility = View.VISIBLE }
        avatarView = view
        stage.addView(view, 0, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
        showFilters()
    }

    /** What is going on, as on the Mac: the scene, the live face, the sound, the shapes set by hand. */
    private fun showChips() {
        val face = liveFace
        val manual = studio.manual
        val all = listOfNotNull(
            Triple(studio.sceneLabel + if (studio.lightChanged) " · ışık ayarlı" else "", Icon.Kind.BULB, Color.WHITE),
            face?.let {
                Triple(if (!it.isTracking) "Yüz aranıyor" else if (it.measuringRest) "Dinlenme yüzü ölçülüyor…" else "Yüz takip ediliyor", Icon.Kind.CAMERA,
                    if (it.isTracking) Ui.good else Ui.warn)
            },
            speech.playing?.let { Triple(it.id, Icon.Kind.SOUND, Ui.accent) },
            if (manual.order.isEmpty()) null else Triple("Elle ${manual.order.size} blendshape" + if (manual.only) " · yalnız bunlar" else "", Icon.Kind.HAND, Ui.warn),
        )
        val state = all.joinToString("|") { "${it.first}${it.third}" }
        if (state == chipsShown) return
        chipsShown = state
        chips.removeAllViews()
        for ((i, each) in all.withIndex()) chips.addView(chip(context, each.first, each.second, each.third),
            LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { if (i > 0) marginStart = Ui.dp(context, 6) })
    }

    private fun showPlayback() {
        val on = speech.playing != null
        if (speech.begun != begun) {
            begun = speech.begun
            studio.soundBegan()
            moodsOpen = true
        } else if (!on && speech.preparing == null && playback.visibility == View.VISIBLE) moodsOpen = false
        playback.visibility = if (on) View.VISIBLE else View.GONE
        showMoods()
        if (!on) return
        pause.visibility = if (speech.streamed) View.GONE else View.VISIBLE
        val want = if (speech.paused) Icon.Kind.PLAY else Icon.Kind.PAUSE
        if (pause.tag != want) {
            pause.tag = want
            pause.background = symbol(want)
            pause.contentDescription = if (speech.paused) "Sürdür" else "Duraklat"
        }
        val length = maxOf(speech.duration, 0.01)
        progress.show(studio.moodMarks, speech.position, speech.arrived ?: 0.0, length)
        clock.text = "${Ui.clock(speech.position)} / ${Ui.clock(length)}"
    }

    private var moodsShown = ""

    /** The feelings over the avatar, or the button they are behind: the face shown now. */
    private fun showMoods() {
        val on = moodsOpen || speech.playing != null
        val state = "$moodsOpen $on ${studio.feeling.shown}"
        if (state == moodsShown) return
        moodsShown = state
        moods.visibility = if (moodsOpen) View.VISIBLE else View.GONE
        box.visibility = if (on) View.VISIBLE else View.GONE
        meshSlot.visibility = if (on) View.GONE else View.VISIBLE
        room.visibility = if (on) View.GONE else View.VISIBLE
        hint.visibility = if (on || kept.getBoolean("cameraLed", false)) View.GONE else View.VISIBLE       // (not over his chin while he speaks)
        moodSlot.removeAllViews()
        val shown = studio.feeling.shown
        val toggle = { _: View -> moodsOpen = !moodsOpen; showMoods() }
        moodSlot.addView(round(if (moodsOpen) Icon.Kind.DOWN else Icon.Kind.MASKS, if (moodsOpen) "Duyguları kapat" else "Duygular", toggle).apply {
            if (!moodsOpen && shown != null) background = Ui.rounded(Color.argb(120, 0, 0, 0), Ui.dp(context, 20).toFloat())
        })
        if (!moodsOpen && shown != null) moodSlot.addView(com.emrehan.avatarproto.studio.MoodFace(context, shown),
            FrameLayout.LayoutParams(Ui.dp(context, 28), Ui.dp(context, 28), Gravity.CENTER))
    }

    /** The panel folded away: the avatar has the whole screen. */
    private fun showWide() {
        panel.visibility = if (wide) View.GONE else View.VISIBLE
        bottomBar.setPadding(bottomBar.paddingLeft, 0, bottomBar.paddingRight, Ui.dp(context, 12) + if (wide) insetBottom else 0)
        wideSlot.removeAllViews()
        wideSlot.addView(round(if (wide) Icon.Kind.SHRINK else Icon.Kind.EXPAND, if (wide) "Kartları göster" else "Avatarı tam ekran göster") { wide = !wide; showWide() })
    }

    /** The back key: first out of the whole screen. False when there is nothing to go back from here. */
    fun goBack(): Boolean {
        if (!wide) return false
        wide = false
        showWide()
        return true
    }

    /** The callouts of the filters keep below what the screen puts on top of the avatar (the bars, the camera's small picture). */
    private fun placeOverlay() {
        overlayView.topLeft = (insetTop + Ui.dp(context, 92)).toFloat()
        overlayView.topRight = (insetTop + Ui.dp(context, if (liveFace != null) 256 else 92)).toFloat()
        overlayView.invalidate()
    }

    /** The filters' button (white while a filter is on) and what the avatar's view hands to the overlay. */
    private fun showFilters() {
        val active = overlay != FaceOverlayView.Kind.NONE || clay
        filterSlot.removeAllViews()
        filterSlot.addView(Ui.iconButton(context, Icon.Kind.LAYERS, if (active) Color.WHITE else Color.argb(120, 0, 0, 0),
            if (active) Color.BLACK else Color.WHITE, 40, "Filtreler").apply { setOnClickListener { chooseFilters(it) } })
        overlayView.kind = overlay
        val shown = overlayView
        avatarView?.onDrawn = if (overlay != FaceOverlayView.Kind.NONE) { weights, anchors -> shown.feed(weights, anchors) } else null
    }

    /** Filters: what to lay over the avatar, or how to draw it, to see how its face is being driven. */
    private fun chooseFilters(anchor: View) {
        val menu = android.widget.PopupMenu(context, anchor)
        menu.menu.add(0, 1, 0, "Blendshape noktaları").setCheckable(true).isChecked = overlay == FaceOverlayView.Kind.POINTS
        menu.menu.add(0, 2, 1, "Tüm değerler").setCheckable(true).isChecked = overlay == FaceOverlayView.Kind.VALUES
        menu.menu.add(1, 3, 2, "Yalnız şekil (fotoğrafsız)").setCheckable(true).isChecked = clay
        if (studio.bodyView != BodyView.OFF) {          // (without a body its buttons are on the picture: MeshPanel)
            val views = menu.menu.addSubMenu(1, 5, 3, "Ağ görünümü")
            for (view in MeshView.entries) views.add(3, 10 + view.ordinal, view.ordinal, view.label).setCheckable(true).isChecked = view == studio.meshView
            views.setGroupCheckable(3, true, true)
        }
        liveFace?.let { menu.menu.add(2, 4, 4, if (it.recording) "Kaydı bitir" else "Hareketi kaydet") }
        menu.setOnMenuItemClickListener { item ->
            when (item.itemId) {
                1 -> overlay = if (overlay == FaceOverlayView.Kind.POINTS) FaceOverlayView.Kind.NONE else FaceOverlayView.Kind.POINTS
                2 -> overlay = if (overlay == FaceOverlayView.Kind.VALUES) FaceOverlayView.Kind.NONE else FaceOverlayView.Kind.VALUES
                3 -> { clay = !clay; showLook() }
                in 10..13 -> studio.meshView = MeshView.entries[item.itemId - 10]
                4 -> liveFace?.let { if (it.recording) it.stopRecording() else it.startRecording(); showCorner() }
            }
            showFilters()
            true
        }
        menu.show()
    }

    // ---- the camera

    private fun showCameraButton() {
        cameraButton.text = Ui.withIcon(context, if (cameraWanted) "Kapat" else "Kamerayı aç", if (cameraWanted) Icon.Kind.STOP else Icon.Kind.CAMERA, Color.WHITE, 15)
        cameraButton.background = Ui.pressable(if (cameraWanted) Ui.tint(Ui.bad, 0.85f) else Ui.accent, Ui.dp(context, 19).toFloat(), true)
        cameraButton.contentDescription = if (cameraWanted) "Kamerayı kapat" else "Kamerayı aç: avatar ayna gibi sizi taklit eder. Görüntü bu telefondan çıkmaz."
    }

    private fun openCamera() {
        cameraWanted = true
        cameraProblem = null
        if (options.mirrorPictures != null || context.checkSelfPermission(android.Manifest.permission.CAMERA) == android.content.pm.PackageManager.PERMISSION_GRANTED) {
            startLive()
        } else {
            (context as? Activity)?.requestPermissions(arrayOf(android.Manifest.permission.CAMERA), 2)
        }
        showCameraButton()
    }

    /** The answer to the camera permission this screen asked for. */
    fun cameraAnswered(granted: Boolean) {
        if (!cameraWanted) return
        if (granted) return startLive()
        closeCamera()
        cameraProblem = "Canlı yüz için kamera izni gerekir."
        showCorner()
    }

    private fun startLive() {
        if (liveFace != null) return
        val face = LiveFace(context)
        liveFace = face
        val follow = { _: Boolean, problem: String? ->
            if (problem != null && liveFace === face) {
                closeCamera()
                cameraProblem = problem
            }
            showCorner()
            showChips()
        }
        preview.removeAllViews()
        // The small picture of what the camera sees; it lies over the avatar's own drawing surface.
        val picture = if (options.mirrorPictures == null || options.cameraTest.let { it != null && it != "pictures" })
            android.view.SurfaceView(context).apply { setZOrderMediaOverlay(true) } else null
        picture?.let { preview.addView(it, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT)) }
        cornerShown = ""
        showCorner()
        studio.inputs.live = face
        if (options.mirrorPictures != null) {
            face.startFromPictures(File(shared, options.mirrorPictures), follow)
            options.cameraTest?.let { face.runCamera(it, picture) }
        } else {
            face.start(picture!!, follow)
        }
        placeOverlay()
        showCameraButton()
    }

    private fun closeCamera() {
        cameraWanted = false
        slowSeconds = 0
        paceSeen = 0
        studio.inputs.live = null
        liveFace?.close()
        liveFace = null
        preview.removeAllViews()
        cameraProblem = null
        if (lighter) {
            lighter = false
            showLook()
        }
        showCameraButton()
        showCorner()
        showChips()
        placeOverlay()
    }

    /** What the tracker sees, small, and the resting face to be measured anew; or why there is none. */
    private fun showCorner() {
        val face = liveFace
        recording.visibility = if (face?.recording == true) View.VISIBLE else View.GONE
        if (face?.recording == true) recording.text = "● Kayıt ${Ui.clock(face.recordedSeconds)}  ■"
        val state = "${face != null} ${face?.isTracking} ${face?.measuringRest} $cameraProblem"
        if (state == cornerShown) return
        cornerShown = state
        if (face == null) {
            corner.removeAllViews()
            cameraProblem?.let { why ->
                corner.addView(Ui.label(context, why, 13f, Color.WHITE).apply {
                    val pad = Ui.dp(context, 11)
                    setPadding(pad, pad, pad, pad)
                    maxWidth = Ui.dp(context, 230)
                    setLineSpacing(0f, 1.15f)
                    background = Ui.rounded(Ui.tint(Ui.bad, 0.85f), Ui.dp(context, 11).toFloat())
                    setOnClickListener { cameraProblem = null; showCorner() }
                })
            }
            return
        }
        if (preview.parent == null) {
            corner.removeAllViews()
            if (preview.childCount > 0) corner.addView(preview, LayoutParams(Ui.dp(context, 84), Ui.dp(context, 112)).apply { bottomMargin = Ui.dp(context, 8) })
            corner.addView(restButton)
        }
        preview.foreground = Ui.rounded(0, 0f, if (face.isTracking) Ui.good else Color.argb(128, 255, 255, 255), Ui.dp(context, 2))
        val can = face.isTracking && !face.measuringRest
        restButton.isEnabled = can
        restButton.alpha = if (can) 1f else 0.5f
    }

    /** Once a second of the live face: is the avatar being drawn often enough with the camera on? (see `lighter`) */
    private fun watchPace() {
        val face = liveFace ?: return
        if (lighter || exporting || face.paceStamp == paceSeen) return
        paceSeen = face.paceStamp
        slowSeconds = if (paceSeen > 2 && face.drawnPerSecond < 28f) slowSeconds + 1 else 0     // the first seconds are the camera starting
        if (slowSeconds < 2) return
        Log.i("AvatarProto", "LIVE the avatar is drawn %.0f times a second with the camera on: drawn lighter from here on".format(face.drawnPerSecond))
        lighter = true
        showLook()
    }

    // ---- sounds and videos

    private fun pickSound() {
        val ask = Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("audio/*")
        runCatching { (context as Activity).startActivityForResult(ask, PICK_SOUND) }.onFailure { tell("Dosya seçici açılamadı.") }
    }

    /** The sound picked in the phone's file picker: brought in as a WAV and spoken. */
    fun soundPicked(uri: Uri) {
        thread {
            val brought = runCatching { SoundFile.bring(context, uri, File(shared, "Sesler")) }
            post {
                if (closed) return@post
                brought.onSuccess { speech.add(it) }.onFailure { tell("Ses dosyası alınamadı: ${it.message}") }
            }
        }
    }

    private fun tell(what: String) = android.widget.Toast.makeText(context, what, android.widget.Toast.LENGTH_LONG).show()

    /** The video is drawn as the cards have it. */
    private fun look() = VideoExport.Look(studio.framing, if (videoHead) studio.headStyle else null, studio.inputs.headMotionAmount,
        if (studio.lightChanged) studio.light?.values else null, studio.bodyView, studio.inputs.body, studio.bodyMotion, studio.inputs.orbit.shown)

    /** The video sheet for the clip played last and the scene. start: a shape to begin making at once. */
    private fun openExport(start: VideoExport.Shape? = null) {
        val clip = speech.chosen ?: return
        if (exportSheet != null) return
        speech.stop()
        if (cameraWanted) closeCamera()
        exportSheet = ExportSheet(context, shared, avatar, res, shapeNames, studio.scene, studio.sceneLabel, clip.id, clip.wav, look(),
            mute = options.volume == 0f, start = start, dumpFrames = options.videoFrames, onWorking = { setExporting(it) },
            onMade = { lastVideo = it; exportCard.show() }, onClosed = { exportSheet = null })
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

    /** The Mac's export card, with what the phone has of it. */
    @SuppressLint("ViewConstructor")
    private inner class ExportCard : Card(context, "Dışa aktar", Icon.Kind.SHARE) {
        private val make = SmallButton(context, "Konuşma videosu üret", Icon.Kind.FILM) { openExport() }
        private val share = SmallButton(context, "Son videoyu paylaş", Icon.Kind.SHARE) { lastVideo?.let { if (!ExportSheet.share(context, it)) tell("Video paylaşılamadı.") } }
        private val clip = note()
        private val head = ToggleRow(context, "Videoda baş da oynasın", "Açık: avatar konuşurken başını \"Konuşurken baş\" kartındaki tarzla oynatır. Kapalı: baş sabit, yalnız kamera salınır.", videoHead) { videoHead = it }

        init {
            line(ButtonRow(context, make), 12)
            line(clip, 9)
            line(head, 4)
            line(ButtonRow(context, share), 4)
            line(note("Videolar bu avatarın sesi, sahnesi ve ışığıyla çizilir; uygulamanın Videolar klasöründe durur, paylaşınca galeriye de kopyalanır.", 11.5f, Ui.faint(context)), 10)
            show()
        }

        fun show() {
            make.isEnabled = speech.chosen != null
            clip.text = speech.chosen?.let { "Ses: ${it.id} (Konuşma kartında son çalınan)" } ?: "Önce bir ses ekleyin."
            head.isEnabled = studio.headStyle != null
            share.visibility = if (lastVideo == null) View.GONE else View.VISIBLE
        }
    }

    // ---- leaving

    /** The app is leaving the screen: drawing off screen is not allowed then, and the camera is let go. */
    fun paused() {
        exportSheet?.cancel("Uygulama arka plana alındığı için video yarıda kaldı.")
        if (cameraWanted && liveFace != null) closeCamera()
    }

    /** Stops the sound and the drawing; call when the screen is left. */
    fun close() {
        closed = true
        ticker.removeCallbacksAndMessages(null)
        performance.stop()
        closeCamera()
        speech.close()
        exportSheet?.dismiss()
        avatarView?.shutdown()
        avatarView = null
    }

    companion object { const val PICK_SOUND = 7 }
}
