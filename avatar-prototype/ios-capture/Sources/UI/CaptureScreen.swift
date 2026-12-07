import AVFoundation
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

/// The ring of short lines round the camera picture, in the manner of the phone's own face
/// enrolment: the lines of a part of the ring grow and turn green as a view of the face is taken.
/// A part stands for the way the nose points: left and right for the head turned to that side of
/// the screen, top for the raised head; the front view fills top and bottom. A second, further view
/// in the same direction (the head turned more, the chin raised) makes that part's lines longer still.
struct ScanRing: View, Animatable {
    enum Part: CaseIterable { case top, bottom, left, right }

    var level: [Part: Int]          // how far each part is filled: 1 the first view that way, 2 the one beyond it
    var holding: [Part: Int]        // the parts the pose being held right now would fill, and to which level...
    var progress: Double            // ...and how far the hold has come, 0...1
    var leaning: [Part: Double]     // 0...1: how nearly the head points to a view still to be taken
    var innerRadius: CGFloat        // where the lines start (just outside the picture)

    var animatableData: Double {
        get { progress }
        set { progress = newValue }
    }

    static let short: CGFloat = 12
    static let long: CGFloat = 22
    static let far: CGFloat = 34
    private static let lengths = [short, long, far]
    private static let count = 72

    /// Which part a line belongs to, and how far it is from that part's middle (0 middle ... 1 edge).
    private static func place(_ index: Int) -> (part: Part, fromMiddle: Double) {
        let degrees = Double(index) * 360 / Double(count)          // clockwise from the top
        func span(_ middle: Double) -> Double { abs((degrees - middle + 540).truncatingRemainder(dividingBy: 360) - 180) / 45 }
        if span(90) < 1 { return (.right, span(90)) }
        if span(270) < 1 { return (.left, span(270)) }
        return span(0) <= 1 ? (.top, span(0)) : (.bottom, span(180))
    }

    var body: some View {
        Canvas { context, size in
            let center = CGPoint(x: size.width / 2, y: size.height / 2)
            for index in 0..<Self.count {
                let (part, fromMiddle) = Self.place(index)
                let reached = min(level[part] ?? 0, 2)
                var shown = reached
                if let to = holding[part], to > reached, fromMiddle <= progress { shown = min(to, 2) }   // the hold spreads out from the middle
                var length = Self.lengths[shown]
                var color = shown > 0 ? Theme.good : Color.white.opacity(0.22)
                let width: CGFloat = shown > 0 ? 3.5 : 2.5
                if shown == reached, reached < 2, let lean = leaning[part] {      // waking up towards its next view
                    length += (Self.lengths[reached + 1] - length) * 0.55 * lean
                    if reached == 0 { color = Color.white.opacity(0.4 + 0.5 * lean) }
                }
                let angle = (Double(index) * 360 / Double(Self.count) - 90) * .pi / 180
                let direction = CGPoint(x: cos(angle), y: sin(angle))
                var line = Path()
                line.move(to: CGPoint(x: center.x + direction.x * innerRadius, y: center.y + direction.y * innerRadius))
                line.addLine(to: CGPoint(x: center.x + direction.x * (innerRadius + length), y: center.y + direction.y * (innerRadius + length)))
                context.stroke(line, with: .color(color), style: StrokeStyle(lineWidth: width, lineCap: .round))
            }
        }
    }
}

/// Guided capture in the manner of the phone's face enrolment: the camera picture in a circle, a
/// ring of lines round it. Six views are taken (CaptureStep): front first, the head turned to one
/// side and then further to that side, the same on the other side, and last the chin raised. As
/// the head nears a view that is still missing, that part of the ring wakes up; once the pose is
/// right and held still, the part fills with green from its middle outwards, and when it is full
/// the photo is taken by itself. "Elle çek" takes it by hand at any time (the only way where the
/// live measurement is not available). After the last view the person confirms or starts over.
struct CaptureScreen: View {
    let onFinish: (URL) -> Void
    let onCancel: () -> Void

    @StateObject private var camera = CameraModel()
    @State private var confirmDiscard = false
    @State private var flash = false
    @State private var held = 0.0               // 0...1: how much of the hold before the automatic shot has passed
    @State private var holdBegan: Date?
    @State private var previous: FaceReading?
    @State private var firstSide: Double?       // sign of the yaw at the first side shot (+ = the person's left)
    @State private var frontYaw = 0.0           // what the detector read as the turn at the front shot; turns count from there
    @State private var frontPitch = 0.0         // ...and as the pitch; the raising of the chin counts from there
    @State private var nearTurn: Double?        // how far it read the head as turned at the nearer shot of the present side
    @State private var lastRight: Date?         // when the pose was last right and still
    @State private var restUntil = Date.distantPast

