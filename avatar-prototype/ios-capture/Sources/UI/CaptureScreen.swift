import AVFoundation
import AudioToolbox
import SwiftUI
import UIKit

/// Live camera preview.
struct CameraPreview: UIViewRepresentable {
    let session: AVCaptureSession

    final class PreviewView: UIView {
        override class var layerClass: AnyClass { AVCaptureVideoPreviewLayer.self }
        var previewLayer: AVCaptureVideoPreviewLayer { layer as! AVCaptureVideoPreviewLayer }
    }

    func makeUIView(context: Context) -> PreviewView {
        let view = PreviewView()
        view.previewLayer.session = session
        view.previewLayer.videoGravity = .resizeAspectFill
        return view
    }

    func updateUIView(_ uiView: PreviewView, context: Context) {}
}

/// The stand-in video in the preview's place, a mirror like it (FilmCamera.standIn).
private struct StandInPreview: UIViewRepresentable {
    let layer: AVSampleBufferDisplayLayer

    final class Host: UIView {
        let shown: AVSampleBufferDisplayLayer
        init(_ layer: AVSampleBufferDisplayLayer) {
            shown = layer
            super.init(frame: .zero)
            shown.videoGravity = .resizeAspectFill
            self.layer.addSublayer(shown)
            transform = CGAffineTransform(scaleX: -1, y: 1)
        }
        required init?(coder: NSCoder) { fatalError("not used") }
        override func layoutSubviews() { shown.frame = bounds }
    }

    func makeUIView(context: Context) -> Host { Host(layer) }
    func updateUIView(_ uiView: Host, context: Context) {}
}

/// The ring of short lines round the camera picture, in the manner of the phone's own face enrolment. Each line stands for
/// something that is to be filmed. The upper half are the head's turns: at the top the head that looks straight at the
/// phone, at the left and the right the head turned that way; a line turns green once the head has been filmed at
/// its angle, and a dot shows where the head points now, so the person paints the ring by turning. The lower half fills from
/// the bottom outwards: first while the phone is lowered, then while the teeth show. When the ring is green all round, all is filmed.
struct ScanRing: View, Animatable {
    var part: Int                   // AVC_FILM_FRONT ... AVC_FILM_DONE
    var filming: Bool
    var turned: [Bool]              // the core's turns, from the head turned to the picture's left to its right
    var progress: Double            // of the part
    var marker: Double?             // degrees round the ring from the top, clockwise; nil without a face
    var innerRadius: CGFloat        // where the lines start (just outside the picture)

    var animatableData: AnimatablePair<Double, Double> {
        get { AnimatablePair(progress, marker ?? 0) }
        set {
            progress = newValue.first
            if marker != nil { marker = newValue.second }
        }
    }

    static let short: CGFloat = 10
    static let gate: CGFloat = 17
    static let long: CGFloat = 24
    private static let count = 72
    private static let bottom = 30.0        // the lowered phone's lines: this far to each side of the bottom, then as far the bent head's and the teeth's

    /// Where a turn stands on the ring. The preview is a mirror: the person's own left, the picture's right, is on the left.
    static func place(turn: Double) -> Double { min(max(-turn * 90 / Double(AVC_FILM_REACH), -100), 100) }

    private enum Look { case done, wanted, waiting }

    /// degrees: -180 ..< 180 from the top.
    private func look(_ index: Int, _ degrees: Double) -> Look {
        let done = part >= Int(AVC_FILM_DONE)
        if done { return .done }
        if abs(degrees) <= 90.1 {
            if part == Int(AVC_FILM_FRONT) {
                guard abs(degrees) < 13 else { return .waiting }
                return filming && progress > 0 && abs(degrees) <= 13 * progress ? .done : .wanted
            }
            let k = Int((-degrees / 5).rounded()) + turned.count / 2
            if turned.indices.contains(k), turned[k] { return .done }
            guard part == Int(AVC_FILM_SIDE) || part == Int(AVC_FILM_OTHER_SIDE) else { return .waiting }
            return .wanted
        }
        let up = 180 - abs(degrees)          // from the bottom, 0 ... 90
        let place = min(Int(up / Self.bottom - 0.001), 2), own = [Int(AVC_FILM_BELOW), Int(AVC_FILM_TOP), Int(AVC_FILM_TEETH)][place]
        if part > own { return .done }
        guard part == own else { return .waiting }
        return progress > 0 && up - Double(place) * Self.bottom <= Self.bottom * progress ? .done : .wanted
    }

