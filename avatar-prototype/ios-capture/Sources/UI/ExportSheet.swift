import AVKit
import SwiftUI

/// Makes a video of the avatar speaking a clip and keeps track of how far it is.
@MainActor
final class ExportModel: ObservableObject {
    enum Phase: Equatable {
        case idle, working, done
        case failed(String)
    }

    @Published var shape: VideoExport.Shape = .portrait
    @Published private(set) var phase: Phase = .idle
    @Published private(set) var written = 0
    @Published private(set) var total = 0
    /// Seconds still to go, once enough frames have been written to tell.
    @Published private(set) var remaining: Double?
    @Published private(set) var outcome: VideoExport.Outcome?
    /// The video made last on this screen.
    @Published private(set) var last: URL?

    /// Set from the main thread, read by the thread that writes the video.
    private final class Flag: @unchecked Sendable {
        private let lock = NSLock()
        private var raised = false
        var isRaised: Bool { lock.withLock { raised } }
        func raise() { lock.withLock { raised = true } }
    }
    private var stop = Flag()
    private var stopReason: String?

    var isWorking: Bool { phase == .working }
    var fraction: Double { total > 0 ? Double(written) / Double(total) : 0 }

    func start(avatarFolder: URL, scene: String, clip: SpeechModel.Clip, look: VideoExport.Look, network: SpeechModel.Network = .current) {
        guard !isWorking else { return }
        phase = .working
        written = 0
        total = 0
        remaining = nil
        outcome = nil
        stopReason = nil
        let stop = Flag()
        self.stop = stop
        let shape = shape
        Task {
            do {
                let take = try await SpeechDriver.prepare(wav: clip.wav, closures: clip.closures, model: network.resource)
                let url = VideoExport.fileURL(avatarFolder: avatarFolder, clipName: clip.id, scene: scene, shape: shape)
                let began = CFAbsoluteTimeGetCurrent()
                // Drawing and writing happen on a thread of their own: the renderer belongs to one thread.
                let result: VideoExport.Outcome = try await withCheckedThrowingContinuation { continuation in
                    let thread = Thread { [weak self] in
                        do {
                            let result = try VideoExport.run(avatarFolder: avatarFolder, scene: scene, take: take, wav: clip.wav, shape: shape, look: look, to: url) { done, all in
                                if done % 3 == 0 || done == all {
                                    let elapsed = CFAbsoluteTimeGetCurrent() - began
                                    Task { @MainActor in self?.note(done, of: all, elapsed: elapsed) }
                                }
                                return !stop.isRaised
                            }
                            continuation.resume(returning: result)
                        } catch {
                            continuation.resume(throwing: error)
                        }
                    }
                    thread.name = "video-export"
                    thread.stackSize = 4 << 20
                    thread.qualityOfService = .userInitiated
                    thread.start()
                }
                outcome = result
                last = result.url
                phase = .done
            } catch is VideoExport.Cancelled {
                phase = stopReason.map { Phase.failed($0) } ?? .idle
            } catch {
                phase = .failed(error.localizedDescription)
            }
        }
    }

    private func note(_ done: Int, of all: Int, elapsed: Double) {
        guard isWorking, done >= written else { return }
        written = done
        total = all
        remaining = done >= 15 ? elapsed / Double(done) * Double(all - done) : nil
    }

    /// Gives up; the half-written file is removed. reason: shown afterwards when it was not the person's own choice.
    func cancel(reason: String? = nil) {
        guard isWorking else { return }
        stopReason = reason
        stop.raise()
    }

    /// Back to choosing a shape.
    func reset() {
        guard !isWorking else { return }
        phase = .idle
        outcome = nil
    }
}

/// The sheet over the speaking avatar: choose the picture's shape, watch the video being made,
/// then look at it and pass it on.
struct ExportSheet: View {
    @ObservedObject var model: ExportModel
    let avatarFolder: URL
    let scene: String
    let clip: SpeechModel.Clip
    var look = VideoExport.Look()
    var network = SpeechModel.Network.current

    @Environment(\.dismiss) private var dismiss
    @Environment(\.scenePhase) private var scenePhase
    @State private var player: AVPlayer?
    @State private var clipSeconds = 0.0

