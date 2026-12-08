import AVFoundation
import Foundation
import NativeCore

/// Speech that arrives piece by piece (a voice being generated or sent over a network while the
/// avatar is already speaking), turned into the avatar's blendshape weights as it comes.
///
/// The work is the shared C++ code's (core/src/speech.cpp, avc_speech_stream_*): pushed whole or in
/// pieces of any size, a clip gives the same frames as SpeechDriver.prepare. A frame needs the sound
/// up to `lookahead` seconds after its own moment, so the frames trail the sound that has arrived by
/// that much. Use from one thread at a time.
final class SpeechStream {
    let fps: Double
    let lookahead: Double
    let width: Int                      // values per frame: the avatar's shapes, in drawing order
    private let model: OpaquePointer?            // the shared C++ code's model and stream, or
    private let stream: OpaquePointer?
    private let own: SpeechFrameStream?          // this app's own Swift (CoreChoice)
    private var taken = 0               // frames handed out so far

    /// sampleRate: of the samples that will be pushed (one channel, -1...1).
    /// closures: the clip's M/B/P timings when they are known ahead of the sound.
    init(sampleRate: Double, closures: URL? = nil) throws {
        guard let pack = Bundle.main.path(forResource: "speech_model", ofType: "pack"),
              let config = Bundle.main.path(forResource: "speech_model", ofType: "txt") else {
            throw SpeechDriver.Failure("Ses modeli (speech_model.pack, speech_model.txt) uygulama paketinde yok.")
        }
        if CoreChoice.swift {
            let names = AvatarScene.blendshapeNames
            var options = SpeechOptions()
            options.jawMMPerUnit = SpeechDriver.rig.jawMMPerUnit
            options.sealRatio = SpeechDriver.rig.sealRatio
            options.configPath = config
            let made: SpeechFrameStream
            do {
                made = try SpeechFrameStream(model: try NativeCore.SpeechModel(packPath: pack), sampleRate: sampleRate, avatarNames: names, options: options)
            } catch {
                throw SpeechDriver.Failure("Ses akışı başlatılamadı: \(error)")
            }
            model = nil
            stream = nil
            own = made
            width = names.count
            fps = made.fps
            lookahead = made.lookahead
            if let closures { _ = try? made.addClosuresJSON(path: closures.path) }
            return
        }
        own = nil
        var error = [CChar](repeating: 0, count: 256)
        guard let model = avc_speech_model_load(pack, &error, error.count) else {
            throw SpeechDriver.Failure("Ses modeli yüklenemedi: \(String(cString: error))")
        }
        var options = avc_speech_options()
        avc_speech_default_options(&options)
        options.jaw_mm_per_unit = SpeechDriver.rig.jawMMPerUnit
        options.seal_ratio = SpeechDriver.rig.sealRatio
        let names = AvatarScene.blendshapeNames
        let strings = names.map { strdup($0) }
        defer { strings.forEach { free($0) } }
        let pointers = strings.map { UnsafePointer<CChar>($0) }
        let made = config.withCString { path -> OpaquePointer? in
            options.config_path = path
            return avc_speech_stream_create(model, sampleRate, pointers, Int32(pointers.count), &options, &error, error.count)
        }
        guard let made else {
            avc_speech_model_free(model)
            throw SpeechDriver.Failure("Ses akışı başlatılamadı: \(String(cString: error))")
        }
        self.model = model
        stream = made
        width = names.count
        fps = avc_speech_stream_fps(made)
        lookahead = avc_speech_stream_lookahead(made)
        if let closures { _ = avc_speech_stream_add_closures_json(made, closures.path, &error, error.count) }
    }

    deinit {
        if let stream { avc_speech_stream_free(stream) }
        if let model { avc_speech_model_free(model) }
    }

    /// More sound. Returns the frames it made possible, row after row (often none, for a short piece).
    func push(_ samples: [Float]) -> [Float] {
        fresh(upTo: own.map { $0.push(samples) } ?? Int(avc_speech_stream_push(stream, samples, samples.count)))
    }

    /// No more sound will come. Returns the frames the clip's end allows.
    func finish() -> [Float] {
        if let own { return fresh(upTo: (try? own.finish()) ?? -1) }
        var error = [CChar](repeating: 0, count: 256)
        return fresh(upTo: Int(avc_speech_stream_finish(stream, &error, error.count)))
    }

