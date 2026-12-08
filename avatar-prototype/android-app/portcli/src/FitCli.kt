// Runs the fitting core on a fixture written by tools/export_core.py.
//
//   fit_cli <template.pack> <input.pack> <output.pack> [photo|depth] [repeat]
//
// "photo" ignores the depth maps (the Android path); "depth" uses them (iPhone TrueDepth).
// Kotlin twin of core/tools/fit_cli.cpp: the same arguments, the same output pack, the same printed line.
package portcli

import com.emrehan.avatarproto.core.Fixture
import java.util.Locale
import kotlin.system.exitProcess

// What atoi makes of a text: blanks, a sign and the digits it starts with; 0 when there are none.
private fun fitCliAtoi(text: String): Int {
    var i = 0
    while (i < text.length && (text[i] == ' ' || text[i] in '\t'..'\r')) ++i
    var negative = false
    if (i < text.length && (text[i] == '+' || text[i] == '-')) negative = text[i++] == '-'
    var value = 0
    while (i < text.length && text[i] in '0'..'9') value = value * 10 + (text[i++] - '0')
    return if (negative) -value else value
}

fun main(args: Array<String>) {
    if (args.size < 3) {
        System.err.println("usage: fit_cli <template.pack> <input.pack> <output.pack> [photo|depth] [repeat]")
        exitProcess(2)
    }
    val useDepth = args.size < 4 || args[3] == "depth"
    val repeat = if (args.size > 4) fitCliAtoi(args[4]) else 1
    val t = try {
        Fixture.run(args[0], args[1], useDepth, repeat, args[2])
    } catch (e: Exception) {
        // The C++ program keeps the message in 256 bytes, so it prints at most 255 of them.
        val message = (e.message ?: e.toString()).toByteArray(Charsets.UTF_8)
        System.err.write("error: ".toByteArray(Charsets.UTF_8))
        System.err.write(message, 0, minOf(message.size, 255))
        System.err.write('\n'.code)
        System.err.flush()
        exitProcess(1)
    }
    System.out.print(String.format(Locale.ROOT, "%s: template %.3f s, fit %.3f s, free surface %.3f s\n",
                                   if (useDepth) "depth" else "photo", t.secondsLoadTemplate, t.secondsFit, t.secondsRefine))
    System.out.flush()
}
