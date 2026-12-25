import SwiftUI
import UniformTypeIdentifiers

/// One avatar and everything there is to set on it: the Mac app's screen, laid out for the phone. The avatar is drawn live
/// on top, with the camera, the mesh and the playing sound over it as on the Mac; underneath are the same cards, the
/// speech first (Sources/Studio, the files both apps are built from), and a strip of their names to jump from one to another.
struct SpeakingScreen: View {
    let avatarFolder: URL
    let onBack: () -> Void
    let onRetake: () -> Void

    @StateObject private var studio: StudioModel
    @StateObject private var speech: SpeechModel
    @StateObject private var face = LiveFace()
    @StateObject private var export = ExportModel()
    /// Kept, not watched: its card alone is drawn anew each second, not the whole screen.
    @State private var performance = PerformanceModel()
    @State private var importing = false
    @State private var videoHead = true
    @State private var problem: String?
    /// The card at the top of the panel.
    @State private var card: StudioCard? = .speech
    /// The panel is folded away and the avatar has the whole screen.
    @State private var wide = CommandLine.arguments.contains("-wide")
    // What is laid over the avatar to show how its face is driven. "-filter points", "-filter values" or
    // "-filter clay" on the command line (or several, with commas) turn them on at the start.
    @State private var overlay: FaceOverlay = {
        let wanted = Self.filterArguments
        return wanted.contains("points") ? .points : (wanted.contains("values") ? .values : .none)
    }()
    @AppStorage("cameraLed") private var cameraLed = false
    /// The feelings are open over the avatar: a sound that begins opens them, and its end closes them.
    @State private var moodsOpen = false
    @State private var clay = SpeakingScreen.filterArguments.contains("clay")
    // "-video" on the command line opens the video sheet ("-videorun": and starts making one), for checking from a computer.
    @State private var exportShown = CommandLine.arguments.contains("-video") || CommandLine.arguments.contains("-videorun")

    init(avatarFolder: URL, onBack: @escaping () -> Void, onRetake: @escaping () -> Void) {
        self.avatarFolder = avatarFolder
        self.onBack = onBack
        self.onRetake = onRetake
        let studio = StudioModel()
        _studio = StateObject(wrappedValue: studio)
        _speech = StateObject(wrappedValue: SpeechModel(inputs: studio.inputs))
    }

    private static func argument(_ name: String) -> String? {
        let arguments = CommandLine.arguments
        guard let i = arguments.firstIndex(of: name), i + 1 < arguments.count else { return nil }
        return arguments[i + 1]
    }
    private static var filterArguments: [String] { argument("-filter")?.split(separator: ",").map(String.init) ?? [] }

    var body: some View {
        GeometryReader { space in
            VStack(spacing: 0) {
                canvas
                if !wide {
                    panel.frame(height: space.size.height * 0.5)
                }
            }
        }
        .background(Color.black.ignoresSafeArea())
        .toolbar(.hidden, for: .navigationBar)
        .statusBarHidden(true)
        .onChange(of: face.running) { studio.inputs.live = face.running ? face : nil }
        .fileImporter(isPresented: $importing, allowedContentTypes: [.wav, .audio]) { result in
            guard case .success(let picked) = result else { return }
            // Copy the picked file into the app's temporary folder: access to it ends with this call.
            let scoped = picked.startAccessingSecurityScopedResource()
            defer { if scoped { picked.stopAccessingSecurityScopedResource() } }
            let local = FileManager.default.temporaryDirectory.appendingPathComponent(picked.lastPathComponent)
            try? FileManager.default.removeItem(at: local)
            do {
                try FileManager.default.copyItem(at: picked, to: local)
                speech.add(file: local)
            } catch { problem = "Ses dosyası alınamadı: \(error.localizedDescription)" }
        }
        .alert("Olmadı", isPresented: Binding(get: { problem != nil }, set: { if !$0 { problem = nil } })) {
            Button("Tamam") {}
        } message: { Text(problem ?? "") }
        .sheet(isPresented: $exportShown, onDismiss: { export.reset() }) {
            if let clip = speech.chosen {
                ExportSheet(model: export, avatarFolder: avatarFolder, scene: studio.scene, clip: clip, look: look)
            }
        }
        .onChange(of: speech.begun) {
            studio.soundBegan()
            withAnimation(.easeInOut(duration: 0.2)) { moodsOpen = true }
        }
        .onChange(of: speech.playing) { if speech.playing == nil && speech.preparing == nil { withAnimation(.easeInOut(duration: 0.2)) { moodsOpen = false } } }
        .onChange(of: studio.feeling.shown) { if speech.playing != nil { studio.markMood(at: speech.position) } }
        .onAppear { appeared() }
        .onDisappear {
            speech.stop()
            face.stop()
            performance.stop()
            UIApplication.shared.isIdleTimerDisabled = false
        }
    }