    /// How long the pose has to be held: a little shorter for the views after the front one, which are harder
    /// to hold and which the person cannot watch as well with their head turned.
    private var holdSeconds: Double { taken == 0 ? 0.9 : 0.7 }
    /// A reading that is not right does not start the count over unless the pose stays wrong this long: the
    /// detector's numbers jump now and then by themselves (see FaceGuide.steady).
    private static let graceSeconds = 0.35
    private static let viewCount = CaptureStep.allCases.count

    private var taken: Int { camera.shots.count }
    private var done: Bool { taken >= Self.viewCount }
    private var step: CaptureStep { CaptureStep(rawValue: min(taken, Self.viewCount - 1)) ?? .raised }
    private var reading: FaceReading? { camera.guide.reading }
    private var advice: GuideAdvice {
        FaceGuide.advice(step: step, reading: reading, available: camera.guide.available, firstSide: firstSide,
                         frontYaw: frontYaw, frontPitch: frontPitch, nearTurn: nearTurn, holding: holdBegan != nil)
    }

    /// The side of the ring a yaw points to. The preview is a mirror, so the person's left (positive
    /// yaw, as in the saved photos) is the left of the screen.
    private func side(_ sign: Double) -> ScanRing.Part { sign > 0 ? .left : .right }
    private var firstPart: ScanRing.Part { side(firstSide ?? 1) }
    private var secondPart: ScanRing.Part { side(-(firstSide ?? 1)) }

    /// Views already taken, as how far each part of the ring is filled.
    private var levels: [ScanRing.Part: Int] {
        var levels: [ScanRing.Part: Int] = [:]
        if taken >= 1 { levels[.top] = 1; levels[.bottom] = 1 }
        if taken >= 2 { levels[firstPart] = 1 }
        if taken >= 3 { levels[firstPart] = 2 }
        if taken >= 4 { levels[secondPart] = 1 }
        if taken >= 5 { levels[secondPart] = 2 }
        if taken >= 6 { levels[.top] = 2 }
        return levels
    }

    /// What the present pose would fill.
    private var holdingParts: [ScanRing.Part: Int] {
        guard !done, held > 0 else { return [:] }
        switch step {
        case .front: return [.top: 1, .bottom: 1]
        case .side: return [side((reading?.yaw ?? 1) - frontYaw): 1]
        case .sideFar: return [firstPart: 2]
        case .otherSide: return [secondPart: 1]
        case .otherSideFar: return [secondPart: 2]
        case .raised: return [.top: 2]
        }
    }

    /// How nearly the head points to each view that is still to be taken (for waking that part of the ring).
    private var leaning: [ScanRing.Part: Double] {
        guard !done else { return [:] }
        let yaw = reading.map { $0.yaw - frontYaw }
        func toward(_ sign: Double) -> Double { yaw.map { min(max($0 * sign / 20, 0), 1) } ?? 0 }
        func beyond(_ sign: Double) -> Double { yaw.map { min(max(($0 * sign - 20) / 18, 0), 1) } ?? 0 }
        let first = firstSide ?? 1
        switch step {
        case .front:
            let straight = reading.map { 1 - min(abs($0.yaw) / 20, 1) } ?? 0
            return [.top: straight, .bottom: straight]
        case .side: return [.left: toward(1), .right: toward(-1)]
        case .sideFar: return [firstPart: beyond(first)]
        case .otherSide: return [secondPart: toward(-first)]
        case .otherSideFar: return [secondPart: beyond(-first)]
        case .raised: return [.top: reading.map { min(max((frontPitch - $0.pitch) / 12, 0), 1) } ?? 0]
        }
    }

    private var title: String {
        if camera.problem != nil { return "Kamera kullanılamıyor" }
        if done { return "Tarama tamamlandı" }
        switch step {
        case .front: return "Kameraya düz bakın"
        case .side: return "Başınızı yavaşça yana çevirin"
        case .sideFar, .otherSideFar: return "Aynı yöne biraz daha çevirin"
        case .otherSide: return "Şimdi öbür yana çevirin"
        case .raised: return "Öne dönüp çenenizi kaldırın"
        }
    }

    private var detail: String {
        if let problem = camera.problem { return problem }
        if done { return "Avatarınızı şimdi oluşturabilirsiniz" }
        if let error = camera.captureError { return error }
        return advice.text
    }

