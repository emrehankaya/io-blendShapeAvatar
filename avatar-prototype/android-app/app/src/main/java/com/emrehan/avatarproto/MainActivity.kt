package com.emrehan.avatarproto

import android.app.Activity
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import com.emrehan.avatarproto.studio.BodyView
import com.emrehan.avatarproto.studio.FaceInputs
import com.emrehan.avatarproto.studio.Mood
import com.emrehan.avatarproto.studio.Scenes
import com.emrehan.avatarproto.studio.Speech
import com.emrehan.avatarproto.studio.Take
import com.emrehan.avatarproto.ui.Ui
import java.io.File
import java.nio.ByteBuffer
import kotlin.concurrent.thread

private data class Speed(val label: String, val width: Int, val height: Int, val extra: String)

/**
 * The app: one screen at a time (the same flow as the iPhone app's ContentView.swift).
 *
 *   home (the chosen avatar, alive)  ->  a new avatar (film or pick a video)  ->  processing  ->  the speaking avatar
 *
 * Without arguments the app opens on the home screen. For checks from a computer:
 *   adb shell am start -n com.emrehan.avatarproto/.MainActivity --ei capture 1     opens the camera. With --es filmtest <file>
 *                                    a video in the app folder is played in the camera's place and the camera stays shut (FILMGUIDE
 *                                    lines); --ez filmgo true starts and goes on to the avatar without a touch
 *   ... --ei new 1                   the screen before it
 *   ... --es bring <file>            makes a session of a video in the app folder, as picking it in the gallery does, and its avatar
 *   ... --es process <session>       makes the avatar from the capture session <app folder>/<session> (the app makes the folder
 *                                    if it is missing: one made with adb cannot be listed). --ez nodepth true uses the photos
 *                                    only; --ez nonormals true leaves the normal model out. Prints PROCESS lines.
 *   ... --es avatar <folder>         chooses the avatar to show, with any of the others
 *   ... --ei speak 1                 the chosen avatar's screen, silent. With this, speech, mirror or video: --es card mood|headMotion|
 *                                    scene|body|performance|light|head|speech|weights|export goes to that card, --ez wide true gives
 *                                    the avatar the whole screen; --es scene ofis|ev|dis|studyo|loft|kafe|sokak|iskele|galeri and
 *                                    --es bodyview off|face|half|whole open it so instead of in the gallery; --es orbit <yaw>,<pitch>,<nearer>
 *                                    leads the camera there as with the fingers, --es orbit round takes it round him, on and on;
 *                                    --es moodat 2:happy,5:sad chooses feelings on the strip so many seconds in
 *   ... --es import mac_<name>       makes the folders <app folder>/mac_<name>/avatar, for an avatar of the Mac app's to be pushed
 *                                    into with adb (the app cannot read folders adb has made)
 *   ... --es speech <clip>           the chosen avatar speaks that clip (--ef volume 0 plays it silently); leaves
 *                                    speech_take.pack in the app folder for tools/compare_speech.py. --ez stream true hands
 *                                    the clip over in pieces, as a voice service would (STREAM lines); --ez stall true stops
 *                                    the sending for a second and a half, three seconds in. --es video dikey|kare|yatay
 *                                    makes a video of the clip instead (VIDEO lines; the file goes to <app folder>/Videolar);
 *                                    --es videoframes 0,45,90 also keeps those frames as drawn in <app folder>/video_check.
 *                                    --es overlay points|values and --ez clay true open the screen with those filters on
 *   ... --ei selftest 1              the developer screen's self test (SPEEDTEST, AVATAR, RENDER, FPS lines)
 *   ... --ei live 1                  the chosen avatar full screen, moved by a recorded clip's weights in a loop
 *   ... --ei perf 180                the same, measured for 180 s (PERF lines). --es track <folder> runs the mirror's face
 *                                    measurement meanwhile on the pictures in <app folder>/<folder> (a mirror recording's
 *                                    pictures; no camera), to see what it costs the drawing (TRACK lines);
 *                                    --ei trackrate 15: so many measurements a second at most (30 otherwise);
 *                                    --ez trackgpu true: the measurement's models on the graphics chip
 *                                    --ef rate 30: ask the display for that many frames a second instead of 60
 *                                    (--ef rate 0: leave the display alone, 120 on a 120 Hz screen). --es scene, --es bodyview as above
 *   ... --es onscreen "msaa 4"       with any of these: the job lines of everything drawn on the screen, in place of AvatarView.onScreen
 *   ... --es photoquality <folder>   scores the photos in <app folder>/<folder> with the code that chooses a video's frames
 *                                    (QUALITY lines); no camera
 *   ... --ei mirror 1                the chosen avatar in mirror mode: it follows the face the front camera sees (LIVE lines).
 *                                    --es mirrorpictures <folder>: it follows the stored pictures in <app folder>/<folder>
 *                                    (a mirror recording's pictures) instead, and the camera stays shut, unless
 *                                    --es cameratest both|pictures|preview|both15 is given too: then the camera runs as well
 *                                    (OPENS THE CAMERA; its pictures are thrown away unlooked at), to see what it costs the
 *                                    drawing. --es quality "msaa 1;shadowtype pcf": a lighter drawing on this screen
 *   ... --es livetest <folder>       runs the mirror's face measurement on the photos in <app folder>/<folder>
 *   ... --es mirrortest <folder>     runs the mirror's measuring over a mirror recording's pictures in <app folder>/<folder>,
 *                                    in the order and at the times they were taken (its meta.json; 0.2 s apart without one):
 *                                    the resting face, the brows and the lips' rounding as the mirror works them out
 *                                    (MIRRORTEST lines); no camera
 *   ... --ei thumbs 1                draws every avatar's small picture again, as the drawing is now (THUMBS lines)
 *   ... --ei ahead N                 with any of the above: at most N frames on their way to the screen at once (1 as it
 *                                    comes; 0: no limit, as it was until 7 Dec 2026). DRAW lines say how late a frame is shown
 */
