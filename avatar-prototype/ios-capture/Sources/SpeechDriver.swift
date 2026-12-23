import AVFoundation
import Foundation

/// Turns a speech clip into blendshape weights for the avatar, one row per video frame.
///
/// The work is done by the shared C++ code (core/src/speech.cpp), the same that runs on Android
/// and the Mac: mel spectrogram, the lip-sync network, then what the model's config file
/// (speech_model.txt) and the rig say: which output drives which shape, the jaw gain (derived
/// from the rig instead of a fixed ×10), limiting to 0…1, smoothing, and closing the lips where
/// the clip comes with M/B/P timings.
///
/// The path this replaced is kept as `.coreML` for checking one against the other: the main app's
/// own mel code and Core ML model (Sources/Audio, copied) run the network, and what comes after it
/// is the shared C++ code's shaping (avc_speech_shape), so the two differ only in the network.
enum SpeechDriver {
    enum Engine { case shared, coreML }

    struct Take {
        let fps: Double
        let frames: [[Float]]            // avatar order (AvatarScene.blendshapeNames)
        let modelNames: [String]
        let modelScores: [[Double]]      // straight from the model
        let shapedScores: [[Double]]     // model order, after gain, limit, smoothing and closures (no longer made: empty)
        let jawGain: Double
        let closureCount: Int
        let secondsMel: Double
        let secondsModel: Double
    }

    struct Failure: LocalizedError {
        let errorDescription: String?
        init(_ text: String) { errorDescription = text }
    }

    /// (mm the lips open per unit of jawOpen, how much mouthClose cancels one unit of jawOpen), from the template.
    static let rig: (jawMMPerUnit: Double, sealRatio: Double) = {
        if let url = Bundle.main.url(forResource: "rig", withExtension: "txt"),
           let parts = try? String(contentsOf: url, encoding: .utf8).split(whereSeparator: { $0 == " " || $0.isNewline }).compactMap({ Double($0) }),
           parts.count >= 2 {
            return (parts[0], parts[1])
        }
        return (32.758, 0.8412)
    }()

    private struct NameFile: Decodable { let blendshape_names: [String] }
    private struct ClosureFile: Decodable {
        struct Closure: Decodable { let t0: Double; let t1: Double }
        let closures: [Closure]
    }

    /// `model`: the name of the network's pack and settings in the bundle (<model>.pack, <model>.txt). The apps use
    /// "speech_model"; they also carry the ones before it, "speech_model_v2" and "speech_model_v1", for comparing them (shared code only).
    static func prepare(wav: URL, closures closureURL: URL? = nil, engine: Engine = .shared,
                        model: String = "speech_model") async throws -> Take {
        switch engine {
        case .shared: return try prepareShared(wav: wav, closures: closureURL, model: model)
        case .coreML:
            guard model == "speech_model" else { throw Failure("\(model) yalnızca ortak C++ koduyla çalışır.") }
            return try await prepareWithCoreML(wav: wav, closures: closureURL)
        }
    }

    /// The shared C++ code. Model-specific settings come from speech_model.txt, the rig's two numbers from rig.txt.
    private static func prepareShared(wav: URL, closures closureURL: URL?, model: String) throws -> Take {
        guard let pack = Bundle.main.path(forResource: model, ofType: "pack"),
              let config = Bundle.main.path(forResource: model, ofType: "txt"),
              let names = Bundle.main.path(forResource: "blendshapes", ofType: "txt") else {
            throw Failure("Ses modeli (\(model).pack, \(model).txt) uygulama paketinde yok.")
        }
        var error = [CChar](repeating: 0, count: 256)
        guard let model = avc_speech_model_load(pack, &error, error.count) else { throw Failure("Ses modeli yüklenemedi: \(String(cString: error))") }
        defer { avc_speech_model_free(model) }
        var options = avc_speech_options()
        avc_speech_default_options(&options)
        options.jaw_mm_per_unit = rig.jawMMPerUnit
        options.seal_ratio = rig.sealRatio
        var take = avc_speech_take()
        let status = config.withCString { configPath -> Int32 in
            options.config_path = configPath
            return avc_speech_from_wav(model, wav.path, closureURL?.path, names, &options, &take, &error, error.count)
        }
        guard status == 0 else { throw Failure("Ses işlenemedi: \(String(cString: error))") }
        defer { avc_speech_take_free(&take) }
        let frameCount = Int(take.frame_count), modelWidth = Int(take.model_width), avatarWidth = Int(take.avatar_width)
        let frames = (0..<frameCount).map { f in Array(UnsafeBufferPointer(start: take.avatar_frames + f * avatarWidth, count: avatarWidth)) }
        let scores = (0..<frameCount).map { f in UnsafeBufferPointer(start: take.model_scores + f * modelWidth, count: modelWidth).map(Double.init) }
        return Take(fps: options.fps, frames: frames, modelNames: (0..<modelWidth).map { String(cString: avc_speech_model_name(model, Int32($0))) },
                    modelScores: scores, shapedScores: [], jawGain: take.jaw_gain, closureCount: Int(take.closure_count),
                    secondsMel: take.seconds_mel, secondsModel: take.seconds_model)
    }

