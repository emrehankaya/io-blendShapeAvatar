import AVFoundation
import SwiftUI
import UniformTypeIdentifiers

/// One avatar: drawn live in the middle, its controls on the right.
struct AvatarStudioView: View {
    let item: AvatarItem
    @ObservedObject var library: AvatarLibrary
    @ObservedObject var maker: Maker
    @StateObject private var studio: StudioModel
    @StateObject private var speech: SpeechModel
    @StateObject private var live = LiveCamera()
    @StateObject private var export = ExportModel()
    @StateObject private var performance = PerformanceModel()
    @StateObject private var keys = GameKeys()
    @State private var videoHead = true
    @State private var problem: String?
    @State private var choosingSound = false
    @AppStorage("cameraLed") private var cameraLed = false      // the hint about leading the camera has done its work

    static let panelWidth: CGFloat = 360

    init(item: AvatarItem, library: AvatarLibrary, maker: Maker) {
        self.item = item
        self.library = library
        self.maker = maker
        let studio = StudioModel()
        _studio = StateObject(wrappedValue: studio)
        _speech = StateObject(wrappedValue: SpeechModel(inputs: studio.inputs))
    }

    var body: some View {
        HStack(spacing: 0) {
            canvas
            Divider()
            ScrollView {
                VStack(spacing: 12) {
                    // Each card is in ios-capture/Sources/Studio, where the iPhone app shows it too.
                    SceneCard(studio: studio)
                    BodyCard(studio: studio)                  // (the Mac's only, so far)
                    MoodCard(studio: studio)
                    HeadMotionCard(inputs: studio.inputs, style: $studio.headStyle)
                    PerformanceCard(performance: performance, speech: speech, liveRate: live.state == .running ? live.rate : nil)
                    LightCard(studio: studio)
                    HeadCard(studio: studio)
                    SpeechCard(speech: speech) { choosingSound = true }
                    WeightsCard(inputs: studio.inputs, manual: $studio.manual)
                    exportCard
                }
                // A vertical ScrollView does not hold its content to its own width: while a slider was dragged the
                // column grew past the panel and was cut off on both sides (14 Dec 2026). The column's width is fixed.
                .frame(width: Self.panelWidth - 28)
                .padding(14)
            }
            .frame(width: Self.panelWidth)
            .background(.background)
        }
        .background(WindowReader { window in
            guard let window else { return }
            DispatchQueue.main.async { keys.start(studio, in: window); keys.works = studio.bodyView != .off }
        })
        .onChange(of: studio.bodyView) { keys.works = studio.bodyView != .off }
        .onAppear { startMeasuring() }
        .onChange(of: live.state) { studio.inputs.live = live.state == .running ? live : nil }
        .navigationTitle(item.name)
        .navigationSubtitle(item.created.map { Format.day.string(from: $0) } ?? "")
        .onDisappear {
            keys.stop()
            speech.stop()
            live.stop()
            performance.stop()
        }
        .fileImporter(isPresented: $choosingSound, allowedContentTypes: [.wav, .audio]) { result in
            if case .success(let url) = result { speech.add(file: url) }
        }
    }

    // MARK: the avatar