class MainActivity : Activity(), Navigator {
    private lateinit var shared: File
    private lateinit var resourcesPath: String
    private lateinit var shapeNames: Array<String>
    private lateinit var library: AvatarLibrary

    private var screen: View? = null
    private var log: TextView? = null
    private var picture: ImageView? = null
    private var measured: AvatarView? = null
    @Volatile private var busy = false

    override fun onCreate(savedInstanceState: Bundle?) {
        // Dialogs and menus follow the phone's light or dark setting, like the screens do.
        setTheme(if (Ui.dark(this)) android.R.style.Theme_Material_NoActionBar else android.R.style.Theme_Material_Light_NoActionBar)
        super.onCreate(savedInstanceState)
        shared = getExternalFilesDir(null) ?: filesDir
        resourcesPath = unpackAssets().absolutePath
        shapeNames = File(resourcesPath, "blendshapes.txt").readLines().filter { it.isNotBlank() }.toTypedArray()
        intent.getStringExtra("import")?.let { name -> if (name.startsWith("mac_") && '/' !in name) Log.i("AvatarProto", "IMPORT $name: " + if (File(File(shared, name), "avatar").mkdirs()) "ready" else "there already") }
        File(shared, "Sesler").mkdirs()
        library = AvatarLibrary(this, shared)
        intent.getStringExtra("avatar")?.let { library.selectedId = it }
        if (Build.VERSION.SDK_INT >= 33) {
            onBackInvokedDispatcher.registerOnBackInvokedCallback(android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT) { goBack() }
        }
        if (Build.VERSION.SDK_INT >= 30) window.setDecorFitsSystemWindows(false)
        window.statusBarColor = Color.TRANSPARENT
        window.navigationBarColor = Color.TRANSPARENT

        val perfSeconds = intent.getIntExtra("perf", 0)
        AvatarView.framesAhead = intent.getIntExtra("ahead", AvatarView.framesAhead)     // --ei ahead N: frames on their way at once (0: no limit)
        intent.getStringExtra("onscreen")?.let { AvatarView.onScreen = it.replace(";", "\n") }
        val session = intent.getStringExtra("process")
        val clip = intent.getStringExtra("speech")
        when {
            perfSeconds > 0 || intent.getIntExtra("live", 0) > 0 -> showMeasured(perfSeconds)
            session != null -> process(File(shared, session).apply { mkdirs() })
            clip != null -> library.current?.avatar?.let { showSpeaking(it, clip) } ?: run { tools(); say("SPEECH error: avatar yok, önce bir çekimden avatar oluşturun") }
            intent.getIntExtra("mirror", 0) > 0 || intent.getIntExtra("speak", 0) > 0 -> library.current?.avatar?.let { showSpeaking(it, null) } ?: run { tools(); say("LIVE error: avatar yok, önce bir çekimden avatar oluşturun") }
            intent.getStringExtra("livetest") != null -> { tools(); inBackground { liveTest(intent.getStringExtra("livetest")!!) } }
            intent.getStringExtra("mirrortest") != null -> { tools(); inBackground { mirrorTest(intent.getStringExtra("mirrortest")!!) } }
            intent.getIntExtra("selftest", 0) > 0 -> { tools(); inBackground { selfTest() } }
            intent.getStringExtra("bring") != null -> { tools(); inBackground { bring(File(shared, intent.getStringExtra("bring")!!)) } }
            intent.getIntExtra("new", 0) > 0 -> newAvatar()
            intent.getStringExtra("photoquality") != null -> { tools(); inBackground { photoQuality(intent.getStringExtra("photoquality")!!) } }
            intent.getIntExtra("thumbs", 0) > 0 -> { tools(); inBackground { redrawThumbnails() } }
            intent.getIntExtra("capture", 0) > 0 -> capture()
            else -> home()
        }
    }

