package com.emrehan.avatarproto.studio

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.graphics.BitmapFactory
import android.graphics.Color
import android.graphics.Outline
import android.graphics.drawable.GradientDrawable
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.ViewOutlineProvider
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import java.io.File
import java.util.Locale
import kotlin.math.abs
import kotlin.math.roundToInt

private fun degrees(value: Double) = "${value.roundToInt()}°"

fun copyText(context: Context, text: String) =
    (context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(ClipData.newPlainText("avatar", text))

/** The scene, the camera's distance and its turn round the head (the Mac and iPhone apps' SceneCards.swift, as the two cards below). */
class SceneCard(context: Context, private val studio: StudioModel) : Card(context, "Sahne", Icon.Kind.BULB) {
    private val tiles = ArrayList<SceneTile>()

    init {
        line(note("3D mekânlar"), 12)
        rows(Scenes.places.chunked(2).let { r -> if (Scenes.places.size % 2 == 1) listOf(Scenes.places.take(2), Scenes.places.drop(2)) else r }) { if (it == 2) 84 else 64 }
        line(note("Fotoğraf arka plan"), 12)
        rows(listOf(Scenes.photographs)) { 48 }
        line(SliderRow(context, "Uzaklık", 0.8, 1.8, studio.framing, { "%.2f×".format(Locale.US, it) }, "Kameranın başa uzaklığı; 1 sahnenin yakın görünüşü.") { studio.framing = it })
        line(SliderRow(context, "Döndür", -180.0, 180.0, studio.turn, ::degrees, "Kamerayı başın çevresinde döndürür.") { studio.turn = it }, 0)
        line(ToggleRow(context, "Kamera yavaşça salınsın", on = studio.sway) { studio.sway = it }, 0)
        show()
    }

    private fun rows(rows: List<List<Pair<String, String>>>, high: (Int) -> Int) {
        for (row in rows) line(LinearLayout(context).apply {
            for ((k, scene) in row.withIndex()) {
                val tile = SceneTile(context, scene.first, scene.second, large = row.size == 2) { studio.scene = scene.first }
                tiles += tile
                addView(tile, LayoutParams(0, Ui.dp(context, high(row.size)), 1f).apply { if (k > 0) marginStart = Ui.dp(context, 8) })
            }
        }, 7)
    }

    /** The scene that is shown, marked. */
    fun show() { for (tile in tiles) tile.chosen = tile.key == studio.scene }
}

/** A scene to choose, shown by its picture (<key>_thumb.jpg among the resources). */
@android.annotation.SuppressLint("ViewConstructor")
private class SceneTile(context: Context, val key: String, name: String, large: Boolean, onPick: () -> Unit) : FrameLayout(context) {
    private val round = Ui.dp(context, 9).toFloat()
    private val rim = View(context)
    var chosen = false
        set(value) {
            if (field == value && rim.background != null) return
            field = value
            rim.background = Ui.rounded(0, round, if (value) Ui.accent else Ui.line(context), Ui.dp(context, if (value) 2.5f else 1f))
            isSelected = value
        }

    init {
        clipToOutline = true
        outlineProvider = object : ViewOutlineProvider() {
            override fun getOutline(view: View, outline: Outline) = outline.setRoundRect(0, 0, view.width, view.height, round)
        }
        setBackgroundColor(Ui.subtle(context))
        addView(ImageView(context).apply {
            scaleType = ImageView.ScaleType.CENTER_CROP
            BitmapFactory.decodeFile(File(context.filesDir, key + "_thumb.jpg").path)?.let { setImageBitmap(it) }
        }, LayoutParams(MATCH_PARENT, MATCH_PARENT))
        val side = Ui.dp(context, if (large) 8 else 5)
        addView(Ui.label(context, name, if (large) 15f else 11.5f, Color.WHITE, bold = true).apply {
            maxLines = 1
            ellipsize = android.text.TextUtils.TruncateAt.END
            setPadding(side, Ui.dp(context, 14), side, Ui.dp(context, if (large) 6 else 4))
            background = GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, intArrayOf(Color.TRANSPARENT, Color.argb(166, 0, 0, 0)))
        }, LayoutParams(MATCH_PARENT, WRAP_CONTENT, Gravity.BOTTOM))
        addView(rim, LayoutParams(MATCH_PARENT, MATCH_PARENT))
        foreground = Ui.pressable(0, round, true)
        isClickable = true
        contentDescription = name
        setOnClickListener { onPick() }
        chosen = false
    }
}

/** The scene's light: the key light's place, strength, colour and shadow, and the room's light. Kept per scene. */
class LightCard(context: Context, private val studio: StudioModel) : Card(context, "Işık", Icon.Kind.SUN) {
    private val body = LinearLayout(context).apply { orientation = VERTICAL }
    private val waiting = note("Avatar yüklenince sahnenin ışığı burada ayarlanır.")
    private val azimuth = slider("Yön", -180.0, 180.0, ::side, "Ana ışığın başın çevresindeki yeri: 0 önden, eksi resmin solundan, artı sağından; ±180 arkadan.") { l, v -> l.copy(azimuth = v) }
    private val elevation = slider("Yükseklik", -30.0, 90.0, ::degrees, "Ana ışık ne kadar yukarıdan geliyor: 0 yüz hizasından, 90 tam tepeden, eksi aşağıdan.") { l, v -> l.copy(elevation = v) }
    private val lux = slider("Şiddet", 0.0, 150000.0, { thousands(it) + " lx" }, "Ana ışığın gücü (lüks).") { l, v -> l.copy(lux = v) }
    private val kelvin = slider("Renk", 2000.0, 9000.0, { "${(it / 50).toInt() * 50} K" }, "Ana ışığın renk sıcaklığı: düşük sıcak (akkor lamba), yüksek soğuk (gölgede gün ışığı).") { l, v -> l.copy(kelvin = v) }
    private val room = slider("Oda ışığı", 0.0, 80000.0, { thousands(it) + " lx" }, "Odanın (HDRI) her yönden gelen ışığı; gölgedeki yerleri bu aydınlatır. Arka plan da bununla açılır, kararır.") { l, v -> l.copy(room = v) }
    private val shadows = ToggleRow(context, "Gölge", "Ana ışık gölge düşürsün: burun yanağa, çene boyna, saç alna.", true) { on -> change { it.copy(shadows = on) } }
    private val softness = slider("Gölge kenarı", 0.2, 4.0, { "%.1f".format(Locale.US, it) }, "Gölgenin kenarı: küçük keskin (küçük, uzak ışık), büyük yumuşak (büyük, yakın ışık).") { l, v -> l.copy(softness = v) }
    private val own = SmallButton(context, "Sahnenin ışığı") { studio.resetLight() }
    private val about = note()
    private val copy: SmallButton = SmallButton(context, "Değerleri kopyala", Icon.Kind.COPY) { copied() }