    var body: some View {
        Canvas { context, size in
            let center = CGPoint(x: size.width / 2, y: size.height / 2)
            func point(_ degrees: Double, _ radius: CGFloat) -> CGPoint {
                let angle = (degrees - 90) * .pi / 180
                return CGPoint(x: center.x + cos(angle) * radius, y: center.y + sin(angle) * radius)
            }
            for index in 0..<Self.count {
                var degrees = Double(index) * 360 / Double(Self.count)          // clockwise from the top
                if degrees >= 180 { degrees -= 360 }
                let (length, color, width): (CGFloat, Color, CGFloat)
                switch look(index, degrees) {
                case .done: (length, color, width) = (Self.long, Theme.good, 3.5)
                case .wanted: (length, color, width) = (Self.gate, Color.white.opacity(0.92), 3)
                case .waiting: (length, color, width) = (Self.short, Color.white.opacity(0.22), 2.5)
                }
                var line = Path()
                line.move(to: point(degrees, innerRadius))
                line.addLine(to: point(degrees, innerRadius + length))
                context.stroke(line, with: .color(color), style: StrokeStyle(lineWidth: width, lineCap: .round))
            }
            if let marker {
                // The dot rides on the lines, with a dark rim so that it shows on white lines too.
                let at = point(marker, innerRadius + Self.gate / 2)
                context.fill(Path(ellipseIn: CGRect(x: at.x - 12, y: at.y - 12, width: 24, height: 24)), with: .color(.black.opacity(0.55)))
                context.fill(Path(ellipseIn: CGRect(x: at.x - 9, y: at.y - 9, width: 18, height: 18)), with: .color(.white))
            }
        }
    }
}

/// Arrows over the camera picture that point the way to go: the head to a side, the phone down or up.
struct WayHint: View {
    enum Way { case left, right, up, down }
    let way: Way
    @State private var lit = false

    var body: some View {
        let across = way == .left || way == .right
        let backwards = way == .left || way == .up
        let symbol = switch way { case .left: "chevron.left"; case .right: "chevron.right"; case .up: "chevron.up"; case .down: "chevron.down" }
        let layout = across ? AnyLayout(HStackLayout(spacing: -6)) : AnyLayout(VStackLayout(spacing: -4))
        layout {
            ForEach(0..<3, id: \.self) { index in
                Image(systemName: symbol)
                    .font(.system(size: 28, weight: .bold))
                    .opacity(lit ? 1 : 0.15)
                    .animation(.easeInOut(duration: 0.55).repeatForever(autoreverses: true).delay(Double(backwards ? 2 - index : index) * 0.16), value: lit)
            }
        }
        .foregroundStyle(.white)
        .shadow(color: .black.opacity(0.55), radius: 5)
        .onAppear { lit = true }
        .accessibilityHidden(true)
    }
}

/// Films the person for their avatar (FilmCamera, the shared guide): the camera picture in a circle with the ring of what is
/// to be filmed round it, what to do now under it. The person starts the filming; it ends by itself when all is filmed.
struct CaptureScreen: View {
    let onFinish: (URL) -> Void
    let onCancel: () -> Void

    @StateObject private var camera = FilmCamera()
    @State private var confirmDiscard = false

    private var filming: Bool { camera.phase == .filming }
    private var part: Int { Int(camera.state.part) }
    private var saved: URL? { if case .done(let session) = camera.phase { return session } else { return nil } }
    private var problem: String? { if case .failed(let why) = camera.phase { return why } else { return nil } }