    /// Called for every new reading (about eight a second): counts how long the right pose has been
    /// held still and takes the photo when that is long enough.
    private func follow(_ reading: FaceReading?) {
        defer { previous = reading }
        let now = Date()
        guard !done, camera.ready, !camera.isCapturing, now >= restUntil else {
            stopHold()
            return
        }
        guard advice == .good, let reading, let previous, FaceGuide.steady(reading, previous) else {
            // One odd reading in the middle of a hold: wait for the next before starting over.
            if holdBegan == nil || now.timeIntervalSince(lastRight ?? .distantPast) > Self.graceSeconds { stopHold() }
            return
        }
        lastRight = now
        if holdBegan == nil { UIImpactFeedbackGenerator(style: .light).impactOccurred() }      // felt with the head turned away: "stay like this"
        let began = holdBegan ?? now
        holdBegan = began
        let fraction = min(now.timeIntervalSince(began) / holdSeconds, 1)
        withAnimation(.linear(duration: 0.12)) { held = fraction }
        if fraction >= 1 { shoot() }
    }

    private func stopHold() {
        holdBegan = nil
        lastRight = nil
        if held != 0 { withAnimation(.easeOut(duration: 0.15)) { held = 0 } }
    }

    private func shoot() {
        guard !done, camera.ready, !camera.isCapturing else { return }
        let view = step
        // The front shot settles what the detector calls straight ahead (a few degrees at most are believed)
        // and level.
        if view == .front {
            frontYaw = min(max(reading?.yaw ?? 0, -8), 8)
            frontPitch = min(max(reading?.pitch ?? 0, -10), 22)
        }
        // The first side shot settles which side that was; the later ones are then that side again, and the other.
        if view == .side, firstSide == nil, let yaw = reading?.yaw, abs(yaw - frontYaw) > 8 { firstSide = yaw > frontYaw ? 1 : -1 }
        if view == .side || view == .otherSide { nearTurn = reading.map { abs($0.yaw - frontYaw) } }
        let first = (firstSide ?? 1) > 0 ? "sol" : "sag", second = (firstSide ?? 1) > 0 ? "sag" : "sol"
        let label: String
        switch view {
        case .front: label = "on"
        case .side: label = first
        case .sideFar: label = first + "2"
        case .otherSide: label = second
        case .otherSideFar: label = second + "2"
        case .raised: label = "alt"
        }
        holdBegan = nil
        lastRight = nil
        restUntil = Date().addingTimeInterval(1.2)      // time to see the part fill and start turning
        camera.capture(label: label)                    // file names: 01_on, 02_sol, 03_sol2, 04_sag, 05_sag2, 06_alt
    }

    var body: some View {
        VStack(spacing: 0) {
            HStack {
                Button("Vazgeç") {
                    if taken > 0 { confirmDiscard = true } else { onCancel() }
                }
                .font(.body)
                .foregroundStyle(.white.opacity(0.85))
                Spacer()
            }
            .padding(.horizontal, Theme.gutter)
            .padding(.top, 12)

            Spacer(minLength: 12)
            scanner
            Spacer(minLength: 12)

            VStack(spacing: 8) {
                stepMarks
                    .padding(.bottom, 6)
                Text(title)
                    .font(.title2.weight(.semibold))
                    .foregroundStyle(.white)
                    .multilineTextAlignment(.center)
                Text(detail)
                    .font(.body)
                    .foregroundStyle(detailColor)
                    .multilineTextAlignment(.center)
                    .frame(minHeight: 44, alignment: .top)
            }
            .padding(.horizontal, 32)
            .animation(.easeInOut(duration: 0.2), value: title)

            Spacer(minLength: 12)
            controls
        }
        .background(Color.black.ignoresSafeArea())
        .environment(\.colorScheme, .dark)
        .toolbar(.hidden, for: .navigationBar)
        .statusBarHidden(true)
        .onAppear {
            camera.newSession()
            camera.start()
            UIApplication.shared.isIdleTimerDisabled = true
        }
        .onDisappear {
            camera.stop()
            UIApplication.shared.isIdleTimerDisabled = false
            if camera.shots.isEmpty { camera.discardSession() }      // nothing was shot: leave nothing behind
        }
        .onChange(of: camera.guide.readings) { _, _ in follow(reading) }
        .onChange(of: taken) { _, count in
            withAnimation(.easeOut(duration: 0.15)) { held = 0 }
            guard count > 0 else { return }
            UINotificationFeedbackGenerator().notificationOccurred(.success)
            flash = true
            withAnimation(.easeOut(duration: 0.35)) { flash = false }
        }
        .confirmationDialog("Çekimden çıkılsın mı?", isPresented: $confirmDiscard, titleVisibility: .visible) {
            Button("Çık ve fotoğrafları sil", role: .destructive) {
                camera.discardSession()
                onCancel()
            }
            Button("Çekime devam et", role: .cancel) {}
        } message: {
            Text("Bu çekimde çekilen \(taken) fotoğraf silinir.")
        }
    }

    // MARK: - Pieces

