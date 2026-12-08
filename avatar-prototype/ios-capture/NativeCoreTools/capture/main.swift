// Makes an avatar from a capture pack (as the phone apps do), on the Mac.
// Swift twin of core/tools/capture_cli.cpp.
//
//   capture_cli <template.pack> <capture.pack> <static render dir> <out dir> [result.pack]
import Foundation

private func complain(_ text: String) {
    FileHandle.standardError.write((text + "\n").data(using: .utf8)!)
}

private func run() -> Int32 {
    let arguments = CommandLine.arguments
    if arguments.count < 5 {
        complain("usage: capture_cli <template.pack> <capture.pack> <static render dir> <out dir> [result.pack]")
        return 2
    }
    do {
        let r = try avatarFromCapture(templatePath: arguments[1], capturePackPath: arguments[2], staticDir: arguments[3], outDir: arguments[4],
                                      resultPackPath: arguments.count > 5 ? arguments[5] : nil)
        print("\(r.viewCount) photos" + (r.withNormals ? ", normals" : "") + (r.withDepth ? ", depth" : "")
              + String(format: ": read %.2f s, fit %.2f s, free surface %.2f s, texture %.2f s, write %.2f s; coefficient rms %.3f, coverage %.3f",
                       r.secondsRead, r.secondsFit, r.secondsRefine, r.secondsTexture, r.secondsWrite, r.coefficientRms, Double(r.textureCoverage)))
    } catch {
        complain("error: \(error)")
        return 1
    }
    return 0
}

exit(run())
