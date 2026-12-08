// Makes an avatar from a capture pack (as the phone apps do), on the Mac.
// Kotlin twin of core/tools/capture_cli.cpp: same arguments, same files written, same printed line.
//
//   capture_cli <template.pack> <capture.pack> <static render dir> <out dir> [result.pack]
//
// With the environment variable PORT_REPEAT set, the whole avatar is made that many times (at least twice) in
// the one process and the line is printed each time: the first run is partly the JVM warming up.
package portcli

import com.emrehan.avatarproto.core.Capture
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

fun main(args: Array<String>) {
    if (args.size < 4) {
        System.err.println("usage: capture_cli <template.pack> <capture.pack> <static render dir> <out dir> [result.pack]")
        exitProcess(2)
    }
    val repeat = System.getenv("PORT_REPEAT")?.let { maxOf(it.toIntOrNull() ?: 2, 2) } ?: 1
    for (run in 1..repeat) {
        val r = try {
            Capture.avatarFromCapture(args[0], args[1], args[2], args[3], if (args.size > 4) args[4] else null)
        } catch (e: Exception) {
            System.err.println("error: ${e.message}")
            exitProcess(1)
        }
        print("${r.viewCount} photos${if (r.withNormals) ", normals" else ""}${if (r.withDepth) ", depth" else ""}: read ${fixed(r.secondsRead, 2)} s, " +
            "fit ${fixed(r.secondsFit, 2)} s, free surface ${fixed(r.secondsRefine, 2)} s, texture ${fixed(r.secondsTexture, 2)} s, " +
            "write ${fixed(r.secondsWrite, 2)} s; coefficient rms ${fixed(r.coefficientRms, 3)}, coverage ${fixed(r.textureCoverage.toDouble(), 3)}\n")
    }
    System.out.flush()
    exitProcess(0)
}
