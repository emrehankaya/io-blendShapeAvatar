package com.emrehan.avatarproto.studio

import android.graphics.Color
import com.emrehan.avatarproto.LiveFace
import com.emrehan.avatarproto.SpeechPlayback
import com.emrehan.avatarproto.StreamPlayback
import com.emrehan.avatarproto.ui.Icon

/** A clip's blendshape weights: `count` rows of `width` values in the avatar's order, `fps` rows a second. */
class Take(val rows: FloatArray, val count: Int, val width: Int, val fps: Double = 30.0)

/** What the avatar speaks: the take, and the sound that says where in it to be (null: the take in a loop, without a sound). */
class Speech(val take: Take, val voice: SpeechPlayback?)

/** One thing the waiting does in a round (avc_idle_beat): from `start` seconds for `length`, of kind IdleKind. */
class IdleBeat(val start: Float, val length: Float, val kind: Int)
class IdleClock(val seconds: Double, val round: Int)
class IdlePlan(val mood: Int, val round: Int, val beats: List<IdleBeat>)

/** How the avatar is being drawn, over the last second (AvatarDriver counts it as it draws). */
class FrameStats(
    val fps: Double = 0.0,
    val stepMs: Double = 0.0,           // the drawing thread's processor time per frame: controller, weights, the renderer's draw call
    val gpuMs: Double = 0.0,            // from asking for a frame to the GPU having finished it (avatar::Renderer::lateness)
)

/**
 * What the face does at each moment, for the avatar's view to draw (the Mac and iPhone apps' FaceInputs.swift). The
 * cards write it on the main thread and the drawing thread reads it, so every field is volatile and what it holds is
 * replaced, never changed in place.
 */
class FaceInputs {
    @Volatile var speech: Speech? = null
    /** Speech that arrives piece by piece; while set, it takes the clip's place. */
    @Volatile var stream: StreamPlayback? = null
    @Volatile var live: LiveFace? = null
    /** Sound is coming out right now (a take without a sound counts too). */
    val talking: Boolean get() = stream?.isActive ?: speech?.let { it.voice?.isPlaying ?: true } ?: false

    @Volatile var sway = true                       // the camera turns slowly round the head while nothing else moves it
    @Volatile var manualYaw = 0f                    // degrees, added to the camera's turn
    val orbit = OrbitCamera()                       // the camera led round him by hand
    /** The body's controls that are not at rest (BodyGuide's names to a weight, -1 to 1), as the face's shapes are weights. */
    @Volatile var body: Map<String, Float> = emptyMap()
    /** What the body does by itself. */
    @Volatile var bodyMotion = BodyMotion()
    /** The head turned on the neck by hand (yaw, pitch, roll in degrees), added to the person's own while the camera follows them. */
    @Volatile var manualHead = floatArrayOf(0f, 0f, 0f)
    @Volatile var followHead = true                 // the person's head turns the avatar's head (not the camera)
    /** How the head moves with the speech, times `headMotionAmount`; null for a still head. */
    @Volatile var headStyle: HeadStyle? = HeadStyle.HAPPY
    @Volatile var headMotionAmount = 1f
    /** The scene's light as set in the light card (SceneLight.values), or null for the scene file's own; applied when the stamp changes. */
    @Volatile var lighting: FloatArray? = null
    @Volatile var lightingStamp = 0
    /** Shapes given a weight by hand (index to weight), put in place of what the speech, the live face and the blinks give. */
    @Volatile var manual: Map<Int, Float> = emptyMap()
    /** Only the shapes set by hand are drawn: every other weight is 0. */
    @Volatile var manualOnly = false
    @Volatile var meshView = MeshView.OFF
    /** The feeling on the face and its idle life, null for none; applied when `moodStamp` changes. */
    @Volatile var mood: Mood? = Mood.NEUTRAL
    @Volatile var moodIntensity = 1f
    @Volatile var moodPace = 1f
    @Volatile var moodNoise = 1f
    @Volatile var moodStamp = 0

    // Set by the view as it draws.
    @Volatile var idleClock: IdleClock? = null
    @Volatile var idlePlan: IdlePlan? = null
    /** The weights drawn last, for the panel that shows them. */
    @Volatile var lastWeights = FloatArray(0)
    @Volatile var frameStats = FrameStats()
}

