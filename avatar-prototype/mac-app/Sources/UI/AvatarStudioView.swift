import AVFoundation
import SwiftUI
import UniformTypeIdentifiers

/// One avatar: drawn live in the middle, its controls on the right.
struct AvatarStudioView: View {
    let item: AvatarItem
    @ObservedObject var library: AvatarLibrary
    private let inputs: FaceInputs
    @StateObject private var speech: SpeechModel
    @StateObject private var live = LiveCamera()
    @StateObject private var export = ExportModel()
    @State private var scene = "ofis"
    @State private var framing = 1.25
    @State private var sway = true
    @State private var turn = 0.0
    @State private var headYaw = 0.0
    @State private var headPitch = 0.0
    @State private var headRoll = 0.0
    @State private var followHead = true
    @State private var headMotion = true
    @State private var headMotionAmount = 1.0
    @State private var videoHead = true
    @State private var problem: String?
    @State private var choosingSound = false
    /// The light in the lighting panel, the scene file's own light (as the renderer read it) and that light's numbers.
    @State private var light: SceneLight?
    @State private var sceneLight: SceneLight?
    @State private var sceneLightValues: [Float] = []
    @State private var copied = false

    init(item: AvatarItem, library: AvatarLibrary) {
        self.item = item
        self.library = library
        let inputs = FaceInputs()
        self.inputs = inputs
        _speech = StateObject(wrappedValue: SpeechModel(inputs: inputs))
    }

    var body: some View {
        HStack(spacing: 0) {
            canvas
            Divider()
            ScrollView {
                VStack(spacing: 12) {
                    sceneCard
                    lightCard
                    headCard
                    speechCard
                    liveCard
                    WeightsCard(inputs: inputs)
                    exportCard
                }
                .padding(14)
            }
            .frame(width: 340)
            .background(.background)
        }
        .navigationTitle(item.name)
        .navigationSubtitle(item.created.map { Format.day.string(from: $0) } ?? "")
        .onDisappear {
            speech.stop()
            live.stop()
        }
        .fileImporter(isPresented: $choosingSound, allowedContentTypes: [.wav, .audio]) { result in
            if case .success(let url) = result { speech.add(file: url) }
        }
    }

    // MARK: the avatar

