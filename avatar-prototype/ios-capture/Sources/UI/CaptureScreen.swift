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
/// enrolment, with a gate for each view and a dot that shows where the head points: at the top for
/// a face that looks straight at the phone, moving round the ring to the left or the right as the
/// head turns that way, and standing in the middle of a side gate when the head is turned by the
/// target (FaceGuide.targetTurn). The gates of the views that can be taken now are lit; a gate
/// fills with green from its middle outwards while the dot is held in it, and stays green, with a
/// check mark, once its photo is taken. So the person never has to judge an angle: they bring the
/// dot to the gate.
struct ScanRing: View, Animatable {
    enum Part: CaseIterable { case front, left, right }

    var done: Set<Part>             // views already taken
    var wanted: Set<Part>           // views that can be taken now: their gates are lit
    var holding: Part?              // the gate the pose is being held in right now...
    var progress: Double            // ...and how far the hold has come, 0...1
    var marker: Double?             // where the head points: degrees round the ring from the top, clockwise; nil without a face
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
    static let long: CGFloat = 26
    /// Room outside the lines for a taken view's check mark.
    static let badge: CGFloat = 26
    /// How much of the ring a gate takes to each side of its middle, in degrees: what FaceGuide.gateTurn is on the ring.
    static let gateHalf = FaceGuide.gateTurn * 90 / FaceGuide.targetTurn
    private static let count = 72

    /// The middle of a view's gate, in degrees round the ring from the top, clockwise.
    static func middle(_ part: Part) -> Double { part == .front ? 0 : part == .right ? 90 : -90 }

    /// Where the dot stands for a head turned by `turn` degrees (positive towards the left of the screen).
    static func marker(turn: Double) -> Double { min(max(-turn * 90 / FaceGuide.targetTurn, -150), 150) }

    /// The gate a line stands in, and how far it is from that gate's middle (0 middle ... 1 edge); nil between the gates.
    private static func place(_ degrees: Double) -> (part: Part, fromMiddle: Double)? {
        for part in Part.allCases {
            let off = abs((degrees - middle(part) + 540).truncatingRemainder(dividingBy: 360) - 180)
            if off <= gateHalf { return (part, off / gateHalf) }
        }
        return nil
    }

    var body: some View {
        Canvas { context, size in
            let center = CGPoint(x: size.width / 2, y: size.height / 2)
            func point(_ degrees: Double, _ radius: CGFloat) -> CGPoint {
                let angle = (degrees - 90) * .pi / 180
                return CGPoint(x: center.x + cos(angle) * radius, y: center.y + sin(angle) * radius)
            }
            for index in 0..<Self.count {
                let degrees = Double(index) * 360 / Double(Self.count)          // clockwise from the top
                var length = Self.short
                var color = Color.white.opacity(0.16)
                var width: CGFloat = 2.5
                if let place = Self.place(degrees) {
                    if done.contains(place.part) || (holding == place.part && place.fromMiddle <= progress) {
                        length = Self.long                       // taken, or reached by the hold spreading out from the middle
                        color = Theme.good
                        width = 3.5
                    } else if wanted.contains(place.part) {      // a gate to bring the dot to
                        length = Self.gate
                        color = Color.white.opacity(0.92)
                        width = 3
                    } else {                                     // a gate whose turn has not come
                        color = Color.white.opacity(0.32)
                    }
                }
                var line = Path()
                line.move(to: point(degrees, innerRadius))
                line.addLine(to: point(degrees, innerRadius + length))
                context.stroke(line, with: .color(color), style: StrokeStyle(lineWidth: width, lineCap: .round))
            }
            for part in done {
                var mark = context.resolve(Image(systemName: "checkmark.circle.fill"))
                mark.shading = .color(Theme.good)
                let at = point(Self.middle(part), innerRadius + Self.long + Self.badge / 2 + 2)
                context.draw(mark, in: CGRect(x: at.x - 10, y: at.y - 10, width: 20, height: 20))
            }
            if let marker {
                // The dot rides on the gates' lines, with a dark rim so that it shows on white lines too.
                let at = point(marker, innerRadius + Self.gate / 2)
                context.fill(Path(ellipseIn: CGRect(x: at.x - 12, y: at.y - 12, width: 24, height: 24)), with: .color(.black.opacity(0.55)))
                context.fill(Path(ellipseIn: CGRect(x: at.x - 9, y: at.y - 9, width: 18, height: 18)), with: .color(holding != nil ? Theme.good : .white))
            }
        }
    }
}

