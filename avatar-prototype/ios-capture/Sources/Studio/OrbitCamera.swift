import Foundation

/// The camera led round the avatar by hand: a finger's drag turns it all the way round him and over him, two fingers bring it nearer or
/// further, and let go it runs on a little and comes to rest. What the hand asks for is followed softly, so nothing jumps.
/// Used from the main thread, where the pictures are asked for too.
final class OrbitCamera {
    struct View: Equatable {
        var yaw = 0.0                       // degrees round him, on top of the card's turn
        var pitch = 0.0                     // degrees down, on top of the scene's own view
        var zoom = 1.0                      // times the card's distance
        var led = 0.0                       // 0...1: how far the camera is the hand's (its own slow sway gives way)
    }

    /// How near and how far it may come: the head alone, or a body's views, whose nearest is his face.
    var body = BodyView.off { didSet { if body != oldValue { reset(at: wanted) } } }
    private(set) var shown = View()
    private var wanted = View()
    private var speed = (yaw: 0.0, pitch: 0.0)      // degrees a second, after the finger has left
    private var held = false
    private var last: Double?

    private var nearest: Double {
        switch body {
        case .off, .face: 0.55
        case .half: 0.42
        case .whole: 0.2
        }
    }
    private var furthest: Double { body == .off || body == .face ? 1.6 : 1.3 }

    /// How far the camera looks from his middle to his face.
    static func towardsFace(_ zoom: Double, body: BodyView) -> Double {
        let from: Double, to: Double
        switch body {
        case .off, .face: return 0
        case .half: (from, to) = (0.95, 0.45)
        case .whole: (from, to) = (0.9, 0.3)
        }
        let x = min(max((from - zoom) / (from - to), 0), 1)
        return x * x * (3 - 2 * x)
    }
    var towardsFace: Double { Self.towardsFace(shown.zoom, body: body) }
    var isLed: Bool { wanted.led > 0 }

    /// The finger moved: by how much, as shares of the view's width. He turns with the finger.
    func drag(dx: Double, dy: Double) {
        held = true
        speed = (0, 0)
        wanted.led = 1
        wanted.yaw -= dx * 220
        wanted.pitch = bounded(wanted.pitch + dy * 130)
    }

    /// The finger left, so fast (shares of the width a second).
    func release(dx: Double, dy: Double) {
        held = false
        speed = (min(max(-dx * 220, -540), 540), min(max(dy * 130, -200), 200))
    }

    func pinch(by scale: Double) {
        guard scale > 0 else { return }
        wanted.led = 1
        wanted.zoom = min(max(wanted.zoom / scale, nearest), furthest)
        wanted.pitch = bounded(wanted.pitch)
    }

    /// Back to where the scene has it, the short way round.
    func reset() { reset(at: View()) }

    private func reset(at view: View) {
        speed = (0, 0)
        let turns = (shown.yaw / 360).rounded() * 360
        shown.yaw -= turns
        wanted.yaw = view.led > 0 ? view.yaw - turns : 0
        wanted.pitch = view.led > 0 ? bounded(view.pitch) : 0
        wanted.zoom = 1
        wanted.led = view.led
    }

    /// Looking up from below only from near: from afar the floor would be in the way.
    private func bounded(_ pitch: Double) -> Double {
        min(max(pitch, -4 - 22 * (body == .off || body == .face ? 0.7 : Self.towardsFace(wanted.zoom, body: body))), 62)
    }

    /// The camera now.
    @discardableResult
    func step(to time: Double) -> View {
        let dt = min(max(time - (last ?? time), 0), 0.1)
        last = time
        if !held, speed.yaw != 0 || speed.pitch != 0 {
            wanted.yaw += speed.yaw * dt
            wanted.pitch = bounded(wanted.pitch + speed.pitch * dt)
            let slower = exp(-dt / 0.38)
            speed = (speed.yaw * slower, speed.pitch * slower)
            if abs(speed.yaw) + abs(speed.pitch) < 0.5 { speed = (0, 0) }
        }
        let near = 1 - exp(-dt / (held ? 0.055 : 0.13)), slowly = 1 - exp(-dt / 0.35)
        shown.yaw += near * (wanted.yaw - shown.yaw)
        shown.pitch += near * (wanted.pitch - shown.pitch)
        shown.zoom += (1 - exp(-dt / 0.09)) * (wanted.zoom - shown.zoom)
        shown.led += slowly * (wanted.led - shown.led)
        return shown
    }
}
