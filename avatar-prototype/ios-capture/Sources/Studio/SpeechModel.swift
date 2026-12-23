import AVFoundation
import Foundation

/// The speech panel's state: the sample clips, which speech code turns them into blendshapes, what plays.
final class SpeechModel: ObservableObject {
    struct Clip: Identifiable, Hashable { let id: String; let wav: URL; let closures: URL?; let seconds: Double }
    enum Engine: String, CaseIterable, Identifiable {
        case coreML = "Core ML (mlpackage)", shared = "Ortak C++"
        var id: String { rawValue }
        var driver: SpeechDriver.Engine { self == .coreML ? .coreML : .shared }
        var note: String {
            self == .coreML ? "mel2blendshape.mlpackage, uygulamanın kendi mel kodu"
                            : "core/src/speech.cpp: telefonların bugün kullandığı yol"
        }
    }

    /// Which network: the apps' own (README, "Yeni konuşma modeli: tcb3"), or one of the two before it, kept to hear and
    /// see them on the same clip and avatar.
    enum Network: String, CaseIterable, Identifiable {
        case current = "Yeni ağ (tcb3)", december = "17 Aralık ağı", previous = "İlk ağ (v1)"
        var id: String { rawValue }
        var resource: String { switch self { case .current: "speech_model"; case .december: "speech_model_v2"; case .previous: "speech_model_v1" } }
        var note: String {
            switch self {
            case .current: "23 Aralık 2026'dan beri uygulamaların ağı; dudakları kendisi kapatır, 50 ms ileriyi duyar"
            case .december: "17–23 Aralık arasındaki ağ; yalnızca ortak C++ koduyla"
            case .previous: "17 Aralık'a dek kullanılan ağ; yalnızca ortak C++ koduyla"
            }
        }
    }

    #if os(macOS)
    @Published var engine = Engine.coreML { didSet { takes.removeAll() } }
    #else
    @Published var engine = Engine.shared { didSet { takes.removeAll() } }
    #endif
    @Published var network = Network.current {
        didSet {
            takes.removeAll()
            if network != .current { engine = .shared }
        }
    }
    @Published private(set) var clips: [Clip] = []
    @Published private(set) var playing: Clip.ID?
    @Published private(set) var preparing: Clip.ID?
    @Published private(set) var problem: String?
    @Published private(set) var lastTiming: String?
    private var takes: [String: SpeechDriver.Take] = [:]
    private var timer: Timer?
    let inputs: FaceInputs
    #if os(iOS)
    /// The clip the video is made of: the one played last, the first one until then.
    @Published private(set) var chosen: Clip?
    /// The clip is handed over piece by piece, as a voice service would send it, and the avatar starts speaking while the
    /// rest is still on its way ("-stream" on the command line turns it on). Always with today's network, in shared C++.
    @Published var streamed = CommandLine.arguments.contains("-stream") || CommandLine.arguments.contains("-streamrun") {
        didSet { if streamed != oldValue { stop(); problem = nil } }
    }
    /// Length of the clip being streamed (the stand-in for a network knows it; a real stream would not).
    private(set) var streamLength = 0.0
    private var streamer: ClipStreamer?
    /// "-mute" on the command line plays without sound (for checking the screen from a computer).
    private let volume: Float = CommandLine.arguments.contains("-mute") ? 0 : 1
    #else
    private let volume: Float = 1
    #endif

    init(inputs: FaceInputs) {
        self.inputs = inputs
        clips = SpeechModel.ownClips() + SpeechDriver.bundledClips().map { Clip(id: $0.name, wav: $0.wav, closures: $0.closures, seconds: SpeechModel.length($0.wav)) }
        #if os(iOS)
        chosen = clips.first
        #endif
    }

