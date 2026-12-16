import AVFoundation
import SwiftUI
import UniformTypeIdentifiers

/// One avatar: drawn live in the middle, its controls on the right.
struct AvatarStudioView: View {
    let item: AvatarItem
    @ObservedObject var library: AvatarLibrary
    @ObservedObject var maker: Maker
    private let inputs: FaceInputs
    @StateObject private var speech: SpeechModel
    @StateObject private var live = LiveCamera()
    @StateObject private var export = ExportModel()
    @StateObject private var performance = PerformanceModel()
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
    /// The shapes given a weight by hand in the blendshape card.
    @State private var manual = ManualShapes()
    @State private var meshView = MeshView.off
    @State private var meshParts: [MeshPart] = []

    static let panelWidth: CGFloat = 360

    init(item: AvatarItem, library: AvatarLibrary, maker: Maker) {
        self.item = item
        self.library = library
        self.maker = maker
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
                    MoodCard(inputs: inputs)
                    sceneCard
                    performanceCard
                    lightCard
                    headCard
                    speechCard
                    WeightsCard(inputs: inputs, manual: $manual)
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
        .onAppear { startMeasuring() }
        .onChange(of: live.state) { inputs.live = live.state == .running ? live : nil }
        .onChange(of: meshView) { inputs.meshView = meshView }
        .onChange(of: manual) {
            inputs.manual = manual.weights
            inputs.manualOnly = manual.only
        }
        .navigationTitle(item.name)
        .navigationSubtitle(item.created.map { Format.day.string(from: $0) } ?? "")
        .onDisappear {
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
            AvatarCanvas(avatarFolder: item.avatarFolder, scene: scene, framing: framing, inputs: inputs, onProblem: { message in
                DispatchQueue.main.async { problem = message }
            }, onLighting: { own in
                DispatchQueue.main.async { sceneLoaded(own) }
            }, onMesh: { parts in
                DispatchQueue.main.async { meshParts = parts }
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
                    if live.tracking && !live.measuringRest && !live.restIsCalm {
                        Chip(text: "Dinlenme yüzü için bir saniye gevşeyin", symbol: "face.dashed", tint: Theme.warn)
                    }
                }
                if let playing = speech.playing { Chip(text: playing, symbol: "waveform", tint: Theme.accent) }
                if !manual.order.isEmpty {
                    Chip(text: "Elle \(manual.order.count) blendshape" + (manual.only ? " · yalnız bunlar" : ""),
                         symbol: "hand.point.up.left", tint: Theme.warn)
                }
            }
            .padding(14)
            .padding(.trailing, live.state == .running ? 234 : 160)      // the camera's corner
            MeshPanel(view: $meshView, parts: meshParts, shapes: AvatarScene.blendshapeNames.count)
                .padding(.leading, 14).padding(.top, 50)
            cameraCorner
                .padding(14)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topTrailing)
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

    // MARK: the panels

    private var sceneCard: some View {
        Card(title: "Sahne", symbol: "lightbulb") {
            Picker("Işık", selection: $scene) {
                ForEach(AvatarScene.scenes, id: \.key) { Text($0.label).tag($0.key) }
            }
            .pickerStyle(.segmented).labelsHidden()
            SliderRow(label: "Uzaklık", value: $framing, range: 0.8...1.8, shown: String(format: "%.2f×", framing),
                      tip: "Kameranın başa uzaklığı; 1 telefonun yakın görünüşü.")
            SliderRow(label: "Döndür", value: $turn, range: -90...90, shown: "\(Int(turn.rounded()))°",
                      tip: "Kamerayı başın çevresinde döndürür.")
                .onChange(of: turn) { inputs.manualYaw = Float(turn) }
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
                    .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            } else {
                Text("Avatar yüklenince sahnenin ışığı burada ayarlanır.").font(.caption).foregroundStyle(.secondary)
            }
        }
    }

