package com.emrehan.avatarproto.studio

import android.content.Context
import android.util.Log
import java.io.File
import java.io.IOException

/**
 * The scenes there are, and the camera's distances in them (the iPhone app's AvatarScene.swift). Four are a photograph behind
 * the avatar; five are places he stands in (tools/make_places.py), each 60 to 110 MB of files. The C++ side reads files by
 * path, so a place is copied out of the package the first time it is opened (ready), not with the rest when the app is new.
 */
object Scenes {
    val photographs = listOf("ofis" to "Ofis", "ev" to "Ev", "dis" to "Dış mekân", "studyo" to "Stüdyo")
    val places = listOf("loft" to "Loft", "kafe" to "Kafe", "sokak" to "Gece sokağı", "iskele" to "İskele", "galeri" to "Galeri")

    fun label(scene: String) = (photographs + places).firstOrNull { it.first == scene }?.second ?: scene
    fun isPlace(scene: String) = places.any { it.first == scene }

    /** Whether a file of the package belongs to a place and waits for it: everything but its picture for the card and its two short texts. */
    fun waits(name: String) = places.any { name.startsWith(it.first + "_") } && !name.endsWith("_thumb.jpg")

    /** The place's files laid out in the app's folder, if they are not there yet. Takes about a second the first time; from any thread. */
    @Synchronized fun ready(context: Context, scene: String, resources: String) {
        if (!isPlace(scene)) return
        val began = System.nanoTime()
        val stamp = File(resources, "place_${scene}_${context.packageManager.getPackageInfo(context.packageName, 0).lastUpdateTime}")
        if (stamp.exists()) return
        val names = (context.assets.list("") ?: emptyArray()).filter { it.startsWith(scene + "_") && waits(it) }
        if (names.isEmpty()) throw IOException("mekânın dosyaları uygulamada yok: $scene")
        File(resources).listFiles { f -> f.name.startsWith("place_${scene}_") }?.forEach { it.delete() }
        for (name in names) context.assets.open(name).use { input -> File(resources, name).outputStream().use { input.copyTo(it, 1 shl 20) } }
        stamp.createNewFile()
        Log.i("AvatarProto", "PLACE $scene: ${names.size} files laid out in %.2f s".format((System.nanoTime() - began) / 1e9))
    }

    /** The camera's distance from the face in a scene's file, metres. */
    private fun metres(resources: String, scene: String): Double = metresOf.getOrPut(scene) {
        runCatching { File(resources, "$scene.scene").readLines().first { it.startsWith("lens ") }.split(' ')[2].toDouble() }.getOrDefault(1.05)
    }
    private val metresOf = java.util.concurrent.ConcurrentHashMap<String, Double>()

    /** How many times further back the camera stands in a view of this size, to keep the head's width in it (avatar::composeJob). */
    private fun stepBack(width: Int, height: Int): Double {
        val aspect = width.toDouble() / maxOf(height, 1)
        return if (aspect < 0.72) minOf(0.72 / aspect, 1.6) else 1.0
    }

    /**
     * Native.setDistance's two numbers for a distance of the slider: how far from the face, metres (the scene's `lens`), and how
     * far for the views of the body (the renderer's `shot`), as on the Mac and the iPhone.
     */
    fun distances(resources: String, scene: String, framing: Double, width: Int, height: Int, body: BodyView): Pair<Float, Float> =
        (metres(resources, scene) * framing * stepBack(width, height)).toFloat() to (framing / 1.25 * if (body == BodyView.WHOLE) 1.12 else 1.0).toFloat()

    /** The job's lines for how much of the default body is under the head and in the picture (Native.loadAvatar's `extra`). */
    fun bodyLines(resources: String, body: BodyView) = if (body == BodyView.OFF) "" else "body $resources\nshot ${body.key}"
}