    private var canvas: some View {
        ZStack(alignment: .topLeading) {
            Theme.canvas
            AvatarCanvas(avatarFolder: item.avatarFolder, scene: studio.scene, framing: studio.framing, body: studio.bodyView, inputs: studio.inputs, onProblem: { message in
                DispatchQueue.main.async { problem = message }
            }, onLighting: { own in
                DispatchQueue.main.async { studio.sceneLoaded(own) }
            }, onMesh: { parts in
                DispatchQueue.main.async { studio.meshParts = parts }
            }, onLed: { if !cameraLed { withAnimation { cameraLed = true } } })
            if !cameraLed && problem == nil && speech.playing == nil {
                // Once, until it has been tried.
                Label("Sürükleyip çevirin · tekerlekle ya da iki parmağı açarak yaklaşın · çift tıklayıp sıfırlayın", systemImage: "hand.draw")
                    .font(.callout).foregroundStyle(.white)
                    .padding(.horizontal, 14).padding(.vertical, 9)
                    .background(Capsule().fill(.black.opacity(0.5)))
                    .padding(18)
                    .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: studio.bodyView == .off ? .bottom : .bottomTrailing)
                    .allowsHitTesting(false)
                    .transition(.opacity)
            }
            if let problem {
                VStack(spacing: 8) {
                    Image(systemName: "exclamationmark.triangle").font(.largeTitle)
                    Text("Avatar çizilemedi").font(.headline)
                    Text(problem).font(.callout).multilineTextAlignment(.center).foregroundStyle(.secondary)
                }
                .padding(30).frame(maxWidth: .infinity, maxHeight: .infinity)
            }
            HStack(spacing: 8) {
                Chip(text: studio.sceneLabel + (studio.lightChanged ? " · ışık ayarlı" : ""), symbol: "lightbulb")
                if live.state == .running {
                    Chip(text: live.tracking ? (live.measuringRest ? "Dinlenme yüzü ölçülüyor…" : "Yüz takip ediliyor") : "Yüz aranıyor",
                         symbol: "camera.fill", tint: live.tracking ? Theme.good : Theme.warn)
                    if live.tracking && !live.measuringRest && !live.restIsCalm {
                        Chip(text: "Dinlenme yüzü için bir saniye gevşeyin", symbol: "face.dashed", tint: Theme.warn)
                    }
                }
                if let playing = speech.playing { Chip(text: playing, symbol: "waveform", tint: Theme.accent) }
                if !studio.manual.order.isEmpty {
                    Chip(text: "Elle \(studio.manual.order.count) blendshape" + (studio.manual.only ? " · yalnız bunlar" : ""),
                         symbol: "hand.point.up.left", tint: Theme.warn)
                }
            }
            .padding(14)
            .padding(.trailing, live.state == .running ? 234 : 160)      // the camera's corner
            MeshPanel(view: $studio.meshView, parts: studio.meshParts, shapes: AvatarScene.blendshapeNames.count)
                .padding(.leading, 14).padding(.top, 50)
            cameraCorner
                .padding(14)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topTrailing)
            if studio.bodyView != .off {
                GameKeysView(keys: keys)
                    .padding(14)
                    .padding(.bottom, speech.playing != nil ? 44 : 0)     // over the sound's bar
                    .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottomLeading)
            }
            if speech.playing != nil, let clip = speech.clips.first(where: { $0.id == speech.playing }) {
                HStack(spacing: 10) {
                    Button { speech.stop() } label: { Image(systemName: "stop.fill") }.buttonStyle(.plain)
                    TimelineView(.periodic(from: .now, by: 0.1)) { _ in
                        HStack(spacing: 10) {
                            ProgressView(value: min(speech.position / max(clip.seconds, 0.01), 1))
                            Text("\(Format.clock(speech.position)) / \(Format.clock(clip.seconds))").font(.caption.monospacedDigit())
                        }
                    }
                }
                .foregroundStyle(.white)
                .padding(.horizontal, 14).padding(.vertical, 9)
                .background(Capsule().fill(.black.opacity(0.5)))
                .padding(18)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottom)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    /// The live face's camera, over the avatar's top right corner: in the side panel its button had to be scrolled to each
    /// time (the user, 16 Dec 2026).
    private var cameraCorner: some View {
        VStack(alignment: .trailing, spacing: 8) {
            switch live.state {
            case .off, .failed:
                CornerButton(text: "Kamerayı aç", symbol: "camera.fill", fill: Theme.accent) { live.start() }
                    .help("Yüzünüzü Mac'in kamerasından izler; avatar ayna gibi sizi taklit eder. Görüntü bu Mac'ten çıkmaz.")
                if case .failed(let why) = live.state {
                    Text(why).font(.caption).foregroundStyle(.white).multilineTextAlignment(.leading)
                        .padding(10).frame(width: 220, alignment: .leading)
                        .background(RoundedRectangle(cornerRadius: 10).fill(.red.opacity(0.75)))
                }
            case .starting:
                CornerButton(text: "Başlıyor… Durdur", symbol: "stop.fill") { live.stop() }
            case .running:
                CameraPreview(session: live.session)
                    .frame(width: 220, height: 124)
                    .clipShape(RoundedRectangle(cornerRadius: 10))
                    .overlay(RoundedRectangle(cornerRadius: 10).strokeBorder(.white.opacity(0.25)))
                HStack(spacing: 8) {
                    CornerButton(text: "Dinlenme yüzü", symbol: "face.smiling") { live.measureRest() }
                        .help("Yüzünüzü gevşek tutun, ağzınız kapalı kameraya bakın: avatar bu hali sıfır sayar. Gülümserken ölçülürse sayılmaz; yüzünüz gevşeyince kendiliğinden ölçülür.")
                        .disabled(live.measuringRest)
                    CornerButton(text: "Kapat", symbol: "stop.fill", fill: .red.opacity(0.8)) { live.stop() }
                        .help(String(format: "Kamerayı kapatır. Şu anda saniyede %.0f ölçüm yapılıyor.", live.rate))
                }
            }
        }
    }

    /// What runs for this screen besides the app, asked for each second by the performance card.
    private func startMeasuring() {
        let live = self.live, export = self.export, maker = self.maker, inputs = studio.inputs
        performance.sources = {
            var out: [(String, pid_t, Bool)] = []
            if let pid = live.helperPID { out.append(("Yüz izleyici (MediaPipe)", pid, false)) }
            if let pid = export.pid { out.append(("Konuşma videosu üretimi", pid, true)) }
            if let pid = maker.job?.pid { out.append(("Videodan avatar yapımı", pid, true)) }
            return out
        }
        performance.frameSource = { inputs.frameStats }
        performance.start()
    }

    private var exportCard: some View {
        Card(title: "Dışa aktar", symbol: "square.and.arrow.up") {
            Button { NSWorkspace.shared.open(item.hairUSDZ) } label: { Label("Saçı 3B aç (USDZ)", systemImage: "cube") }
                .disabled(!FileManager.default.fileExists(atPath: item.hairUSDZ.path))
            HStack {
                Button { export.render(item: item, scene: studio.scene, head: videoHead ? studio.headStyle : nil, light: studio.lightChanged ? studio.light : nil) } label: { Label("Konuşma videosu üret", systemImage: "film") }
                    .disabled(export.running)
                if export.running { ProgressView(value: export.progress).frame(width: 90) }
            }
            Toggle("Videoda baş da oynasın", isOn: $videoHead)
                .disabled(studio.headStyle == nil)
                .help("Açık: avatar konuşurken başını \"Konuşurken baş\" kartındaki tarzla oynatır (avatar_video.py --head-style), kamera ±35° döner. Kapalı: baş sabit, kamera ±55° döner.")
            if let done = export.done {
                Button { NSWorkspace.shared.open(done) } label: { Label("Videoyu aç", systemImage: "play.rectangle") }
            }
            Button { NSWorkspace.shared.activateFileViewerSelecting([item.folder]) } label: { Label("Klasörü göster", systemImage: "folder") }
            if let hold = item.holdMM {
                Text(String(format: "Saç kenarı, en uç ifadede deriden en çok %.2f mm oynuyor.", hold)).font(.caption).foregroundStyle(.secondary)
            }
            if let problem = export.problem { Text(problem).font(.caption).foregroundStyle(.red) }
        }
    }
}

