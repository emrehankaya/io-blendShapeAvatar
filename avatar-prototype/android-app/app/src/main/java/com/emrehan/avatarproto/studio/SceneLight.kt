package com.emrehan.avatarproto.studio

import android.content.Context
import org.json.JSONObject
import java.util.Locale
import kotlin.math.cos
import kotlin.math.ln
import kotlin.math.pow
import kotlin.math.sin

/**
 * A scene's light as the light card sets it (avatar::Lighting in the shared renderer): the key light's place, strength,
 * colour and shadows, and the room's light. Each scene starts from its own file's light; what is set by hand is kept per
 * scene until "Sahnenin ışığı" brings the file's light back. The Mac and iPhone apps' SceneLight.swift.
 */
data class SceneLight(
    val azimuth: Double = 0.0,          // degrees round the head: 0 in front, +90 at the picture's right
    val elevation: Double = 30.0,       // degrees above level
    val lux: Double = 30000.0,
    val kelvin: Double = 6500.0,        // the key light's colour as a temperature
    val shadows: Boolean = true,
    val softness: Double = 1.0,         // how soft the shadows' edges are (PCSS penumbra scale)
    val room: Double = 30000.0,         // the room's light (the HDRI), which also sets the backdrop's brightness
) {
    /** The nine numbers of Native.setLighting. */
    val values: FloatArray get() {
        val c = rgb(kelvin)
        return floatArrayOf(azimuth.toFloat(), elevation.toFloat(), lux.toFloat(), c[0].toFloat(), c[1].toFloat(), c[2].toFloat(),
            if (shadows) 1f else 0f, softness.toFloat(), room.toFloat())
    }

    /** The light as lines of a scene file (assets/core/scenes), to be written into a scene or a preset. */
    val sceneLines: String get() {
        val a = Math.toRadians(azimuth)
        val e = Math.toRadians(elevation)
        val c = rgb(kelvin)
        return String.format(Locale.US, "light %.3f %.3f %.3f %.2f %.2f %.2f %.0f %d\nibl … %.0f   (oda ışığı)\nshadow_softness %.2f",
            -sin(a) * cos(e), -sin(e), -cos(a) * cos(e), c[0], c[1], c[2], lux, if (shadows) 1 else 0, room, softness)
    }

    companion object {
        /** From the renderer's numbers (as the scene file set them); the colour becomes the nearest temperature. */
        fun of(v: FloatArray) = SceneLight(v[0].toDouble(), v[1].toDouble(), v[2].toDouble(), kelvin(v[3].toDouble(), v[4].toDouble(), v[5].toDouble()),
            v[6] > 0.5f, v[7].toDouble(), v[8].toDouble())

        // ---- kept per scene

        private fun store(context: Context) = context.getSharedPreferences("lighting", Context.MODE_PRIVATE)

        fun saved(context: Context, scene: String): SceneLight? = store(context).getString(scene, null)?.let { text ->
            runCatching {
                val o = JSONObject(text)
                SceneLight(o.getDouble("azimuth"), o.getDouble("elevation"), o.getDouble("lux"), o.getDouble("kelvin"), o.getBoolean("shadows"),
                    o.getDouble("softness"), o.getDouble("room"))
            }.getOrNull()
        }

        fun save(context: Context, light: SceneLight?, scene: String) = store(context).edit().apply {
            if (light == null) remove(scene)
            else putString(scene, JSONObject().put("azimuth", light.azimuth).put("elevation", light.elevation).put("lux", light.lux).put("kelvin", light.kelvin)
                .put("shadows", light.shadows).put("softness", light.softness).put("room", light.room).toString())
        }.apply()

        // ---- colour temperature

        /** The colour of a black body at `kelvin`, sRGB, scaled so that its largest channel is 1 (Tanner Helland's fit to the CIE tables). */
        fun rgb(kelvin: Double): DoubleArray {
            val t = kelvin / 100
            val r = if (t <= 66) 255.0 else 329.698727446 * (t - 60).pow(-0.1332047592)
            val g = if (t <= 66) 99.4708025861 * ln(t) - 161.1195681661 else 288.1221695283 * (t - 60).pow(-0.0755148492)
            val b = if (t > 66) 255.0 else if (t <= 19) 0.0 else 138.5177312231 * ln(t - 10) - 305.0447927307
            val c = doubleArrayOf(r, g, b).map { it.coerceIn(0.0, 255.0) / 255 }
            val top = maxOf(c.max(), 1e-3)
            return DoubleArray(3) { c[it] / top }
        }

        /** The temperature whose colour is nearest to an sRGB colour (both scaled to a largest channel of 1). */
        fun kelvin(r: Double, g: Double, b: Double): Double {
            val top = maxOf(r, g, b, 1e-3)
            val want = doubleArrayOf(r / top, g / top, b / top)
            return (1500..12000 step 50).minByOrNull { k ->
                val have = rgb(k.toDouble())
                (0..2).sumOf { (have[it] - want[it]).pow(2) }
            }!!.toDouble()
        }
    }
}
