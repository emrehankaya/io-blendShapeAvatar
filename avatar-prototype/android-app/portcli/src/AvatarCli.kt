// Bakes the texture for a fixture and writes the drawable avatar, as the phone does.
// Kotlin twin of core/tools/avatar_cli.cpp: same arguments, same files written, same printed lines.
//
//   avatar_cli <template.pack> <texture_input.pack> <static render dir> <out dir>
package portcli

import com.emrehan.avatarproto.core.AvatarFiles
import com.emrehan.avatarproto.core.CoreException
import com.emrehan.avatarproto.core.HeadTemplate
import com.emrehan.avatarproto.core.Pack
import com.emrehan.avatarproto.core.PackArray
import com.emrehan.avatarproto.core.Texture
import com.emrehan.avatarproto.core.TextureView
import com.emrehan.avatarproto.core.readPack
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
    if (args.size < 4) {
        System.err.println("usage: avatar_cli <template.pack> <texture_input.pack> <static render dir> <out dir>")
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
            v.skinMask = m.floats(); v.mh = m.shape[0]; v.mw = m.shape[1]
            input[p + "hair_mask"]?.let { hair ->
                v.hairMask = hair.floats(); v.hh = hair.shape[0]; v.hw = hair.shape[1]
            }
            views.add(v)
        }
        val points = at(input, "points").floats()
        val tex = Texture.bake(tpl, points, views)
        val iris = AvatarFiles.irisColor(views)
        AvatarFiles.write(tpl, points, tex.rgb, tex.size, tex.skinTone, iris, args[2], args[3])
        val picture = AvatarFiles.addEyes(tpl, points, views, args[3])
        print("eyes: ${if (picture) "the iris was read from the photo" else "too little of the eyes shows in the photo"}\n")
        print("wrote ${args[3]}: skin tone ${fixed(tex.skinTone[0].toDouble(), 0)} ${fixed(tex.skinTone[1].toDouble(), 0)} ${fixed(tex.skinTone[2].toDouble(), 0)}, " +
            "iris ${fixed(iris[0].toDouble(), 0)} ${fixed(iris[1].toDouble(), 0)} ${fixed(iris[2].toDouble(), 0)}\n")
    } catch (e: Exception) {
        System.err.println("error: ${e.message}")
        exitProcess(1)
    }
    System.out.flush()
    exitProcess(0)
}
