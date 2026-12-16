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

    /// The clip is handed over piece by piece, as a voice service would send it, and the avatar
    /// starts speaking while the rest is still on its way ("-stream" on the command line turns it on).
    @Published var streamed = CommandLine.arguments.contains("-stream") || CommandLine.arguments.contains("-streamrun") {
        didSet {
            guard streamed != oldValue else { return }
            stop()
            stream = nil
            problem = nil
        }
    }
    @Published private(set) var stream: StreamPlayback?
    /// Length of the clip being streamed (the stand-in for a network knows it; a real stream would not).
    private(set) var streamLength = 0.0
    private var streamer: ClipStreamer?

    let clips: [Clip] = SpeechDriver.bundledClips().map { Clip(name: $0.name, wav: $0.wav, closures: $0.closures) }

    init() { clip = clips.first }

    /// The big button: prepare and play the chosen clip, pause it, pick it up again, or play it once more.
    func toggle() {
        guard !busy, let clip else { return }
        if streamed {
            if stream?.isActive == true { stop() } else { startStream(clip) }
            return
        }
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
        if streamed { startStream(clip) } else { speak(clip) }
    }

    /// The clip as a stream: pieces of a tenth of a second, a little faster than they are heard.
    private func startStream(_ clip: Clip) {
        stop()
        problem = nil
        do {
            let sound = try ClipStreamer.samples(of: clip.wav)
            let source = try SpeechStream(sampleRate: sound.sampleRate, closures: clip.closures)
            let player = try StreamPlayback(sampleRate: sound.sampleRate, fps: source.fps, width: source.width,
                                            volume: CommandLine.arguments.contains("-mute") ? 0 : 1)
            player.onEnd = { [weak self] in self?.objectWillChange.send() }
            let sender = ClipStreamer()
            // "-streamstall": sending stops for a second and a half, three seconds in (a bad connection).
            sender.start(samples: sound.samples, sampleRate: sound.sampleRate, stream: source, to: player,
                         stallAt: CommandLine.arguments.contains("-streamstall") ? 3 : nil)
            streamLength = Double(sound.samples.count) / sound.sampleRate
            streamer = sender
            stream = player
        } catch {
            problem = error.localizedDescription
        }
    }

    private func speak(_ clip: Clip) {
        guard !busy else { return }
        stop()
        stream = nil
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

    func stop() {
        playback?.stop()
        streamer?.cancel()
        streamer = nil
        stream?.stop()
    }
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
    // What is laid over the avatar to show how its face is driven. "-filter points", "-filter values" or
    // "-filter clay" on the command line (or several, with commas) turn them on at the start.
    @State private var overlay: FaceOverlay = {
        let wanted = Self.filterArguments
        return wanted.contains("points") ? .points : (wanted.contains("values") ? .values : .none)
    }()
    @State private var clay = SpeakingScreen.filterArguments.contains("clay")

    private static var filterArguments: [String] {
        let arguments = CommandLine.arguments
        guard let i = arguments.firstIndex(of: "-filter"), i + 1 < arguments.count else { return [] }
        return arguments[i + 1].split(separator: ",").map(String.init)
    }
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
                    AvatarLiveView(avatarFolder: avatarFolder, scene: scene, speech: speech.playback, live: mode == .mirror ? face : nil,
                                   stream: speech.stream, overlay: overlay, clay: clay)
                        .ignoresSafeArea(edges: .top)
                }
                topBar
                filterButton
                    .frame(maxWidth: .infinity, alignment: .trailing)
                    .padding(.trailing, 16)
                    .padding(.top, 60)
                if face.recording {
                    // Recording what the tracker measures: a red light and the seconds; a tap ends it.
                    Button { face.stopRecording() } label: {
                        TimelineView(.periodic(from: .now, by: 0.5)) { _ in
                            HStack(spacing: 6) {
                                Circle().fill(Color.red).frame(width: 9, height: 9)
                                Text("Kayıt " + Format.clock(face.recordedSeconds)).monospacedDigit()
                                Image(systemName: "stop.fill").font(.caption2)
                            }
                            .font(.subheadline.weight(.semibold))
                            .foregroundStyle(.white)
                            .padding(.horizontal, 14).padding(.vertical, 8)
                            .background { Capsule().fill(.ultraThinMaterial).environment(\.colorScheme, .dark) }
                        }
                    }
                    .accessibilityLabel("Kaydı bitir")
                    .padding(.top, 64)
                }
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
            // "-liverecord <seconds>" on the command line records the mirror mode for that long (for checking from a computer).
            if let i = CommandLine.arguments.firstIndex(of: "-liverecord"), i + 1 < CommandLine.arguments.count,
               let seconds = Double(CommandLine.arguments[i + 1]), mode == .mirror {
                face.startRecording()
                DispatchQueue.main.asyncAfter(deadline: .now() + seconds) { face.stopRecording() }
            }
            // "-streamrun" on the command line starts the streamed clip at once (for checking from a computer).
            if CommandLine.arguments.contains("-streamrun"), mode == .voice, speech.stream == nil { speech.toggle() }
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
            Spacer(minLength: 0)
            HStack(spacing: 5) {
                ForEach(AvatarScene.scenes, id: \.key) { item in
                    Button { scene = item.key } label: { OverlayChip(text: item.label, filled: scene == item.key, compact: true) }
                        .buttonStyle(.plain)
                }
            }
        }
        .padding(.horizontal, 16)
        .padding(.top, 8)
    }

    /// Filters: what to lay over the avatar, or how to draw it, to see how its face is being driven.
    private var filterButton: some View {
        let active = overlay != .none || clay
        return Menu {
            Section("Yüzün üstünde göster") {
                Toggle(isOn: Binding(get: { overlay == .points }, set: { overlay = $0 ? .points : .none })) {
                    Label("Blendshape noktaları", systemImage: "smallcircle.filled.circle")
                }
                Toggle(isOn: Binding(get: { overlay == .values }, set: { overlay = $0 ? .values : .none })) {
                    Label("Tüm değerler", systemImage: "chart.bar.xaxis")
                }
            }
            Section("Çizim") {
                Toggle(isOn: $clay) { Label("Yalnız şekil (fotoğrafsız)", systemImage: "cube") }
            }
            if mode == .mirror {
                Section("Canlı kip") {
                    Button {
                        if face.recording { face.stopRecording() } else { face.startRecording() }
                    } label: {
                        Label(face.recording ? "Kaydı bitir" : "Hareketi kaydet", systemImage: face.recording ? "stop.circle" : "record.circle")
                    }
                    .disabled(face.problem != nil)
                }
            }
        } label: {
            Image(systemName: "square.3.layers.3d")
                .font(.subheadline.weight(.semibold))
                .foregroundStyle(active ? Color.black : Color.white)
                .frame(width: 40, height: 40)
                .background {
                    if active { Circle().fill(Color.white) } else { Circle().fill(.ultraThinMaterial).environment(\.colorScheme, .dark) }
                }
        }
        .accessibilityLabel("Filtreler")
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
                Image(systemName: face.problem != nil ? "exclamationmark.triangle" : (face.measuringRest ? "dot.viewfinder" : (face.tracking ? "face.smiling" : "face.dashed")))
                    .font(.title2)
                    .foregroundStyle(face.problem != nil ? Color.orange : (face.tracking ? Theme.good : Color.secondary))
                    .frame(width: 32)
                VStack(alignment: .leading, spacing: 2) {
                    Text(face.problem ?? (face.measuringRest ? "Rahat bir yüzle bakın…" : (face.tracking ? "Yüzünüz izleniyor" : "Yüzünüzü kameraya gösterin"))).font(.headline)
                    Text(mirrorNote)
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                }
                Spacer(minLength: 0)
                Button { face.measureRest() } label: {
                    Label("Nötrle", systemImage: "dot.viewfinder")
                        .font(.subheadline.weight(.medium))
                        .lineLimit(1)
                        .fixedSize()
                        .padding(.horizontal, 14).frame(height: 44)
                        .background(Color.primary.opacity(0.06), in: Capsule())
                }
                .foregroundStyle(.primary)
                .disabled(face.problem != nil || !face.tracking || face.measuringRest)
                .accessibilityLabel("Nötr yüzü yeniden ölç")
            }
        }
        .padding(.bottom, 8)
    }

    private var mirrorNote: String {
        if face.problem != nil { return "Canlı ayna bu telefonda kullanılamıyor." }
        if face.measuringRest { return "Dinlenen yüzünüz ölçülüyor (1–2 sn); avatar bunu sıfır sayacak." }
        if face.recording { return "Hareketiniz ve küçük kamera görüntüleri kaydediliyor; bitirmek için üstteki kırmızı düğmeye dokunun." }
        if let last = face.lastRecording {
            return "Son kayıt: \(Format.seconds(last.seconds)), \(last.frames) ölçüm. Dosyalar › Derinlik Çekimi › Kayitlar altında."
        }
        return "Avatar, yüz ifadenizi aynadaki gibi izler. Yüzünüz rahatken avatar rahat durmuyorsa \"Nötrle\"ye basın."
    }

    private var voiceControls: some View {
        VStack(spacing: 14) {
            TimelineView(.periodic(from: .now, by: 0.1)) { _ in
                let stream = speech.streamed ? speech.stream : nil
                let length = speech.streamed ? (stream == nil ? 0 : speech.streamLength) : (speech.playback?.duration ?? 0)
                let at = speech.streamed ? (stream?.position ?? 0) : (speech.playback.map { $0.isPlaying || $0.isPaused ? $0.position : 0 } ?? 0)
                VStack(spacing: 8) {
                    HStack(alignment: .firstTextBaseline) {
                        VStack(alignment: .leading, spacing: 2) {
                            HStack(spacing: 8) {
                                Text(speech.clip.map { Format.clipName($0.name) } ?? "Ses yok").font(.headline).lineLimit(1)
                                if speech.streamed {
                                    Label("Akış", systemImage: "dot.radiowaves.left.and.right")
                                        .font(.caption2.weight(.semibold))
                                        .padding(.horizontal, 7).padding(.vertical, 3)
                                        .background(Color.primary.opacity(0.08), in: Capsule())
                                        .fixedSize()
                                }
                            }
                            Text(statusLine).font(.footnote).foregroundStyle(speech.problem == nil ? Color.secondary : Color.orange).lineLimit(2)
                        }
                        Spacer()
                        if length > 0 {
                            Text("\(Format.clock(at)) / \(Format.clock(length))").font(.footnote.monospacedDigit()).foregroundStyle(.secondary)
                        }
                    }
                    if speech.streamed {
                        // What has arrived (pale) and what has been heard (dark).
                        StreamBar(heard: length > 0 ? at / length : 0, arrived: length > 0 ? (stream?.arrivedSeconds ?? 0) / length : 0)
                    } else {
                        ProgressView(value: length > 0 ? min(at / length, 1) : 0).tint(.primary)
                    }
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
                    Divider()
                    Toggle(isOn: $speech.streamed) { Label("Parça parça gelsin (akış)", systemImage: "dot.radiowaves.left.and.right") }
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
                            Image(systemName: speaking ? (speech.streamed ? "stop.fill" : "pause.fill") : "play.fill")
                                .font(.title2)
                                .foregroundStyle(Color(.systemBackground))
                        }
                    }
                }
                .disabled(speech.clip == nil)
                .accessibilityLabel(speaking ? (speech.streamed ? "Durdur" : "Duraklat") : "Konuştur")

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

    /// Sound is coming out right now (or, for a stream, is about to).
    private var speaking: Bool {
        speech.streamed ? speech.stream?.isActive == true : speech.playback?.isPlaying == true
    }

    private var statusLine: String {
        if let problem = speech.problem { return problem }
        if speech.streamed {
            guard let stream = speech.stream else { return "Oynatınca ses parça parça gelir, avatar beklemeden konuşur" }
            guard let after = stream.startedAfter else { return "İlk parçalar bekleniyor…" }
            if stream.isWaiting { return "Ses bekleniyor…" }
            let waits = stream.waits > 0 ? " · \(stream.waits) kez ses beklendi" : ""
            return "İlk ses, ilk parçadan \(Format.seconds(after)) sonra" + waits
        }
        if speech.busy { return "Ses işleniyor…" }
        if speech.playback == nil { return "Oynat düğmesine basın" }
        return speech.detail
    }
}

/// A thin bar with two fills: how much of a streamed clip has arrived, and how much has been heard.
private struct StreamBar: View {
    let heard: Double
    let arrived: Double

    var body: some View {
        GeometryReader { space in
            ZStack(alignment: .leading) {
                Capsule().fill(Color.primary.opacity(0.1))
                Capsule().fill(Color.primary.opacity(0.28)).frame(width: space.size.width * min(max(arrived, 0), 1))
                Capsule().fill(Color.primary).frame(width: space.size.width * min(max(heard, 0), 1))
            }
        }
        .frame(height: 4)
        .animation(.linear(duration: 0.1), value: heard)
        .animation(.linear(duration: 0.1), value: arrived)
        .accessibilityLabel("Akış")
        .accessibilityValue("yüzde \(Int(min(max(arrived, 0), 1) * 100)) geldi, yüzde \(Int(min(max(heard, 0), 1) * 100)) dinlendi")
    }
}
