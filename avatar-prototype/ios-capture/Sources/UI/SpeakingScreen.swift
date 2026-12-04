import SwiftUI
import UniformTypeIdentifiers

/// Prepares and plays speech clips for the avatar on screen.
@MainActor
final class SpeechModel: ObservableObject {
    struct Clip: Equatable {
        let name: String
        let wav: URL
        let closures: URL?
    }

    @Published private(set) var playback: SpeechPlayback?
    @Published private(set) var busy = false
    @Published private(set) var problem: String?
    @Published private(set) var detail = ""
    @Published var clip: Clip?
    private var prepared: Clip?

    let clips: [Clip] = SpeechDriver.bundledClips().map { Clip(name: $0.name, wav: $0.wav, closures: $0.closures) }

    init() { clip = clips.first }

    /// The big button: prepare and play the chosen clip, pause it, pick it up again, or play it once more.
    func toggle() {
        guard !busy, let clip else { return }
        if let playback, prepared == clip {
            if playback.isPlaying { playback.pause() } else if playback.isPaused { playback.resume() } else { playback.play() }
            objectWillChange.send()
            return
        }
        speak(clip)
    }

    /// Another clip was chosen: play it straight away.
    func choose(_ clip: Clip) {
        self.clip = clip
        speak(clip)
    }

    private func speak(_ clip: Clip) {
        guard !busy else { return }
        playback?.stop()
        busy = true
        problem = nil
        Task {
            do {
                let take = try await SpeechDriver.prepare(wav: clip.wav, closures: clip.closures)
                // "-mute" on the command line plays without sound (for checking the screen from a computer).
                let fresh = try SpeechPlayback(take: take, wav: clip.wav, volume: CommandLine.arguments.contains("-mute") ? 0 : 1)
                playback = fresh
                prepared = clip
                detail = take.closureCount > 0 ? "\(take.closureCount) dudak kapanması işaretli" : "Dudak kapanması verisi yok"
                fresh.play()
            } catch {
                problem = error.localizedDescription
            }
            busy = false
        }
    }

    func stop() { playback?.stop() }
}

/// The avatar, full screen, with the scene on top and, underneath, either the voice (a clip the
/// avatar speaks) or the mirror (the avatar does what the person's own face does, live).
struct SpeakingScreen: View {
    enum Mode: String, CaseIterable {
        case voice = "Ses"
        case mirror = "Canlı"
    }

    let avatarFolder: URL
    let onBack: () -> Void
    let onRetake: () -> Void

    @State private var scene = "ev"
    @State private var importing = false
    @StateObject private var speech = SpeechModel()
    @StateObject private var face = LiveFace()
    @StateObject private var export = ExportModel()
    // "-video" on the command line opens the video sheet ("-videorun": and starts making one), for checking from a computer.
    @State private var exportShown = CommandLine.arguments.contains("-video") || CommandLine.arguments.contains("-videorun")
    // "-live" on the command line opens the screen in mirror mode (for checking it from a computer).
    @State private var mode: Mode = CommandLine.arguments.contains("-live") ? .mirror : .voice