    private var detailColor: Color {
        if camera.problem != nil || done { return .white.opacity(0.65) }
        if camera.captureError != nil { return Theme.caution }
        return advice == .good ? Theme.good : .white.opacity(0.65)
    }

    /// One short bar per view: green once taken, white for the one being taken now.
    private var stepMarks: some View {
        HStack(spacing: 6) {
            ForEach(0..<Self.viewCount, id: \.self) { index in
                Capsule()
                    .fill(index < taken ? Theme.good : Color.white.opacity(index == taken ? 0.9 : 0.22))
                    .frame(width: index == taken ? 26 : 16, height: 4)
            }
        }
        .animation(.easeInOut(duration: 0.25), value: taken)
        .accessibilityElement()
        .accessibilityLabel(done ? "Altı fotoğrafın hepsi çekildi" : "Fotoğraf \(taken + 1) / \(Self.viewCount)")
    }

    /// The camera picture in a circle with the ring of lines round it.
    private var scanner: some View {
        GeometryReader { geometry in
            let margin: CGFloat = 12 + ScanRing.far
            let diameter = max(min(geometry.size.width - 2 * (margin + 16), geometry.size.height - 2 * margin), 120)
            ZStack {
                ScanRing(level: levels, holding: holdingParts, progress: held, leaning: leaning, innerRadius: diameter / 2 + 12)
                    .frame(width: diameter + 2 * margin, height: diameter + 2 * margin)
                    .animation(.easeInOut(duration: 0.25), value: levels)
                Group {
                    if camera.problem != nil {
                        unavailable
                    } else {
                        CameraPreview(session: camera.session)
                        Color.white.opacity(flash ? 0.7 : 0)
                        if done {
                            Color.black.opacity(0.45)
                            Image(systemName: "checkmark")
                                .font(.system(size: 64, weight: .semibold))
                                .foregroundStyle(Theme.good)
                                .transition(.scale.combined(with: .opacity))
                        }
                    }
                }
                .frame(width: diameter, height: diameter)
                .clipShape(Circle())
                .animation(.easeInOut(duration: 0.25), value: done)
            }
            .frame(width: geometry.size.width, height: geometry.size.height)
        }
        .frame(maxHeight: 440)
    }

    private var unavailable: some View {
        VStack(spacing: 12) {
            Image(systemName: "video.slash").font(.system(size: 40, weight: .light)).foregroundStyle(.white.opacity(0.6))
            if AVCaptureDevice.authorizationStatus(for: .video) == .denied {
                Button("Ayarlar'ı aç") {
                    if let url = URL(string: UIApplication.openSettingsURLString) { UIApplication.shared.open(url) }
                }
                .buttonStyle(.bordered)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(Color.white.opacity(0.08))
    }

    private var controls: some View {
        Group {
            if done {
                VStack(spacing: 10) {
                    HStack(spacing: 6) {
                        ForEach(camera.shots.prefix(Self.viewCount), id: \.self) { shot in
                            PhotoThumbnail(url: camera.sessionFolder?.appendingPathComponent(shot + ".jpg"))
                                .frame(width: 45, height: 60)
                                .clipShape(RoundedRectangle(cornerRadius: 7, style: .continuous))
                        }
                    }
                    Button { if let folder = camera.sessionFolder { onFinish(folder) } } label: { Label("Avatarı oluştur", systemImage: "sparkles") }
                        .buttonStyle(PrimaryButtonStyle())
                    Button("Baştan çek") {
                        camera.discardSession()
                        camera.newSession()
                        firstSide = nil
                        frontYaw = 0
                        frontPitch = 0
                        nearTurn = nil
                    }
                    .buttonStyle(SecondaryButtonStyle())
                }
                .padding(.horizontal, Theme.gutter)
            } else if camera.problem == nil {
                VStack(spacing: 8) {
                    Button { shoot() } label: {
                        Label("Elle çek", systemImage: "camera")
                            .font(.subheadline.weight(.medium))
                            .foregroundStyle(.white)
                            .padding(.horizontal, 18).frame(height: 44)
                            .background(Color.white.opacity(camera.guide.available ? 0.12 : 0.24), in: Capsule())
                    }
                    .disabled(!camera.ready || camera.isCapturing)
                    .opacity(camera.ready ? 1 : 0.35)
                    Text(camera.guide.available ? "Poz uygun olunca telefon hafifçe titrer; öylece durun, fotoğraf kendiliğinden çekilir" : "Bu cihazda canlı ölçüm yok")
                        .multilineTextAlignment(.center)
                        .padding(.horizontal, 32)
                        .font(.caption)
                        .foregroundStyle(.white.opacity(0.5))
                }
            }
        }
        .padding(.bottom, 16)
    }
}
