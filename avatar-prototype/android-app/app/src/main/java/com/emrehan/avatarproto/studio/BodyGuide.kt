package com.emrehan.avatarproto.studio

import com.emrehan.avatarproto.Native

// The body under the head and how it is moved: what the body card shows and sets (the Mac and iPhone apps' BodyCard.swift,
// its words and numbers; the card itself is BodyCard.kt).

/** How much of the person is in the picture: the head alone without a body, or the body under it seen from near to far (the renderer's `shot`). */
enum class BodyView(val key: String, val label: String) {
    OFF("off", "Bedensiz"), FACE("face", "Yüz"), HALF("half", "Yarım"), WHOLE("whole", "Tam boy");

    companion object {
        fun named(key: String?) = entries.firstOrNull { it.key == key }
    }
}

/** What the body does by itself (avatar::BodyMotion): stands alive, talks with its hands, makes a gesture. On the phones it does not walk. */
data class BodyMotion(
    val alive: Boolean = true,          // standing he breathes, shifts his weight, looks about
    val handsTalk: Boolean = true,      // his hands go with what he says
    val gesture: Int = -1,              // which of BodyGuide.gestures ...
    val gestures: Int = 0,              // ... counted up for each he makes
)

/** The parts of the body to move. Left and right are the person's own. */
enum class BodyPart(val title: String, val pairTitle: String, val side: String?) {
    TORSO("Gövde", "Gövde", null), WHOLE("Bütün beden", "Bütün beden", null),
    LEFT_ARM("Sol kol", "İki kol", "Left"), RIGHT_ARM("Sağ kol", "İki kol", "Right"),
    LEFT_HAND("Sol el", "İki el", "Left"), RIGHT_HAND("Sağ el", "İki el", "Right"),
    LEFT_LEG("Sol bacak", "İki bacak", "Left"), RIGHT_LEG("Sağ bacak", "İki bacak", "Right");

    val isHand get() = this == LEFT_HAND || this == RIGHT_HAND
}

/** The fingers. */
enum class Digit(val key: String, val title: String) {
    THUMB("thumb", "Başparmak"), INDEX("index", "İşaret parmağı"), MIDDLE("middle", "Orta parmak"), RING("ring", "Yüzük parmağı"), LITTLE("little", "Serçe parmak")
}

/** The body's controls (body.txt, made by tools/body) by part, each with a short name and what it does. */
object BodyGuide {
    class Control(val name: String, val label: String, val tip: String, val from: Double = -1.0)
    /** A movement he can be asked for: `index` in the renderer's order. */
    class Gesture(val index: Int, val key: String, val title: String, val tip: String)
    /** Weights to start from, by the controls' names (a hand's without the side). */
    class Pose(val key: String, val title: String, val weights: Map<String, Double>)

    private var folder = ""
    private var controlNames = emptyArray<String>()
    private var gestureNames = emptyArray<String>()

    @Synchronized private fun read(from: String) {
        if (folder == from) return
        controlNames = Native.bodyNames(from, false)
        gestureNames = Native.bodyNames(from, true)
        folder = from
    }

    /** The controls' names in the renderer's order; empty where the app has no body in it. */
    fun names(resources: String): Array<String> { read(resources); return controlNames }

    /** The movements he can be asked for (moves.txt, keyed in Blender by tools/body/moves.py). */
    fun gestures(resources: String): List<Gesture> {
        read(resources)
        return gestureNames.withIndex().mapNotNull { (k, name) -> ours[name]?.let { Gesture(k, name, it.first, it.second) } }
    }

    private val ours = mapOf(
        "salla" to ("El salla" to "Sağ eliyle selam verir."),
        "goster" to ("İşaret et" to "İşaret parmağıyla size doğru gösterir."),
        "omuz" to ("Omuz silk" to "Omuzlarını kaldırır, avuçlarını açar."),
        "say" to ("Parmakla say" to "Birden beşe kadar parmaklarını tek tek açar."),
        "begen" to ("Beğen" to "Başparmağını kaldırır."),
        "tamam" to ("Tamam" to "Başparmağı ile işaret parmağını birleştirir."),
        "dusun" to ("Düşün" to "Elini çenesine götürür, parmağıyla hafifçe vurur."),
        "alkis" to ("Alkışla" to "Ellerini çırpar."),
        "parmaklar" to ("Parmak oynat" to "Her parmağını sırayla kapatıp açar, sonra tek tek başparmağına değdirir."),
    )

