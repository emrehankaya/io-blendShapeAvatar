import ARKit
import SwiftUI

@main
struct TrueDepthCaptureApp: App {
    init() {
        setvbuf(stdout, nil, _IOLBF, 0)         // what the app prints reaches a computer that listens line by line, not in lumps
        // `devicectl device process launch --console ... -speedtest` runs the speed test without
        // the UI and prints the timings, so they can be collected from the Mac.
        if CommandLine.arguments.contains("-speedtest") {
            Self.printSpeedTest()
            exit(0)
        }
        // `... -- -speech <bundled clip name>` runs audio -> mel -> model -> shaping for a clip without the
        // UI, prints the timings and writes the scores to Documents/speech_<clip>.json for checking on the Mac.
        // With `-coreml` it uses the previous path (the main app's mel code + Core ML) and writes speech_<clip>_coreml.json.
        // -arkitshapes: what ARKit means by each of its blendshape values, as geometry: its own face mesh at rest
        // and with each shape alone at 1 (and the jaw at a half, to see whether it is a straight line). No camera
        // and no tracking session: the mesh is worked out from the values. Written to Documents/arkit_shapes.
        if CommandLine.arguments.contains("-arkitshapes") {
            Self.writeARKitShapes()
            exit(0)
        }
        // `... -- -browcheck <recording folder name | latest>` measures the brows in the camera pictures of a saved
        // live recording with the code the live face uses (no camera), for comparing with the Mac. See LiveBrows.check.
        if let i = CommandLine.arguments.firstIndex(of: "-browcheck"), i + 1 < CommandLine.arguments.count {
            LiveBrows.check(recording: CommandLine.arguments[i + 1])
            exit(0)
        }
        if let i = CommandLine.arguments.firstIndex(of: "-speech"), i + 1 < CommandLine.arguments.count {
            Self.printSpeech(clip: CommandLine.arguments[i + 1])
            exit(0)
        }
        // `... -- -stream <bundled clip name>` hands a clip to the streamed speech code in tenths of a second,
        // without the UI or sound, and prints how its frames compare with the whole clip's and how long a piece takes.
        if let i = CommandLine.arguments.firstIndex(of: "-stream"), i + 1 < CommandLine.arguments.count,
           !CommandLine.arguments.contains("-open") {
            Self.printStream(clip: CommandLine.arguments[i + 1])
            exit(0)
        }
        // `... -- -fps <session folder name> [scene ...]` times off-screen drawing of that session's avatar.
        if let i = CommandLine.arguments.firstIndex(of: "-fps"), i + 1 < CommandLine.arguments.count {
            let folder = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
                .appendingPathComponent(CommandLine.arguments[i + 1]).appendingPathComponent("avatar")
            // Scenes named after it are timed instead of the usual two; in a 3D place he walks about, the whole of him in the picture.
            let named = CommandLine.arguments[(i + 2)...].prefix { !$0.hasPrefix("-") }
            for (w, h) in [(1170, 1560), (1170, 2532)] {
                for scene in named.isEmpty ? ["ev", "dis"] : Array(named) {
                    do {
                        let r = try AvatarScene.drawingSpeed(avatarFolder: folder, scene: scene, body: AvatarScene.isPlace(scene) ? .whole : .off, width: w, height: h)
                        print(String(format: "FPS %dx%d scene %@: %d frames in %.2f s = %.0f fps", w, h, scene, r.drawn, r.seconds, Double(r.drawn) / r.seconds))
                    } catch {
                        print("FPS error: \(error.localizedDescription)")
                    }
                }
            }
            exit(0)
        }
        // `... -- -thumbs [session folder name]` draws the list's small picture of every avatar anew (after the
        // drawing itself has changed: lashes, the lids' shadow) and, for the named session, a large picture into
        // tmp/draw_check.png for looking at on the Mac. No camera.
        if let i = CommandLine.arguments.firstIndex(of: "-thumbs") {
            let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            let sessions = ((try? FileManager.default.contentsOfDirectory(atPath: documents.path)) ?? []).sorted()
            var drawn = 0
            for name in sessions {
                let avatar = documents.appendingPathComponent(name).appendingPathComponent("avatar")
                guard FileManager.default.fileExists(atPath: avatar.appendingPathComponent("avatar.job").path) else { continue }
                do {
                    try AvatarScene.writeThumbnail(avatarFolder: avatar)
                    drawn += 1
                } catch {
                    print("THUMBS \(name): \(error.localizedDescription)")
                }
            }
            print("THUMBS drew \(drawn) small pictures anew")
            if i + 1 < CommandLine.arguments.count {
                let avatar = documents.appendingPathComponent(CommandLine.arguments[i + 1]).appendingPathComponent("avatar")
                let file = FileManager.default.temporaryDirectory.appendingPathComponent("draw_check.png")
                do {
                    try AvatarScene.writeThumbnail(avatarFolder: avatar, width: 1170, height: 1463, to: file)
                    print("THUMBS wrote tmp/draw_check.png")
                } catch {
                    print("THUMBS large picture: \(error.localizedDescription)")
                }
            }
            exit(0)
        }
        // `... -- -export <session folder name | latest> [clip] [dikey|kare|yatay] [scene]` writes the video of
        // that session's avatar speaking a bundled clip to Documents/Videolar without the UI and prints the
        // timings. Three of the drawn frames are saved as PNG in tmp/video_check, for checking the file on the Mac.
        if let i = CommandLine.arguments.firstIndex(of: "-export"), i + 1 < CommandLine.arguments.count {
            Self.printExport(Array(CommandLine.arguments[(i + 1)...]))
            exit(0)
        }
        // `... -- -process <session folder name>` runs the whole on-device pipeline on a session in
        // the app's Documents folder and prints each stage's time. The app starts first, with an empty screen: the system ends
        // one that has not started after twenty seconds, and an avatar from a whole video takes longer.
        if let session = Self.processed {
            Thread.detachNewThread {
                Thread.current.qualityOfService = .userInitiated
                Self.printPipeline(session: session)
                exit(0)
            }
            return
        }
        // `... -- -quality <session folder name>` measures a session's saved photos with the code the capture uses to
        // choose the best of several (PhotoMeter), without the camera, for comparing with the Mac.
        if let i = CommandLine.arguments.firstIndex(of: "-quality"), i + 1 < CommandLine.arguments.count {
            PhotoMeter.printSession(CommandLine.arguments[i + 1])
            exit(0)
        }
        // `... -- -film <session folder name>` takes a session's video apart (lens, best frames) without the screen and
        // prints the times; `-bring <file in Documents>` first makes a session of a video, as picking one does. No camera.
        if let i = CommandLine.arguments.firstIndex(of: "-film"), i + 1 < CommandLine.arguments.count {
            VideoFrames.printSession(CommandLine.arguments[i + 1])
            exit(0)
        }
        if let i = CommandLine.arguments.firstIndex(of: "-bring"), i + 1 < CommandLine.arguments.count {
            let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            do {
                let session = try FilmInfo.bring(documents.appendingPathComponent(CommandLine.arguments[i + 1]), to: documents)
                print("BRING \(CommandLine.arguments[i + 1]) -> \(session.lastPathComponent)")
            } catch { print("BRING error: \(error.localizedDescription)") }
            exit(0)
        }
        // `... -- -removetest <name> ...` deletes what was put on the phone for a test: folders named capture_test..., videos
        // lying in Documents itself (the app keeps its own in folders), and the sessions made of a film_test video. A person's own captures are never deleted this way.
        if let i = CommandLine.arguments.firstIndex(of: "-removetest"), i + 1 < CommandLine.arguments.count {
            for name in CommandLine.arguments[(i + 1)...] {
                let file = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent(name)
                let test = name.hasPrefix("capture_test") || ["mov", "mp4"].contains(file.pathExtension.lowercased()) || FilmInfo.load(file)?.original?.hasPrefix("film_test") == true
                if test, !name.contains("/") {
                    try? FileManager.default.removeItem(at: file)
                    print("REMOVETEST \(name): \(FileManager.default.fileExists(atPath: file.path) ? "still there" : "gone")")
                } else {
                    print("REMOVETEST \(name): not a test's, left alone")
                }
            }
            exit(0)
        }
    }