    private func lightSlider(_ label: String, value: Binding<Double>, range: ClosedRange<Double>, shown: String, tip: String) -> some View {
        SliderRow(label: label, value: value, range: range, shown: shown, tip: tip)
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
            HStack {
                Spacer()
                Button("Açıları sıfırla") { headYaw = 0; headPitch = 0; headRoll = 0 }
                    .controlSize(.small)
                    .disabled(headYaw == 0 && headPitch == 0 && headRoll == 0)
            }
            Toggle("Konuşurken başını oynatsın", isOn: $headMotion)
                .onChange(of: headMotion) { inputs.headMotion = headMotion }
                .help("Videodaki gibi: konuşurken baş kendiliğinden sağa-sola döner, eğilir, yana yatar; susunca daha az. Kaydırıcılar bunun üstüne eklenir.")
            SliderRow(label: "Hareket", value: $headMotionAmount, range: 0.2...1.5, shown: "\(Int((headMotionAmount * 100).rounded()))%",
                      tip: "Konuşurken başın kendi hareketinin ne kadarı oynasın.")
                .onChange(of: headMotionAmount) { inputs.headMotionAmount = Float(headMotionAmount) }
                .disabled(!headMotion)
            Toggle("Kamerada başımı izlesin", isOn: $followHead)
                .onChange(of: followHead) { inputs.followHead = followHead }
                .help("Açık: başınızı çevirince avatar da boynuyla başını çevirir. Kapalı: telefonlardaki gibi kamera avatarın etrafında döner.")
        }
    }

    private func headSlider(_ label: String, value: Binding<Double>, range: ClosedRange<Double>, tip: String) -> some View {
        SliderRow(label: label, value: value, range: range, shown: "\(Int(value.wrappedValue.rounded()))°", tip: tip)
            .onChange(of: value.wrappedValue) {
                inputs.manualHead = [Float(headYaw), Float(headPitch), Float(headRoll)]
            }
    }

    // MARK: performance

    /// What runs for this screen besides the app, asked for each second by the performance card.
    private func startMeasuring() {
        let live = self.live, export = self.export, maker = self.maker, inputs = self.inputs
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

    private var performanceCard: some View {
        Card(title: "Performans", symbol: "gauge.with.dots.needle.33percent") {
            VStack(alignment: .leading, spacing: 6) {
                Text("UYGULAMA VE ÇİZİCİ").font(.caption2.weight(.semibold)).foregroundStyle(.secondary)
                MetricRow(label: "Bellek", value: PerformanceModel.megabytes(performance.app.memory))
                Sparkline(values: performance.appHistory)
                MetricRow(label: "İşlemci", value: String(format: "%.0f%%", performance.app.cpu), detail: "bir çekirdeğin")
            }
            Divider()
            VStack(alignment: .leading, spacing: 6) {
                Text("ÇİZİM").font(.caption2.weight(.semibold)).foregroundStyle(.secondary)
                MetricRow(label: "Kare hızı", value: String(format: "%.0f kare/sn", performance.frames.fps),
                          tint: performance.frames.fps >= 30 || performance.frames.fps == 0 ? .primary : Theme.warn)
                Sparkline(values: performance.fpsHistory, tint: Theme.good)
                MetricRow(label: "Kare başına işlemci", value: String(format: "%.1f ms", performance.frames.stepMS))
                MetricRow(label: "İstekten GPU'nun bitirmesine", value: performance.frames.gpuMS > 0 ? String(format: "%.1f ms", performance.frames.gpuMS) : "—")
            }
            if live.state == .running || !performance.others.isEmpty {
                Divider()
                VStack(alignment: .leading, spacing: 6) {
                    Text("YANINDA ÇALIŞANLAR").font(.caption2.weight(.semibold)).foregroundStyle(.secondary)
                    ForEach(performance.others) { row in
                        MetricRow(label: row.id, value: PerformanceModel.megabytes(row.usage.memory),
                                  detail: String(format: "%.0f%%", row.usage.cpu) + (row.usage.processes > 1 ? " · \(row.usage.processes) süreç" : ""))
                    }
                    if live.state == .running {
                        MetricRow(label: "Yüz ölçümü", value: String(format: "%.0f /sn", live.rate))
                    }
                }
            }
            if let timing = speech.lastTiming {
                Divider()
                VStack(alignment: .leading, spacing: 6) {
                    Text("SON KONUŞMA KLİBİ (\(speech.engine.rawValue.uppercased(with: Locale(identifier: "tr_TR"))))")
                        .font(.caption2.weight(.semibold)).foregroundStyle(.secondary).lineLimit(1)
                    Text(timing).font(.callout.monospacedDigit())
                }
            }
            Text("Sistemin süreç başına okuduğu değerler, Etkinlik Monitörü'ndeki gibi: bellek fiziksel ayak izi (GPU belleği dahil), işlemci bir çekirdeğin yüzdesi. Saniyede bir güncellenir.")
                .font(.caption2).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
        }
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

/// Shapes given a weight by hand, in the order they were added; drawn in place of what the speech, the live face and
/// the blinks give for them (FaceInputs.manual).
struct ManualShapes: Equatable {
    var order: [Int] = []
    var values: [Int: Double] = [:]
    /// Only these shapes are drawn: every other weight is 0, so the shape is seen alone.
    var only = false

    var weights: [Int: Float] { Dictionary(uniqueKeysWithValues: order.map { ($0, Float(values[$0] ?? 0)) }) }
}

/// The 52 ARKit shapes (and the split brow and cheek ones of the template) in groups by part of the face, each with
/// a short word on what it does.
enum ShapeGuide {
    static let groups: [(title: String, prefix: String)] = [
        ("Kaşlar", "brow"), ("Gözler", "eye"), ("Yanaklar", "cheek"), ("Burun", "nose"), ("Çene", "jaw"), ("Ağız", "mouth"),
    ]

    private static let words: [String: String] = [
        "browDown": "Kaş aşağı iner, çatılır.",
        "browInnerUp": "Kaşın iç ucu kalkar (endişe, üzüntü).",
        "browOuterUp": "Kaşın dış ucu kalkar.",
        "cheekPuff": "Yanak şişer.",
        "cheekSquint": "Yanak gözün altına doğru kalkar.",
        "eyeBlink": "Göz kapağı kapanır.",
        "eyeLookDown": "Göz aşağı bakar.",
        "eyeLookIn": "Göz burna doğru bakar.",
        "eyeLookOut": "Göz dışa doğru bakar.",
        "eyeLookUp": "Göz yukarı bakar.",
        "eyeSquint": "Göz kısılır, alt kapak kalkar.",
        "eyeWide": "Göz irileşir, üst kapak kalkar.",
        "jawForward": "Çene öne çıkar.",
        "jawLeft": "Çene sola kayar.",
        "jawRight": "Çene sağa kayar.",
        "jawOpen": "Çene açılır.",
        "mouthClose": "Çene açıkken dudaklar kapanır; jawOpen ile birlikte kullanılır.",
        "mouthDimple": "Ağız köşesi geriye çekilir (gamze).",
        "mouthFrown": "Ağız köşesi aşağı iner.",
        "mouthFunnel": "Dudaklar huni gibi öne açılır (\"o\").",
        "mouthLeft": "Ağzın tamamı sola kayar.",
        "mouthRight": "Ağzın tamamı sağa kayar.",
        "mouthLowerDown": "Alt dudak aşağı iner.",
        "mouthPress": "Dudaklar birbirine bastırılır.",
        "mouthPucker": "Dudaklar büzülür (öpücük).",
        "mouthRollLower": "Alt dudak içe kıvrılır.",
        "mouthRollUpper": "Üst dudak içe kıvrılır.",
        "mouthShrugLower": "Alt dudak yukarı itilir.",
        "mouthShrugUpper": "Üst dudak yukarı itilir.",
        "mouthSmile": "Ağız köşesi yukarı ve yana kalkar (gülümseme).",
        "mouthStretch": "Ağız köşesi yana gerilir.",
        "mouthUpperUp": "Üst dudak kalkar.",
        "noseSneer": "Burun kanadı kalkar, burun kırışır.",
    ]

    static func word(_ name: String) -> String {
        var base = name, side = ""
        if name.hasSuffix("Left") { base = String(name.dropLast(4)); side = " Kişinin kendi solu." }
        if name.hasSuffix("Right") { base = String(name.dropLast(5)); side = " Kişinin kendi sağı." }
        if base == "jaw" || base == "mouth" { base = name; side = "" }       // jawLeft, mouthRight: the side is the move
        return (words[base] ?? "") + side
    }

    /// The shapes of one group, as indices into AvatarScene.blendshapeNames.
    static func shapes(_ prefix: String) -> [Int] {
        AvatarScene.blendshapeNames.indices.filter { AvatarScene.blendshapeNames[$0].hasPrefix(prefix) }
    }
}

/// The weights the avatar is drawn with, the strongest first, a few times a second; below them, shapes to set by hand.
struct WeightsCard: View {
    let inputs: FaceInputs
    @Binding var manual: ManualShapes
    @State private var open = false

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
                                .foregroundStyle(manual.order.contains(k) ? Theme.warn : .primary)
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
            Divider()
            DisclosureGroup(isExpanded: $open) {
                handSet.padding(.top, 8)
            } label: {
                HStack(spacing: 6) {
                    Label("Elle dene", systemImage: "hand.point.up.left").font(.callout.weight(.medium))
                    if !manual.order.isEmpty {
                        Text("\(manual.order.count)").font(.caption2.monospacedDigit().weight(.semibold))
                            .padding(.horizontal, 6).padding(.vertical, 1)
                            .background(Capsule().fill(Theme.warn.opacity(0.25)))
                    }
                }
                .contentShape(Rectangle())
                .onTapGesture { withAnimation(.easeOut(duration: 0.15)) { open.toggle() } }
            }
        }
    }

    private var handSet: some View {
        let names = AvatarScene.blendshapeNames
        return VStack(alignment: .leading, spacing: 10) {
            Text("Bir blendshape seçip değer verin: avatar onu konuşmanın, canlı yüzün ve göz kırpmanın yerine bu değerle çizer.")
                .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            Menu {
                ForEach(ShapeGuide.groups, id: \.prefix) { group in
                    // One submenu a part of the face: the 55 shapes in one list ran off the bottom of the screen.
                    Menu(group.title) {
                        ForEach(ShapeGuide.shapes(group.prefix), id: \.self) { k in
                            Button(names[k]) { add(k) }.disabled(manual.order.contains(k)).help(ShapeGuide.word(names[k]))
                        }
                    }
                }
            } label: {
                Label("Blendshape ekle", systemImage: "plus.circle")
            }
            .menuStyle(.button)
            .fixedSize()
            if manual.order.isEmpty {
                Text("Henüz blendshape eklenmedi.").font(.caption).foregroundStyle(.tertiary)
            } else {
                VStack(spacing: 8) {
                    ForEach(manual.order, id: \.self) { k in row(k, name: names[k]) }
                }
                Toggle("Yalnız bunlar çizilsin", isOn: $manual.only)
                    .help("Açık: öteki bütün ağırlıklar 0; konuşma, canlı yüz ve göz kırpma durur, şekil tek başına görünür. Kapalı: seçilenler, gelen ağırlıkların yerine geçer; geri kalan yüz oynamaya devam eder.")
                HStack {
                    Button("Hepsini 0 yap") { for k in manual.order { manual.values[k] = 0 } }
                    Button("Hepsini 1 yap") { for k in manual.order { manual.values[k] = 1 } }
                    Spacer()
                    Button(role: .destructive) { manual = ManualShapes() } label: { Text("Temizle") }
                }
                .controlSize(.small)
            }
        }
    }

    private func row(_ k: Int, name: String) -> some View {
        let value = Binding(get: { manual.values[k] ?? 0 }, set: { manual.values[k] = $0 })
        return VStack(alignment: .leading, spacing: 2) {
            HStack(spacing: 6) {
                Text(name).font(.caption.monospaced()).lineLimit(1)
                Spacer(minLength: 4)
                Text(String(format: "%.2f", value.wrappedValue)).font(.caption.monospacedDigit()).foregroundStyle(.secondary)
                Button { remove(k) } label: { Image(systemName: "xmark.circle.fill").foregroundStyle(.secondary) }
                    .buttonStyle(.plain).help("Kaldır")
            }
            Slider(value: value, in: 0...1) { Text(name) }.labelsHidden().controlSize(.small)
            let word = ShapeGuide.word(name)
            if !word.isEmpty { Text(word).font(.caption2).foregroundStyle(.secondary) }
        }
        .padding(8)
        .background(RoundedRectangle(cornerRadius: 8).fill(.quaternary.opacity(0.35)))
    }

    private func add(_ k: Int) {
        manual.order.append(k)
        manual.values[k] = 1
    }

    private func remove(_ k: Int) {
        manual.order.removeAll { $0 == k }
        manual.values[k] = nil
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
