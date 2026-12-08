import AVFoundation
import Foundation
import NativeCore

/// Turns a speech clip into blendshape weights for the avatar, one row per video frame.
///
/// The work is done by the shared C++ code (core/src/speech.cpp), the same that runs on Android
/// and the Mac: mel spectrogram, the lip-sync network, then what the model's config file
/// (speech_model.txt) and the rig say: which output drives which shape, the jaw gain (derived
/// from the rig instead of a fixed ×10), limiting to 0…1, smoothing, and closing the lips where
/// the clip comes with M/B/P timings.
///
/// The path this replaced is kept as `.coreML` for checking one against the other on a phone: the
/// main app's own mel code and Core ML model (Sources/Audio, copied), shaped here in Swift.
enum SpeechDriver {
    enum Engine { case shared, swift, coreML }
    /// The writing chosen at launch (CoreChoice): this app's own Swift, or the shared C++ code.
    static var preferred: Engine { CoreChoice.swift ? .swift : .shared }

    struct Settings {
        var jawOpeningMM = 10.0     // how far a model output of 0.1 should open the lips
        var clamp = true
        var smoothMS = 36.0         // one-pole low-pass time constant; 0 = off
        var useClosures = true
    }

    struct Take {
        let fps: Double
        let frames: [[Float]]            // avatar order (AvatarScene.blendshapeNames)
        let modelNames: [String]
        let modelScores: [[Double]]      // straight from the model
        let shapedScores: [[Double]]     // model order, after gain, limit, smoothing and closures (.coreML only)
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

    /// Shapes that pull the lips apart; faded out while the lips must be shut.
    private static let openers = ["mouthFunnel", "mouthLowerDownLeft", "mouthLowerDownRight", "mouthUpperUpLeft", "mouthUpperUpRight", "mouthShrugUpper"]

    static func prepare(wav: URL, closures closureURL: URL? = nil, engine: Engine = preferred) async throws -> Take {
        switch engine {
        case .shared: return try prepareShared(wav: wav, closures: closureURL)
        case .swift: return try prepareSwift(wav: wav, closures: closureURL)
        case .coreML: return try await prepareWithCoreML(wav: wav, closures: closureURL)
        }
    }

