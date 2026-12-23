import SwiftUI
import UIKit
import UniformTypeIdentifiers

/// Builds render jobs for the shared Filament renderer and shows the avatar, off screen or live.
enum AvatarScene {
    static let scenes: [(key: String, label: String)] = [("ofis", "Ofis"), ("ev", "Ev"), ("dis", "Dış mekân"), ("studyo", "Stüdyo")]
    /// The Mac's 3D places (tools/make_places.py) are not on the phones yet.
    static let places: [(key: String, label: String)] = []
    static func label(_ scene: String) -> String { scenes.first { $0.key == scene }?.label ?? scene }
    static func isPlace(_ scene: String) -> Bool { false }

    /// Blendshape names in the order the avatar's morph targets are stored.
    static let blendshapeNames: [String] = {
        guard let url = Bundle.main.url(forResource: "blendshapes", withExtension: "txt"),
              let text = try? String(contentsOf: url, encoding: .utf8) else { return [] }
        return text.split(whereSeparator: \.isNewline).map(String.init)
    }()

    /// The job for an avatar folder written by avc_write_avatar, lit by one of the bundled scenes.
    /// framing: how far the camera stands from the head, in the scene's own distances (1: its close view of the face).
    /// clay: the skin without the photographs, in one plain colour, so that the head's shape is seen on its own.
    static func jobText(avatarFolder: URL, scene: String, width: Int, height: Int, framing: Double = 1, clay: Bool = false) throws -> String {
        guard let resources = Bundle.main.resourcePath,
              let sceneURL = Bundle.main.url(forResource: scene, withExtension: "scene") else {
            throw AvatarPipeline.Failure.message("Sahne dosyası uygulama paketinde yok: \(scene)")
        }
        let sceneText = try String(contentsOf: sceneURL, encoding: .utf8).replacingOccurrences(of: "{res}", with: resources)
        // The avatar's own lines carry the paths of the moment it was written; the app's
        // folders move between installs, so point them at where the files are now.
        var avatarLines: [String] = []
        for line in try String(contentsOf: avatarFolder.appendingPathComponent("avatar.job"), encoding: .utf8).split(whereSeparator: \.isNewline) {
            var fields = line.split(separator: " ").map(String.init)
            switch fields.first {
            case "dir": avatarLines.append("dir \(avatarFolder.path)")
            case "static": avatarLines.append("static \(resources)")
            case "lens": continue                                  // the view sets the camera
            case "part" where clay && fields.count > 9 && fields[2] == "skin":
                // part <name> <material> <first index> <index count> <r> <g> <b> <roughness> <texture> ...
                fields[5...7] = ["0.74", "0.74", "0.76"]
                fields[9] = "-"
                avatarLines.append(fields.prefix(10).joined(separator: " ") + " 0 0")
            case "part" where fields.count > 9 && fields[9] != "-":
                fields[9] = avatarFolder.appendingPathComponent((fields[9] as NSString).lastPathComponent).path
                avatarLines.append(fields.joined(separator: " "))
            default: avatarLines.append(String(line))
            }
        }
        // The scenes frame the head for a picture about as wide as it is tall. In a tall, narrow view the
        // same lens would cut the ears off, so the camera steps back (stepBack) to keep the head's width.
        var camera: [String] = []
        let back = framing * stepBack(width: width, height: height)
        if back != 1, let lens = sceneText.split(whereSeparator: \.isNewline).first(where: { $0.hasPrefix("lens ") }) {
            let fields = lens.split(separator: " ").compactMap { Double($0) }
            if fields.count == 3 {
                camera = [String(format: "lens %.1f %.3f %.1f", fields[0], fields[1] * back, fields[2])]
            }
        }
        return (["materials \(resources)", "size \(width) \(height)", "msaa 4"] + [sceneText] + camera + avatarLines).joined(separator: "\n") + "\n"
    }

    /// How many times further back the camera stands in a view of this size, to keep the head's width in it.
    static func stepBack(width: Int, height: Int) -> Double {
        let aspect = Double(width) / Double(max(height, 1))
        return aspect < 0.72 ? min(0.72 / aspect, 1.6) : 1
    }

    static func weights(_ named: [String: Float]) -> [Float] {
        blendshapeNames.map { named[$0] ?? 0 }
    }