    var body: some View {
        VStack(spacing: 0) {
            topBar
            Spacer(minLength: 12)
            scanner
            Spacer(minLength: 12)
            VStack(spacing: 8) {
                partMarks.padding(.bottom, 6)
                Text(title)
                    .font(.title2.weight(.semibold))
                    .foregroundStyle(.white)
                    .multilineTextAlignment(.center)
                    .lineLimit(2).minimumScaleFactor(0.85)
                Text(detail)
                    .font(.body)
                    .foregroundStyle(detailColor)
                    .multilineTextAlignment(.center)
                    .frame(minHeight: 44, alignment: .top)
            }
            .padding(.horizontal, 28)
            .animation(.easeInOut(duration: 0.2), value: title)
            Spacer(minLength: 12)
            controls
        }
        .background(Color.black.ignoresSafeArea())
        .environment(\.colorScheme, .dark)
        .toolbar(.hidden, for: .navigationBar)
        .statusBarHidden(true)
        .onAppear {
            camera.open()
            UIApplication.shared.isIdleTimerDisabled = true
        }
        .onDisappear {
            camera.close()
            UIApplication.shared.isIdleTimerDisabled = false
        }
        // Felt with the head turned away: this part is filmed.
        .onChange(of: camera.state.part) { old, new in
            guard filming, new > old else { return }
            UINotificationFeedbackGenerator().notificationOccurred(.success)
            if Int(old) == Int(AVC_FILM_TOP) { AudioServicesPlaySystemSound(1057) }       // the bent head cannot see the screen (the video has no sound)
        }
        .onChange(of: camera.phase) { _, phase in
            if CommandLine.arguments.contains("-filmgo") {         // with -filmtest: start and go on without a touch
                if case .done(let session) = phase { DispatchQueue.main.asyncAfter(deadline: .now() + 3) { onFinish(session) } }
            }
        }
        .onChange(of: camera.state.may_skip) { _, may in
            if may == 1, CommandLine.arguments.contains("-filmgo") { camera.skipPart() }
        }
        .onChange(of: camera.state.ready) { _, ready in
            if ready == 1, CommandLine.arguments.contains("-filmgo"), camera.phase == .framing { camera.start() }
        }
        .confirmationDialog("Çekimden çıkılsın mı?", isPresented: $confirmDiscard, titleVisibility: .visible) {
            Button("Çık ve videoyu sil", role: .destructive) {
                if let saved { try? FileManager.default.removeItem(at: saved) }
                onCancel()
            }
            Button("Vazgeç", role: .cancel) {}
        } message: { Text("Bu çekimin videosu silinir.") }
    }

    // MARK: - Words

    private var title: String {
        switch camera.phase {
        case .failed: return "Çekim yapılamıyor"
        case .preparing: return "Kamera hazırlanıyor"
        case .framing: return camera.state.ready == 1 ? "Hazırsınız" : "Yüzünüzü yerleştirin"
        case .filming: return String(cString: avc_film_title(camera.state.part))
        case .saving: return "Video kaydediliyor"
        case .done: return "Çekim tamamlandı"
        }
    }

    private var detail: String {
        switch camera.phase {
        case .failed(let why): return why
        case .preparing, .saving: return " "
        case .framing:
            if camera.dim { return "Işık az: yüzünüzü pencereye ya da lambaya dönün" }
            return camera.state.ready == 1 ? "Başlayınca adım adım yönlendirileceksiniz" : String(cString: avc_film_words(camera.state.advice))
        case .filming: return String(cString: avc_film_words(camera.state.advice))
        case .done: return camera.turned.filter { $0 }.count * 10 < camera.turned.count * 8 ? "Bazı açılar eksik kaldı; isterseniz baştan çekin" : "Avatarınızı şimdi oluşturabilirsiniz"
        }
    }

    private var detailColor: Color {
        switch camera.phase {
        case .framing: return camera.dim ? Theme.caution : camera.state.ready == 1 ? Theme.good : .white.opacity(0.65)
        case .filming: return [AVC_ADVICE_KEEP, AVC_ADVICE_BENT].map { Int($0) }.contains(Int(camera.state.advice)) ? Theme.good : Int(camera.state.advice) == Int(AVC_ADVICE_SLOWER) ? Theme.caution : .white.opacity(0.75)
        default: return .white.opacity(0.65)
        }
    }

