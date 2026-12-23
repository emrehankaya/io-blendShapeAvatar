import AppKit
import QuartzCore
import SwiftUI

/// The avatar, drawn live by the shared Filament renderer into a Metal layer, one frame per screen refresh. What it does
/// at each moment is AvatarDriver's, as in the iPhone app's AvatarMetalView.
final class AvatarNSView: NSView {
    private var renderer: AvatarFilament?
    private var link: CADisplayLink?
    private var started = CACurrentMediaTime()
    private var avatarFolder: URL?
    private var scene = "ofis"
    private var framing = 1.25
    private var body = BodyView.off
    private let driver = AvatarDriver()
    var inputs = FaceInputs()
    var onProblem: ((String?) -> Void)?
    /// What the mesh is made of, when it is first shown for this avatar.
    var onMesh: (([MeshPart]) -> Void)? {
        get { driver.onMesh }
        set { driver.onMesh = newValue }
    }
    /// The scene's own light (SceneLight.values) each time the avatar is loaded, for the lighting panel.
    var onLighting: (([Float]) -> Void)?

    override init(frame: NSRect) {
        super.init(frame: frame)
        wantsLayer = true
        layerContentsRedrawPolicy = .never
    }
    required init?(coder: NSCoder) { fatalError("not used") }

    override func makeBackingLayer() -> CALayer {
        let metal = CAMetalLayer()
        metal.isOpaque = true
        metal.pixelFormat = .bgra8Unorm
        return metal
    }

    func show(avatarFolder: URL, scene: String, framing: Double, body: BodyView) {
        guard avatarFolder != self.avatarFolder || scene != self.scene || framing != self.framing || body != self.body || renderer == nil else { return }
        let onlyFraming = renderer != nil && avatarFolder == self.avatarFolder && scene == self.scene && body == self.body
        if scene != self.scene { inputs.lighting = nil }     // another scene: its own light until the panel says otherwise
        self.avatarFolder = avatarFolder
        self.scene = scene
        self.framing = framing
        self.body = body
        if onlyFraming { placeCamera() } else { rebuild() }
    }

    /// The camera's distance alone, while its slider is dragged or the window changes its shape: nothing is loaded again.
    private func placeCamera() {
        let (w, h) = pixelSize()
        let camera = AvatarScene.distances(sceneMetres: AvatarScene.sceneMetres(scene), framing: framing, width: w, height: h, body: body)
        renderer?.setDistance(Float(camera.metres), shotTimes: Float(camera.times))
    }

    private func pixelSize() -> (Int, Int) {
        let scale = window?.backingScaleFactor ?? 2
        return (max(Int(bounds.width * scale), 16), max(Int(bounds.height * scale), 16))
    }

    private func rebuild() {
        guard let avatarFolder, window != nil, bounds.width > 1, bounds.height > 1, let metal = layer as? CAMetalLayer else { return }
        link?.invalidate()
        link = nil
        renderer = nil                                  // one engine at a time
        let (w, h) = pixelSize()
        metal.contentsScale = window?.backingScaleFactor ?? 2
        metal.drawableSize = CGSize(width: w, height: h)
        let fresh = AvatarFilament(layer: metal, width: Int32(w), height: Int32(h))
        var problem: String?
        do {
            problem = fresh.loadJob(try AvatarScene.jobText(avatarFolder: avatarFolder, scene: scene, width: w, height: h, framing: framing, body: body))
        } catch {
            problem = error.localizedDescription
        }
        onProblem?(problem)
        guard problem == nil else { return }
        renderer = fresh
        driver.loaded(fresh)
        started = CACurrentMediaTime()
        var own = [Float](repeating: 0, count: 9)
        fresh.lighting(into: &own)
        onLighting?(own)
        let link = displayLink(target: self, selector: #selector(step))
        // At most 60 frames a second, as on the phones (iPhone: 30 to 60; Android asks its display for 60 Hz): the
        // speech gives 30 frames a second, and a 120 Hz display drew twice the frames for nothing (14 Dec 2026).
        link.preferredFrameRateRange = CAFrameRateRange(minimum: 30, maximum: 60, preferred: 60)
        link.add(to: .main, forMode: .common)
        self.link = link
    }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        if window == nil {
            link?.invalidate()
            link = nil
            renderer = nil
        } else if renderer == nil {
            rebuild()
        }
    }

    override func layout() {
        super.layout()
        guard let metal = layer as? CAMetalLayer else { return }
        let (w, h) = pixelSize()
        if renderer == nil {
            rebuild()
        } else if Int(metal.drawableSize.width) != w || Int(metal.drawableSize.height) != h {
            metal.drawableSize = CGSize(width: w, height: h)
            renderer?.resize(toWidth: Int32(w), height: Int32(h))
            placeCamera()
        }
    }

    @objc private func step() {
        guard let renderer else { return }
        let began = CACurrentMediaTime()
        _ = driver.pose(renderer, inputs: inputs, at: began - started)
        _ = renderer.draw()
        driver.count(from: began, renderer, inputs: inputs)
    }
}

struct AvatarCanvas: NSViewRepresentable {
    let avatarFolder: URL
    let scene: String
    var framing = 1.25
    var body = BodyView.off
    let inputs: FaceInputs
    var onProblem: (String?) -> Void = { _ in }
    var onLighting: ([Float]) -> Void = { _ in }
    var onMesh: ([MeshPart]) -> Void = { _ in }

    func makeNSView(context: Context) -> AvatarNSView {
        let view = AvatarNSView()
        view.inputs = inputs
        return view
    }

    func updateNSView(_ view: AvatarNSView, context: Context) {
        view.inputs = inputs
        view.onProblem = onProblem
        view.onLighting = onLighting
        view.onMesh = onMesh
        view.show(avatarFolder: avatarFolder, scene: scene, framing: framing, body: body)
    }
}