    /// Three test frames side by side (neutral, talking smile from the left, blink from the right),
    /// the same as tools/render_device_avatar.py draws on the Mac. Returns RGBA8 and its size.
    static func testSheet(avatarFolder: URL, scene: String = "ev", side: Int = 640) throws -> (pixels: [UInt8], width: Int, height: Int) {
        let frames: [(yaw: Float, weights: [String: Float])] = [
            (0, [:]), (28, ["jawOpen": 0.5, "mouthSmileLeft": 0.6, "mouthSmileRight": 0.6]), (-25, ["eyeBlinkLeft": 1, "eyeBlinkRight": 1]),
        ]
        let renderer = AvatarFilament(offscreenWithWidth: Int32(side), height: Int32(side))
        if let problem = renderer.loadJob(try jobText(avatarFolder: avatarFolder, scene: scene, width: side, height: side)) {
            throw AvatarPipeline.Failure.message("Çizim hazırlanamadı: \(problem)")
        }
        var sheet = [UInt8](repeating: 255, count: side * frames.count * side * 4)
        for (index, frame) in frames.enumerated() {
            let w = weights(frame.weights)
            renderer.setWeights(w, count: Int32(w.count))
            renderer.setYaw(frame.yaw)
            guard let data = renderer.drawAndReadRGBA(), data.count == side * side * 4 else {
                throw AvatarPipeline.Failure.message("Kare okunamadı.")
            }
            data.withUnsafeBytes { src in
                for y in 0..<side {
                    let from = src.baseAddress!.advanced(by: y * side * 4)
                    sheet.withUnsafeMutableBytes { $0.baseAddress!.advanced(by: (y * side * frames.count + index * side) * 4).copyMemory(from: from, byteCount: side * 4) }
                }
            }
        }
        return (sheet, side * frames.count, side)
    }

    /// A small picture of the avatar itself (resting face, from the front), kept next to it as
    /// thumb.png for the list of avatars.
    static func writeThumbnail(avatarFolder: URL, scene: String = "ev", width: Int = 480, height: Int = 600, to file: URL? = nil) throws {
        let renderer = AvatarFilament(offscreenWithWidth: Int32(width), height: Int32(height))
        if let problem = renderer.loadJob(try jobText(avatarFolder: avatarFolder, scene: scene, width: width, height: height)) {
            throw AvatarPipeline.Failure.message("Çizim hazırlanamadı: \(problem)")
        }
        let w = weights([:])
        renderer.setWeights(w, count: Int32(w.count))
        renderer.setYaw(0)
        _ = renderer.drawAndReadRGBA()                   // uploads and shadow maps settle
        guard let data = renderer.drawAndReadRGBA(), data.count == width * height * 4 else {
            throw AvatarPipeline.Failure.message("Kare okunamadı.")
        }
        savePNG(rgba: [UInt8](data), width: width, height: height, to: file ?? avatarFolder.appendingPathComponent("thumb.png"))
    }

    /// How fast the phone draws the animated avatar off screen (no display, so no 60 Hz cap):
    /// `frames` frames with changing blendshapes and camera, each one waited for until the GPU
    /// has finished it. That is slower than normal drawing, where frames overlap, so the real
    /// rate is at least this.
    static func drawingSpeed(avatarFolder: URL, scene: String = "ev", width: Int, height: Int, frames: Int = 300) throws -> (drawn: Int, seconds: Double) {
        let renderer = AvatarFilament(offscreenWithWidth: Int32(width), height: Int32(height))
        if let problem = renderer.loadJob(try jobText(avatarFolder: avatarFolder, scene: scene, width: width, height: height)) {
            throw AvatarPipeline.Failure.message("Çizim hazırlanamadı: \(problem)")
        }
        _ = renderer.drawAndReadRGBA()                   // uploads and shadow maps settle before timing
        let started = CFAbsoluteTimeGetCurrent()
        var drawn = 0
        for i in 0..<frames {
            let t = Float(i) / 30
            let w = weights(["jawOpen": max(0, sin(t * 3.1)) * 0.35, "eyeBlinkLeft": i % 90 < 4 ? 1 : 0, "eyeBlinkRight": i % 90 < 4 ? 1 : 0])
            renderer.setWeights(w, count: Int32(w.count))
            renderer.setYaw(18 * sin(t * 0.5))
            renderer.drawAndWait()
            drawn += 1
        }
        return (drawn, CFAbsoluteTimeGetCurrent() - started)
    }

    static func savePNG(rgba: [UInt8], width: Int, height: Int, to url: URL) {
        let data = Data(rgba)
        guard let provider = CGDataProvider(data: data as CFData),
              let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
                                  space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipLast.rawValue),
                                  provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent),
              let destination = CGImageDestinationCreateWithURL(url as CFURL, "public.png" as CFString, 1, nil) else { return }
        CGImageDestinationAddImage(destination, image, nil)
        CGImageDestinationFinalize(destination)
    }
}

/// A view backed by a Metal layer that Filament draws the avatar into, every screen refresh.
final class AvatarMetalView: UIView {
    override class var layerClass: AnyClass { CAMetalLayer.self }

