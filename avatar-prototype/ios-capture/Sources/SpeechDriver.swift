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

    static func prepare(wav: URL, closures closureURL: URL? = nil, engine: Engine = .shared) async throws -> Take {
        switch engine {
        case .shared: return try prepareShared(wav: wav, closures: closureURL)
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

    /// The sample clips the list begins with, in this order; the others follow by name. The Android app has the same
    /// list (studio/SpeechModel.kt).
    private static let firstClips = ["11_af_heart_3", "supertonic_F2_30sn", "supertonic_M1_30sn", "supertonic_F2", "supertonic_M2",
                                     "10_Wavenet-F", "03_Chirp3-HD-Sulafat"]

    /// Speech clips that ship with the app, and the M/B/P timings that come with each.
    static func bundledClips() -> [(name: String, wav: URL, closures: URL?)] {
        (Bundle.main.urls(forResourcesWithExtension: "wav", subdirectory: nil) ?? [])
            .map { (name: $0.deletingPathExtension().lastPathComponent, url: $0) }
            .sorted { a, b in
                let place = { (name: String) in firstClips.firstIndex(of: name) ?? firstClips.count }
                return (place(a.name), a.name) < (place(b.name), b.name)
            }
            .map { name, url in
                return (name, url, Bundle.main.url(forResource: name + ".closures", withExtension: "json"))
            }
    }
}

/// Plays a clip and tells which row of its take belongs to the current moment of the audio.
///
/// Every picture of the avatar asks where the sound is, and the player must not be asked that often from the drawing thread: about
/// once a second its answer takes some 50 ms on an iPhone, three pictures' time (seen on 25 Dec 2026 as a stutter of the speaking
/// avatar). So a queue of its own asks the player now and then, and in between the moment is counted on from the last answer.
final class SpeechPlayback {
    let take: SpeechDriver.Take
    let duration: Double
    private let player: AVAudioPlayer
    private let loops: Bool
    private let queue = DispatchQueue(label: "speech.position", qos: .userInitiated)
    private let lock = NSLock()
    // Under the lock. The sound's moment is the clock minus `origin` while it runs, `held` while it stands or has not been heard yet.
    private var running = false, paused = false
    private var origin: Double?
    private var held = 0.0
    private var turn = 0                    // counted up by every play, pause and stop: an answer asked for before it is dropped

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
        duration = player.duration
        loops = loop
    }

    var isPlaying: Bool { lock.withLock { running } }
    var isPaused: Bool { lock.withLock { paused } }
    /// Where the clip is, whether it is playing, paused or over (then 0).
    var position: Double { lock.withLock { moment } }

    /// From the beginning.
    func play() {
        player.currentTime = 0
        lock.withLock { held = 0 }
        start()
    }

    func pause() {
        guard isPlaying else { return }
        lock.withLock {
            held = moment
            (running, paused, origin) = (false, true, nil)
            turn += 1
        }
        player.pause()
    }

    func resume() {
        guard isPaused else { return }
        start()
    }

    func stop() {
        lock.withLock {
            (running, paused, origin, held) = (false, false, nil, 0)
            turn += 1
        }
        player.stop()
    }

    /// Seconds of the clip the face should show: where the sound is while it plays, where it was
    /// paused while it is paused, nil otherwise (the face rests). The controller turns this into the
    /// take's frame: frame i covers audio time [i / fps, (i + 1) / fps), as in the main app.
    var currentSeconds: Double? { lock.withLock { running || paused ? moment : nil } }

    /// (Under the lock.)
    private var moment: Double {
        guard running, let origin else { return held }
        let heard = max(CACurrentMediaTime() - origin, 0)
        return loops && duration > 0 ? heard.truncatingRemainder(dividingBy: duration) : min(heard, duration)
    }

    private func start() {
        let on = player.play()
        let now = lock.withLock {
            (running, paused, origin) = (on, false, nil)
            turn += 1
            return turn
        }
        if on { queue.async { [weak self] in self?.look(now, looks: 0) } }
    }

    /// Asks the player where it is: often until the sound has begun, then twice a second (which also notices its end).
    private func look(_ asked: Int, looks: Int) {
        let before = CACurrentMediaTime()
        let on = player.isPlaying, heard = player.currentTime
        let after = CACurrentMediaTime()
        let goesOn: Bool = lock.withLock {
            guard asked == turn else { return false }
            guard on else {                         // over, or taken away (a call)
                (running, origin, held) = (false, nil, 0)
                return false
            }
            // An answer that was long in coming does not say which moment it is the answer for.
            if after - before < 0.004, heard > held || origin != nil {
                let from = (before + after) / 2 - heard
                if let origin, abs(from - origin) < 0.1, looks > 12 { self.origin = origin + 0.3 * (from - origin) } else { origin = from }
            }
            return true
        }
        guard goesOn else { return }
        // The end is looked for when it is due, not up to half a second later.
        let left = loops ? .infinity : duration - heard
        let wait = looks < 12 ? 0.03 : min(0.5, max(left + 0.01, 0.03))
        queue.asyncAfter(deadline: .now() + wait) { [weak self] in self?.look(asked, looks: looks + 1) }
    }
}