    var body: some View {
        VStack(spacing: 0) {
            ZStack(alignment: .top) {
                if export.isWorking {
                    // The video is being drawn off screen: the avatar on screen makes way for it (one
                    // drawing engine at a time), its still picture stands in.
                    Color.black
                        .overlay { PhotoThumbnail(url: avatarFolder.appendingPathComponent("thumb.png")) }
                        .overlay(Color.black.opacity(0.45))
                        .clipped()                  // the picture fills the space without widening the screen
                        .ignoresSafeArea(edges: .top)
                } else {
                    AvatarLiveView(avatarFolder: avatarFolder, scene: scene, speech: speech.playback, live: mode == .mirror ? face : nil)
                        .ignoresSafeArea(edges: .top)
                }
                topBar
                if mode == .mirror && face.problem == nil {
                    // What the tracker sees, small, under the back button.
                    LivePreview(session: face.session)
                        .frame(width: 84, height: 112)
                        .clipShape(RoundedRectangle(cornerRadius: 14, style: .continuous))
                        .overlay {
                            RoundedRectangle(cornerRadius: 14, style: .continuous)
                                .strokeBorder(face.tracking ? Theme.good : Color.white.opacity(0.5), lineWidth: 2)
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .padding(.leading, 16)
                        .padding(.top, 64)
                        .transition(.opacity)
                }
            }
            panel
        }
        .onChange(of: mode) { _, new in switchTo(new) }
        .background(Color.black.ignoresSafeArea())
        .toolbar(.hidden, for: .navigationBar)
        .statusBarHidden(true)
        .fileImporter(isPresented: $importing, allowedContentTypes: [.wav, .audio]) { result in
            guard case .success(let picked) = result else { return }
            // Copy the picked file into the app's temporary folder: access to it ends with this call.
            let scoped = picked.startAccessingSecurityScopedResource()
            defer { if scoped { picked.stopAccessingSecurityScopedResource() } }
            let local = FileManager.default.temporaryDirectory.appendingPathComponent("picked_" + picked.lastPathComponent)
            try? FileManager.default.removeItem(at: local)
            if (try? FileManager.default.copyItem(at: picked, to: local)) != nil {
                speech.choose(.init(name: picked.deletingPathExtension().lastPathComponent, wav: local, closures: nil))
            }
        }
        .sheet(isPresented: $exportShown, onDismiss: { export.reset() }) {
            if let clip = speech.clip {
                ExportSheet(model: export, avatarFolder: avatarFolder, scene: scene, clip: clip)
            }
        }
        .onAppear {
            UIApplication.shared.isIdleTimerDisabled = true
            if mode == .mirror { switchTo(.mirror) }
            if CommandLine.arguments.contains("-videorun"), let clip = speech.clip, export.phase == .idle {
                export.start(avatarFolder: avatarFolder, scene: scene, clip: clip)
            }
        }
        .onDisappear {
            speech.stop()
            face.stop()
            UIApplication.shared.isIdleTimerDisabled = false
        }
    }

    /// The voice and the mirror do not run together: the avatar either speaks a clip or follows the person.
    private func switchTo(_ mode: Mode) {
        switch mode {
        case .voice: face.stop()
        case .mirror:
            speech.stop()
            face.start()
        }
    }

    private var topBar: some View {
        HStack(spacing: 8) {
            Button { onBack() } label: {
                Image(systemName: "chevron.left")
                    .font(.body.weight(.semibold))
                    .foregroundStyle(.white)
                    .frame(width: 40, height: 40)
                    .background { Circle().fill(.ultraThinMaterial).environment(\.colorScheme, .dark) }
            }
            .accessibilityLabel("Geri")
            Button { onRetake() } label: {
                Image(systemName: "camera")
                    .font(.subheadline.weight(.semibold))
                    .foregroundStyle(.white)
                    .frame(width: 40, height: 40)
                    .background { Circle().fill(.ultraThinMaterial).environment(\.colorScheme, .dark) }
            }
            .accessibilityLabel("Yeni çekim")
            Spacer()
            ForEach(AvatarScene.scenes, id: \.key) { item in
                Button { scene = item.key } label: { OverlayChip(text: item.label, filled: scene == item.key) }
                    .buttonStyle(.plain)
            }
        }
        .padding(.horizontal, 16)
        .padding(.top, 8)
    }

    private var panel: some View {
        VStack(spacing: 14) {
            Picker("Kip", selection: $mode) {
                ForEach(Mode.allCases, id: \.self) { Text($0.rawValue).tag($0) }
            }
            .pickerStyle(.segmented)
            if mode == .mirror { mirrorControls } else { voiceControls }
        }
        .padding(.horizontal, Theme.gutter)
        .padding(.top, 18)
        .padding(.bottom, 10)
        .background(
            UnevenRoundedRectangle(topLeadingRadius: 24, topTrailingRadius: 24, style: .continuous)
                .fill(Color(.systemBackground))
                .ignoresSafeArea(edges: .bottom)
        )
        .padding(.top, -24)
        .animation(.easeInOut(duration: 0.2), value: mode)
    }

    /// The mirror: nothing to press; the line says whether the face is being followed.
    private var mirrorControls: some View {
        VStack(spacing: 14) {
            HStack(alignment: .top, spacing: 12) {
                Image(systemName: face.problem != nil ? "exclamationmark.triangle" : (face.tracking ? "face.smiling" : "face.dashed"))
                    .font(.title2)
                    .foregroundStyle(face.problem != nil ? Color.orange : (face.tracking ? Theme.good : Color.secondary))
                    .frame(width: 32)
                VStack(alignment: .leading, spacing: 2) {
                    Text(face.problem ?? (face.tracking ? "Yüzünüz izleniyor" : "Yüzünüzü kameraya gösterin")).font(.headline)
                    Text(face.problem != nil ? "Canlı ayna bu telefonda kullanılamıyor." : "Avatar, yüz ifadenizi ve başınızın dönüşünü aynadaki gibi izler.")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
                Spacer(minLength: 0)
            }
        }
        .padding(.bottom, 8)
    }

    private var voiceControls: some View {
        VStack(spacing: 14) {
            TimelineView(.periodic(from: .now, by: 0.1)) { _ in
                let length = speech.playback?.duration ?? 0
                let at = speech.playback.map { $0.isPlaying || $0.isPaused ? $0.position : 0 } ?? 0
                VStack(spacing: 8) {
                    HStack(alignment: .firstTextBaseline) {
                        VStack(alignment: .leading, spacing: 2) {
                            Text(speech.clip.map { Format.clipName($0.name) } ?? "Ses yok").font(.headline).lineLimit(1)
                            Text(statusLine).font(.footnote).foregroundStyle(speech.problem == nil ? Color.secondary : Color.orange).lineLimit(2)
                        }
                        Spacer()
                        if length > 0 {
                            Text("\(Format.clock(at)) / \(Format.clock(length))").font(.footnote.monospacedDigit()).foregroundStyle(.secondary)
                        }
                    }
                    ProgressView(value: length > 0 ? min(at / length, 1) : 0).tint(.primary)
                }
            }
            HStack {
                Menu {
                    ForEach(speech.clips, id: \.name) { clip in
                        Button { speech.choose(clip) } label: {
                            if clip == speech.clip { Label(Format.clipName(clip.name), systemImage: "checkmark") } else { Text(Format.clipName(clip.name)) }
                        }
                    }
                    Divider()
                    Button { importing = true } label: { Label("Dosyadan seç…", systemImage: "folder") }
                } label: {
                    Label("Ses seç", systemImage: "waveform")
                        .font(.subheadline.weight(.medium))
                        .lineLimit(1)
                        .fixedSize()
                        .padding(.horizontal, 14).frame(height: 44)
                        .background(Color.primary.opacity(0.06), in: Capsule())
                }
                .disabled(speech.busy)
                .frame(maxWidth: .infinity, alignment: .leading)

                Button { speech.toggle() } label: {
                    ZStack {
                        Circle().fill(Color.primary).frame(width: 64, height: 64)
                        if speech.busy {
                            ProgressView().tint(Color(.systemBackground))
                        } else {
                            Image(systemName: speech.playback?.isPlaying == true ? "pause.fill" : "play.fill")
                                .font(.title2)
                                .foregroundStyle(Color(.systemBackground))
                        }
                    }
                }
                .disabled(speech.clip == nil)
                .accessibilityLabel(speech.playback?.isPlaying == true ? "Duraklat" : "Konuştur")

                Button {
                    speech.stop()
                    exportShown = true
                } label: {
                    Label("Video", systemImage: "film")
                        .font(.subheadline.weight(.medium))
                        .lineLimit(1)
                        .fixedSize()
                        .padding(.horizontal, 14).frame(height: 44)
                        .background(Color.primary.opacity(0.06), in: Capsule())
                }
                .disabled(speech.clip == nil || speech.busy)
                .frame(maxWidth: .infinity, alignment: .trailing)
            }
            .foregroundStyle(.primary)
        }
    }

    private var statusLine: String {
        if let problem = speech.problem { return problem }
        if speech.busy { return "Ses işleniyor…" }
        if speech.playback == nil { return "Oynat düğmesine basın" }
        return speech.detail
    }
}