    private func fresh(upTo made: Int) -> [Float] {
        guard made > taken else { return [] }
        if let own {
            let out = own.read(first: taken, count: made - taken)
            taken += out.count / max(width, 1)
            return out
        }
        var out = [Float](repeating: 0, count: (made - taken) * width)
        let copied = Int(avc_speech_stream_read(stream, Int32(taken), Int32(made - taken), &out))
        taken += copied
        return copied * width == out.count ? out : Array(out.prefix(copied * width))
    }
}

/// Plays sound that arrives piece by piece and tells which moment of it is being heard, so the
/// avatar can show the frame that belongs to that moment.
///
/// Playing starts once frames exist for the first moments of the sound (about a third of a second
/// after the first piece arrived). If the sound stops arriving, playing waits where it is instead of
/// running ahead of the face, and goes on when more has come. Use from the main thread.
final class StreamPlayback {
    let fps: Double
    let sampleRate: Double
    private let width: Int
    private let engine = AVAudioEngine()
    private let node = AVAudioPlayerNode()
    private let format: AVAudioFormat
    private let created = CACurrentMediaTime()
    private var playing = false                 // the player is running right now (not waiting for more)
    private var last = 0.0                      // seconds heard, as of the last look
    private var lastLog = 0.0

    /// Every frame made so far, row after row; the view that draws the avatar takes the ones it has not seen.
    private(set) var frames: [Float] = []
    private(set) var frameCount = 0
    /// Seconds of sound that have arrived.
    private(set) var arrivedSeconds = 0.0
    /// The stream has said that no more sound will come.
    private(set) var complete = false
    /// Everything has been heard, or the stream was stopped.
    private(set) var ended = false
    /// Seconds from the first piece's arrival to the first sound.
    private(set) var startedAfter: Double?
    /// How often playing had to wait for more sound to arrive.
    private(set) var waits = 0
    private var firstArrival: Double?
    /// Called once, when everything has been heard.
    var onEnd: (() -> Void)?

    /// How much face has to exist beyond the moment being heard before playing starts, and before it
    /// goes on after a wait (more then, so that a slow connection does not make it stop and go).
    private let margin = 0.12, marginAfterWait = 0.4

    init(sampleRate: Double, fps: Double, width: Int, volume: Float = 1) throws {
        self.sampleRate = sampleRate
        self.fps = fps
        self.width = width
        guard let format = AVAudioFormat(standardFormatWithSampleRate: sampleRate, channels: 1) else {
            throw SpeechDriver.Failure("Bu örnekleme hızı çalınamıyor: \(sampleRate)")
        }
        self.format = format
        try AVAudioSession.sharedInstance().setCategory(.playback, mode: .default)
        try AVAudioSession.sharedInstance().setActive(true)
        engine.attach(node)
        engine.connect(node, to: engine.mainMixerNode, format: format)
        node.volume = volume
        try engine.start()
    }

    /// Seconds of the sound for which frames exist.
    var readySeconds: Double { Double(frameCount) / fps }
    /// The player is waiting for more sound to arrive.
    var isWaiting: Bool { !ended && !playing && startedAfter != nil }
    var isActive: Bool { !ended }