    init {
        line(waiting)
        line(body, 6)
        for (view in listOf(azimuth, elevation, lux, kelvin, room, shadows, softness)) body.addView(view)
        body.addView(ButtonRow(context, own, copy, apart = true), LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT).apply { topMargin = Ui.dp(context, 8) })
        body.addView(about, LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
        show()
    }

    private fun slider(label: String, from: Double, to: Double, shown: (Double) -> String, tip: String, set: (SceneLight, Double) -> SceneLight) =
        SliderRow(context, label, from, to, from, shown, tip) { v -> change { set(it, v) } }

    private fun change(how: (SceneLight) -> SceneLight) {
        studio.setLight(how(studio.light ?: return))
        state()
    }

    private fun copied() {
        val light = studio.light ?: return
        copyText(context, "# ${studio.scene}\n${light.sceneLines}")
        copy.set("Kopyalandı", Icon.Kind.CHECK)
    }

    /** The model's light into the controls (another scene, or back to the scene's own). */
    fun show() {
        val light = studio.light
        waiting.visibility = if (light == null) View.VISIBLE else View.GONE
        body.visibility = if (light == null) View.GONE else View.VISIBLE
        if (light == null) return
        val place = Scenes.isPlace(studio.scene)
        lux.upTo(if (place) 400000.0 else 150000.0)
        about.text = if (place) "Mekânın güneşi ve lambaları yerinde durur: yön ve yükseklik avatarın ışığını ve gölgesini çevirir; şiddet, renk ve oda ışığı mekânda da değişir. Ayarlar bu sahne için saklanır."
            else "Ayarlar bu sahne için saklanır; konuşma videosu da bu ışıkla çizilir."
        azimuth.value = light.azimuth; elevation.value = light.elevation; lux.value = light.lux; kelvin.value = light.kelvin; room.value = light.room
        shadows.isOn = light.shadows; softness.value = light.softness
        state()
    }

    private var tinted = 0
    private fun state() {
        val light = studio.light ?: return
        own.isEnabled = studio.lightChanged
        softness.isEnabled = light.shadows
        copy.set("Değerleri kopyala", Icon.Kind.COPY)
        val c = SceneLight.rgb(light.kelvin)
        val tint = Color.rgb((c[0] * 255).toInt(), (c[1] * 255).toInt(), (c[2] * 255).toInt())
        if (tint != tinted) { tinted = tint; kelvin.tint(tint) }
    }

    private companion object {
        /** Where the light stands, in words: "önden", "56° sol", "140° sağ". */
        fun side(azimuth: Double): String {
            val a = azimuth.roundToInt()
            return if (abs(a) <= 2) "önden" else if (abs(a) >= 178) "arkadan" else "${abs(a)}° " + if (a < 0) "sol" else "sağ"
        }

        fun thousands(value: Double) = if (value >= 1000) "%.0f bin".format(value / 1000) else "%.0f".format(value)
    }
}

/** The head turned on the neck by hand, and whether the person's own head turns it while the camera follows them. */
class HeadCard(context: Context, private val studio: StudioModel) : Card(context, "Baş ve boyun", Icon.Kind.PERSON) {
    private val yaw = line(SliderRow(context, "Sağa – sola", -80.0, 80.0, studio.headYaw, ::degrees, "Yüz avatarın soluna (resmin sağına) döner") { studio.headYaw = it; state() }, 6)
    private val pitch = line(SliderRow(context, "Aşağı – yukarı", -45.0, 45.0, studio.headPitch, ::degrees, "Artı: aşağı bakar") { studio.headPitch = it; state() }, 0)
    private val roll = line(SliderRow(context, "Yana yatır", -40.0, 40.0, studio.headRoll, ::degrees, "Artı: sağ omzuna doğru") { studio.headRoll = it; state() }, 0)
    private val zero = SmallButton(context, "Açıları sıfırla") {
        studio.headYaw = 0.0; studio.headPitch = 0.0; studio.headRoll = 0.0
        yaw.value = 0.0; pitch.value = 0.0; roll.value = 0.0
        state()
    }

    init {
        line(LinearLayout(context).apply { gravity = android.view.Gravity.END; addView(zero) }, 6)
        line(ToggleRow(context, "Kamerada başımı izlesin", "Açık: başınızı çevirince avatar da boynuyla başını çevirir. Kapalı: kamera avatarın etrafında döner.", studio.followHead) { studio.followHead = it }, 4)
        state()
    }

    private fun state() { zero.isEnabled = studio.headYaw != 0.0 || studio.headPitch != 0.0 || studio.headRoll != 0.0 }
}
