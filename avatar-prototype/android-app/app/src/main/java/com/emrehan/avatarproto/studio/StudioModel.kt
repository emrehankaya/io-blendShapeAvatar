package com.emrehan.avatarproto.studio

import android.content.Context

/**
 * What the cards beside the avatar set: the scene and its light, the camera, the head, the shapes set by hand and the
 * mesh (the Mac and iPhone apps' StudioModel.swift). What the drawing reads of it is in `inputs`. Main thread only.
 */
class StudioModel(private val context: Context) {
    companion object {
        val scenes = listOf("ofis" to "Ofis", "ev" to "Ev", "dis" to "Dış mekân", "studyo" to "Stüdyo")
    }

    val inputs = FaceInputs()
    /** The scene, the camera's distance, or the mesh was changed: the avatar's view and the chips have to follow. */
    var onChange: () -> Unit = {}

    var scene = "ofis"
        set(value) { if (field != value) { field = value; onChange() } }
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

    val sceneLabel get() = scenes.firstOrNull { it.first == scene }?.second ?: scene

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