    private static var processed: String? {
        CommandLine.arguments.firstIndex(of: "-process").flatMap { $0 + 1 < CommandLine.arguments.count ? CommandLine.arguments[$0 + 1] : nil }
    }

    var body: some Scene {
        WindowGroup {
            if Self.processed != nil {
                Color.black.ignoresSafeArea().onAppear { UIApplication.shared.isIdleTimerDisabled = true }
            } else if let perf = PerformanceTest.request {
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

    private static func writeARKitShapes() {
        let all: [ARFaceAnchor.BlendShapeLocation] = [
            .browDownLeft, .browDownRight, .browInnerUp, .browOuterUpLeft, .browOuterUpRight, .cheekPuff, .cheekSquintLeft, .cheekSquintRight,
            .eyeBlinkLeft, .eyeBlinkRight, .eyeLookDownLeft, .eyeLookDownRight, .eyeLookInLeft, .eyeLookInRight, .eyeLookOutLeft, .eyeLookOutRight,
            .eyeLookUpLeft, .eyeLookUpRight, .eyeSquintLeft, .eyeSquintRight, .eyeWideLeft, .eyeWideRight, .jawForward, .jawLeft, .jawOpen, .jawRight,
            .mouthClose, .mouthDimpleLeft, .mouthDimpleRight, .mouthFrownLeft, .mouthFrownRight, .mouthFunnel, .mouthLeft, .mouthLowerDownLeft,
            .mouthLowerDownRight, .mouthPressLeft, .mouthPressRight, .mouthPucker, .mouthRight, .mouthRollLower, .mouthRollUpper, .mouthShrugLower,
            .mouthShrugUpper, .mouthSmileLeft, .mouthSmileRight, .mouthStretchLeft, .mouthStretchRight, .mouthUpperUpLeft, .mouthUpperUpRight,
            .noseSneerLeft, .noseSneerRight, .tongueOut]
        // Each row: one pose. Rest first, every shape alone at 1, then a few poses of several shapes together.
        var poses: [(name: String, values: [ARFaceAnchor.BlendShapeLocation: NSNumber])] = [("rest", [:])]
        poses += all.map { ($0.rawValue, [$0: 1]) }
        poses += [("jawOpen@0.5", [.jawOpen: 0.5]), ("jawOpen@0.25", [.jawOpen: 0.25]),
                  ("jawOpen+mouthClose", [.jawOpen: 1, .mouthClose: 1]), ("jawOpen+mouthClose@0.3", [.jawOpen: 0.3, .mouthClose: 0.3]),
                  ("browInnerUp+browOuterUp_L", [.browInnerUp: 1, .browOuterUpLeft: 1])]
        var rows: [Float] = []
        var names: [String] = []
        var vertexCount = 0
        var triangles: [Int16] = []
        for pose in poses {
            guard let geometry = ARFaceGeometry(blendShapes: pose.values) else {
                print("ARKITSHAPES this device gives no face mesh for blendshape values (\(pose.name))")
                return
            }
            vertexCount = geometry.vertices.count
            if triangles.isEmpty { triangles = geometry.triangleIndices }
            names.append(pose.name)
            for v in geometry.vertices { rows.append(contentsOf: [v.x, v.y, v.z]) }
        }
        let folder = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("arkit_shapes")
        do {
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            let meta: [String: Any] = ["poses": names, "vertices": vertexCount, "triangles": triangles.count / 3,
                                       "layout": "meshes.f32: per pose, x y z of every vertex, metres, ARKit's face axes (x to the face's left, y up, z out of the face); triangles.i16: three vertex numbers each"]
            try JSONSerialization.data(withJSONObject: meta, options: [.prettyPrinted]).write(to: folder.appendingPathComponent("meta.json"))
            try rows.withUnsafeBufferPointer { Data(buffer: $0) }.write(to: folder.appendingPathComponent("meshes.f32"))
            try triangles.withUnsafeBufferPointer { Data(buffer: $0) }.write(to: folder.appendingPathComponent("triangles.i16"))
            print("ARKITSHAPES wrote \(names.count) poses of \(vertexCount) vertices to Documents/arkit_shapes")
        } catch {
            print("ARKITSHAPES could not be saved: \(error.localizedDescription)")
        }
    }

    private static func printExport(_ arguments: [String]) {
        let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
        var session = arguments[0]
        if session == "latest" {
            let found = ((try? FileManager.default.contentsOfDirectory(atPath: documents.path)) ?? [])
                .filter { FileManager.default.fileExists(atPath: documents.appendingPathComponent($0).appendingPathComponent("avatar/avatar.job").path) }
                .sorted()
            guard let last = found.last else { return print("EXPORT error: no avatar on this device") }
            session = last
        }
        let avatar = documents.appendingPathComponent(session).appendingPathComponent("avatar")
        let clips = SpeechDriver.bundledClips()
        guard let clip = arguments.count > 1 ? clips.first(where: { $0.name == arguments[1] }) : clips.first else {
            return print("EXPORT error: no such bundled clip; have \(clips.map(\.name))")
        }
        let shape = arguments.count > 2 ? VideoExport.Shape.allCases.first { $0.slug == arguments[2] } ?? .portrait : .portrait
        let scene = arguments.count > 3 ? arguments[3] : "ev"
        // The take is made by async code; this thread waits for it, then draws and writes here.
        var prepared: Result<SpeechDriver.Take, Error>?
        let done = DispatchSemaphore(value: 0)
        Task.detached {
            do { prepared = .success(try await SpeechDriver.prepare(wav: clip.wav, closures: clip.closures)) } catch { prepared = .failure(error) }
            done.signal()
        }
        done.wait()
        // Check pictures used to be written next to the videos; that folder is for videos only.
        for old in (try? FileManager.default.contentsOfDirectory(at: VideoExport.folder, includingPropertiesForKeys: nil)) ?? []
        where old.pathExtension == "png" || old.lastPathComponent.contains(".mp4.sb-") {
            try? FileManager.default.removeItem(at: old)
        }
        do {
            let take = try prepared!.get()
            let url = VideoExport.fileURL(avatarFolder: avatar, clipName: clip.name, scene: scene, shape: shape)
            let middle = take.frames.count / 2
            let result = try VideoExport.run(avatarFolder: avatar, scene: scene, take: take, wav: clip.wav, shape: shape,
                                             look: VideoExport.Look(framing: AvatarScene.isPlace(scene) ? 1.25 : 1, body: AvatarScene.isPlace(scene) ? .half : .off), to: url,
                                             dumpFrames: [0, middle, max(take.frames.count - 2, 0)])
            print(String(format: "EXPORT %@ %@ %@ %dx%d: %d frames (%.2f s of video) in %.2f s = %.1fx real time; drawing %.2f s (%.1f ms a frame), encoding %.2f s; %.2f MB",
                         session, clip.name, scene, result.width, result.height, result.frames, result.seconds, result.took, result.seconds / result.took,
                         result.secondsDrawing, result.secondsDrawing * 1000 / Double(result.frames), result.secondsEncoding, Double(result.bytes) / 1_048_576))
            print("EXPORT file \(url.path)")
        } catch {
            print("EXPORT error: \(error.localizedDescription)")
        }
    }

    private static func printStream(clip: String) {
        guard let found = SpeechDriver.bundledClips().first(where: { $0.name == clip }) else {
            return print("STREAM error: no bundled clip named \(clip); have \(SpeechDriver.bundledClips().map(\.name))")
        }
        var prepared: Result<SpeechDriver.Take, Error>?
        let done = DispatchSemaphore(value: 0)
        Task.detached {
            do { prepared = .success(try await SpeechDriver.prepare(wav: found.wav, closures: found.closures)) } catch { prepared = .failure(error) }
            done.signal()
        }
        done.wait()
        do {
            let take = try prepared!.get()
            let sound = try ClipStreamer.samples(of: found.wav)
            for run in 1...2 {
                let stream = try SpeechStream(sampleRate: sound.sampleRate, closures: found.closures)
                let piece = Int(sound.sampleRate / 10)
                var frames: [Float] = []
                var slowest = 0.0, total = 0.0, latest = 0.0
                var at = 0
                while at < sound.samples.count {
                    let part = Array(sound.samples[at..<min(at + piece, sound.samples.count)])
                    at += part.count
                    let began = CFAbsoluteTimeGetCurrent()
                    frames += stream.push(part)
                    let took = CFAbsoluteTimeGetCurrent() - began
                    slowest = max(slowest, took)
                    total += took
                    // How far the face trails the sound that has arrived.
                    latest = max(latest, Double(at) / sound.sampleRate - Double(frames.count / stream.width) / stream.fps)
                }
                frames += stream.finish()
                let flat = take.frames.flatMap { $0 }
                let worst = zip(frames, flat).map { abs($0 - $1) }.max() ?? -1
                print(String(format: "STREAM run %d  %@: %d frames (whole clip: %d), largest difference %.3g; %d pieces of 100 ms: %.2f ms each on average, slowest %.2f ms; face trails the arrived sound by at most %.3f s (look-ahead %.3f s)",
                             run, clip, frames.count / stream.width, take.frames.count, worst, (sound.samples.count + piece - 1) / piece,
                             total * 1000 / Double((sound.samples.count + piece - 1) / piece), slowest * 1000, latest, stream.lookahead))
            }
        } catch {
            print("STREAM error: \(error.localizedDescription)")
        }
    }

    private static func printPipeline(session: String) {
        let folder = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent(session)
        // The second run shows the time without first-use costs. "-once" leaves it out.
        for run in 1...(CommandLine.arguments.contains("-once") ? 1 : 2) {
            let started = CFAbsoluteTimeGetCurrent()
            do {
                // "-nodepth" ignores the depth maps: the path a phone without a depth sensor takes.
                // "-normals" adds the normal model (DAViD) to the fit; it only works in a build that bundles the model.
                let outcome = try AvatarPipeline.run(folder: folder, useNormals: CommandLine.arguments.contains("-normals"),
                                                     useDepth: !CommandLine.arguments.contains("-nodepth"), renderCheck: true)
                for stage in outcome.stages {
                    print(String(format: "PIPELINE run %d  %@: %.0f ms", run, stage.name, stage.seconds * 1000))
                }
                print(String(format: "PIPELINE run %d  total %.0f ms; %d shots, depth %@, normals %@, coefficient rms %.3f, texture coverage %.3f, texture reach %.0f mm",
                             run, (CFAbsoluteTimeGetCurrent() - started) * 1000, outcome.shots,
                             outcome.withDepth ? "yes" : "no", outcome.withNormals ? "yes" : "no", outcome.coefficientRMS,
                             outcome.textureCoverage, outcome.textureReach * 1000))
                // The list's small picture is of the avatar that was there before.
                try AvatarScene.writeThumbnail(avatarFolder: folder.appendingPathComponent("avatar"))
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