    private var renderer: AvatarFilament?
    private var link: CADisplayLink?
    private var started = CACurrentMediaTime()
    private var avatarFolder: URL?
    private var scene = "ev"
    private var framing = 1.0
    private var clay = false
    private var pendingRebuild: DispatchWorkItem?
    private var loadedStepBack = 1.0
    /// What is drawn over the avatar: nothing, a dot where each blendshape acts, or every value as a bar.
    var overlay = FaceOverlay.none {
        didSet { if overlay == .none { overlayView.update(kind: .none, names: [], values: [], anchors: []) } }
    }
    private let overlayView = FaceOverlayView()
    private var anchorBuffer: [Float] = []
    private(set) var problem: String? {
        didSet { showProblem() }
    }
    private let problemLabel = UILabel()
    /// What the avatar does: the speech, the person's own face while it is followed, the feeling, the head, the light.
    var inputs = FaceInputs()
    private let driver = AvatarDriver()
    private var liveShown = false
    /// What the mesh is made of, when it is first shown for this avatar.
    var onMesh: (([MeshPart]) -> Void)? {
        get { driver.onMesh }
        set { driver.onMesh = newValue }
    }
    /// The scene's own light (SceneLight.values) each time the avatar is loaded, for the light card.
    var onLighting: (([Float]) -> Void)?
    /// Called for every screen refresh with whether a frame was drawn and the refresh's time (for measuring).
    var onFrame: ((Bool, CFTimeInterval) -> Void)?
    /// `-perf` and `-drawlog`: print once a second how late a frame reaches the screen (DRAW lines).
    static let logsLateness = CommandLine.arguments.contains("-perf") || CommandLine.arguments.contains("-drawlog")
    private var latenessSecond = -1

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = .black                    // until the first frame, and if drawing fails
        problemLabel.textColor = UIColor(white: 1, alpha: 0.8)
        problemLabel.font = .preferredFont(forTextStyle: .footnote)
        problemLabel.numberOfLines = 0
        problemLabel.textAlignment = .center
        problemLabel.isHidden = true
        addSubview(problemLabel)
        overlayView.isHidden = true
        addSubview(overlayView)
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    /// What went wrong, where the avatar would be, instead of an empty picture.
    private func showProblem() {
        problemLabel.text = problem.map { "Avatar çizilemedi\n\($0)" }
        problemLabel.isHidden = problem == nil
        setNeedsLayout()
    }

