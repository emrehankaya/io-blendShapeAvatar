// Bakes a texture from a fixture written by tools/export_core.py texture.
// Kotlin twin of core/tools/texture_cli.cpp: same arguments, same pack written, same printed line.
//
//   texture_cli <template.pack> <texture_input.pack> <output.pack>
//
// With the environment variable PORT_REPEAT set, the texture is baked that many times (at least twice) in the
// one process and the line is printed each time: the first bake is partly the JVM warming up.
package portcli

import com.emrehan.avatarproto.core.CoreException
import com.emrehan.avatarproto.core.HeadTemplate
import com.emrehan.avatarproto.core.Pack
import com.emrehan.avatarproto.core.PackArray
import com.emrehan.avatarproto.core.Texture
import com.emrehan.avatarproto.core.TextureOptions
import com.emrehan.avatarproto.core.TextureView
import com.emrehan.avatarproto.core.readPack
import com.emrehan.avatarproto.core.writePack
import java.math.BigDecimal
import java.math.RoundingMode
import kotlin.system.exitProcess

/** printf's "%.<places>f": the exact value, rounded half to even, whatever the computer's language. */
private fun fixed(value: Double, places: Int): String {
    if (value.isNaN()) return "nan"
    if (value.isInfinite()) return if (value < 0) "-inf" else "inf"
    val sign = if (value < 0 || (value == 0.0 && 1.0 / value < 0)) "-" else ""
    return sign + BigDecimal(Math.abs(value)).setScale(places, RoundingMode.HALF_EVEN).toPlainString()
}

/** std::map::at: the array of that name, or the error the C++ program gives when it is missing. */
private fun at(pack: Pack, name: String): PackArray = pack[name] ?: throw CoreException("map::at:  key not found")

fun main(args: Array<String>) {
    if (args.size < 3) {
        System.err.println("usage: texture_cli <template.pack> <texture_input.pack> <output.pack>")
        exitProcess(2)
    }
    val tpl = try {
        HeadTemplate.load(args[0])
    } catch (e: Exception) {
        System.err.println("template: ${e.message}")
        exitProcess(1)
    }
    try {
        val input = readPack(args[1])
        val count = at(input, "view_count").ints()[0]
        val views = ArrayList<TextureView>()
        for (i in 0 until count) {
            val p = "v${i}_"
            val img = at(input, p + "image")
            val K = at(input, p + "K").floats()
            val Rf = at(input, p + "R").floats()
            val tf = at(input, p + "t").floats()
            val v = TextureView(
                width = img.shape[1], height = img.shape[0],
                fx = K[0].toDouble(), fy = K[1].toDouble(), cx = K[2].toDouble(), cy = K[3].toDouble(),
                R = DoubleArray(9) { Rf[it].toDouble() }, t = DoubleArray(3) { tf[it].toDouble() },
                pixels = img.bytes(), channels = img.shape[2], landmarks = at(input, p + "landmarks").floats(),
            )
            val m = at(input, p + "skin_mask")
            v.skinMask = m.floats()
            v.mh = m.shape[0]
            v.mw = m.shape[1]
            input[p + "hair_mask"]?.let { hair ->
                v.hairMask = hair.floats(); v.hh = hair.shape[0]; v.hw = hair.shape[1]
            }
            views.add(v)
        }
        val options = TextureOptions()
        input["texture_reach"]?.let { options.reach = it.floats()[0].toDouble() }
        input["texture_below_chin"]?.let { options.belowChin = it.floats()[0].toDouble() }
        input["texture_detail_sigma"]?.let { options.detailSigma = it.floats()[0].toDouble() }
        input["texture_detail_power"]?.let { options.detailPower = it.floats()[0].toDouble() }
        val points = at(input, "points").floats()
        val repeat = System.getenv("PORT_REPEAT")?.let { maxOf(it.toIntOrNull() ?: 2, 2) } ?: 1
        for (run in 1..repeat) {
            val tex = try {
                Texture.bake(tpl, points, views, options)
            } catch (e: CoreException) {
                System.err.println("bake: ${e.message}")
                exitProcess(1)
            }
            if (run == repeat) {
                val out = Pack()
                out["texture"] = PackArray.bytes(intArrayOf(tex.size, tex.size, 3), tex.rgb)
                out["info"] = PackArray.floats(intArrayOf(5), floatArrayOf(tex.coverage, tex.seconds.toFloat(), tex.skinTone[0], tex.skinTone[1], tex.skinTone[2]))
                writePack(args[2], out)
            }
            print("texture ${tex.size} px in ${fixed(tex.seconds, 2)} s, coverage ${fixed(tex.coverage.toDouble(), 3)}, skin tone " +
                "${fixed(tex.skinTone[0].toDouble(), 0)} ${fixed(tex.skinTone[1].toDouble(), 0)} ${fixed(tex.skinTone[2].toDouble(), 0)}\n")
        }
    } catch (e: Exception) {
        System.err.println("error: ${e.message}")
        exitProcess(1)
    }
    System.out.flush()
    exitProcess(0)
}