/** How the head moves while the avatar talks (AVC_HEAD_*, core/include/avatar_core_control.h). */
enum class HeadStyle(val title: String, val turkish: String, val icon: Icon.Kind, val tint: Int, val note: String) {
    CALM("Calm", "Sakin", Icon.Kind.LEAF, Color.rgb(89, 191, 158),
        "Baş neredeyse sabit, hafif öne eğik; vurgularda küçük başı sallamalar, en çok 6° dönüş."),
    HAPPY("Happy", "Neşeli", Icon.Kind.SUN, Color.rgb(250, 194, 56),
        "Baş yana daha çok eğilir, çene hafif yukarıda; vurgularda belirgin başı sallama, 12°'ye kadar dönüş."),
    EXCITED("Excited", "Heyecanlı", Icon.Kind.BOLT, Color.rgb(250, 140, 51),
        "Daha geniş ve hızlı: 19°'ye kadar dönüş, hecelerle birlikte hafif zıplama."),
    SUPER_EXCITED("Super Excited", "Çok heyecanlı", Icon.Kind.FLAME, Color.rgb(240, 77, 89),
        "En canlısı: 28°'ye kadar hızlı dönüşler, hecelerle zıplama, güçlü vurgularda kısa baş sallamaları.");

    /** 1...4, for the card's little bars. */
    val level get() = ordinal + 1
}

/** The feelings the shared controller can put on the face (AVC_MOOD_*, core/include/avatar_core_control.h). */
enum class Mood(val title: String, val turkish: String, val tint: Int, val note: String) {
    NEUTRAL("Neutral", "Nötr", Color.rgb(158, 168, 184),
        "İfade yok; sakin bekler: çoğu zaman size bakar, ara sıra etrafa göz atar, arada hafifçe gülümser ya da dudaklarını bastırır."),
    HAPPY("Happy", "Mutlu", Color.rgb(250, 194, 56),
        "Gülümser; yanaklar kalkar, gözler kısılır. Size dönerken sık sık gülümser, kaş kaldırır; baş dik ve daha eğik."),
    SAD("Sad", "Üzgün", Color.rgb(92, 148, 242),
        "Kaşların içi kalkar, ağız köşeleri düşer, göz kapakları ağırlaşır; çoğunlukla aşağı bakar, yavaş kırpar, iç çeker."),
    ANGRY("Angry", "Kızgın", Color.rgb(240, 92, 82),
        "Kaşlar çatılır, gözler kısılıp dikleşir, dudaklar bastırılır; uzun uzun dik bakar, az kırpar, kısa kaçamak bakışlar."),
    SURPRISED("Surprised", "Şaşkın", Color.rgb(179, 122, 245),
        "Kaşlar kalkar, gözler açılır, çene biraz düşer; etrafa sık ve hızlı bakar, kaşları tekrar tekrar kalkar."),
}

/** The kinds of beat (AVC_IDLE_*), as the mood card names and colours them. */
enum class IdleKind(private val words: String, val color: Int) {
    LOOK("Size bakıyor", 0),
    GLANCE("Yana kısa bir bakış", Color.rgb(115, 199, 217)),
    AWAY("Uzağa bakıyor", Color.rgb(77, 140, 242)),
    DOWN("Aşağı bakıyor, düşünür gibi", Color.rgb(107, 102, 217)),
    UP("Yukarı bakıyor", Color.rgb(140, 217, 242)),
    SMILE("gülümsüyor", Color.rgb(250, 194, 56)),
    BROWS("kaşlarını kaldırıyor", Color.rgb(179, 122, 245)),
    PRESS("dudaklarını bastırıyor", Color.rgb(237, 115, 158)),
    LIPS("dudaklarını ıslatıyor", Color.rgb(237, 115, 158)),
    SIGH("iç çekiyor", Color.rgb(140, 166, 191)),
    SWALLOW("yutkunuyor", Color.rgb(237, 115, 158)),
    SNEER("burnunu kırıştırıyor", Color.rgb(240, 92, 82)),
    WIDE("gözleri açılıyor", Color.rgb(179, 122, 245)),
    SMIRK("yarım gülümsüyor", Color.rgb(250, 194, 56)),
    SQUINT("gözlerini kısıyor", Color.rgb(184, 143, 102)),
    POSTURE("duruşunu değiştiriyor", Color.rgb(89, 191, 158));

    /** 0: where it looks; 1: the face; 2: the head. */
    val lane get() = if (this == POSTURE) 2 else if (ordinal <= 4) 0 else 1
    fun doing(mood: Mood) = if (this == BROWS && mood == Mood.SAD) "kaşlarının içi kalkıyor" else words

    companion object {
        fun of(kind: Int) = entries.getOrNull(kind)
    }
}

/** How the avatar is shown: as it looks, or the mesh it is made of (avatar::Renderer::MeshView, in its order). */
enum class MeshView(val label: String, val help: String) {
    OFF("Avatar", "Avatarın olağan görünüşü"),
    OVER("Avatar + ağ", "Üçgenlerin kenarları avatarın üstünde"),
    EDGES("Ağ", "Yalnız üçgen ağı"),
    POINTS("Noktalar", "Her vertex bir nokta"),
}

