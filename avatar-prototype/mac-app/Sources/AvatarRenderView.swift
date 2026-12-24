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
    private var zoomShown = 1.0
    var inputs = FaceInputs()
    /// The camera was led by hand.
    var onLed: (() -> Void)?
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
        inputs.orbit.body = body
        if onlyFraming { placeCamera() } else { rebuild() }
    }

    /// The camera's distance alone, while its slider is dragged or the window changes its shape: nothing is loaded again.
    private func placeCamera() {
        let (w, h) = pixelSize()
        zoomShown = inputs.orbit.shown.zoom
        let camera = AvatarScene.distances(sceneMetres: AvatarScene.sceneMetres(scene), framing: framing * zoomShown, width: w, height: h, body: body)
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
        placeCamera()                                   // (as near as the hand had it)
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
        if abs(inputs.orbit.shown.zoom - zoomShown) > 0.0005 { placeCamera() }
        _ = renderer.draw()
        driver.count(from: began, renderer, inputs: inputs)
    }

    // MARK: the camera led by hand

    // As on the iPhone (AvatarMetalView): the mouse's drag, or two fingers on the trackpad, turn it round him; the pinch or the mouse's wheel
    // brings it nearer; a double click puts it back.
    private var grabbed: NSPoint?                       // where the mouse was last, while its button is down
    private var moved = false
    private var trail: [(at: Double, dx: Double, dy: Double)] = []      // the hand's last movements, for how fast it let go

    override var mouseDownCanMoveWindow: Bool { false }
    override func resetCursorRects() { addCursorRect(bounds, cursor: .openHand) }

    /// By so many points, to the right and down.
    private func lead(_ dx: Double, _ dy: Double, at time: Double) {
        let width = Double(max(min(bounds.width, bounds.height), 1))
        trail.removeAll { time - $0.at > 0.08 }
        trail.append((time, dx / width, dy / width))
        inputs.orbit.drag(dx: dx / width, dy: dy / width)
        onLed?()
    }

    private func letGo(at time: Double) {
        let last = trail.filter { time - $0.at <= 0.08 }
        trail = []
        // (over at least two pictures' time: a single movement tells no speed)
        let since = max(time - (last.first?.at ?? time), 1 / 30)
        inputs.orbit.release(dx: last.reduce(0) { $0 + $1.dx } / since, dy: last.reduce(0) { $0 + $1.dy } / since)
    }

    /// A hand laid on it stops the camera where it is still running on.
    private func hold() {
        trail = []
        if inputs.orbit.isLed { inputs.orbit.drag(dx: 0, dy: 0) }
    }

    private func nearer(by scale: Double) {
        inputs.orbit.pinch(by: scale)
        onLed?()
    }

    override func mouseDown(with event: NSEvent) {
        window?.makeFirstResponder(nil)                 // what was being typed is done: the keys are his again (GameKeys)
        grabbed = event.locationInWindow
        moved = false
        hold()
        NSCursor.closedHand.set()
    }

    override func mouseDragged(with event: NSEvent) {
        guard let from = grabbed else { return }
        let to = event.locationInWindow
        grabbed = to
        if to != from { moved = true }
        lead(to.x - from.x, from.y - to.y, at: event.timestamp)
    }

    override func mouseUp(with event: NSEvent) {
        guard grabbed != nil else { return }
        grabbed = nil
        NSCursor.openHand.set()
        letGo(at: event.timestamp)
        if event.clickCount == 2, !moved { inputs.orbit.reset() }
    }

    override func magnify(with event: NSEvent) { nearer(by: 1 + event.magnification) }
    override func smartMagnify(with event: NSEvent) { inputs.orbit.reset() }

    override func scrollWheel(with event: NSEvent) {
        guard event.momentumPhase.isEmpty else { return }       // it runs on by itself (OrbitCamera)
        // A wheel, or anything with the command key: nearer and further.
        if event.phase.isEmpty || event.modifierFlags.contains(.command) {
            let steps = min(max(event.scrollingDeltaY / (event.hasPreciseScrollingDeltas ? 12 : 1), -3), 3)
            if steps != 0 { nearer(by: pow(1.08, steps)) }
            return
        }
        switch event.phase {
        case .mayBegin, .began: hold()
        case .ended, .cancelled: letGo(at: event.timestamp); return
        default: break
        }
        if event.scrollingDeltaX != 0 || event.scrollingDeltaY != 0 { lead(event.scrollingDeltaX, event.scrollingDeltaY, at: event.timestamp) }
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
    var onLed: () -> Void = {}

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
        view.onLed = onLed
        view.show(avatarFolder: avatarFolder, scene: scene, framing: framing, body: body)
    }
}