    var body: some View {
        VStack(spacing: 20) {
            header
            switch model.phase {
            case .idle: choosing
            case .working: working
            case .done: finished
            case .failed(let message): failed(message)
            }
        }
        .padding(.horizontal, Theme.gutter)
        .padding(.top, 20)
        .padding(.bottom, 12)
        .frame(maxHeight: .infinity, alignment: .top)
        .presentationDetents(model.phase == .done ? [.large] : [.height(476)])
        .presentationDragIndicator(.hidden)
        .presentationBackground(Color(.systemBackground))      // opaque: the avatar behind must not show through the text
        .interactiveDismissDisabled(model.isWorking)
        .animation(.easeInOut(duration: 0.2), value: model.phase)
        .task { clipSeconds = (try? AVAudioPlayer(contentsOf: clip.wav))?.duration ?? 0 }
        .onChange(of: scenePhase) { _, phase in
            // Drawing is not allowed once the app is no longer on screen.
            if phase == .background { model.cancel(reason: "Uygulama arka plana alındığı için video yarıda kaldı.") }
        }
        .onChange(of: model.phase) { _, phase in
            if phase == .done, let url = model.outcome?.url {
                // The video is played as sound that is meant to be heard. Until a clip has been played on the
                // speaking screen the app's sound is still of the kind the phone's silent switch turns off, and a
                // video made straight away (or after the mirror) played without its sound.
                let session = AVAudioSession.sharedInstance()
                let before = session.category.rawValue
                try? session.setCategory(.playback, mode: .default)
                try? session.setActive(true)
                print("VIDEO preview: sound category \(before) -> \(session.category.rawValue)")
                let fresh = AVPlayer(url: url)
                player = fresh
                // "-mute" on the command line: no sound (for checking the screen from a computer).
                fresh.isMuted = CommandLine.arguments.contains("-mute")
                fresh.play()
            } else {
                player?.pause()
                player = nil
            }
        }
        .onDisappear { player?.pause() }
    }

    private var header: some View {
        HStack {
            Text(model.phase == .done ? "Video hazır" : "Video oluştur").font(.title2.weight(.bold))
            Spacer()
            Button { dismiss() } label: {
                Image(systemName: "xmark")
                    .font(.footnote.weight(.bold))
                    .foregroundStyle(.secondary)
                    .frame(width: 32, height: 32)
                    .background(Color.primary.opacity(0.08), in: Circle())
            }
            .accessibilityLabel("Kapat")
            .disabled(model.isWorking)
            .opacity(model.isWorking ? 0.4 : 1)
        }
    }

    private var sceneLabel: String { AvatarScene.scenes.first { $0.key == scene }?.label ?? scene }

    // MARK: Choosing

