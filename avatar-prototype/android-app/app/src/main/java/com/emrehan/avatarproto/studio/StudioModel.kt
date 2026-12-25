package com.emrehan.avatarproto.studio

import android.content.Context

/**
 * What the cards beside the avatar set: the scene and its light, the camera, the head, the shapes set by hand and the
 * mesh (the Mac and iPhone apps' StudioModel.swift). What the drawing reads of it is in `inputs`. Main thread only.
 * opening, openingBody: another scene and view of the body than the usual, for checks from a computer.
 */
class StudioModel(private val context: Context, opening: String? = null, openingBody: BodyView? = null) {
    private val kept = context.getSharedPreferences("studio", Context.MODE_PRIVATE)

    val inputs = FaceInputs()
    /** The scene, the camera's distance, or the mesh was changed: the avatar's view and the chips have to follow. */
    var onChange: () -> Unit = {}

    /** An avatar always opens in the gallery, whatever was picked before (as on the iPhone). */
    var scene = opening?.takeIf { key -> (Scenes.photographs + Scenes.places).any { it.first == key } } ?: "galeri"
        set(value) {
            if (field == value) return
            field = value
            if (Scenes.isPlace(value) && bodyView == BodyView.OFF) bodyView = BodyView.WHOLE        // a head alone would hang in the room
            else onChange()
        }
    /** The body under the head: how much of the person is in the picture (kept for the next time). */
    var bodyView = (openingBody ?: BodyView.named(kept.getString("bodyView", null)) ?: BodyView.OFF).let { if (it == BodyView.OFF && Scenes.isPlace(scene)) BodyView.WHOLE else it }
        set(value) {
            if (field == value) return
            field = value
            kept.edit().putString("bodyView", value.key).apply()
            onChange()
        }
    /** Its joints' weights by the controls' names, those that are not at rest. */
    var body: Map<String, Double> = emptyMap()
        set(value) { field = value; inputs.body = value.mapValues { it.value.toFloat() } }
    var bodyMotion = BodyMotion()
        set(value) { field = value; inputs.bodyMotion = value }
    /** The camera's distance from the head; 1 is the scene's own, close view. */
    var framing = 1.25
        set(value) { field = value; onChange() }
    var sway = true
        set(value) { field = value; inputs.sway = value }
    var turn = 0.0
        set(value) { field = value; inputs.manualYaw = value.toFloat() }

    /** The head turned on the neck by hand, degrees. */
    var headYaw = 0.0
        set(value) { field = value; headTurned() }
    var headPitch = 0.0
        set(value) { field = value; headTurned() }
    var headRoll = 0.0
        set(value) { field = value; headTurned() }
    var followHead = true
        set(value) { field = value; inputs.followHead = value }
    var headStyle: HeadStyle? = HeadStyle.HAPPY
        set(value) { field = value; inputs.headStyle = value; onChange() }

    /** The feeling, as the mood card and the strip over the avatar set it (the two always show the same). */
    var feeling = Feeling()
        set(value) {
            if (field == value) return
            field = value
            inputs.mood = value.shown
            inputs.moodIntensity = value.intensity.toFloat()
            inputs.moodPace = (value.pace * if (value.quick) Feeling.QUICKLY else 1.0).toFloat()
            inputs.moodNoise = value.noise.toFloat()
            inputs.moodStamp += 1
            onFeeling()
        }
    var onFeeling: () -> Unit = {}

    /** Chosen while the avatar is watched: the face goes over in half the time. */
    fun pickQuickly(mood: Mood) { feeling = feeling.copy(mood = mood, alive = true, quick = true) }

    /** The feelings the playing sound has been heard with so far, from its beginning. */
    var moodMarks = emptyList<MoodMark>()
        private set
    fun soundBegan() { moodMarks = listOf(MoodMark(0.0, feeling.shown)) }
    /** Another feeling, so many seconds into the sound. */
    fun markMood(at: Double) { moodMarks = MoodMark.adding(feeling.shown, at, moodMarks) }

    var manual = ManualShapes()
        set(value) {
            field = value
            inputs.manual = value.order.associateWith { value.values[it] ?: 0f }
            inputs.manualOnly = value.only
            onChange()
        }
    var meshView = MeshView.OFF
        set(value) { field = value; inputs.meshView = value; onChange() }
    var meshParts: List<MeshPart> = emptyList()
        set(value) { field = value; onChange() }

    private fun headTurned() { inputs.manualHead = floatArrayOf(headYaw.toFloat(), headPitch.toFloat(), headRoll.toFloat()) }

    val sceneLabel get() = Scenes.label(scene)

    // ---- the light

    /** The light in the light card and the scene file's own (as the renderer read it); null until the avatar is drawn. */
    var light: SceneLight? = null
        private set
    private var sceneLight: SceneLight? = null
    private var sceneLightValues = FloatArray(0)
    val lightChanged get() = light != null && light != sceneLight
    /** The light card has to show other numbers than it does. */
    var onLight: () -> Unit = {}

    /** The scene's light was read as the avatar was loaded: the card shows the light kept for this scene, or the scene's own. */
    fun sceneLoaded(own: FloatArray) {
        sceneLightValues = own
        sceneLight = SceneLight.of(own)
        val kept = SceneLight.saved(context, scene)
        light = kept ?: sceneLight
        inputs.lighting = kept?.values
        inputs.lightingStamp += 1
        onLight()
        onChange()
    }

    /** A change by hand is drawn at once and kept for this scene. */
    fun setLight(changed: SceneLight) {
        light = changed
        SceneLight.save(context, changed, scene)
        inputs.lighting = changed.values
        inputs.lightingStamp += 1
        onChange()
    }

    /** Back to the light of the scene's file. */
    fun resetLight() {
        light = sceneLight
        SceneLight.save(context, null, scene)
        inputs.lighting = sceneLightValues
        inputs.lightingStamp += 1
        onLight()
        onChange()
    }
}

/** The feeling on the face and how it comes there. */
data class Feeling(
    val mood: Mood = Mood.NEUTRAL,
    val intensity: Double = 1.0,
    val pace: Double = 1.0,             // times the usual time of going over from one feeling to another
    val noise: Double = 1.0,
    val alive: Boolean = true,          // off: speech and blinks alone
    val quick: Boolean = false,         // chosen on the strip: QUICKLY times the pace
) {
    val shown: Mood? get() = if (alive) mood else null
    companion object { const val QUICKLY = 0.5 }
}

/** From this moment of the sound on it was heard with this feeling. */
data class MoodMark(val seconds: Double, val mood: Mood?) {
    companion object {
        fun adding(mood: Mood?, at: Double, to: List<MoodMark>): List<MoodMark> {
            val kept = to.filter { it.seconds < at - 0.1 }          // (two touches at once are one)
            return if (kept.isNotEmpty() && kept.last().mood == mood) kept else kept + MoodMark(if (kept.isEmpty()) 0.0 else at, mood)
        }
    }
}