    // ---- going from screen to screen

    /** Puts a screen up: whatever the last one held (camera, drawing engine, sound) is released first. */
    private fun show(view: View, lightBars: Boolean) {
        closeScreen()
        screen = view
        // The screen draws under the status and navigation bars; its content keeps clear of them.
        val left = view.paddingLeft; val top = view.paddingTop; val right = view.paddingRight; val bottom = view.paddingBottom
        view.setOnApplyWindowInsetsListener { v, insets ->
            if (Build.VERSION.SDK_INT >= 30) {
                val bars = insets.getInsets(WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout())
                if (v is SpeakingScreen) v.setInsets(bars.top, bars.bottom)         // full bleed: it places its own bars
                else v.setPadding(left + bars.left, top + bars.top, right + bars.right, bottom + bars.bottom)
            }
            insets
        }
        setContentView(view)
        if (Build.VERSION.SDK_INT >= 30) {
            val light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS or WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS
            window.insetsController?.setSystemBarsAppearance(if (lightBars) light else 0, light)
            window.insetsController?.show(WindowInsets.Type.systemBars())
        }
    }

    private fun closeScreen() {
        when (val s = screen) {
            is HomeScreen -> s.close()
            is CaptureScreen -> s.close()
            is ProcessingScreen -> s.close()
            is SpeakingScreen -> s.close()
        }
        measured?.shutdown()
        measured = null
        log = null
        picture = null
        screen = null
        window.clearFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    }

    override fun home() {
        library.reload()
        show(HomeScreen(this, library, resourcesPath, shapeNames, this), lightBars = !Ui.dark(this))
    }

    /** A new avatar: film a video, or pick one. */
    override fun newAvatar() = show(NewAvatarScreen(this, shared, onFilm = { capture() }, onVideo = { process(it) }, onBack = { home() }), lightBars = !Ui.dark(this))

    /** The camera screen; asks for the camera permission the first time. */
    private fun capture() {
        val standIn = intent.getStringExtra("filmtest")?.let { File(shared, it) }
        if (standIn == null && checkSelfPermission(android.Manifest.permission.CAMERA) != android.content.pm.PackageManager.PERMISSION_GRANTED) {
            return requestPermissions(arrayOf(android.Manifest.permission.CAMERA), 1)
        }
        show(CaptureScreen(this, shared, onFinish = { folder -> process(folder) }, onCancel = { newAvatar() }, standIn = standIn, goAlone = intent.getBooleanExtra("filmgo", false)), lightBars = false)
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        val granted = grantResults.firstOrNull() == android.content.pm.PackageManager.PERMISSION_GRANTED
        if (requestCode == 2) {             // asked by the avatar screen's mirror
            (screen as? SpeakingScreen)?.cameraAnswered(granted)
            return
        }
        if (granted) capture()
        else android.widget.Toast.makeText(this, "Çekim için kamera izni gerekir", android.widget.Toast.LENGTH_LONG).show()
    }