    private func appeared() {
        UIApplication.shared.isIdleTimerDisabled = true
        let inputs = studio.inputs
        performance.frameSource = { inputs.frameStats }
        performance.start()
        // For checking from a computer: "-card <name>" goes to a card; "-live" opens the camera, "-liverecord <seconds>" records it for that long;
        // "-play <clip>" plays a clip, "-streamrun" the first one as a stream; "-videorun" makes a video.
        if let wanted = Self.argument("-card").flatMap(StudioCard.init(rawValue:)) {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) { card = wanted }
        }
        if CommandLine.arguments.contains("-live") {
            face.start()
            if let seconds = Self.argument("-liverecord").flatMap(Double.init) {
                face.startRecording()
                DispatchQueue.main.asyncAfter(deadline: .now() + seconds) { face.stopRecording() }
            }
        }
        if let name = Self.argument("-play"), let clip = speech.clips.first(where: { $0.id == name }) { speech.play(clip) }
        if CommandLine.arguments.contains("-streamrun"), speech.playing == nil, let clip = speech.clips.first { speech.play(clip) }
        // "-snap 6,9": the whole screen as it is after so many seconds, into tmp/snap_<seconds>.png (some phones give a computer no screenshot);
        // "-orbit <yaw>,<pitch>,<nearer>": the camera led there from the second second on, as with the fingers; "-orbit round": round him, on and on.
        for part in Self.argument("-snap")?.split(separator: ",") ?? [] {
            guard let after = Double(part) else { continue }
            DispatchQueue.main.asyncAfter(deadline: .now() + after) { Self.snap(to: "snap_\(part).png") }
        }
        if let way = Self.argument("-orbit") {
            let to = way.split(separator: ",").compactMap { Double($0) }
            DispatchQueue.main.asyncAfter(deadline: .now() + 2) {
                let orbit = studio.inputs.orbit
                if to.count == 3 { orbit.pinch(by: to[2]); orbit.drag(dx: -to[0] / 220, dy: to[1] / 130); orbit.release(dx: 0, dy: 0) }
                if way == "round" { Timer.scheduledTimer(withTimeInterval: 1 / 60, repeats: true) { _ in orbit.drag(dx: 0.004, dy: 0) } }
            }
        }
        // "-moodat 2:happy,5:sad": the feelings chosen on the strip so many seconds after the screen has opened.
        for part in Self.argument("-moodat")?.split(separator: ",") ?? [] {
            let pair = part.split(separator: ":")
            guard pair.count == 2, let after = Double(pair[0]), let mood = Mood.allCases.first(where: { $0.name.lowercased() == pair[1] }) else { continue }
            DispatchQueue.main.asyncAfter(deadline: .now() + after) { studio.pickQuickly(mood) }
        }
        if CommandLine.arguments.contains("-videorun"), let clip = speech.chosen, export.phase == .idle {
            export.start(avatarFolder: avatarFolder, scene: studio.scene, clip: clip, look: look)
        }
    }

    private static func snap(to name: String) {
        guard let window = UIApplication.shared.connectedScenes.compactMap({ ($0 as? UIWindowScene)?.keyWindow }).first else { return }
        let picture = UIGraphicsImageRenderer(bounds: window.bounds).pngData { _ in window.drawHierarchy(in: window.bounds, afterScreenUpdates: false) }
        try? picture.write(to: FileManager.default.temporaryDirectory.appendingPathComponent(name))
        print("SNAP wrote tmp/\(name), \(Int(PerformanceTest.memoryMB())) MB")
    }

    /// The video is drawn as the cards have it.
    private var look: VideoExport.Look {
        VideoExport.Look(framing: studio.framing,
                         head: videoHead ? studio.headStyle.map { ($0, studio.inputs.headMotionAmount) } : nil,
                         lighting: studio.lightChanged ? studio.light?.values : nil,
                         body: studio.bodyView, pose: studio.inputs.body, motion: studio.bodyMotion, camera: studio.inputs.orbit.shown)
    }

    // MARK: the avatar

    private var canvas: some View {
        ZStack(alignment: .top) {
            if export.isWorking {
                // The video is being drawn off screen: the avatar on screen makes way for it (one
                // drawing engine at a time), its still picture stands in.
                Color.black
                    .overlay { PhotoThumbnail(url: avatarFolder.appendingPathComponent("thumb.png")) }
                    .overlay(Color.black.opacity(0.45))
                    .clipped()                  // the picture fills the space without widening the screen
                    .ignoresSafeArea()
            } else {
                AvatarLiveView(avatarFolder: avatarFolder, scene: studio.scene, framing: studio.framing, figure: studio.bodyView, inputs: studio.inputs,
                               overlay: overlay, clay: clay, onLighting: { own in
                    DispatchQueue.main.async { studio.sceneLoaded(own) }
                }, onMesh: { parts in
                    DispatchQueue.main.async { studio.meshParts = parts }
                }, onLed: { if !cameraLed { withAnimation { cameraLed = true } } })
                .ignoresSafeArea(edges: wide ? .all : .top)
            }
            VStack(spacing: 8) {
                topBar
                chips
                HStack(alignment: .top) {
                    if face.recording { recordingButton }
                    Spacer(minLength: 0)
                    cameraCorner
                }
                .padding(.horizontal, 16)
                Spacer(minLength: 0)
                bottomBar
            }
            .padding(.top, 8)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    private var topBar: some View {
        HStack(spacing: 8) {
            Button(action: onBack) { RoundSymbol("chevron.left") }.accessibilityLabel("Geri")
            Button(action: onRetake) { RoundSymbol("arrow.triangle.2.circlepath.camera") }.accessibilityLabel("Yeni çekim")
            filterButton
            Spacer(minLength: 0)
            if face.running {
                CornerButton(text: "Kapat", symbol: "stop.fill", fill: .red.opacity(0.8)) { face.stop() }
                    .accessibilityLabel("Kamerayı kapat")
            } else {
                CornerButton(text: "Kamerayı aç", symbol: "camera.fill", fill: Theme.accent) { face.start() }
                    .accessibilityHint("Yüzünüzü ön kameradan izler; avatar ayna gibi sizi taklit eder. Görüntü bu telefondan çıkmaz.")
            }
        }
        .padding(.horizontal, 16)
    }

    /// What is going on, as on the Mac: the scene, the live face, the sound, the shapes set by hand.
    private var chips: some View {
        ScrollView(.horizontal, showsIndicators: false) {
            HStack(spacing: 6) {
                Chip(text: studio.sceneLabel + (studio.lightChanged ? " · ışık ayarlı" : ""), symbol: "lightbulb")
                if face.running {
                    Chip(text: face.tracking ? (face.measuringRest ? "Dinlenme yüzü ölçülüyor…" : "Yüz takip ediliyor") : "Yüz aranıyor",
                         symbol: "camera.fill", tint: face.tracking ? Theme.good : Theme.warn)
                }
                if let playing = speech.playing { Chip(text: playing, symbol: "waveform", tint: Theme.accent) }
                if !studio.manual.order.isEmpty {
                    Chip(text: "Elle \(studio.manual.order.count) blendshape" + (studio.manual.only ? " · yalnız bunlar" : ""),
                         symbol: "hand.point.up.left", tint: Theme.warn)
                }
            }
            .padding(.horizontal, 16)
        }
    }

    /// What the tracker sees, small, and the resting face to be measured anew.
    @ViewBuilder private var cameraCorner: some View {
        if face.running {
            VStack(alignment: .trailing, spacing: 8) {
                LivePreview(session: face.session)
                    .frame(width: 78, height: 104)
                    .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
                    .overlay {
                        RoundedRectangle(cornerRadius: 12, style: .continuous)
                            .strokeBorder(face.tracking ? Theme.good : Color.white.opacity(0.5), lineWidth: 2)
                    }
                CornerButton(text: "Dinlenme yüzü", symbol: "face.smiling") { face.measureRest() }
                    .disabled(!face.tracking || face.measuringRest)
                    .accessibilityHint("Yüzünüzü gevşek tutun, ağzınız kapalı telefona bakın: avatar bu hali sıfır sayar.")
            }
        } else if let why = face.problem {
            Text(why).font(.caption).foregroundStyle(.white)
                .padding(10).frame(maxWidth: 220, alignment: .leading)
                .background(RoundedRectangle(cornerRadius: 10).fill(.red.opacity(0.75)))
        }
    }

    /// Recording what the tracker measures: a red light and the seconds; a tap ends it.
    private var recordingButton: some View {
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
                .background { Capsule().fill(Theme.overPicture) }
            }
        }
        .accessibilityLabel("Kaydı bitir")
    }

    private var bottomBar: some View {
        VStack(alignment: .leading, spacing: 8) {
            if !cameraLed && !export.isWorking && speech.playing == nil && !moodsOpen {
                // Once, until it has been tried; not over his chin while he speaks.
                Label("Sürükleyip çevirin · iki parmakla yaklaşın · çift dokunup sıfırlayın", systemImage: "hand.draw")
                    .font(.caption).foregroundStyle(.white).lineLimit(1).minimumScaleFactor(0.75)
                    .padding(.horizontal, 12).padding(.vertical, 8)
                    .background(Capsule().fill(.black.opacity(0.5)))
                    .frame(maxWidth: .infinity)
                    .allowsHitTesting(false)
                    .transition(.opacity)
            }
            HStack(alignment: .bottom, spacing: 8) {
                if speech.playing != nil || moodsOpen { soundAndMoods }
                // With his whole body in the picture the feet stand down here: the mesh, unless it is shown, is in the filters' menu then.
                else if studio.bodyView == .off || studio.meshView != .off {
                    MeshPanel(view: $studio.meshView, parts: studio.meshParts, shapes: AvatarScene.blendshapeNames.count)
                }
                if speech.playing == nil && !moodsOpen { Spacer(minLength: 0) }
                VStack(spacing: 8) {
                    Button { withAnimation(.easeInOut(duration: 0.2)) { moodsOpen.toggle() } } label: {
                        if !moodsOpen, let mood = studio.feeling.shown {
                            MoodFace(mood: mood).frame(width: 28, height: 28).frame(width: 40, height: 40)
                                .background { Circle().fill(Theme.overPicture) }.contentShape(Circle())
                        } else { RoundSymbol(moodsOpen ? "chevron.down" : "theatermasks") }
                    }
                    .accessibilityLabel(moodsOpen ? "Duyguları kapat" : "Duygular")
                    Button { wide.toggle() } label: { RoundSymbol(wide ? "rectangle.bottomhalf.inset.filled" : "arrow.up.left.and.arrow.down.right") }
                        .accessibilityLabel(wide ? "Kartları göster" : "Avatarı tam ekran göster")
                }
            }
        }
        .padding(.horizontal, 16)
        .padding(.bottom, 12)
    }

    /// The feelings and the playing sound in one box.
    private var soundAndMoods: some View {
        VStack(spacing: 2) {
            if moodsOpen { MoodStrip(studio: studio) }
            if speech.playing != nil { playbackBar }
        }
        .padding(.horizontal, 8).padding(.vertical, 5)
        .background(RoundedRectangle(cornerRadius: 22, style: .continuous).fill(.black.opacity(0.55)))
    }

    private var playbackBar: some View {
        let length = speech.streamed ? speech.streamLength : (speech.clips.first { $0.id == speech.playing }?.seconds ?? 0)
        return HStack(spacing: 12) {
            if !speech.streamed {
                Button { speech.togglePause() } label: { Image(systemName: speech.paused ? "play.fill" : "pause.fill").frame(width: 28, height: 32) }
                    .accessibilityLabel(speech.paused ? "Sürdür" : "Duraklat")
            }
            Button { speech.stop() } label: { Image(systemName: "stop.fill").frame(width: 28, height: 32) }
                .accessibilityLabel("Durdur")
            TimelineView(.periodic(from: .now, by: 0.1)) { _ in         // (this line alone moves with the sound)
                HStack(spacing: 12) {
                    MoodLine(marks: studio.moodMarks, position: speech.position, length: length)
                    Text("\(Format.clock(speech.position)) / \(Format.clock(length))").font(.caption.monospacedDigit())
                }
            }
        }
        .buttonStyle(.plain)
        .foregroundStyle(.white)
        .padding(.horizontal, 6)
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
                if studio.bodyView != .off {
                    Picker(selection: $studio.meshView) {
                        ForEach(MeshView.allCases, id: \.self) { Text($0.label).tag($0) }
                    } label: { Label("Ağ görünümü", systemImage: "circle.grid.cross") }
                    .pickerStyle(.menu)
                }
            }
            if face.running {
                Section("Canlı yüz") {
                    Button {
                        if face.recording { face.stopRecording() } else { face.startRecording() }
                    } label: {
                        Label(face.recording ? "Kaydı bitir" : "Hareketi kaydet", systemImage: face.recording ? "stop.circle" : "record.circle")
                    }
                }
            }
        } label: {
            RoundSymbol("square.3.layers.3d", filled: active)
        }
        .accessibilityLabel("Filtreler")
    }

    // MARK: the cards

    private var panel: some View {
        VStack(spacing: 0) {
            CardStrip(card: $card)
            Divider()
            ScrollView {
                VStack(spacing: 12) {
                    SpeechCard(speech: speech) { importing = true }.id(StudioCard.speech)
                    MoodCard(studio: studio).id(StudioCard.mood)
                    HeadMotionCard(inputs: studio.inputs, style: $studio.headStyle).id(StudioCard.headMotion)
                    SceneCard(studio: studio).id(StudioCard.scene)
                    BodyCard(studio: studio).id(StudioCard.body)
                    PerformanceCard(performance: performance, speech: speech, liveRate: face.running ? face.rate : nil).id(StudioCard.performance)
                    LightCard(studio: studio).id(StudioCard.light)
                    HeadCard(studio: studio).id(StudioCard.head)
                    WeightsCard(inputs: studio.inputs, manual: $studio.manual).id(StudioCard.weights)
                    exportCard.id(StudioCard.export)
                }
                .scrollTargetLayout()
                .padding(.horizontal, 14)
            }
            .contentMargins(.vertical, 12, for: .scrollContent)      // (margins, not padding: a card jumped to stops below the strip)
            .scrollPosition(id: $card, anchor: .top)
        }
        .background(Color(.systemBackground).ignoresSafeArea(edges: .bottom))
    }

    private var exportCard: some View {
        Card(title: "Dışa aktar", symbol: "square.and.arrow.up") {
            HStack {
                Button {
                    speech.stop()
                    exportShown = true
                } label: { Label("Konuşma videosu üret", systemImage: "film") }
                    .disabled(speech.chosen == nil || export.isWorking)
                Spacer()
            }
            .cardButtons()
            if let clip = speech.chosen {
                Text("Ses: \(clip.id) (Konuşma kartında son çalınan)").font(.caption).foregroundStyle(.secondary)
            }
            Toggle(isOn: $videoHead) {
                TipLabel("Videoda baş da oynasın", tip: "Açık: avatar konuşurken başını \"Konuşurken baş\" kartındaki tarzla oynatır. Kapalı: baş sabit, yalnız kamera salınır.")
            }
            .disabled(studio.headStyle == nil)
            HStack {
                if let done = export.last {
                    ShareLink(item: done, preview: SharePreview("Avatar videosu")) { Label("Son videoyu paylaş", systemImage: "play.rectangle") }
                }
                Button {
                    // The Files app, at the avatar's folder.
                    if let url = URL(string: "shareddocuments://" + avatarFolder.deletingLastPathComponent().path) { UIApplication.shared.open(url) }
                } label: { Label("Klasörü göster", systemImage: "folder") }
                Spacer(minLength: 0)
            }
            .cardButtons()
        }
    }
}