    /// The path used before: the main app's mel code and Core ML model run the network. What comes after it (the
    /// config's map and offset lines, the jaw's gain from the rig, limit, smoothing, M/B/P) is the shared C++ code's,
    /// the same as in prepareShared: it once was a Swift copy, which did not follow speech_model.txt.
    private static func prepareWithCoreML(wav: URL, closures closureURL: URL? = nil, fps: Double = 30) async throws -> Take {
        guard let namesURL = Bundle.main.url(forResource: "blendshape_names", withExtension: "json"),
              let names = try? JSONDecoder().decode(NameFile.self, from: Data(contentsOf: namesURL)).blendshape_names else {
            throw Failure("blendshape_names.json uygulama paketinde yok.")
        }
        guard let config = Bundle.main.path(forResource: "speech_model", ofType: "txt") else {
            throw Failure("Ses modelinin ayar dosyası (speech_model.txt) uygulama paketinde yok.")
        }
        var clock = CFAbsoluteTimeGetCurrent()
        let processor = AudioProcessor()
        guard let mel = await processor.computeMelFromWavURL(wav) else { throw Failure("Ses dosyası okunamadı ya da mel çıkarılamadı.") }
        let secondsMel = CFAbsoluteTimeGetCurrent() - clock
        clock = CFAbsoluteTimeGetCurrent()
        guard let runner = ModelRunner() else { throw Failure("Ses modeli yüklenemedi.") }
        let raw = runner.timeColumns == 16 ? try runner.predict(chunks: processor.chunkMelForFPS(mel: mel, fps: fps, melStepSize: 16))
                                           : try runner.predict(mel: mel, fps: fps)
        let secondsModel = CFAbsoluteTimeGetCurrent() - clock
        guard let width = raw.first?.count, width > 0, names.count >= width else { throw Failure("Model çıktı vermedi.") }

        let outputs = Array(names.prefix(width))
        var t0: [Double] = [], t1: [Double] = []
        if let closureURL, let file = try? JSONDecoder().decode(ClosureFile.self, from: Data(contentsOf: closureURL)) {
            t0 = file.closures.map(\.t0)
            t1 = file.closures.map(\.t1)
        }
        let avatarNames = AvatarScene.blendshapeNames
        var options = avc_speech_options()
        avc_speech_default_options(&options)
        options.fps = fps
        options.jaw_mm_per_unit = rig.jawMMPerUnit
        options.seal_ratio = rig.sealRatio
        let scores = raw.flatMap { $0.map(Float.init) }
        var shaped = [Float](repeating: 0, count: raw.count * avatarNames.count)
        var error = [CChar](repeating: 0, count: 256)
        let status = withCStrings(outputs) { outputPointers in
            withCStrings(avatarNames) { avatarPointers in
                config.withCString { configPath -> Int32 in
                    options.config_path = configPath
                    return avc_speech_shape(scores, Int32(raw.count), outputPointers, Int32(outputs.count), t0, t1, Int32(t0.count),
                                            avatarPointers, Int32(avatarNames.count), &options, &shaped, &error, error.count)
                }
            }
        }
        guard status == 0 else { throw Failure("Ses işlenemedi: \(String(cString: error))") }
        let n = avatarNames.count
        let frames = (0..<raw.count).map { f in Array(shaped[f * n..<(f + 1) * n]) }
        return Take(fps: fps, frames: frames, modelNames: outputs, modelScores: raw, shapedScores: [],
                    jawGain: 1, closureCount: t0.count,
                    secondsMel: secondsMel, secondsModel: secondsModel)
    }

    /// C strings for the duration of body.
    private static func withCStrings<R>(_ strings: [String], _ body: ([UnsafePointer<CChar>?]) -> R) -> R {
        let copies = strings.map { strdup($0) }
        defer { copies.forEach { free($0) } }
        return body(copies.map { UnsafePointer($0) })
    }

    /// Speech clips that ship with the app, and the M/B/P timings that come with each.
    static func bundledClips() -> [(name: String, wav: URL, closures: URL?)] {
        (Bundle.main.urls(forResourcesWithExtension: "wav", subdirectory: nil) ?? [])
            .sorted { $0.lastPathComponent < $1.lastPathComponent }
            .map { url in
                let name = url.deletingPathExtension().lastPathComponent
                return (name, url, Bundle.main.url(forResource: name + ".closures", withExtension: "json"))
            }
    }
}

/// Plays a clip and tells which row of its take belongs to the current moment of the audio.
final class SpeechPlayback {
    let take: SpeechDriver.Take
    private let player: AVAudioPlayer

    /// loop: start over when the clip ends (the frame index follows the audio, so it starts over too).
    init(take: SpeechDriver.Take, wav: URL, loop: Bool = false, volume: Float = 1) throws {
        self.take = take
        #if os(iOS)                                 // (the Mac app shares this file; a Mac has no audio session to set)
        try AVAudioSession.sharedInstance().setCategory(.playback, mode: .default)
        try AVAudioSession.sharedInstance().setActive(true)
        #endif
        player = try AVAudioPlayer(contentsOf: wav)
        player.numberOfLoops = loop ? -1 : 0
        player.volume = volume
        player.prepareToPlay()
    }

    var isPlaying: Bool { player.isPlaying }
    private(set) var isPaused = false
    var duration: Double { player.duration }
    /// Where the clip is, whether it is playing, paused or over (then 0).
    var position: Double { player.currentTime }

    /// From the beginning.
    func play() {
        isPaused = false
        player.currentTime = 0
        player.play()
    }

    func pause() {
        guard player.isPlaying else { return }
        player.pause()
        isPaused = true
    }

    func resume() {
        guard isPaused else { return }
        isPaused = false
        player.play()
    }

    func stop() {
        isPaused = false
        player.stop()
    }

    /// Seconds of the clip the face should show: where the sound is while it plays, where it was
    /// paused while it is paused, nil otherwise (the face rests). The controller turns this into the
    /// take's frame: frame i covers audio time [i / fps, (i + 1) / fps), as in the main app.
    var currentSeconds: Double? { player.isPlaying || isPaused ? player.currentTime : nil }
}