    override fun process(session: File) {
        val model = File(shared, NormalModel.FILE).takeIf { it.exists() && !intent.getBooleanExtra("nonormals", false) }
        if (model == null) Log.i("AvatarProto", "PROCESS normal modeli kullanılmıyor (${NormalModel.FILE} uygulama klasöründe yok ya da kapatıldı)")
        show(ProcessingScreen(this, session, shared, resourcesPath, model, useDepth = !intent.getBooleanExtra("nodepth", false),
            onDone = { avatar ->
                library.reload()
                library.selectedId = session.name
                showSpeaking(avatar, null)
            }, onRetake = { newAvatar() }, onClose = { home() }), lightBars = !Ui.dark(this))
    }

    override fun speak(avatar: File) = showSpeaking(avatar, null)

    private fun showSpeaking(avatar: File, autoplay: String?) {
        show(SpeakingScreen(this, avatar, resourcesPath, shapeNames, shared, this, SpeakingScreen.Options(
            autoplay = autoplay, volume = intent.getFloatExtra("volume", 1f), dump = if (autoplay != null) File(shared, "speech_take.pack").absolutePath else "",
            streamed = intent.getBooleanExtra("stream", false), stall = intent.getBooleanExtra("stall", false),
            card = intent.getStringExtra("card"), wide = intent.getBooleanExtra("wide", false),
            mirror = intent.getIntExtra("mirror", 0) > 0, mirrorPictures = intent.getStringExtra("mirrorpictures"), cameraTest = intent.getStringExtra("cameratest"),
            video = VideoExport.Shape.named(intent.getStringExtra("video")),
            videoFrames = (intent.getStringExtra("videoframes") ?: "").split(",").mapNotNull { it.trim().toIntOrNull() }.toSet(),
            overlay = when (intent.getStringExtra("overlay")) {
                "points" -> FaceOverlayView.Kind.POINTS
                "values" -> FaceOverlayView.Kind.VALUES
                else -> FaceOverlayView.Kind.NONE
            }, clay = intent.getBooleanExtra("clay", false),
            moodAt = (intent.getStringExtra("moodat") ?: "").split(",").mapNotNull { part ->
                val (after, name) = part.split(":").takeIf { it.size == 2 } ?: return@mapNotNull null
                (after.toDoubleOrNull() ?: return@mapNotNull null) to (Mood.entries.firstOrNull { it.name.equals(name, ignoreCase = true) } ?: return@mapNotNull null)
            },
            scene = intent.getStringExtra("scene"), body = BodyView.named(intent.getStringExtra("bodyview")), orbit = intent.getStringExtra("orbit"), quality = (intent.getStringExtra("quality") ?: "").replace(";", "\n"))), lightBars = false)
    }