    private val torso = listOf(
        Control("backBend", "Öne eğil", "Bel ve sırt öne eğilir; eksi: geriye yaslanır."),
        Control("backLean", "Yana eğil", "Gövde yana eğilir."),
        Control("backTurn", "Beli döndür", "Gövde belden döner, ayaklar yerinde kalır."),
        Control("hipsBend", "Kalça", "Kalça öne devrilir; eksi: arkaya. Bacaklar da onunla gider."),
        Control("hipsLean", "Kalça yana", "Kalça yana yatar: artı sol kalçayı indirir, eksi sağ kalçayı."),
    )
    private val whole = listOf(
        Control("hipsTurn", "Çevir", "Kişi olduğu yerde döner; ±1 arkasını döndürür."),
        Control("moveUp", "Yüksel", "Beden yerden yükselir (zıplama), metre.", 0.0),
        Control("moveLeft", "Yana git", "Beden kendi soluna gider, eksi: sağına; 1 üç metredir."),
        Control("moveForward", "Öne git", "Beden öne gider, eksi: geriye; 1 üç metredir."),
    )
    private val arm = listOf(
        Control("armForward", "Öne kaldır", "Kol öne ve yukarı kalkar; eksi: arkaya."),
        Control("armOut", "Yana aç", "Kol yana ve yukarı açılır; eksi: gövdenin önüne kapanır."),
        Control("armTurn", "Kolu döndür", "Kol kendi ekseninde döner: yana açık ve dirsek bükülüyken artı eli yukarı, eksi aşağı getirir."),
        Control("elbowBend", "Dirsek", "Dirsek bükülür.", 0.0),
        Control("shoulderUp", "Omuz yukarı", "Omuz kalkar (omuz silkme); eksi: düşer."),
        Control("shoulderForward", "Omuz öne", "Omuz öne gelir; eksi: geriye çekilir."),
    )
    /** The wrist and the palm, without the fingers. */
    val palm = listOf(
        Control("forearmTurn", "Avuç içi", "Ön kol döner: artı avuç yukarı bakar, eksi aşağı."),
        Control("wristBend", "Bilek bük", "Bilek avuca doğru bükülür; eksi: elin sırtına doğru."),
        Control("wristSide", "Bilek yana", "Bilek serçe parmak ile başparmak yönünde oynar."),
    )
    private val leg = listOf(
        Control("legForward", "Öne kaldır", "Bacak kalçadan öne kalkar; eksi: geriye."),
        Control("legOut", "Yana aç", "Bacak yana açılır; eksi: öteki bacağın önüne geçer."),
        Control("legTurn", "Döndür", "Bacak kendi ekseninde döner."),
        Control("kneeBend", "Diz", "Diz bükülür.", 0.0),
        Control("footUp", "Ayak bileği", "Ayağın ucu kalkar; eksi: topuk kalkar, parmak ucuna basar."),
        Control("footRoll", "Bilek yana", "Ayağın dış kenarı kalkar; eksi: iç kenarı."),
        Control("toesUp", "Ayak parm.", "Ayak parmakları yukarı kıvrılır; eksi: aşağı."),
    )

    /** A finger's joints: all together, then one by one. */
    fun digit(d: Digit): List<Control> = if (d == Digit.THUMB) listOf(
        Control("thumbClose", "Kapan", "Başparmak yumruğun üstüne kapanır; eksi: açılır."),
        Control("thumbAcross", "Karşıya", "Başparmak avucun önünden serçe parmağa doğru gider; eksi: elden uzaklaşır."),
        Control("thumbForward", "Öne", "Başparmak avucun önüne çıkar; eksi: elin yanına yatar."),
        Control("thumbCurl", "Uç boğumlar", "Başparmağın iki uç boğumu bükülür; eksi: gerilir."),
    ) else listOf(
        Control(d.key + "Close", "Kapan", "Parmak bütün boğumlarıyla kapanır; eksi: geriye gerilir."),
        Control(d.key + "Bend", "Kök boğum", "Parmak yalnız elle birleştiği yerden bükülür; eksi: geriye."),
        Control(d.key + "Curl", "Uç boğumlar", "Parmağın iki uç boğumu kıvrılır; eksi: dümdüz olur."),
        Control(d.key + "Side", "Yana aç", "Parmak yanındakinden ayrılır; eksi: ona yaklaşır."),
    )

    val fingerNames = Digit.entries.flatMap { d -> digit(d).map { it.name } }

    fun controls(part: BodyPart): List<Control> = when (part) {
        BodyPart.TORSO -> torso
        BodyPart.WHOLE -> whole
        BodyPart.LEFT_ARM, BodyPart.RIGHT_ARM -> arm
        BodyPart.LEFT_HAND, BodyPart.RIGHT_HAND -> palm + Digit.entries.flatMap { digit(it) }
        BodyPart.LEFT_LEG, BodyPart.RIGHT_LEG -> leg
    }