    private var canvas: some View {
        ZStack(alignment: .topLeading) {
            Theme.canvas
            AvatarCanvas(avatarFolder: item.avatarFolder, scene: scene, framing: framing, inputs: inputs, onProblem: { message in
                DispatchQueue.main.async { problem = message }
            }, onLighting: { own in
                DispatchQueue.main.async { sceneLoaded(own) }
            })
            if let problem {
                VStack(spacing: 8) {
                    Image(systemName: "exclamationmark.triangle").font(.largeTitle)
                    Text("Avatar çizilemedi").font(.headline)
                    Text(problem).font(.callout).multilineTextAlignment(.center).foregroundStyle(.secondary)
                }
                .padding(30).frame(maxWidth: .infinity, maxHeight: .infinity)
            }
            HStack(spacing: 8) {
                Chip(text: (AvatarScene.scenes.first { $0.key == scene }?.label ?? scene) + (lightChanged ? " · ışık ayarlı" : ""), symbol: "lightbulb")
                if live.state == .running {
                    Chip(text: live.tracking ? (live.measuringRest ? "Dinlenme yüzü ölçülüyor…" : "Yüz takip ediliyor") : "Yüz aranıyor",
                         symbol: "camera.fill", tint: live.tracking ? Theme.good : Theme.warn)
                }
                if let playing = speech.playing { Chip(text: playing, symbol: "waveform", tint: Theme.accent) }
            }
            .padding(14)
            if live.state == .running {
                CameraPreview(session: live.session)
                    .frame(width: 220, height: 124)
                    .clipShape(RoundedRectangle(cornerRadius: 10))
                    .overlay(RoundedRectangle(cornerRadius: 10).strokeBorder(.white.opacity(0.25)))
                    .padding(14)
                    .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topTrailing)
            }
            if speech.playing != nil, let clip = speech.clips.first(where: { $0.id == speech.playing }) {
                HStack(spacing: 10) {
                    Button { speech.stop() } label: { Image(systemName: "stop.fill") }.buttonStyle(.plain)
                    ProgressView(value: min(speech.position / max(clip.seconds, 0.01), 1))
                    Text("\(Format.clock(speech.position)) / \(Format.clock(clip.seconds))").font(.caption.monospacedDigit())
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

    // MARK: the panels

    private var sceneCard: some View {
        Card(title: "Sahne", symbol: "lightbulb") {
            Picker("Işık", selection: $scene) {
                ForEach(AvatarScene.scenes, id: \.key) { Text($0.label).tag($0.key) }
            }
            .pickerStyle(.segmented).labelsHidden()
            LabeledContent("Uzaklık") {
                Slider(value: $framing, in: 0.8...1.8) { Text("Uzaklık") }.labelsHidden()
            }
            LabeledContent("Döndür") {
                Slider(value: $turn, in: -90...90) { Text("Döndür") }.labelsHidden()
                    .onChange(of: turn) { inputs.manualYaw = Float(turn) }
            }
            Toggle("Kamera yavaşça salınsın", isOn: $sway).onChange(of: sway) { inputs.sway = sway }
        }
    }

    // MARK: the light

    /// The scene's light was read as the avatar was loaded: the panel shows the light kept for this scene, or the
    /// scene's own.
    private func sceneLoaded(_ own: [Float]) {
        sceneLightValues = own
        sceneLight = SceneLight(values: own)
        if let kept = SceneLight.saved(scene: scene) {
            light = kept
            inputs.lighting = kept.values
        } else {
            light = sceneLight
            inputs.lighting = nil
        }
        inputs.lightingStamp += 1
    }

    private var lightChanged: Bool { light != nil && light != sceneLight }

    /// A slider's binding to one of the light's numbers: a change is drawn at once and kept for this scene.
    private func lightValue<T>(_ path: WritableKeyPath<SceneLight, T>) -> Binding<T> {
        Binding(get: { (light ?? SceneLight())[keyPath: path] },
                set: { value in
                    var changed = light ?? SceneLight()
                    changed[keyPath: path] = value
                    light = changed
                    SceneLight.save(changed, scene: scene)
                    inputs.lighting = changed.values
                    inputs.lightingStamp += 1
                    copied = false
                })
    }

    private var lightCard: some View {
        Card(title: "Işık", symbol: "sun.max") {
            if light != nil {
                lightSlider("Yön", value: lightValue(\.azimuth), range: -180...180, shown: Self.side(light?.azimuth ?? 0),
                            tip: "Ana ışığın başın çevresindeki yeri: 0 önden, eksi resmin solundan, artı sağından; ±180 arkadan.")
                lightSlider("Yükseklik", value: lightValue(\.elevation), range: -30...90, shown: "\(Int((light?.elevation ?? 0).rounded()))°",
                            tip: "Ana ışık ne kadar yukarıdan geliyor: 0 yüz hizasından, 90 tam tepeden, eksi aşağıdan.")
                lightSlider("Şiddet", value: lightValue(\.lux), range: 0...150000, shown: Self.thousands(light?.lux ?? 0) + " lx",
                            tip: "Ana ışığın gücü (lüks).")
                lightSlider("Renk", value: lightValue(\.kelvin), range: 2000...9000, shown: "\(Int((light?.kelvin ?? 0) / 50) * 50) K",
                            tip: "Ana ışığın renk sıcaklığı: düşük sıcak (akkor lamba), yüksek soğuk (gölgede gün ışığı).")
                    .tint(Self.tint(kelvin: light?.kelvin ?? 6500))
                lightSlider("Oda ışığı", value: lightValue(\.room), range: 0...80000, shown: Self.thousands(light?.room ?? 0) + " lx",
                            tip: "Odanın (HDRI) her yönden gelen ışığı; gölgedeki yerleri bu aydınlatır. Arka plan da bununla açılır, kararır.")
                Toggle("Gölge", isOn: lightValue(\.shadows))
                    .help("Ana ışık gölge düşürsün: burun yanağa, çene boyna, saç alna.")
                lightSlider("Gölge kenarı", value: lightValue(\.softness), range: 0.2...4, shown: String(format: "%.1f", light?.softness ?? 1),
                            tip: "Gölgenin kenarı: küçük keskin (küçük, uzak ışık), büyük yumuşak (büyük, yakın ışık).")
                    .disabled(light?.shadows != true)
                HStack {
                    Button("Sahnenin ışığı") {
                        light = sceneLight
                        SceneLight.save(nil, scene: scene)
                        inputs.lighting = sceneLightValues
                        inputs.lightingStamp += 1
                    }
                    .disabled(!lightChanged)
                    .help("Bu sahnenin dosyadaki ışığına dön.")
                    Spacer()
                    Button { copyLight() } label: { Label(copied ? "Kopyalandı" : "Değerleri kopyala", systemImage: copied ? "checkmark" : "doc.on.doc") }
                        .help("Işığı sahne dosyası satırları olarak panoya kopyalar; sahnenin kendisi bu ışıkla güncellenebilir.")
                }
                Text("Ayarlar bu sahne için saklanır; konuşma videosu da bu ışıkla çizilir.")
                    .font(.caption).foregroundStyle(.secondary)
            } else {
                Text("Avatar yüklenince sahnenin ışığı burada ayarlanır.").font(.caption).foregroundStyle(.secondary)
            }
        }
    }

    private func lightSlider(_ label: String, value: Binding<Double>, range: ClosedRange<Double>, shown: String, tip: String) -> some View {
        LabeledContent {
            HStack(spacing: 8) {
                Slider(value: value, in: range) { Text(label) }.labelsHidden()
                Text(shown).monospacedDigit().foregroundStyle(.secondary).frame(width: 62, alignment: .trailing)
            }
        } label: { Text(label) }
        .help(tip)
    }

    private func copyLight() {
        guard let light else { return }
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString("# \(scene)\n" + light.sceneLines, forType: .string)
        copied = true
    }

    /// Where the light stands, in words: "önden", "56° solda", "140° sağda (arkadan)".
    private static func side(_ azimuth: Double) -> String {
        let a = Int(azimuth.rounded())
        if abs(a) <= 2 { return "önden" }
        if abs(a) >= 178 { return "arkadan" }
        return "\(abs(a))° " + (a < 0 ? "sol" : "sağ")
    }

    private static func thousands(_ value: Double) -> String {
        value >= 1000 ? String(format: "%.0f bin", value / 1000) : String(format: "%.0f", value)
    }

    private static func tint(kelvin: Double) -> Color {
        let c = SceneLight.rgb(kelvin: kelvin)
        return Color(red: c.0, green: c.1, blue: c.2)
    }

    private var headCard: some View {
        Card(title: "Baş ve boyun", symbol: "person.crop.circle") {
            headSlider("Sağa – sola", value: $headYaw, range: -80...80, tip: "Yüz avatarın soluna (resmin sağına) döner")
            headSlider("Aşağı – yukarı", value: $headPitch, range: -45...45, tip: "Artı: aşağı bakar")
            headSlider("Yana yatır", value: $headRoll, range: -40...40, tip: "Artı: sağ omzuna doğru")
            Toggle("Konuşurken başını oynatsın", isOn: $headMotion)
                .onChange(of: headMotion) { inputs.headMotion = headMotion }
                .help("Videodaki gibi: konuşurken baş kendiliğinden sağa-sola döner, eğilir, yana yatar; susunca daha az. Kaydırıcılar bunun üstüne eklenir.")
            LabeledContent("Hareket") {
                HStack(spacing: 8) {
                    Slider(value: $headMotionAmount, in: 0.2...1.5) { Text("Hareket") }.labelsHidden()
                        .onChange(of: headMotionAmount) { inputs.headMotionAmount = Float(headMotionAmount) }
                    Text("\(Int((headMotionAmount * 100).rounded()))%").monospacedDigit().foregroundStyle(.secondary).frame(width: 38, alignment: .trailing)
                }
            }
            .disabled(!headMotion)
            HStack {
                Toggle("Kamerada başımı izlesin", isOn: $followHead)
                    .onChange(of: followHead) { inputs.followHead = followHead }
                    .help("Açık: başınızı çevirince avatar da boynuyla başını çevirir. Kapalı: telefonlardaki gibi kamera avatarın etrafında döner.")
                Spacer()
                Button("Sıfırla") { headYaw = 0; headPitch = 0; headRoll = 0 }
                    .disabled(headYaw == 0 && headPitch == 0 && headRoll == 0)
            }
        }
    }

    private func headSlider(_ label: String, value: Binding<Double>, range: ClosedRange<Double>, tip: String) -> some View {
        LabeledContent {
            HStack(spacing: 8) {
                Slider(value: value, in: range) { Text(label) }.labelsHidden()
                    .onChange(of: value.wrappedValue) {
                        inputs.manualHead = [Float(headYaw), Float(headPitch), Float(headRoll)]
                    }
                Text("\(Int(value.wrappedValue.rounded()))°").monospacedDigit().foregroundStyle(.secondary).frame(width: 38, alignment: .trailing)
            }
        } label: { Text(label) }
        .help(tip)
    }

    private var speechCard: some View {
        Card(title: "Konuşma", symbol: "waveform") {
            Picker("Model", selection: $speech.engine) {
                ForEach(SpeechModel.Engine.allCases) { Text($0.rawValue).tag($0) }
            }
            .pickerStyle(.segmented).labelsHidden()
            Text(speech.engine.note).font(.caption).foregroundStyle(.secondary)
            VStack(spacing: 2) {
                ForEach(speech.clips) { clip in
                    ClipRow(clip: clip, playing: speech.playing == clip.id, preparing: speech.preparing == clip.id) {
                        speech.playing == clip.id ? speech.stop() : speech.play(clip)
                    }
                }
            }
            HStack {
                Button { choosingSound = true } label: { Label("Ses dosyası aç…", systemImage: "folder") }
                Spacer()
                if let timing = speech.lastTiming { Text(timing).font(.caption2).foregroundStyle(.secondary) }
            }
            if let problem = speech.problem { Text(problem).font(.caption).foregroundStyle(.red) }
        }
    }

    private var liveCard: some View {
        Card(title: "Canlı (Mac kamerası)", symbol: "camera") {
            Text("Yüzünüzü MediaPipe ile izler; avatar ayna gibi sizi taklit eder. Görüntü bu Mac'ten çıkmaz.")
                .font(.caption).foregroundStyle(.secondary)
            HStack {
                if live.state == .running || live.state == .starting {
                    Button(role: .destructive) { live.stop() } label: { Label("Kamerayı kapat", systemImage: "stop.circle") }
                    Button { live.measureRest() } label: { Label("Dinlenme yüzü", systemImage: "face.smiling") }
                        .help("Yüzünüzü gevşek tutun ve kameraya bakın: avatar bu hali sıfır sayar.")
                        .disabled(live.measuringRest)
                } else {
                    Button { live.start() } label: { Label("Kamerayı aç", systemImage: "camera.fill") }.buttonStyle(.borderedProminent)
                }
            }
            switch live.state {
            case .starting: HStack { ProgressView().controlSize(.small); Text("Başlıyor…").font(.caption) }
            case .running:
                Text(String(format: "%@ · %.0f ölçüm/sn", live.tracking ? "Yüz bulundu" : "Yüz yok", live.rate))
                    .font(.caption.monospacedDigit()).foregroundStyle(live.tracking ? Theme.good : Theme.warn)
            case .failed(let why): Text(why).font(.caption).foregroundStyle(.red)
            case .off: EmptyView()
            }
        }
        .onChange(of: live.state) { inputs.live = live.state == .running ? live : nil }
    }

    private var exportCard: some View {
        Card(title: "Dışa aktar", symbol: "square.and.arrow.up") {
            Button { NSWorkspace.shared.open(item.hairUSDZ) } label: { Label("Saçı 3B aç (USDZ)", systemImage: "cube") }
                .disabled(!FileManager.default.fileExists(atPath: item.hairUSDZ.path))
            HStack {
                Button { export.render(item: item, scene: scene, head: videoHead, light: lightChanged ? light : nil) } label: { Label("Konuşma videosu üret", systemImage: "film") }
                    .disabled(export.running)
                if export.running { ProgressView(value: export.progress).frame(width: 90) }
            }
            Toggle("Videoda baş da oynasın", isOn: $videoHead)
                .help("Açık: avatar konuşurken başını boynunun üstünde çevirir (avatar_video.py --head), kamera ±35° döner. Kapalı: baş sabit, kamera ±55° döner.")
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

struct ClipRow: View {
    let clip: SpeechModel.Clip
    let playing: Bool
    let preparing: Bool
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 8) {
                Group {
                    if preparing { ProgressView().controlSize(.small) } else {
                        Image(systemName: playing ? "stop.circle.fill" : "play.circle.fill")
                            .foregroundStyle(playing ? Theme.warn : Theme.accent)
                    }
                }
                .frame(width: 18)
                Text(clip.id).lineLimit(1)
                Spacer()
                Text(Format.clock(clip.seconds)).font(.caption.monospacedDigit()).foregroundStyle(.secondary)
            }
            .padding(.vertical, 5).padding(.horizontal, 8)
            .background(RoundedRectangle(cornerRadius: 7).fill(playing ? Theme.accent.opacity(0.15) : .clear))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }
}

/// The weights the avatar is drawn with, the strongest first, a few times a second.
struct WeightsCard: View {
    let inputs: FaceInputs

    var body: some View {
        Card(title: "Blendshape'ler", symbol: "slider.horizontal.3") {
            TimelineView(.periodic(from: .now, by: 0.1)) { _ in
                let names = AvatarScene.blendshapeNames
                let w = inputs.lastWeights
                let top = w.indices.filter { $0 < names.count }.sorted { w[$0] > w[$1] }.prefix(9)
                VStack(spacing: 5) {
                    ForEach(Array(top), id: \.self) { k in
                        HStack(spacing: 8) {
                            Text(names[k]).font(.caption.monospaced()).frame(width: 140, alignment: .leading).lineLimit(1)
                            GeometryReader { g in
                                ZStack(alignment: .leading) {
                                    Capsule().fill(.quaternary)
                                    Capsule().fill(Theme.accent).frame(width: g.size.width * CGFloat(min(max(w[k], 0), 1)))
                                }
                            }
                            .frame(height: 6)
                            Text(String(format: "%.2f", w[k])).font(.caption2.monospacedDigit()).frame(width: 32, alignment: .trailing)
                        }
                    }
                    if top.isEmpty { Text("—").foregroundStyle(.secondary) }
                }
            }
        }
    }
}

/// The talking video (tools/avatar_video.py): expressive speech, the camera swinging from side to side.
final class ExportModel: ObservableObject {
    @Published private(set) var running = false
    @Published private(set) var progress = 0.0
    @Published private(set) var done: URL?
    @Published private(set) var problem: String?
    private var process: ToolProcess?

    /// `light`: the light set by hand in the lighting panel; the video is drawn with the scene's file changed to it.
    func render(item: AvatarItem, scene: String, head: Bool = true, light: SceneLight? = nil) {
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
                                  + (head ? ["--head", "--swing", "35"] : []),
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