/// Arrows over the camera picture that point the way the head is to be turned, shown until it has begun to turn.
struct TurnHint: View {
    let toLeft: Bool
    @State private var lit = false

    var body: some View {
        HStack(spacing: -6) {
            ForEach(0..<3, id: \.self) { index in
                Image(systemName: toLeft ? "chevron.left" : "chevron.right")
                    .font(.system(size: 28, weight: .bold))
                    .opacity(lit ? 1 : 0.15)
                    .animation(.easeInOut(duration: 0.55).repeatForever(autoreverses: true).delay(Double(toLeft ? 2 - index : index) * 0.16), value: lit)
            }
        }
        .foregroundStyle(.white)
        .shadow(color: .black.opacity(0.55), radius: 5)
        .onAppear { lit = true }
        .accessibilityHidden(true)
    }
}

/// Guided capture in the manner of the phone's face enrolment: the camera picture in a circle, a
/// ring of lines round it (ScanRing). Three views are taken (CaptureStep): front first, then the
/// head turned to one side, then to the other. At each, a few photos are taken one after the other
/// and the best is kept. The ring has a gate for each view and a dot for where the head points; the
/// person brings the dot to a lit gate, the gate fills with green while they stay there, and when it
/// is full the photo is taken by itself. Arrows over the picture show which way to turn. Someone who
/// comes to rest short of the gate or past it is not sent back and forth: after settleSeconds the
/// photo is taken where they are, if it can be used from there. "Elle çek" takes it by hand at any
/// time (the only way where the live measurement is not available). After the last view the person
/// confirms or starts over.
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
    @State private var lastRight: Date?         // when the pose was last right and still
    @State private var stillSince: Date?        // since when the face has not moved, wherever it is
    @State private var settled = false          // it has not moved for settleSeconds
    @State private var shooting: ScanRing.Part? // the gate whose photos are being taken right now
    @State private var restUntil = Date.distantPast

    /// How long the pose has to be held: a little shorter for the views after the front one, which are harder
    /// to hold and which the person cannot watch as well with their head turned.
    private var holdSeconds: Double { taken == 0 ? 0.9 : 0.5 }
    /// How long the head has to stand still, wherever it is, to count as settled there (FaceGuide.advice).
    private static let settleSeconds = 1.2
    /// A reading that is not right does not start the count over unless the pose stays wrong this long: the
    /// detector's numbers jump now and then by themselves (see FaceGuide.steady).
    private static let graceSeconds = 0.35
    private static let viewCount = CaptureStep.allCases.count

    private var taken: Int { camera.shots.count }
    private var done: Bool { taken >= Self.viewCount }
    private var step: CaptureStep { CaptureStep(rawValue: min(taken, Self.viewCount - 1)) ?? .otherSide }
    private var reading: FaceReading? { camera.guide.reading }
    private var advice: GuideAdvice { advice(settled: settled) }
    private func advice(settled: Bool) -> GuideAdvice {
        FaceGuide.advice(step: step, reading: reading, available: camera.guide.available, firstSide: firstSide,
                         frontYaw: frontYaw, holding: holdBegan != nil, settled: settled)
    }

    /// The side of the ring a yaw points to. The preview is a mirror, so the person's left (positive
    /// yaw, as in the saved photos) is the left of the screen.
    private func side(_ sign: Double) -> ScanRing.Part { sign > 0 ? .left : .right }

    /// Views already taken, as parts of the ring.
    private var doneParts: Set<ScanRing.Part> {
        var parts: Set<ScanRing.Part> = []
        if taken >= 1 { parts.insert(.front) }
        if taken >= 2 { parts.insert(side(firstSide ?? 1)) }
        if taken >= 3 { parts = Set(ScanRing.Part.allCases) }
        return parts
    }

    /// The part of the ring the present pose would fill, or is filling while its photos are taken.
    private var holdingPart: ScanRing.Part? {
        if camera.isCapturing, let shooting { return shooting }
        guard !done, held > 0 else { return nil }
        return stepPart
    }

    /// The gate of the view being taken now.
    private var stepPart: ScanRing.Part {
        switch step {
        case .front: return .front
        case .side: return side((reading?.yaw ?? 1) - frontYaw)
        case .otherSide: return side(-(firstSide ?? 1))
        }
    }

    /// How full that gate is. Holding the pose fills the first part of it; the rest fills as the photos of the
    /// pose are taken, one share a photo, so that the gate is full, and green for good, only when the last of
    /// them is in. (At first the gate was full when the hold ended and emptied again while the photos were
    /// taken: in the first real capture with it the person took that for "done" and turned back during them.)
    private var fill: Double {
        guard camera.isCapturing, shooting != nil else { return Self.holdShare * held }
        // Towards the share of the photo being taken, and full only when the last one has arrived.
        return Self.holdShare + (1 - Self.holdShare) * min(Double(camera.burstTaken + 1) / (Double(CameraModel.burstCount) + 0.5), 1)
    }
    private static let holdShare = 0.25

    /// The views that can be taken now: their gates are lit.
    private var wantedParts: Set<ScanRing.Part> {
        guard !done, camera.problem == nil else { return [] }
        switch step {
        case .front: return [.front]
        case .side: return [.left, .right]
        case .otherSide: return [side(-(firstSide ?? 1))]
        }
    }

    /// How far the head is turned from where it was at the front shot, in degrees; positive towards the left
    /// of the screen (the preview is a mirror). nil without a face.
    private var turn: Double? { reading.map { $0.yaw - frontYaw } }

    /// The sides arrows point to: the lit side gates, until the head has begun to turn.
    private var hintSides: Set<ScanRing.Part> {
        guard step != .front, !camera.isCapturing, camera.ready, let turn, abs(turn) < 18 else { return [] }
        return wantedParts
    }

    private var title: String {
        if camera.problem != nil { return "Kamera kullanılamıyor" }
        if done { return "Tarama tamamlandı" }
        if camera.isCapturing { return "Kıpırdamayın" }     // the photos of a pose take about two seconds
        switch step {
        case .front: return "Kameraya düz bakın"
        case .side: return "Başınızı yavaşça yana çevirin"
        case .otherSide: return "Şimdi öbür yana çevirin"
        }
    }

    private var detail: String {
        if let problem = camera.problem { return problem }
        if done { return "Avatarınızı şimdi oluşturabilirsiniz" }
        if let error = camera.captureError { return error }
        // A few photos are taken at each pose and the best is kept: the head stays still until the last one.
        if camera.isCapturing {
            return camera.burstTaken < CameraModel.burstCount ? "Fotoğraf çekiliyor · \(min(camera.burstTaken + 1, CameraModel.burstCount)) / \(CameraModel.burstCount)" : "En iyi kare seçiliyor"
        }
        // The advice that only repeats the title gives way to what the dot is for.
        let hint = advice.text
        return hint == title ? "Nokta parlak çizgilere gelince fotoğraf çekilir" : hint
    }

    /// Called for every new reading (about eight a second): counts how long the right pose has been
    /// held still and takes the photo when that is long enough.
    private func follow(_ reading: FaceReading?) {
        defer { previous = reading }
        let now = Date()
        guard !done, camera.ready, !camera.isCapturing, now >= restUntil else {
            stillSince = nil
            settled = false
            stopHold()
            return
        }
        // Standing still, wherever: after settleSeconds of it the photo is taken there, if it can be used from there.
        if let reading, let previous, FaceGuide.steady(reading, previous) { stillSince = stillSince ?? now } else { stillSince = nil }
        let isSettled = stillSince.map { now.timeIntervalSince($0) >= Self.settleSeconds } ?? false
        if isSettled != settled { settled = isSettled }
        guard advice(settled: isSettled) == .good, let reading, let previous, FaceGuide.steady(reading, previous) else {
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
        // The front shot settles what counts as straight ahead (a few degrees at most are believed).
        if view == .front { frontYaw = min(max(reading?.yaw ?? 0, -8), 8) }
        // The first side shot settles which side that was; the last one is then the other side.
        if view == .side, firstSide == nil, let yaw = reading?.yaw, abs(yaw - frontYaw) > 8 { firstSide = yaw > frontYaw ? 1 : -1 }
        let first = (firstSide ?? 1) > 0 ? "sol" : "sag", second = (firstSide ?? 1) > 0 ? "sag" : "sol"
        let label: String
        switch view {
        case .front: label = "on"
        case .side: label = first
        case .otherSide: label = second
        }
        shooting = stepPart
        holdBegan = nil
        lastRight = nil
        restUntil = Date().addingTimeInterval(1.2)      // time to see the part fill and start turning
        camera.capture(label: label)                    // file names: 01_on, 02_sol, 03_sag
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
        .onChange(of: camera.isCapturing) { _, capturing in
            if !capturing { shooting = nil }
        }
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
        if camera.isCapturing { return Theme.good }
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
        .accessibilityLabel(done ? "Üç fotoğrafın hepsi çekildi" : "Fotoğraf \(taken + 1) / \(Self.viewCount)")
    }

    /// The camera picture in a circle with the ring of lines round it.
    private var scanner: some View {
        GeometryReader { geometry in
            let margin: CGFloat = 12 + ScanRing.long + ScanRing.badge
            let diameter = max(min(geometry.size.width - 2 * (margin + 16), geometry.size.height - 2 * margin), 120)
            ZStack {
                ScanRing(done: doneParts, wanted: wantedParts, holding: holdingPart, progress: fill,
                         marker: done ? nil : turn.map(ScanRing.marker(turn:)), innerRadius: diameter / 2 + 12)
                    .frame(width: diameter + 2 * margin, height: diameter + 2 * margin)
                    .animation(.easeInOut(duration: 0.25), value: doneParts)
                    .animation(.linear(duration: 0.7), value: camera.burstTaken)        // a photo takes about that long
                    .animation(.linear(duration: 0.7), value: camera.isCapturing)
                    .animation(.easeInOut(duration: 0.25), value: wantedParts)
                    .animation(.linear(duration: 0.14), value: turn)
                Group {
                    if camera.problem != nil {
                        unavailable
                    } else {
                        CameraPreview(session: camera.session)
                        HStack {
                            if hintSides.contains(.left) { TurnHint(toLeft: true).transition(.opacity) }
                            Spacer()
                            if hintSides.contains(.right) { TurnHint(toLeft: false).transition(.opacity) }
                        }
                        .padding(.horizontal, 18)
                        .animation(.easeInOut(duration: 0.3), value: hintSides)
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
                    HStack(spacing: 8) {
                        ForEach(camera.shots.prefix(Self.viewCount), id: \.self) { shot in
                            PhotoThumbnail(url: camera.sessionFolder?.appendingPathComponent(shot + ".jpg"))
                                .frame(width: 54, height: 72)
                                .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                        }
                    }
                    Button { if let folder = camera.sessionFolder { onFinish(folder) } } label: { Label("Avatarı oluştur", systemImage: "sparkles") }
                        .buttonStyle(PrimaryButtonStyle())
                    Button("Baştan çek") {
                        camera.discardSession()
                        camera.newSession()
                        firstSide = nil
                        frontYaw = 0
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
                    Text(camera.guide.available ? "Beyaz noktayı parlak çizgilere getirip durun; fotoğraf kendiliğinden çekilir" : "Bu cihazda canlı ölçüm yok")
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
