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

    @Published var engine = Engine.coreML { didSet { takes.removeAll() } }
    @Published private(set) var clips: [Clip] = []
    @Published private(set) var playing: Clip.ID?
    @Published private(set) var preparing: Clip.ID?
    @Published private(set) var problem: String?
    @Published private(set) var lastTiming: String?
    private var takes: [String: SpeechDriver.Take] = [:]
    private var timer: Timer?
    let inputs: FaceInputs

    init(inputs: FaceInputs) {
        self.inputs = inputs
        clips = SpeechDriver.bundledClips().map { Clip(id: $0.name, wav: $0.wav, closures: $0.closures, seconds: SpeechModel.length($0.wav)) }
    }

    static func length(_ wav: URL) -> Double {
        guard let file = try? AVAudioFile(forReading: wav) else { return 0 }
        return Double(file.length) / file.processingFormat.sampleRate
    }

    var position: Double { inputs.speech?.position ?? 0 }

    func add(file: URL) {
        let clip = Clip(id: file.deletingPathExtension().lastPathComponent, wav: file, closures: nil, seconds: SpeechModel.length(file))
        if !clips.contains(clip) { clips.insert(clip, at: 0) }
        play(clip)
    }

    func play(_ clip: Clip) {
        stop()
        problem = nil
        preparing = clip.id
        let key = engine.rawValue + clip.id
        Task { @MainActor in
            do {
                let take: SpeechDriver.Take
                if let known = takes[key] { take = known } else {
                    take = try await SpeechDriver.prepare(wav: clip.wav, closures: clip.closures, engine: engine.driver)
                    takes[key] = take
                }
                lastTiming = String(format: "%d kare, mel %.0f ms, model %.0f ms", take.frames.count, take.secondsMel * 1000, take.secondsModel * 1000)
                let playback = try SpeechPlayback(take: take, wav: clip.wav)
                inputs.speech = playback
                playback.play()
                preparing = nil
                playing = clip.id
                timer = Timer.scheduledTimer(withTimeInterval: 0.1, repeats: true) { [weak self] _ in
                    guard let self else { return }
                    self.objectWillChange.send()                       // the progress bar
                    if !(self.inputs.speech?.isPlaying ?? false) && !(self.inputs.speech?.isPaused ?? false) { self.stop() }
                }
            } catch {
                preparing = nil
                problem = error.localizedDescription
            }
        }
    }

    func stop() {
        timer?.invalidate()
        timer = nil
        inputs.speech?.stop()
        inputs.speech = nil
        playing = nil
    }
}
