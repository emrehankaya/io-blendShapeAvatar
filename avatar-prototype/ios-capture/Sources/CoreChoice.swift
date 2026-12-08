import Foundation
import NativeCore

/// Which writing of the on-phone work answers (the fit, the texture, the avatar's files, speech to weights,
/// the layered face): this app's own Swift (ios-capture/NativeCore, the module NativeCore) or, with `-shared`
/// at launch, the shared C++ code (core/). The drawing is the shared Filament renderer either way.
enum CoreChoice {
    static let swift = !CommandLine.arguments.contains("-shared")
    static var name: String { swift ? "Swift" : "C++" }

    /// The fit on a recorded capture (the speed test), by the writing chosen. timing is nil on failure, with the reason.
    static func runFixture(template: String, fixture: String, useDepth: Bool, repeats: Int) -> (timing: avc_fixture_timing?, error: String) {
        var timing = avc_fixture_timing()
        if swift {
            do {
                let t = try NativeCore.runFixture(templatePath: template, fixturePath: fixture, useDepth: useDepth, repeatCount: repeats, outputPath: nil)
                timing.seconds_load_template = t.secondsLoadTemplate
                timing.seconds_fit = t.secondsFit
                timing.seconds_refine = t.secondsRefine
                timing.vertex_count = Int32(t.vertexCount)
                timing.view_count = Int32(t.viewCount)
                timing.coefficient_rms = t.coefficientRMS
                return (timing, "")
            } catch {
                return (nil, "\(error)")
            }
        }
        var error = [CChar](repeating: 0, count: 256)
        if avc_run_fixture(template, fixture, useDepth ? 1 : 0, Int32(repeats), nil, &timing, &error, error.count) != 0 {
            return (nil, String(cString: error))
        }
        return (timing, "")
    }
}