/// A button over the avatar's picture, readable on any scene.
private struct CornerButton: View {
    let text: String
    let symbol: String
    var fill: Color = .black.opacity(0.5)
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Label(text, systemImage: symbol)
                .font(.callout.weight(.medium)).foregroundStyle(.white).lineLimit(1).fixedSize()
                .padding(.horizontal, 12).padding(.vertical, 7)
                .background(Capsule().fill(fill))
                .contentShape(Capsule())
        }
        .buttonStyle(.plain)
    }
}

/// The talking video (tools/avatar_video.py): expressive speech, the camera swinging from side to side.
final class ExportModel: ObservableObject {
    @Published private(set) var running = false
    @Published private(set) var progress = 0.0
    @Published private(set) var done: URL?
    @Published private(set) var problem: String?
    private var process: ToolProcess?
    /// The video tool's process while it runs (for the performance card).
    var pid: pid_t? { running ? process?.pid : nil }

    /// The head style as tools/avatar_video.py --head-style spells it.
    static func styleArgument(_ style: HeadStyle) -> String {
        switch style {
        case .calm: "calm"
        case .happy: "happy"
        case .excited: "excited"
        case .superExcited: "super"
        }
    }

    /// `light`: the light set by hand in the lighting panel; the video is drawn with the scene's file changed to it.
    func render(item: AvatarItem, scene: String, head: HeadStyle? = .happy, light: SceneLight? = nil) {
        if let problem = Paths.problem { self.problem = problem; return }
        var sceneArgument = scene
        if let light, let url = Bundle.main.url(forResource: scene, withExtension: "scene"),
           let text = try? String(contentsOf: url, encoding: .utf8) {
            let file = FileManager.default.temporaryDirectory.appendingPathComponent("\(scene)_isik.scene")
            do {
                try light.applied(to: text).write(to: file, atomically: true, encoding: .utf8)
                sceneArgument = file.path
            } catch { self.problem = error.localizedDescription; return }
        }
        running = true
        progress = 0
        problem = nil
        let process = ToolProcess(Paths.python, ["-u", Paths.tool("avatar_video.py").path, item.folder.path, item.talkVideo.path, "--scene", sceneArgument]
                                  + (head.map { ["--head-style", Self.styleArgument($0), "--swing", "35"] } ?? []),
                                  line: { [weak self] line in
                                      let words = line.split(separator: " ")
                                      if words.first == "drawn", words.count >= 4, let a = Double(words[1]), let b = Double(words[3]) { self?.progress = a / b }
                                  },
                                  ended: { [weak self] status in
                                      guard let self else { return }
                                      self.running = false
                                      if status == 0 { self.done = item.talkVideo } else { self.problem = "Video üretilemedi (çıkış \(status))." }
                                  })
        self.process = process
        do { try process.start() } catch { running = false; self.problem = error.localizedDescription }
    }
}
