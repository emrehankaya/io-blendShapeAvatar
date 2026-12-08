// Runs the fitting core on a fixture written by tools/export_core.py. Swift twin of core/tools/fit_cli.cpp.
//
//   fit_cli <template.pack> <input.pack> <output.pack> [photo|depth] [repeat]
//
// "photo" ignores the depth maps (the Android path); "depth" uses them (iPhone TrueDepth).
import Foundation

let arguments = CommandLine.arguments
if arguments.count < 4 {
    fputs("usage: fit_cli <template.pack> <input.pack> <output.pack> [photo|depth] [repeat]\n", stderr)
    exit(2)
}
let useDepth = arguments.count < 5 || arguments[4] == "depth"
let repeatCount = arguments.count > 5 ? Int(atoi(arguments[5])) : 1
do {
    let t = try runFixture(templatePath: arguments[1], fixturePath: arguments[2], useDepth: useDepth, repeatCount: repeatCount,
                           outputPath: arguments[3])
    print(String(format: "%@: template %.3f s, fit %.3f s, free surface %.3f s", useDepth ? "depth" : "photo",
                 t.secondsLoadTemplate, t.secondsFit, t.secondsRefine))
} catch {
    fputs("error: \(error)\n", stderr)
    exit(1)
}