    // MARK: - Pieces

    private var topBar: some View {
        ZStack {
            HStack {
                Button("Vazgeç") { if filming || saved != nil { confirmDiscard = true } else { onCancel() } }
                    .font(.body).foregroundStyle(.white.opacity(0.85))
                    .frame(minHeight: 44)
                Spacer()
            }
            if filming {
                HStack(spacing: 7) {
                    Circle().fill(.red).frame(width: 9, height: 9)
                    Text(Format.clock(camera.state.seconds)).font(.subheadline.weight(.semibold).monospacedDigit()).foregroundStyle(.white)
                }
                .padding(.horizontal, 12).padding(.vertical, 6)
                .background(Color.white.opacity(0.12), in: Capsule())
            }
        }
        .padding(.horizontal, Theme.gutter)
        .padding(.top, 8)
    }

    /// One short bar a part: green once filmed, white for the one being filmed now.
    private var partMarks: some View {
        let now = saved != nil ? Int(AVC_FILM_DONE) : filming ? part : -1
        return HStack(spacing: 6) {
            ForEach(0..<Int(AVC_FILM_PARTS), id: \.self) { index in
                Capsule()
                    .fill(index < now ? Theme.good : Color.white.opacity(index == now ? 0.9 : 0.22))
                    .frame(width: index == now ? 26 : 16, height: 4)
            }
        }
        .animation(.easeInOut(duration: 0.25), value: now)
        .accessibilityElement()
        .accessibilityLabel(now < 0 ? "Çekim başlamadı" : now >= Int(AVC_FILM_PARTS) ? "Bütün bölümler çekildi" : "Bölüm \(now + 1) / \(Int(AVC_FILM_PARTS))")
    }

    private var ways: [WayHint.Way] {
        guard filming else { return [] }
        let turn = Double(camera.state.turn), advice = Int(camera.state.advice)
        switch part {
        case Int(AVC_FILM_SIDE): return abs(turn) < 15 ? [.left, .right] : []
        case Int(AVC_FILM_OTHER_SIDE):
            let toLeft = camera.state.side < 0          // the picture's right, the first side's other, is the screen's left
            return turn * Double(-camera.state.side) < 15 ? [toLeft ? .left : .right] : []
        default: return advice == Int(AVC_ADVICE_LOWER) || advice == Int(AVC_ADVICE_BEND) ? [.down] : advice == Int(AVC_ADVICE_RAISE) ? [.up] : []
        }
    }

    /// The camera picture in a circle with the ring of lines round it.
    private var scanner: some View {
        GeometryReader { geometry in
            let margin: CGFloat = 14 + ScanRing.long
            let diameter = max(min(geometry.size.width - 2 * (margin + 12), geometry.size.height - 2 * margin), 120)
            ZStack {
                ScanRing(part: saved != nil ? Int(AVC_FILM_DONE) : filming || camera.phase == .saving ? part : Int(AVC_FILM_FRONT), filming: filming, turned: camera.turned,
                         progress: filming ? Double(camera.state.progress) : 0, marker: marker, innerRadius: diameter / 2 + 12)
                    .frame(width: diameter + 2 * margin, height: diameter + 2 * margin)
                    .animation(.linear(duration: 0.12), value: camera.state.turn)
                    .animation(.linear(duration: 0.12), value: camera.state.progress)
                Group {
                    if let saved {
                        PhotoThumbnail(url: FilmInfo.folder(saved).appendingPathComponent("poster.jpg"))
                        Color.black.opacity(0.4)
                        Image(systemName: "checkmark").font(.system(size: 64, weight: .semibold)).foregroundStyle(Theme.good)
                    } else if problem != nil {
                        unavailable
                    } else {
                        if FilmCamera.standIn != nil { StandInPreview(layer: camera.standInLayer) } else { CameraPreview(session: camera.session) }
                        hints
                        if camera.phase == .saving { Color.black.opacity(0.45); ProgressView().tint(.white) }
                    }
                }
                .frame(width: diameter, height: diameter)
                .clipShape(Circle())
                .animation(.easeInOut(duration: 0.25), value: saved)
            }
            .frame(width: geometry.size.width, height: geometry.size.height)
        }
        .frame(maxHeight: 440)
    }