    private var choosing: some View {
        VStack(spacing: 20) {
            HStack(spacing: 14) {
                PhotoThumbnail(url: avatarFolder.appendingPathComponent("thumb.png"))
                    .frame(width: 52, height: 64)
                    .clipShape(RoundedRectangle(cornerRadius: Theme.smallCorner, style: .continuous))
                VStack(alignment: .leading, spacing: 3) {
                    Text(Format.clipName(clip.id)).font(.headline).lineLimit(1)
                    Text((clipSeconds > 0 ? Format.clock(clipSeconds) + " · " : "") + sceneLabel + " sahnesi" + (look.head.map { " · baş: " + $0.style.turkish.lowercased(with: Locale(identifier: "tr_TR")) } ?? ""))
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
                Spacer(minLength: 0)
            }
            .padding(12)
            .background(Color.primary.opacity(0.05), in: RoundedRectangle(cornerRadius: 16, style: .continuous))

            VStack(alignment: .leading, spacing: 10) {
                Text("Biçim").font(.subheadline.weight(.semibold))
                HStack(spacing: 10) {
                    ForEach(VideoExport.Shape.allCases) { shape in
                        Button { model.shape = shape } label: { ShapeCard(shape: shape, chosen: model.shape == shape) }
                            .buttonStyle(.plain)
                            .accessibilityLabel("\(shape.label), \(shape.ratio)")
                            .accessibilityAddTraits(model.shape == shape ? .isSelected : [])
                    }
                }
                Text(verbatim: "\(model.shape.size.width) × \(model.shape.size.height) · 30 kare/sn · sesli, MP4")
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            }

            Spacer(minLength: 0)
            Button { model.start(avatarFolder: avatarFolder, scene: scene, clip: clip, look: look, network: network) } label: {
                Label("Videoyu oluştur", systemImage: "film")
            }
            .buttonStyle(PrimaryButtonStyle())
        }
    }

    private struct ShapeCard: View {
        let shape: VideoExport.Shape
        let chosen: Bool

        var body: some View {
            VStack(spacing: 8) {
                // The picture's outline, to scale, in a box 44 points across.
                let size = shape.size
                let scale = 44 / CGFloat(max(size.width, size.height))
                ZStack {
                    RoundedRectangle(cornerRadius: 5, style: .continuous)
                        .fill(Color.primary.opacity(chosen ? 0.9 : 0.14))
                        .frame(width: CGFloat(size.width) * scale, height: CGFloat(size.height) * scale)
                    Image(systemName: "person.fill")
                        .font(.system(size: 13))
                        .foregroundStyle(chosen ? Color(.systemBackground) : Color.primary.opacity(0.45))
                }
                .frame(width: 44, height: 44)
                VStack(spacing: 1) {
                    Text(shape.label).font(.subheadline.weight(.semibold))
                    Text(shape.ratio).font(.caption).foregroundStyle(.secondary)
                }
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 14)
            .background(Color.primary.opacity(chosen ? 0.06 : 0), in: RoundedRectangle(cornerRadius: 16, style: .continuous))
            .overlay {
                RoundedRectangle(cornerRadius: 16, style: .continuous)
                    .strokeBorder(Color.primary.opacity(chosen ? 0.9 : 0.14), lineWidth: chosen ? 2 : 1)
            }
            .contentShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
        }
    }

    // MARK: Working

    private var working: some View {
        VStack(spacing: 18) {
            Spacer(minLength: 0)
            ZStack {
                Circle().stroke(Color.primary.opacity(0.1), lineWidth: 10)
                Circle()
                    .trim(from: 0, to: max(model.fraction, 0.004))
                    .stroke(Color.primary, style: StrokeStyle(lineWidth: 10, lineCap: .round))
                    .rotationEffect(.degrees(-90))
                    .animation(.linear(duration: 0.15), value: model.fraction)
                Text("%\(Int((model.fraction * 100).rounded(.down)))")
                    .font(.system(size: 34, weight: .bold, design: .rounded).monospacedDigit())
            }
            .frame(width: 148, height: 148)
            VStack(spacing: 4) {
                Text(model.total > 0 ? "Kare \(model.written) / \(model.total)" : "Hazırlanıyor…")
                    .font(.headline.monospacedDigit())
                Text(remainingLine).font(.footnote).foregroundStyle(.secondary)
            }
            Spacer(minLength: 0)
            Button("Vazgeç") { model.cancel() }
                .buttonStyle(SecondaryButtonStyle())
        }
    }

    private var remainingLine: String {
        guard let remaining = model.remaining else { return "Bitene kadar uygulamayı açık tutun" }
        let seconds = Int(remaining.rounded(.up))
        return seconds <= 1 ? "Bitmek üzere" : "Yaklaşık \(seconds) sn kaldı · uygulamayı açık tutun"
    }

    // MARK: Finished

    private var finished: some View {
        VStack(spacing: 16) {
            if let outcome = model.outcome {
                Group {
                    if let player {
                        VideoPlayer(player: player)
                    } else {
                        Color.black
                    }
                }
                .aspectRatio(CGFloat(outcome.width) / CGFloat(outcome.height), contentMode: .fit)
                .clipShape(RoundedRectangle(cornerRadius: Theme.corner, style: .continuous))
                .frame(maxWidth: .infinity, maxHeight: .infinity)

                HStack(spacing: 0) {
                    fact(Format.clock(outcome.seconds), "süre")
                    Divider().frame(height: 28)
                    fact("\(outcome.width)×\(outcome.height)", "boyut")
                    Divider().frame(height: 28)
                    fact(String(format: "%.1f MB", Double(outcome.bytes) / 1_048_576).replacingOccurrences(of: ".", with: ","), "dosya")
                    Divider().frame(height: 28)
                    fact(Format.seconds(outcome.took), "hazırlandı")
                }

                ShareLink(item: outcome.url, preview: SharePreview("Avatar videosu")) {
                    Label("Paylaş ya da kaydet", systemImage: "square.and.arrow.up")
                }
                .buttonStyle(PrimaryButtonStyle())
                Button("Başka biçimde oluştur") { model.reset() }
                    .buttonStyle(SecondaryButtonStyle())
            }
        }
    }

    private func fact(_ value: String, _ name: String) -> some View {
        VStack(spacing: 2) {
            Text(value).font(.subheadline.weight(.semibold).monospacedDigit()).lineLimit(1).minimumScaleFactor(0.8)
            Text(name).font(.caption).foregroundStyle(.secondary)
        }
        .frame(maxWidth: .infinity)
    }

    // MARK: Failed

    private func failed(_ message: String) -> some View {
        VStack(spacing: 14) {
            Spacer(minLength: 0)
            Image(systemName: "exclamationmark.triangle")
                .font(.system(size: 40))
                .foregroundStyle(.orange)
            Text("Video oluşturulamadı").font(.headline)
            Text(message)
                .font(.footnote)
                .foregroundStyle(.secondary)
                .multilineTextAlignment(.center)
            Spacer(minLength: 0)
            Button { model.start(avatarFolder: avatarFolder, scene: scene, clip: clip, look: look, network: network) } label: {
                Label("Yeniden dene", systemImage: "arrow.clockwise")
            }
            .buttonStyle(PrimaryButtonStyle())
            Button("Biçim seçimine dön") { model.reset() }
                .buttonStyle(SecondaryButtonStyle())
        }
    }
}