    /// Sounds of one's own, each with its M/B/P timings when <name>.closures.json is beside it: they are in the list at
    /// every start, before the sample clips. The Mac app's are in the project's out/mac_app/sounds (not in the
    /// repository), the iPhone app's in its Documents/Sesler (the Files app shows it).
    static func ownClips() -> [Clip] {
        #if os(macOS)
        let folder = Paths.root.appendingPathComponent("out/mac_app/sounds")
        #else
        let folder = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("Sesler")
        #endif
        let files = (try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil)) ?? []
        return files.filter { $0.pathExtension.lowercased() == "wav" }
            .sorted { $0.lastPathComponent < $1.lastPathComponent }
            .map { clip(for: $0) }
    }

    /// A clip for a sound file, with the M/B/P timings beside it when there are (tools/align_bilabials.py).
    static func clip(for file: URL) -> Clip {
        let timings = file.deletingPathExtension().appendingPathExtension("closures.json")
        return Clip(id: file.deletingPathExtension().lastPathComponent, wav: file,
                    closures: FileManager.default.fileExists(atPath: timings.path) ? timings : nil, seconds: SpeechModel.length(file))
    }

    static func length(_ wav: URL) -> Double {
        guard let file = try? AVAudioFile(forReading: wav) else { return 0 }
        return Double(file.length) / file.processingFormat.sampleRate
    }

    var position: Double {
        #if os(iOS)
        if let stream = inputs.stream { return stream.position }
        #endif
        return inputs.speech?.position ?? 0
    }

    func add(file: URL) {
        let clip = SpeechModel.clip(for: file)
        if !clips.contains(clip) { clips.insert(clip, at: 0) }
        play(clip)
    }

    func play(_ clip: Clip) {
        stop()
        problem = nil
        #if os(iOS)
        chosen = clip
        if streamed { return playStream(clip) }
        #endif
        preparing = clip.id
        let key = network.rawValue + engine.rawValue + clip.id
        Task { @MainActor in
            do {
                let take: SpeechDriver.Take
                if let known = takes[key] { take = known } else {
                    take = try await SpeechDriver.prepare(wav: clip.wav, closures: clip.closures, engine: engine.driver,
                                                          model: network.resource)
                    takes[key] = take
                }
                lastTiming = String(format: "%d kare, mel %.0f ms, model %.0f ms", take.frames.count, take.secondsMel * 1000, take.secondsModel * 1000)
                let playback = try SpeechPlayback(take: take, wav: clip.wav, volume: volume)
                inputs.speech = playback
                playback.play()
                preparing = nil
                playing = clip.id
                watch()
            } catch {
                preparing = nil
                problem = error.localizedDescription
            }
        }
    }

    /// Ten times a second while a clip plays: the progress bar moves, and the end is noticed.
    private func watch() {
        timer?.invalidate()
        timer = Timer.scheduledTimer(withTimeInterval: 0.1, repeats: true) { [weak self] _ in
            guard let self else { return }
            self.objectWillChange.send()
            if !self.inputs.talking && !(self.inputs.speech?.isPaused ?? false) { self.stop() }
        }
    }

    #if os(iOS)
    var paused: Bool { inputs.speech?.isPaused ?? false }

    /// Holds the clip where it is, or goes on from there. (A stream cannot be held.)
    func togglePause() {
        guard let speech = inputs.speech else { return }
        if speech.isPaused { speech.resume() } else { speech.pause() }
        objectWillChange.send()
    }

    /// The clip as a stream: pieces of a tenth of a second, a little faster than they are heard.
    private func playStream(_ clip: Clip) {
        do {
            let sound = try ClipStreamer.samples(of: clip.wav)
            let source = try SpeechStream(sampleRate: sound.sampleRate, closures: clip.closures)
            let player = try StreamPlayback(sampleRate: sound.sampleRate, fps: source.fps, width: source.width, volume: volume)
            let sender = ClipStreamer()
            // "-streamstall": sending stops for a second and a half, three seconds in (a bad connection).
            sender.start(samples: sound.samples, sampleRate: sound.sampleRate, stream: source, to: player,
                         stallAt: CommandLine.arguments.contains("-streamstall") ? 3 : nil)
            streamLength = Double(sound.samples.count) / sound.sampleRate
            streamer = sender
            inputs.stream = player
            playing = clip.id
            watch()
        } catch {
            problem = error.localizedDescription
        }
    }
    #endif

    func stop() {
        timer?.invalidate()
        timer = nil
        #if os(iOS)
        streamer?.cancel()
        streamer = nil
        inputs.stream?.stop()
        inputs.stream = nil
        #endif
        inputs.speech?.stop()
        inputs.speech = nil
        playing = nil
    }
}