    private var hints: some View {
        let ways = ways
        return ZStack {
            HStack {
                if ways.contains(.left) { WayHint(way: .left).transition(.opacity) }
                Spacer()
                if ways.contains(.right) { WayHint(way: .right).transition(.opacity) }
            }
            VStack {
                if ways.contains(.up) { WayHint(way: .up).transition(.opacity) }
                Spacer()
                if ways.contains(.down) { WayHint(way: .down).transition(.opacity) }
            }
        }
        .padding(20)
        .animation(.easeInOut(duration: 0.3), value: ways)
    }

    private var marker: Double? {
        guard saved == nil, problem == nil, Int(camera.state.advice) != Int(AVC_ADVICE_NO_FACE) else { return nil }
        guard filming, part <= Int(AVC_FILM_OTHER_SIDE) else { return nil }
        return ScanRing.place(turn: Double(camera.state.turn))
    }

    private var unavailable: some View {
        VStack(spacing: 12) {
            Image(systemName: "video.slash").font(.system(size: 40, weight: .light)).foregroundStyle(.white.opacity(0.6))
            if camera.denied {
                Button("Ayarlar'ı aç") { if let url = URL(string: UIApplication.openSettingsURLString) { UIApplication.shared.open(url) } }
                    .buttonStyle(.bordered)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(Color.white.opacity(0.08))
    }

    private var controls: some View {
        Group {
            switch camera.phase {
            case .done(let session):
                VStack(spacing: 10) {
                    Button { onFinish(session) } label: { Label("Avatarı oluştur", systemImage: "sparkles") }.buttonStyle(PrimaryButtonStyle())
                    Button("Baştan çek") { camera.again() }.buttonStyle(SecondaryButtonStyle())
                }
                .padding(.horizontal, Theme.gutter)
            case .preparing, .framing:
                let ready = camera.phase == .framing && camera.state.ready == 1
                VStack(spacing: 10) {
                    Button { camera.start() } label: {
                        ZStack {
                            Circle().strokeBorder(.white.opacity(ready ? 1 : 0.35), lineWidth: 4).frame(width: 72, height: 72)
                            Circle().fill(Color.red.opacity(ready ? 1 : 0.35)).frame(width: 56, height: 56)
                        }
                    }
                    .buttonStyle(.plain)
                    .disabled(!ready)
                    .accessibilityLabel("Çekimi başlat")
                    Text("Yaklaşık 40 saniye sürer; ses kaydedilmez").font(.caption).foregroundStyle(.white.opacity(0.5))
                }
            case .filming:
                VStack(spacing: 10) {
                    HStack(spacing: 10) {
                        if camera.state.may_skip == 1 { pill("Bu bölümü geç", "forward.end") { camera.skipPart() } }
                        if part >= Int(AVC_FILM_BELOW) { pill("Burada bitir", "stop.fill") { camera.finish() } }
                    }
                    .frame(minHeight: 44)
                    Text(part <= Int(AVC_FILM_OTHER_SIDE) ? "Başınız döndükçe geçtiğiniz çizgiler yeşile döner" : "Alttaki çizgiler dolunca sonraki bölüme geçilir")
                        .font(.caption).foregroundStyle(.white.opacity(0.5))
                }
                .animation(.easeInOut(duration: 0.2), value: camera.state.may_skip)
            case .saving:
                Color.clear.frame(height: 72)
            case .failed:
                if !camera.denied { Button("Baştan başla") { camera.retry() }.buttonStyle(SecondaryButtonStyle()).padding(.horizontal, Theme.gutter) }
            }
        }
        .frame(minHeight: 112, alignment: .bottom)
        .padding(.bottom, 16)
    }

    private func pill(_ words: String, _ symbol: String, _ action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Label(words, systemImage: symbol)
                .font(.subheadline.weight(.medium)).foregroundStyle(.white)
                .padding(.horizontal, 16).frame(height: 44)
                .background(Color.white.opacity(0.14), in: Capsule())
        }
        .buttonStyle(.plain)
    }
}