    /// A piece of sound and the frames that became possible with it. at: when the piece arrived (CACurrentMediaTime).
    func receive(samples: [Float], frames fresh: [Float], at arrival: Double = CACurrentMediaTime()) {
        guard !ended else { return }
        if firstArrival == nil { firstArrival = arrival }
        if !samples.isEmpty, let buffer = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: AVAudioFrameCount(samples.count)) {
            buffer.frameLength = AVAudioFrameCount(samples.count)
            samples.withUnsafeBufferPointer { buffer.floatChannelData![0].update(from: $0.baseAddress!, count: samples.count) }
            node.scheduleBuffer(buffer)
            arrivedSeconds += Double(samples.count) / sampleRate
        }
        frames.append(contentsOf: fresh)
        frameCount = frames.count / max(width, 1)
        consider()
    }

    /// No more sound will come; `fresh` are the last frames.
    func finish(frames fresh: [Float]) {
        guard !ended else { return }
        frames.append(contentsOf: fresh)
        frameCount = frames.count / max(width, 1)
        complete = true
        consider()
    }

    /// Starts or resumes playing when enough face exists beyond the moment being heard.
    private func consider() {
        guard !ended, !playing, complete || readySeconds >= last + (waits > 0 ? marginAfterWait : margin) else { return }
        if startedAfter == nil { startedAfter = CACurrentMediaTime() - (firstArrival ?? created) }
        node.play()
        playing = true
    }

    /// Call once for every picture drawn. Seconds of the sound the face should show now: what is
    /// being heard while it plays, where it stands while it waits for more, nil before the first
    /// sound and after the last.
    func advance() -> Double? {
        guard !ended, startedAfter != nil else { return nil }
        if playing, let render = node.lastRenderTime, render.isSampleTimeValid, let time = node.playerTime(forNodeTime: render) {
            // What has been handed to the output is heard a little later.
            let handed = Double(time.sampleTime) / time.sampleRate
            last = max(last, min(handed - AVAudioSession.sharedInstance().outputLatency, arrivedSeconds))
            if complete, handed >= arrivedSeconds {
                stop()
                return nil
            }
            // The face is about to run out while more sound is still to come: wait here. (Two frames early:
            // this is looked at once per picture drawn, and the sound already handed over still plays out.)
            if !complete, last >= readySeconds - 2 / fps {
                node.pause()
                playing = false
                waits += 1
            }
        }
        let now = CACurrentMediaTime()
        if now - lastLog >= 1 {             // once a second, for checking from a Mac (devicectl --console)
            lastLog = now
            print(String(format: "STREAM heard %.2f s, face ready to %.2f s, arrived %.2f s, waits %d%@",
                         last, readySeconds, arrivedSeconds, waits, playing ? "" : " (waiting)"))
        }
        return last
    }

    /// Seconds heard so far (for the screen; does not move anything).
    var position: Double { last }

    func stop() {
        guard !ended else { return }
        ended = true
        playing = false
        node.stop()
        engine.stop()
        print(String(format: "STREAM ended: heard %.2f of %.2f s, first sound after %.2f s, waits %d",
                     last, arrivedSeconds, startedAfter ?? -1, waits))
        onEnd?()
    }
}

/// Stands in for a network: hands a clip over in pieces, at a steady pace, as a voice service would
/// send it while it is still being generated. Each piece goes through the stream on a queue of its
/// own; the sound and its frames then reach the player on the main thread.
final class ClipStreamer {
    private let queue = DispatchQueue(label: "clip-streamer", qos: .userInitiated)
    private let lock = NSLock()
    private var cancelled = false

    /// pieceSeconds of sound every `every` seconds (0.1 and 0.08: a little faster than it is heard).
    /// stallAt: seconds into the clip at which sending stops for `stallFor` seconds (to try a bad connection).
    func start(samples: [Float], sampleRate: Double, stream: SpeechStream, to player: StreamPlayback,
               pieceSeconds: Double = 0.1, every: Double = 0.08, stallAt: Double? = nil, stallFor: Double = 1.5) {
        let piece = max(Int(pieceSeconds * sampleRate), 1)
        queue.async { [self] in
            var at = 0
            var stalled = false
            var slowest = 0.0
            while at < samples.count {
                if lock.withLock({ cancelled }) { return }
                if let stallAt, !stalled, Double(at) / sampleRate >= stallAt {
                    stalled = true
                    Thread.sleep(forTimeInterval: stallFor)
                }
                let began = CACurrentMediaTime()
                let part = Array(samples[at..<min(at + piece, samples.count)])
                at += part.count
                let frames = stream.push(part)
                slowest = max(slowest, CACurrentMediaTime() - began)
                DispatchQueue.main.async { player.receive(samples: part, frames: frames, at: began) }
                Thread.sleep(forTimeInterval: max(every - (CACurrentMediaTime() - began), 0))
            }
            let frames = stream.finish()
            print(String(format: "STREAM sent %.2f s in pieces of %.0f ms; slowest piece took %.1f ms to turn into frames",
                         Double(samples.count) / sampleRate, pieceSeconds * 1000, slowest * 1000))
            DispatchQueue.main.async { player.finish(frames: frames) }
        }
    }

    func cancel() { lock.withLock { cancelled = true } }

    /// A WAV's samples as one channel at the file's own rate.
    static func samples(of wav: URL) throws -> (samples: [Float], sampleRate: Double) {
        if CoreChoice.swift {
            do { return try readWav(wav.path) } catch { throw SpeechDriver.Failure("Ses dosyası okunamadı: \(error)") }
        }
        var pointer: UnsafeMutablePointer<Float>?
        var count = 0
        var rate = 0.0
        var error = [CChar](repeating: 0, count: 256)
        guard avc_wav_read(wav.path, &pointer, &count, &rate, &error, error.count) == 0, let pointer else {
            throw SpeechDriver.Failure("Ses dosyası okunamadı: \(String(cString: error))")
        }
        defer { avc_wav_free(pointer) }
        return (Array(UnsafeBufferPointer(start: pointer, count: count)), rate)
    }
}
