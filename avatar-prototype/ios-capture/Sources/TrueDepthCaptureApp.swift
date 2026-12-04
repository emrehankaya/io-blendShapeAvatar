import SwiftUI

@main
struct TrueDepthCaptureApp: App {
    init() {
        // `devicectl device process launch --console ... -speedtest` runs the speed test without
        // the UI and prints the timings, so they can be collected from the Mac.
        if CommandLine.arguments.contains("-speedtest") {
            Self.printSpeedTest()
            exit(0)
        }
        // `... -- -speech <bundled clip name>` runs audio -> mel -> model -> shaping for a clip without the
        // UI, prints the timings and writes the scores to Documents/speech_<clip>.json for checking on the Mac.
        // With `-coreml` it uses the previous path (the main app's mel code + Core ML) and writes speech_<clip>_coreml.json.
        if let i = CommandLine.arguments.firstIndex(of: "-speech"), i + 1 < CommandLine.arguments.count {
            Self.printSpeech(clip: CommandLine.arguments[i + 1])
            exit(0)
        }
        // `... -- -fps <session folder name>` times off-screen drawing of that session's avatar.
        if let i = CommandLine.arguments.firstIndex(of: "-fps"), i + 1 < CommandLine.arguments.count {
            let folder = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
                .appendingPathComponent(CommandLine.arguments[i + 1]).appendingPathComponent("avatar")
            for (w, h) in [(1170, 1560), (1170, 2532)] {
                for scene in ["ev", "dis"] {
                    do {
                        let r = try AvatarScene.drawingSpeed(avatarFolder: folder, scene: scene, width: w, height: h)
                        print(String(format: "FPS %dx%d scene %@: %d frames in %.2f s = %.0f fps", w, h, scene, r.drawn, r.seconds, Double(r.drawn) / r.seconds))
                    } catch {
                        print("FPS error: \(error.localizedDescription)")
                    }
                }
            }
            exit(0)
        }
        // `... -- -process <session folder name>` runs the whole on-device pipeline on a session in
        // the app's Documents folder and prints each stage's time.
        if let i = CommandLine.arguments.firstIndex(of: "-process"), i + 1 < CommandLine.arguments.count {
            Self.printPipeline(session: CommandLine.arguments[i + 1])
            exit(0)
        }
    }

    var body: some Scene {
        WindowGroup {
            if let perf = PerformanceTest.request {
                PerformanceScreen(session: perf.session, seconds: perf.seconds)
            } else {
                ContentView()
            }
        }
    }

    private static func printSpeech(clip: String) {
        guard let found = SpeechDriver.bundledClips().first(where: { $0.name == clip }) else {
            print("SPEECH error: no bundled clip named \(clip); have \(SpeechDriver.bundledClips().map(\.name))")
            return
        }
        let done = DispatchSemaphore(value: 0)
        Task.detached {
            defer { done.signal() }
            do {
                let coreML = CommandLine.arguments.contains("-coreml")
                for run in 1...2 {
                    let started = CFAbsoluteTimeGetCurrent()
                    let take = try await SpeechDriver.prepare(wav: found.wav, closures: found.closures, engine: coreML ? .coreML : .shared)
                    print(String(format: "SPEECH run %d  %@ (%@): %d frames, mel %.0f ms, model %.0f ms, total %.0f ms, jaw gain %.3f, %d closures",
                                 run, clip, coreML ? "Core ML" : "shared C++", take.frames.count, take.secondsMel * 1000, take.secondsModel * 1000,
                                 (CFAbsoluteTimeGetCurrent() - started) * 1000, take.jawGain, take.closureCount))
                    if run == 2 {
                        var out: [String: Any] = ["fps": take.fps, "model_names": take.modelNames, "model_scores": take.modelScores,
                                                  "avatar_names": AvatarScene.blendshapeNames,
                                                  "avatar_frames": take.frames.map { $0.map(Double.init) }, "jaw_gain": take.jawGain]
                        if !take.shapedScores.isEmpty { out["shaped_scores"] = take.shapedScores }
                        let url = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("speech_\(clip)\(coreML ? "_coreml" : "").json")
                        try JSONSerialization.data(withJSONObject: out).write(to: url)
                    }
                }
            } catch {
                print("SPEECH error: \(error.localizedDescription)")
            }
        }
        done.wait()
    }

    private static func printPipeline(session: String) {
        let folder = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent(session)
        for run in 1...2 {                       // the second run shows the time without first-use costs
            let started = CFAbsoluteTimeGetCurrent()
            do {
                // "-nodepth" ignores the depth maps: the path a phone without a depth sensor takes.
                let outcome = try AvatarPipeline.run(folder: folder, useDepth: !CommandLine.arguments.contains("-nodepth"), renderCheck: true)
                for stage in outcome.stages {
                    print(String(format: "PIPELINE run %d  %@: %.0f ms", run, stage.name, stage.seconds * 1000))
                }
                print(String(format: "PIPELINE run %d  total %.0f ms; %d shots, depth %@, normals %@, coefficient rms %.3f, texture coverage %.3f",
                             run, (CFAbsoluteTimeGetCurrent() - started) * 1000, outcome.shots,
                             outcome.withDepth ? "yes" : "no", outcome.withNormals ? "yes" : "no", outcome.coefficientRMS,
                             outcome.textureCoverage))
            } catch {
                print("PIPELINE error: \(error.localizedDescription)")
                return
            }
        }
    }

    private static func printSpeedTest() {
        guard let template = Bundle.main.path(forResource: "template_ict", ofType: "pack"),
              let fixture = Bundle.main.path(forResource: "bench_fixture", ofType: "pack") else {
            print("SPEEDTEST error: template or fixture missing from the app bundle")
            return
        }
        var info = utsname()
        uname(&info)
        let machine = withUnsafePointer(to: &info.machine) {
            $0.withMemoryRebound(to: CChar.self, capacity: 1) { String(cString: $0) }
        }
        for (name, useDepth) in [("photo", Int32(0)), ("depth", Int32(1))] {
            var timing = avc_fixture_timing()
            var error = [CChar](repeating: 0, count: 256)
            if avc_run_fixture(template, fixture, useDepth, 5, nil, &timing, &error, error.count) != 0 {
                print("SPEEDTEST error: \(String(cString: error))")
                return
            }
            print(String(format: "SPEEDTEST %@ %@: template %.0f ms, fit %.0f ms, free surface %.0f ms, coefficient rms %.3f",
                         machine, name, timing.seconds_load_template * 1000, timing.seconds_fit * 1000,
                         timing.seconds_refine * 1000, timing.coefficient_rms))
        }
    }
}