/// The cards: the speech first, what one comes here for; then the Mac app's order.
enum StudioCard: String, CaseIterable, Identifiable {
    case speech, mood, headMotion, scene, body, performance, light, head, weights, export
    var id: String { rawValue }
    var label: String {
        switch self {
        case .mood: "Duygu"
        case .headMotion: "Konuşurken baş"
        case .scene: "Sahne"
        case .body: "Beden"
        case .performance: "Performans"
        case .light: "Işık"
        case .head: "Baş ve boyun"
        case .speech: "Konuşma"
        case .weights: "Blendshape'ler"
        case .export: "Dışa aktar"
        }
    }
    var symbol: String {
        switch self {
        case .mood: "theatermasks"
        case .headMotion: "figure.wave"
        case .scene: "lightbulb"
        case .body: "figure.stand"
        case .performance: "gauge.with.dots.needle.33percent"
        case .light: "sun.max"
        case .head: "person.crop.circle"
        case .speech: "waveform"
        case .weights: "slider.horizontal.3"
        case .export: "square.and.arrow.up"
        }
    }
}

/// The cards' names in a row, the one on top marked; a touch goes to a card.
private struct CardStrip: View {
    @Binding var card: StudioCard?

    var body: some View {
        ScrollViewReader { reader in
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 6) {
                    ForEach(StudioCard.allCases) { item in
                        let chosen = card == item
                        Button { withAnimation(.easeInOut(duration: 0.25)) { card = item } } label: {
                            Label(item.label, systemImage: item.symbol)
                                .font(.footnote.weight(chosen ? .semibold : .medium)).lineLimit(1).fixedSize()
                                .foregroundStyle(chosen ? Color(.systemBackground) : .primary)
                                .padding(.horizontal, 12).frame(height: 34)
                                .background(Capsule().fill(Color.primary.opacity(chosen ? 1 : 0.07)))
                                .contentShape(Capsule())
                        }
                        .buttonStyle(.plain)
                        .accessibilityAddTraits(chosen ? .isSelected : [])
                        .id(item)
                    }
                }
                .padding(.horizontal, 14).padding(.vertical, 8)
            }
            .onChange(of: card) { withAnimation(.easeInOut(duration: 0.2)) { reader.scrollTo(card, anchor: .center) } }
            .onAppear { reader.scrollTo(card, anchor: .center) }
        }
    }
}

/// A round button's picture over the avatar.
struct RoundSymbol: View {
    let name: String
    let filled: Bool

    init(_ name: String, filled: Bool = false) {
        self.name = name
        self.filled = filled
    }

    var body: some View {
        Image(systemName: name)
            .font(.subheadline.weight(.semibold))
            .foregroundStyle(filled ? Color.black : Color.white)
            .frame(width: 40, height: 40)
            .background {
                if filled { Circle().fill(Color.white) } else { Circle().fill(Theme.overPicture) }
            }
            .contentShape(Circle())
    }
}

/// A button over the avatar's picture, readable on any scene (the Mac app's camera corner).
private struct CornerButton: View {
    let text: String
    let symbol: String
    var fill: Color = .black.opacity(0.5)
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Label(text, systemImage: symbol)
                .font(.footnote.weight(.semibold)).foregroundStyle(.white).lineLimit(1).fixedSize()
                .padding(.horizontal, 13).frame(height: 36)
                .background(Capsule().fill(fill))
                .contentShape(Capsule())
        }
        .buttonStyle(.plain)
    }
}