    func show(avatarFolder: URL, scene: String, framing: Double = 1, clay: Bool = false) {
        guard avatarFolder != self.avatarFolder || scene != self.scene || framing != self.framing || clay != self.clay || renderer == nil else { return }
        // The camera's distance is in the job the renderer is built from: a new distance means the avatar loaded again.
        // While its slider is dragged, only once it has stood still for a quarter of a second (as in the Mac app).
        let onlyFraming = renderer != nil && avatarFolder == self.avatarFolder && scene == self.scene && clay == self.clay
        if scene != self.scene { inputs.lighting = nil }     // another scene: its own light until the light card says otherwise
        self.avatarFolder = avatarFolder
        self.scene = scene
        self.framing = framing
        self.clay = clay
        pendingRebuild?.cancel()
        if onlyFraming {
            let work = DispatchWorkItem { [weak self] in self?.rebuild() }
            pendingRebuild = work
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.25, execute: work)
        } else {
            rebuild()
        }
    }

    private func pixelSize() -> (Int, Int) {
        let scale = window?.screen.scale ?? UIScreen.main.scale
        return (max(Int(bounds.width * scale), 16), max(Int(bounds.height * scale), 16))
    }

    private func rebuild() {
        // Only on screen: a view that has been taken off it can still be laid out, and an engine made then was never freed (the
        // display link holds on to the view), so that it went on taking some 380 MB while the next avatar was being made.
        guard window != nil, let avatarFolder, bounds.width > 1, bounds.height > 1, let metal = layer as? CAMetalLayer else { return }
        link?.invalidate()
        renderer = nil                                   // one engine at a time
        let (w, h) = pixelSize()
        loadedStepBack = AvatarScene.stepBack(width: w, height: h)
        metal.drawableSize = CGSize(width: w, height: h)
        metal.isOpaque = true
        let fresh = AvatarFilament(layer: metal, width: Int32(w), height: Int32(h))
        do {
            problem = fresh.loadJob(try AvatarScene.jobText(avatarFolder: avatarFolder, scene: scene, width: w, height: h, framing: framing, clay: clay))
        } catch {
            problem = error.localizedDescription
        }
        guard problem == nil else { return }
        var lipGap: Float = 0, lipDose: Float = 0
        fresh.lipGap(&lipGap, dose: &lipDose)
        print(String(format: "AVATAR lips at rest %.2f mm apart; mouthClose added to every pose %.4f", lipGap, lipDose))
        renderer = fresh
        driver.loaded(fresh)
        var own = [Float](repeating: 0, count: 9)
        fresh.lighting(into: &own)
        onLighting?(own)
        started = CACurrentMediaTime()
        link = CADisplayLink(target: self, selector: #selector(step))
        // 60 frames a second at most, on every iPhone: the Android app asks its display for the same
        // (AvatarView.DEFAULT_FRAME_RATE), so that the two draw alike. (An iPhone 13's display gives 60 anyway; one
        // with a 120 Hz display would, without this, be held to 60 only by the system's default for apps.)
        link?.preferredFrameRateRange = CAFrameRateRange(minimum: 30, maximum: 60, preferred: 60)
        link?.add(to: .main, forMode: .common)
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        problemLabel.frame = bounds.insetBy(dx: 24, dy: 24)
        overlayView.frame = bounds
        // The callouts start below what the screen puts on top of the avatar: the buttons and the chips, and on the right
        // the camera's small picture while the person's face is followed.
        overlayView.topLeft = safeAreaInsets.top + 92
        overlayView.topRight = safeAreaInsets.top + (inputs.live != nil ? 212 : 92)
        guard let metal = layer as? CAMetalLayer else { return }
        let (w, h) = pixelSize()
        if renderer == nil || abs(AvatarScene.stepBack(width: w, height: h) - loadedStepBack) > 0.02 {
            rebuild()                                    // (a narrower or wider view: the camera's distance is in the job)
        } else if Int(metal.drawableSize.width) != w || Int(metal.drawableSize.height) != h {
            metal.drawableSize = CGSize(width: w, height: h)
            renderer?.resize(toWidth: Int32(w), height: Int32(h))
        }
    }

    /// Every screen refresh: what the avatar does at this moment is AvatarDriver's, as in the Mac app.
    @objc private func step() {
        guard let renderer else { return }
        let began = CACurrentMediaTime()
        let t = began - started
        if (inputs.live != nil) != liveShown {           // the camera's small picture came or went: the callouts move
            liveShown = inputs.live != nil
            setNeedsLayout()
        }
        let w = driver.pose(renderer, inputs: inputs, at: t)
        if let live = inputs.live, live.recording { live.noteAvatar(w) }
        let drawn = renderer.draw()
        driver.count(from: began, renderer, drawn: drawn, inputs: inputs)
        if AvatarMetalView.logsLateness, Int(t) != latenessSecond {       // once a second: how far behind its weights the picture is
            latenessSecond = Int(t)
            var late = [Double](repeating: -1, count: 4)
            renderer.lateness(into: &late)
            let ms = late.map { $0 < 0 ? -1 : $0 * 1000 }      // -1: the system does not say (iOS does not report when a frame is shown)
            let stats = inputs.frameStats
            print(String(format: "DRAW a frame is taken up %.0f ms after it is asked for, sent after %.0f, finished by the GPU after %.0f, shown after %.0f; %.0f pictures of the avatar in the last second, %.1f ms of the processor each",
                         ms[0], ms[1], ms[2], ms[3], stats.fps, stats.stepMS))
        }
        if overlay != .none {
            // Where each blendshape acts, in the picture just drawn (same weights, same camera).
            if anchorBuffer.count != w.count * 3 { anchorBuffer = [Float](repeating: 0, count: w.count * 3) }
            _ = renderer.anchors(into: &anchorBuffer, shapes: Int32(w.count))
            overlayView.update(kind: overlay, names: AvatarScene.blendshapeNames, values: w, anchors: anchorBuffer)
        }
        onFrame?(drawn, link?.timestamp ?? CACurrentMediaTime())
    }

    /// Back on screen (e.g. after a screen pushed on top was closed): the engine was freed on the way out.
    override func didMoveToWindow() {
        super.didMoveToWindow()
        if window != nil, renderer == nil { rebuild() }
    }

    override func willMove(toWindow newWindow: UIWindow?) {
        super.willMove(toWindow: newWindow)
        if newWindow == nil {                            // leaving the screen: stop drawing and free the engine
            pendingRebuild?.cancel()
            link?.invalidate()
            link = nil
            renderer = nil
        }
    }
}

struct AvatarLiveView: UIViewRepresentable {
    let avatarFolder: URL
    let scene: String
    var framing = 1.0
    let inputs: FaceInputs
    var overlay = FaceOverlay.none
    var clay = false
    var onLighting: ([Float]) -> Void = { _ in }
    var onMesh: ([MeshPart]) -> Void = { _ in }

    func makeUIView(context: Context) -> AvatarMetalView { AvatarMetalView() }

    func updateUIView(_ view: AvatarMetalView, context: Context) {
        view.inputs = inputs
        view.overlay = overlay
        view.onLighting = onLighting
        view.onMesh = onMesh
        view.show(avatarFolder: avatarFolder, scene: scene, framing: framing, clay: clay)
    }
}