    /// The shared C++ code. Model-specific settings come from speech_model.txt, the rig's two numbers from rig.txt.
    private static func prepareShared(wav: URL, closures closureURL: URL?) throws -> Take {
        guard let pack = Bundle.main.path(forResource: "speech_model", ofType: "pack"),
              let config = Bundle.main.path(forResource: "speech_model", ofType: "txt"),
              let names = Bundle.main.path(forResource: "blendshapes", ofType: "txt") else {
            throw Failure("Ses modeli (speech_model.pack, speech_model.txt) uygulama paketinde yok.")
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

    /// This app's own Swift (NativeCore): the same work as prepareShared, from the same files.
    private static func prepareSwift(wav: URL, closures closureURL: URL?) throws -> Take {
        guard let pack = Bundle.main.path(forResource: "speech_model", ofType: "pack"),
              let config = Bundle.main.path(forResource: "speech_model", ofType: "txt"),
              let names = Bundle.main.path(forResource: "blendshapes", ofType: "txt") else {
            throw Failure("Ses modeli (speech_model.pack, speech_model.txt) uygulama paketinde yok.")
        }
        let model: NativeCore.SpeechModel
        do { model = try NativeCore.SpeechModel(packPath: pack) } catch { throw Failure("Ses modeli yüklenemedi: \(error)") }
        var options = SpeechOptions()
        options.jawMMPerUnit = rig.jawMMPerUnit
        options.sealRatio = rig.sealRatio
        options.configPath = config
        let take: SpeechTake
        do {
            take = try speechFromWav(model: model, wavPath: wav.path, closuresJSONPath: closureURL?.path, avatarNamesPath: names, options: options)
        } catch {
            throw Failure("Ses işlenemedi: \(error)")
        }
        let modelWidth = take.modelWidth, avatarWidth = take.avatarWidth
        let frames = (0..<take.frameCount).map { f in Array(take.avatarFrames[f * avatarWidth ..< (f + 1) * avatarWidth]) }
        let scores = (0..<take.frameCount).map { f in take.modelScores[f * modelWidth ..< (f + 1) * modelWidth].map(Double.init) }
        return Take(fps: options.fps, frames: frames, modelNames: (0..<modelWidth).map { model.name($0) },
                    modelScores: scores, shapedScores: [], jawGain: take.jawGain, closureCount: take.closureCount,
                    secondsMel: take.secondsMel, secondsModel: take.secondsModel)
    }

    /// The path used before: the main app's mel code and Core ML model, shaped in Swift.
    private static func prepareWithCoreML(wav: URL, closures closureURL: URL? = nil, settings: Settings = Settings(), fps: Double = 30) async throws -> Take {
        guard let namesURL = Bundle.main.url(forResource: "blendshape_names", withExtension: "json"),
              let names = try? JSONDecoder().decode(NameFile.self, from: Data(contentsOf: namesURL)).blendshape_names else {
            throw Failure("blendshape_names.json uygulama paketinde yok.")
        }
        var clock = CFAbsoluteTimeGetCurrent()
        let processor = AudioProcessor()
        guard let mel = await processor.computeMelFromWavURL(wav) else { throw Failure("Ses dosyası okunamadı ya da mel çıkarılamadı.") }
        let chunks = processor.chunkMelForFPS(mel: mel, fps: fps, melStepSize: 16)
        let secondsMel = CFAbsoluteTimeGetCurrent() - clock
        clock = CFAbsoluteTimeGetCurrent()
        guard let runner = ModelRunner() else { throw Failure("Ses modeli yüklenemedi.") }
        let raw = try runner.predict(chunks: chunks)
        let secondsModel = CFAbsoluteTimeGetCurrent() - clock
        guard let width = raw.first?.count, width > 0 else { throw Failure("Model çıktı vermedi.") }

        // 1. Jaw gain from the rig, so the same sound opens every avatar's mouth equally wide.
        let gain = settings.jawOpeningMM / (0.1 * rig.jawMMPerUnit)
        let index = Dictionary(uniqueKeysWithValues: names.prefix(width).enumerated().map { ($0.element, $0.offset) })
        var scores = raw
        if let jaw = names.firstIndex(where: { $0.lowercased() == "jawopen" }), jaw < width {
            for f in scores.indices { scores[f][jaw] *= gain }
        }
        // 2. Limit, then smooth (causal, the same at any frame rate).
        if settings.clamp {
            for f in scores.indices { for c in 0..<width { scores[f][c] = min(max(scores[f][c], 0), 1) } }
        }
        if settings.smoothMS > 0 {
            let keep = exp(-(1000.0 / fps) / settings.smoothMS)
            for f in scores.indices.dropFirst() {
                for c in 0..<width { scores[f][c] = keep * scores[f - 1][c] + (1 - keep) * scores[f][c] }
            }
        }
        // 3. M/B/P: last, so smoothing cannot blur a closure that lasts only a frame or two.
        var closureCount = 0
        if settings.useClosures, let closureURL,
           let file = try? JSONDecoder().decode(ClosureFile.self, from: Data(contentsOf: closureURL)), !file.closures.isEmpty,
           let jaw = index["jawOpen"] {
            closureCount = file.closures.count
            let n = scores.count
            var env = [Double](repeating: 0, count: n)
            let attack = 0.07, release = 0.05
            for c in file.closures {
                for f in 0..<n {
                    let t = (Double(f) + 0.5) / fps
                    let up = min(max((t - (c.t0 - attack)) / attack, 0), 1), down = min(max(((c.t1 + release) - t) / release, 0), 1)
                    var e = min(up, down)
                    e = e * e * (3 - 2 * e)                    // smoothstep
                    env[f] = max(env[f], e)
                }
                let mid = min(max(Int((c.t0 + c.t1) / 2 * fps), 0), n - 1)
                env[mid] = 1                                   // at least one frame fully shut
            }
            for f in 0..<n where env[f] > 0 {
                for name in openers { if let i = index[name] { scores[f][i] *= 1 - env[f] } }
                let lifted = scores[f][jaw] * (1 - 0.5 * env[f])     // the jaw comes up part of the way...
                scores[f][jaw] = lifted
                if let close = index["mouthClose"] {                 // ...and the lips cover the rest
                    scores[f][close] = max(scores[f][close], env[f] * rig.sealRatio * lifted)
                }
                for name in ["mouthPressLeft", "mouthPressRight"] {
                    if let i = index[name] { scores[f][i] = max(scores[f][i], 0.2 * env[f]) }
                }
            }
        }
        // 4. The avatar's own order; names the model does not have stay at zero.
        let order = AvatarScene.blendshapeNames.map { index[$0] }
        let frames = scores.map { row in order.map { $0.map { Float(row[$0]) } ?? 0 } }
        return Take(fps: fps, frames: frames, modelNames: Array(names.prefix(width)), modelScores: raw, shapedScores: scores,
                    jawGain: gain, closureCount: closureCount, secondsMel: secondsMel, secondsModel: secondsModel)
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
        try AVAudioSession.sharedInstance().setCategory(.playback, mode: .default)
        try AVAudioSession.sharedInstance().setActive(true)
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