    /** The developer screen: the self test and a log of what ran. */
    override fun tools() {
        val text = TextView(this).apply { textSize = 13f; setTextColor(Ui.text(this@MainActivity)); setTextIsSelectable(true) }
        val image = ImageView(this).apply { adjustViewBounds = true }
        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(Ui.dp(this@MainActivity, 20), Ui.dp(this@MainActivity, 16), Ui.dp(this@MainActivity, 20), Ui.dp(this@MainActivity, 24))
            addView(Ui.label(this@MainActivity, "Geliştirici araçları", 22f, bold = true))
            addView(Ui.label(this@MainActivity, "Oturtma, doku ve çizimi kayıtlı bir çekimde çalıştırır; süreleri aşağıya ve logcat'e (AvatarProto) yazar.", 14f, Ui.secondary(this@MainActivity)).apply {
                setLineSpacing(0f, 1.2f)
                setPadding(0, Ui.dp(this@MainActivity, 6), 0, Ui.dp(this@MainActivity, 16))
            })
            // (the recorded capture it runs on is a person's measured face: not in a release build)
            if (File(resourcesPath, "bench_fixture.pack").exists()) addView(Ui.primaryButton(this@MainActivity, "Kendi kendini sına").apply {
                setOnClickListener { if (busy) say("Önceki iş sürüyor…") else inBackground { selfTest() } }
            }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
            addView(Ui.secondaryButton(this@MainActivity, "Ana ekrana dön").apply { setOnClickListener { if (!busy) home() } },
                LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(this@MainActivity, 10) })
            addView(image, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(this@MainActivity, 16) })
            addView(text, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(this@MainActivity, 12) })
        }
        show(ScrollView(this).apply {
            setBackgroundColor(Ui.background(this@MainActivity))
            addView(column)
        }, lightBars = !Ui.dark(this))
        log = text
        picture = image
        say("${Build.MANUFACTURER} ${Build.MODEL} (${Build.SOC_MODEL}), Android ${Build.VERSION.RELEASE}; ${library.avatars.size} avatar, ${library.entries.size} çekim")
    }

    private fun goBack() {
        if (busy) return
        when (screen) {
            is HomeScreen -> finish()
            is CaptureScreen -> (screen as CaptureScreen).cancel()
            is ProcessingScreen -> Unit         // nowhere to go while the avatar is being made; a failure offers its own ways out
            is SpeakingScreen -> if (!(screen as SpeakingScreen).goBack()) home()
            else -> home()
        }
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: android.content.Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == SpeakingScreen.PICK_SOUND && resultCode == RESULT_OK) data?.data?.let { (screen as? SpeakingScreen)?.soundPicked(it) }
        if (requestCode == NewAvatarScreen.PICK_VIDEO && resultCode == RESULT_OK) data?.data?.let { (screen as? NewAvatarScreen)?.videoPicked(it) }
    }

    @Deprecated("Android 12 and older call this; newer versions use the callback registered in onCreate")
    override fun onBackPressed() = goBack()

    override fun onPause() {
        if (screen is CaptureScreen) home()         // the camera is released whenever the app leaves the screen
        (screen as? SpeakingScreen)?.paused()
        super.onPause()
    }

    override fun onDestroy() {
        closeScreen()
        super.onDestroy()
    }

    // ---- helpers

    private fun inBackground(work: () -> Unit) {
        busy = true
        thread {
            try { work() } finally { busy = false }
        }
    }

    /** A line for logcat (tag AvatarProto) and, while the developer screen is up, for its log. */
    private fun say(line: String) {
        Log.i("AvatarProto", line)
        runOnUiThread { log?.append(line + "\n\n") }
    }

    /**
     * The C++ side reads files by path, so what lies in the APK's assets is copied out once: all but a place's large files, which
     * wait until it is opened (Scenes.ready), and the avatars that come with the app (AvatarLibrary.bringReady).
     */
    private fun unpackAssets(): File {
        val stamp = File(filesDir, "assets_${packageManager.getPackageInfo(packageName, 0).lastUpdateTime}")
        if (!stamp.exists()) {
            // The sample sounds of an earlier version that this one no longer has would stay in the list. (One's own are in Sesler.)
            val here = (assets.list("") ?: emptyArray()).toSet()
            filesDir.listFiles { f -> f.isFile && (f.name.endsWith(".wav") || f.name.endsWith(".closures.json")) && f.name !in here }?.forEach { it.delete() }
            for (name in assets.list("") ?: emptyArray()) {
                if (!name.contains('.')) continue                 // folders: the ready avatars', and the system's "images" and "webkit"
                if (name == AvatarLibrary.READY_LIST || Scenes.waits(name)) continue
                assets.open(name).use { input -> File(filesDir, name).outputStream().use { input.copyTo(it) } }
            }
            stamp.createNewFile()
        }
        return filesDir
    }

    // ---- checks from a computer

    private fun bring(file: File) {
        val made = runCatching { FilmInfo.bring(file.name, shared) { file.copyTo(it) } }
        made.onSuccess { say("BRING ${file.name} -> ${it.name}"); runOnUiThread { busy = false; process(it) } }.onFailure { say("BRING error: ${it.message}") }
    }

    /** Every avatar's small picture, drawn again (after the drawing has changed: eyes, lashes). */
    private fun redrawThumbnails() {
        val avatars = library.avatars.mapNotNull { it.avatar }
        var drawn = 0
        for (avatar in avatars) {
            val started = System.nanoTime()
            val ok = AvatarLibrary.writeThumbnail(avatar, resourcesPath)
            if (ok) drawn += 1
            say("THUMBS %s: %s, %.2f s".format(avatar.parentFile?.name, if (ok) "drawn" else "could not be drawn", (System.nanoTime() - started) / 1e9))
        }
        runOnUiThread { library.reload() }
        say("THUMBS done: $drawn of ${avatars.size}")
    }

    /** The chosen avatar full screen, moved by a recorded clip's weights in a loop; with seconds > 0, measured. */
    private fun showMeasured(seconds: Int) {
        val avatar = library.current?.avatar ?: File(shared, "avatar_selftest").takeIf { File(it, "avatar.job").exists() }
        if (avatar == null) {
            tools()
            return say("PERF error: avatar yok; önce bir çekimden avatar oluşturun ya da kendi kendini sınamayı çalıştırın")
        }
        val raw = File(resourcesPath, "speech_demo.f32").readBytes()
        val floats = ByteBuffer.wrap(raw).order(java.nio.ByteOrder.LITTLE_ENDIAN).asFloatBuffer()
        val rows = FloatArray(raw.size / 4 / shapeNames.size * shapeNames.size) { floats.get(it) }
        val monitor = if (seconds > 0) PerformanceMonitor(this, seconds) else null
        val quality = (intent.getStringExtra("quality") ?: "").replace(";", "\n")      // e.g. --es quality "msaa 1;shadowtype pcf"
        val inputs = FaceInputs().apply {
            speech = Speech(Take(rows, rows.size / shapeNames.size, shapeNames.size), null)
            mood = null                 // as it was measured until now: the speech and the blinks alone
            headStyle = null
        }
        val scene = intent.getStringExtra("scene") ?: "ev"
        val body = BodyView.named(intent.getStringExtra("bodyview")) ?: if (Scenes.isPlace(scene)) BodyView.WHOLE else BodyView.OFF
        val view = AvatarView(this, avatar.absolutePath, resourcesPath, scene, inputs, shapeNames, 1.0, quality,
            force = intent.getBooleanExtra("force", true), frameRate = intent.getFloatExtra("rate", AvatarView.DEFAULT_FRAME_RATE), body = body) { drawn, time -> monitor?.frame(drawn, time) }
        val scale = intent.getFloatExtra("scale", 1f)                                   // e.g. --ef scale 0.75: draw smaller, let the screen enlarge it
        if (scale < 1f) view.holder.setFixedSize((resources.displayMetrics.widthPixels * scale).toInt(), (resources.displayMetrics.heightPixels * scale).toInt())
        closeScreen()
        measured = view
        screen = view
        window.addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        setContentView(view)
        window.insetsController?.hide(WindowInsets.Type.systemBars())
        intent.getStringExtra("track")?.let { track(view, it, intent.getIntExtra("trackrate", 30), intent.getBooleanExtra("trackgpu", false)) }
    }

    /**
     * The mirror's face measurement on stored pictures, as often as the mirror makes it, for as long as `view` is the
     * screen: what the measurement alone (no camera, no copying of its picture) takes from the avatar's drawing.
     */
    private fun track(view: AvatarView, folder: String, rate: Int, gpu: Boolean) {
        kotlin.concurrent.thread(name = "track-test") {
            val files = (File(shared, folder).listFiles { f -> f.name.endsWith(".jpg", ignoreCase = true) } ?: emptyArray()).sortedBy { it.name }
            val pictures = files.filterIndexed { i, _ -> i % 3 == 0 }.mapNotNull { BitmapFactory.decodeFile(it.path) }
                .map { if (it.width == LiveFace.WIDTH && it.height == LiveFace.HEIGHT) it else Bitmap.createScaledBitmap(it, LiveFace.WIDTH, LiveFace.HEIGHT, true) }
            if (pictures.isEmpty()) return@thread Unit.also { Log.i("AvatarProto", "TRACK error: no .jpg in ${File(shared, folder).path}") }
            val face = LiveFace(this, video = true, gpu = gpu)
            Log.i("AvatarProto", "TRACK ${pictures.size} pictures, at most $rate measurements a second, models on the ${if (gpu) "graphics chip" else "processor"}" +
                if (face.available) "" else " (the face measurement could not be made ready)")
            val interval = 1000L / rate.coerceIn(1, 120)
            var count = 0; var found = 0; var spent = 0L; var last = System.nanoTime(); var next = 0
            while (measured === view && !isDestroyed) {
                val began = System.nanoTime()
                if (face.measure(pictures[next++ % pictures.size]) != null) found++
                val now = System.nanoTime()
                spent += now - began
                count++
                if (now - last >= 5_000_000_000L) {
                    Log.i("AvatarProto", "TRACK %.1f measurements a second, %.0f ms each, a face in %d of %d".format(count * 1e9 / (now - last), spent / 1e6 / count, found, count))
                    count = 0; found = 0; spent = 0L; last = now
                }
                Thread.sleep(maxOf(4L, interval - (now - began) / 1_000_000))
            }
            face.close()
        }
    }

    /**
     * The mirror's measuring over the pictures of a mirror recording in <app folder>/<folder> (480 x 640, as the mirror
     * was given them), one after the other and at the times they were taken, so that what the mirror works out over
     * time (the resting face, the mouth's resting width, the brows) comes out as it would have with the camera.
     */
    private fun mirrorTest(folder: String) {
        val dir = File(shared, folder).apply { mkdirs() }
        val pictures = (dir.listFiles { f -> f.name.endsWith(".jpg", ignoreCase = true) } ?: emptyArray()).sortedBy { it.name }
        if (pictures.isEmpty()) return say("MIRRORTEST error: ${dir.path} içinde .jpg yok")
        val times = runCatching {
            // The recording's meta.json lies beside its "pictures" folder.
            org.json.JSONObject((File(dir, "meta.json").takeIf { it.exists() } ?: File(dir.parentFile, "meta.json")).readText()).getJSONObject("pictures").getJSONArray("seconds").let { a -> DoubleArray(a.length()) { a.getDouble(it) } }
        }.getOrNull()?.takeIf { it.size == pictures.size }
        val face = LiveFace(this)
        for ((index, file) in pictures.withIndex()) {
            val bitmap = BitmapFactory.decodeFile(file.path)?.takeIf { it.width == LiveFace.WIDTH && it.height == LiveFace.HEIGHT } ?: continue
            val at = 100.0 + (times?.get(index) ?: (0.2 * index))       // not from 0: the bookkeeping takes 0 for "never"
            face.testClock = at
            val frame = face.measure(bitmap)
            say("MIRRORTEST %s %.1f s: %s".format(file.name, at - 100, frame?.let { face.describe(it) } ?: "no face"))
        }
        face.close()
        say("MIRRORTEST done")
    }

    /** The mirror's face measurement (blendshape values, head turn) on the photos in <app folder>/<folder>. */
    private fun liveTest(folder: String) {
        val dir = File(shared, folder).apply { mkdirs() }
        val photos = (dir.listFiles { f -> f.name.endsWith(".jpg", ignoreCase = true) } ?: emptyArray()).sortedBy { it.name }
        if (photos.isEmpty()) return say("LIVETEST error: ${dir.path} içinde .jpg yok")
        val face = LiveFace(this, video = false)       // unrelated photos: each face is found anew
        for (photo in photos) {
            var bitmap = BitmapFactory.decodeFile(photo.path, BitmapFactory.Options().apply { inSampleSize = 4 }) ?: continue
            val turn = when (runCatching { android.media.ExifInterface(photo.path).getAttributeInt(android.media.ExifInterface.TAG_ORIENTATION, 1) }.getOrDefault(1)) {
                6 -> 90f; 3 -> 180f; 8 -> 270f; else -> 0f
            }
            if (turn != 0f) bitmap = Bitmap.createBitmap(bitmap, 0, 0, bitmap.width, bitmap.height, android.graphics.Matrix().apply { postRotate(turn) }, true)
            val frame = face.measure(Bitmap.createScaledBitmap(bitmap, LiveFace.WIDTH, LiveFace.HEIGHT, true))
            say("LIVETEST ${photo.name}: " + (frame?.let { "${it.values.size} values; " + face.describe(it) +
                "; heights " + (it.brows?.joinToString(" ") { h -> "%.3f".format(h) } ?: "-") } ?: "no face"))
        }
        face.close()
        say("LIVETEST done")
    }

    /** Scores the photos in a folder as the capture does when it keeps the best of a pose's several (PhotoMeter). No camera. */
    private fun photoQuality(folder: String) {
        val dir = File(shared, folder)
        val photos = (dir.listFiles { f -> f.name.endsWith(".jpg", ignoreCase = true) } ?: emptyArray()).sortedBy { it.name }
        if (photos.isEmpty()) return say("QUALITY error: ${dir.path} içinde .jpg yok")
        val meter = PhotoMeter(this)
        for (photo in photos) {
            val started = System.nanoTime()
            val m = meter.measure(photo)
            say("QUALITY ${photo.name}: " + (m?.let {
                "sharpness %.3f, eyes %.3f, mouth %.3f, score %.3f (face %d px wide; %.0f ms)".format(java.util.Locale.US, it.sharpness, it.eyesOpen, it.mouthOpen,
                    it.score, it.faceWidth, (System.nanoTime() - started) / 1e6)
            } ?: "no face found"))
        }
        meter.close()
        say("QUALITY done")
    }

    /**
     * What can be checked without a camera: the fitting core's speed on a recorded capture, then,
     * when a texture fixture has been pushed to the app's folder (adb push texture_input.pack
     * /sdcard/Android/data/com.emrehan.avatarproto/files/), texture baking, the avatar files and
     * a drawing of them. Results go to the screen, to logcat (tag AvatarProto) and to that folder.
     */
    private fun selfTest() {
        try {
            val res = resourcesPath
            val template = "$res/template_ict.pack"
            say("Hız testi (3 çekim, 5 denemenin en iyisi)")
            say("SPEEDTEST " + Native.runFixture(template, "$res/bench_fixture.pack", false, 5))
            say("SPEEDTEST " + Native.runFixture(template, "$res/bench_fixture.pack", true, 5))

            val fixture = File(shared, "texture_input.pack")
            if (!fixture.exists()) return say("SELFTEST done (texture_input.pack yok: doku ve çizim atlandı)")
            // Its own folder: the self test must not replace an avatar made from a capture.
            val avatar = File(shared, "avatar_selftest").apply { mkdirs() }
            var started = System.nanoTime()
            say("AVATAR " + Native.avatarFromFixture(template, fixture.absolutePath, res, avatar.absolutePath))
            say("AVATAR toplam %.2f s".format((System.nanoTime() - started) / 1e9))
            started = System.nanoTime()
            val side = 640
            val rgba = Native.renderTestSheet(avatar.absolutePath, res, "ev", side) ?: return say("RENDER başarısız (logcat'e bakın)")
            say("RENDER 3 kare %d px: %.2f s".format(side, (System.nanoTime() - started) / 1e9))
            val bitmap = Bitmap.createBitmap(side * 3, side, Bitmap.Config.ARGB_8888)
            bitmap.copyPixelsFromBuffer(ByteBuffer.wrap(rgba))
            File(shared, "device_render.png").outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
            runOnUiThread { picture?.setImageBitmap(bitmap) }
            // Off-screen drawing speed at this phone's own screen size (no display, so no refresh-rate cap),
            // for the full look and for lighter settings, to see what each costs.
            val metrics = resources.displayMetrics
            val w = metrics.widthPixels
            val h = metrics.heightPixels
            for ((label, width, height, extra) in listOf(
                Speed("full look (4x MSAA, soft PCSS shadows)", w, h, ""),
                Speed("no MSAA", w, h, "msaa 1"),
                Speed("plain PCF shadows", w, h, "shadowtype pcf"),
                Speed("no MSAA + PCF shadows", w, h, "msaa 1\nshadowtype pcf"),
                Speed("full look at 75% size", w * 3 / 4, h * 3 / 4, ""),
                Speed("PCF shadows at 75% size", w * 3 / 4, h * 3 / 4, "shadowtype pcf"),
            )) {
                say("FPS $label: " + Native.drawingSpeed(avatar.absolutePath, res, "ev", width, height, 240, extra))
            }
            say("SELFTEST done")
        } catch (e: Throwable) {
            say("Hata: $e")
        }
    }
}