/** One part of the mesh, as the renderer counts it (avatar::Renderer::MeshPart). */
class MeshPart(val name: String, val vertices: Int, val points: Int, val triangles: Int, val moved: Int, val color: Int) {
    val label get() = mapOf("face" to "Yüz", "body" to "Ense, boyun, omuzlar", "eyes" to "Gözler", "teeth" to "Dişler", "gums" to "Diş eti ve dil",
        "lashes" to "Kirpikler", "lidshade" to "Kapak gölgesi (çizilmez)", "hair" to "Saç", "crown" to "Tepe saçı")[name] ?: name

    companion object {
        private val order = listOf("face", "body", "eyes", "lashes", "lidshade", "teeth", "gums", "hair", "crown")

        /** From Native.meshParts: a line a part. */
        fun read(text: String): List<MeshPart> = text.lines().mapNotNull { line ->
            val f = line.split(' ')
            if (f.size != 8) return@mapNotNull null
            fun channel(k: Int) = ((f[k].toFloatOrNull() ?: 0f).coerceIn(0f, 1f) * 255 + 0.5f).toInt()
            MeshPart(f[0], f[1].toInt(), f[2].toInt(), f[3].toInt(), f[4].toInt(), Color.rgb(channel(5), channel(6), channel(7)))
        }.sortedBy { p -> order.indexOf(p.name).let { if (it < 0) 99 else it } }
    }
}

/** Shapes given a weight by hand, in the order they were added; drawn in place of what the rest gives for them. */
class ManualShapes(val order: List<Int> = emptyList(), val values: Map<Int, Float> = emptyMap(), val only: Boolean = false) {
    fun with(k: Int, value: Float) = ManualShapes(if (k in order) order else order + k, values + (k to value), only)
    fun without(k: Int) = ManualShapes(order - k, values - k, only)
    fun all(value: Float) = ManualShapes(order, order.associateWith { value }, only)
    fun only(on: Boolean) = ManualShapes(order, values, on)
}

/** The ARKit shapes (and the split brow and cheek ones of the template) in groups by part of the face, each with a short word on what it does. */
object ShapeGuide {
    val groups = listOf("Kaşlar" to "brow", "Gözler" to "eye", "Yanaklar" to "cheek", "Burun" to "nose", "Çene" to "jaw", "Ağız" to "mouth")

    private val words = mapOf(
        "browDown" to "Kaş aşağı iner, çatılır.",
        "browInnerUp" to "Kaşın iç ucu kalkar (endişe, üzüntü).",
        "browOuterUp" to "Kaşın dış ucu kalkar.",
        "cheekPuff" to "Yanak şişer.",
        "cheekSquint" to "Yanak gözün altına doğru kalkar.",
        "eyeBlink" to "Göz kapağı kapanır.",
        "eyeLookDown" to "Göz aşağı bakar.",
        "eyeLookIn" to "Göz burna doğru bakar.",
        "eyeLookOut" to "Göz dışa doğru bakar.",
        "eyeLookUp" to "Göz yukarı bakar.",
        "eyeSquint" to "Göz kısılır, alt kapak kalkar.",
        "eyeWide" to "Göz irileşir, üst kapak kalkar.",
        "jawForward" to "Çene öne çıkar.",
        "jawLeft" to "Çene sola kayar.",
        "jawRight" to "Çene sağa kayar.",
        "jawOpen" to "Çene açılır.",
        "mouthClose" to "Çene açıkken dudaklar kapanır; jawOpen ile birlikte kullanılır.",
        "mouthDimple" to "Ağız köşesi geriye çekilir (gamze).",
        "mouthFrown" to "Ağız köşesi aşağı iner.",
        "mouthFunnel" to "Dudaklar huni gibi öne açılır (\"o\").",
        "mouthLeft" to "Ağzın tamamı sola kayar.",
        "mouthRight" to "Ağzın tamamı sağa kayar.",
        "mouthLowerDown" to "Alt dudak aşağı iner.",
        "mouthPress" to "Dudaklar birbirine bastırılır.",
        "mouthPucker" to "Dudaklar büzülür (öpücük).",
        "mouthRollLower" to "Alt dudak içe kıvrılır.",
        "mouthRollUpper" to "Üst dudak içe kıvrılır.",
        "mouthShrugLower" to "Alt dudak yukarı itilir.",
        "mouthShrugUpper" to "Üst dudak yukarı itilir.",
        "mouthSmile" to "Ağız köşesi yukarı ve yana kalkar (gülümseme).",
        "mouthStretch" to "Ağız köşesi yana gerilir.",
        "mouthUpperUp" to "Üst dudak kalkar.",
        "noseSneer" to "Burun kanadı kalkar, burun kırışır.",
    )

    fun word(name: String): String {
        var base = name
        var side = ""
        if (name.endsWith("Left")) { base = name.removeSuffix("Left"); side = " Kişinin kendi solu." }
        if (name.endsWith("Right")) { base = name.removeSuffix("Right"); side = " Kişinin kendi sağı." }
        if (base == "jaw" || base == "mouth") { base = name; side = "" }        // jawLeft, mouthRight: the side is the move
        return (words[base] ?: "") + side
    }
}