    /** How far a finger is closed, 0..1, for the drawings of a hand; `weight`: a control's by its name. */
    fun closed(d: Digit, weight: (String) -> Double): Float {
        fun v(what: String) = weight(d.key + what)
        val bent = if (d == Digit.THUMB) v("Close") + 0.5 * v("Across") + 0.4 * v("Curl") else v("Close") + 0.45 * v("Bend") + 0.5 * v("Curl")
        return bent.coerceIn(0.0, 1.0).toFloat()
    }

    /** How a hand can be held, to start from. Only the fingers; names without the side. */
    val hands: List<Pose> = run {
        val four = listOf(Digit.INDEX, Digit.MIDDLE, Digit.RING, Digit.LITTLE)
        fun held(closed: List<Digit>, straight: List<Digit>, vararg more: Pair<String, Double>): Map<String, Double> = buildMap {
            putAll(more)
            for (d in closed) put(d.key + "Close", 1.0)
            for (d in straight) { put(d.key + "Curl", -1.0); put(d.key + "Bend", -0.35) }
        }
        listOf(
            Pose("rahat", "Rahat", emptyMap()),
            Pose("acik", "Açık", held(emptyList(), four, "indexSide" to 0.8, "ringSide" to 0.6, "littleSide" to 0.95, "thumbAcross" to -0.8, "thumbCurl" to -0.6)),
            Pose("yumruk", "Yumruk", held(Digit.entries, emptyList())),
            Pose("bir", "Bir", held(listOf(Digit.THUMB, Digit.MIDDLE, Digit.RING, Digit.LITTLE), listOf(Digit.INDEX))),
            Pose("iki", "İki", held(listOf(Digit.THUMB, Digit.RING, Digit.LITTLE), listOf(Digit.INDEX, Digit.MIDDLE), "indexSide" to 0.75, "middleSide" to -0.4)),
            Pose("uc", "Üç", held(listOf(Digit.THUMB, Digit.LITTLE), listOf(Digit.INDEX, Digit.MIDDLE, Digit.RING), "indexSide" to 0.4, "ringSide" to 0.35)),
            Pose("begen", "Beğen", held(four, emptyList(), "thumbAcross" to -1.0, "thumbCurl" to -1.0)),
            Pose("tamam", "Tamam", mapOf("indexBend" to 0.5, "indexCurl" to 0.12, "middleCurl" to -0.5, "ringCurl" to -0.6, "littleCurl" to -0.7, "ringBend" to -0.1, "littleBend" to -0.3,
                "thumbForward" to 0.12, "thumbAcross" to 0.14, "thumbCurl" to 0.2)),
        )
    }

    /** Ready weights to start from; every joint can be moved on from there. */
    val samples: List<Pose> = run {
        fun both(vararg w: Pair<String, Double>) = w.flatMap { listOf(it.first + "Left" to it.second, it.first + "Right" to it.second) }.toMap()
        listOf(
            Pose("ac", "Kolları aç", both("armOut" to 0.6)),
            Pose("comel", "Çömel", both("legForward" to 0.6, "kneeBend" to 0.72, "footUp" to 0.64, "armForward" to 0.45) + ("backBend" to 0.25)),
            Pose("adim", "Adım", mapOf("legForwardLeft" to 0.26, "legForwardRight" to -0.6, "kneeBendRight" to 0.2, "kneeBendLeft" to 0.05, "armForwardLeft" to -0.5,
                "armForwardRight" to 0.18, "elbowBendRight" to 0.25, "elbowBendLeft" to 0.1, "footUpRight" to -0.42, "footUpLeft" to 0.29)),
            Pose("uzan", "Yukarı uzan", both("armForward" to 0.97, "armOut" to 0.06, "elbowBend" to 0.05, "footUp" to -0.45, "shoulderUp" to 0.5) + ("backBend" to -0.25)),
            Pose("egil", "Öne eğil", both("armForward" to 0.45, "legForward" to 0.31, "kneeBend" to 0.06) + mapOf("backBend" to 0.75, "hipsBend" to 0.7)),
            Pose("tek", "Tek ayak", mapOf("legForwardLeft" to 0.62, "kneeBendLeft" to 0.62, "footUpLeft" to -0.3, "armOutLeft" to 0.55, "armOutRight" to 0.55, "backLean" to -0.06)),
        )
    }
}
