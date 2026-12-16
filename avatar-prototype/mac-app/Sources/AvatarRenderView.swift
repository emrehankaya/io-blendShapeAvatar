import AppKit
import QuartzCore
import SwiftUI

/// What the face does at each moment, for the view to draw: the inputs of the shared controller.
final class FaceInputs {
    var speech: SpeechPlayback?
    var live: LiveCamera?
    var sway = true                   // the camera turns slowly round the head while nothing else moves it
    var manualYaw: Float = 0          // degrees, added to the camera's turn
    /// The head turned on the neck by hand (yaw, pitch, roll in degrees; AvatarFilament setHeadYaw), added to the
    /// person's own head pose while the camera follows their face.
    var manualHead: [Float] = [0, 0, 0]
    var followHead = true             // the person's head turns the avatar's head (not the camera)
    /// The head moves by itself as it talks: the same slow, unequal waves as tools/avatar_video.py --head (up to 40
    /// degrees to the sides, 18 of nodding, 12 of tilt), times `headMotionAmount`; a third of that while it is silent.
    var headMotion = true
    var headMotionAmount: Float = 1
    /// The scene's light as set in the lighting panel (SceneLight.values), or nil for the scene file's own light.
    /// Applied when `lightingStamp` changes.
    var lighting: [Float]?
    var lightingStamp = 0
    /// Shapes given a weight by hand in the blendshape panel (shape index → weight), put in place of what the speech,
    /// the live face and the blinks give for them.
    var manual: [Int: Float] = [:]
    /// Only the shapes set by hand are drawn: every other weight is 0.
    var manualOnly = false
    /// The weights drawn last, for the panel that shows them.
    private(set) var lastWeights: [Float] = []
    /// How the avatar was drawn over the last second, for the performance card.
    var frameStats = FrameStats()
    fileprivate func note(_ w: [Float]) { lastWeights = w }
}

/// The avatar, drawn live by the shared Filament renderer into a Metal layer, one frame per screen refresh. The same
/// steps as the iPhone app's AvatarMetalView: the shared controller gives the face for the moment (the speech take at
/// the sound's time, the person's own face while the camera follows it, blinks on top), the renderer draws it.
final class AvatarNSView: NSView {
    private var renderer: (any AvatarDrawing)?
    private var link: CADisplayLink?
    private var started = CACurrentMediaTime()
    private var avatarFolder: URL?
    private var scene = "ofis"
    private var style = ""
    var stamp = 0
    private var framing = 1.25
    private let controller = FaceController(shapeNames: AvatarScene.blendshapeNames)
    var inputs = FaceInputs()
    private var speechShown: SpeechPlayback?
    private var liveStamp = -1
    private var headShown: [Float] = [0, 0, 0]       // the person's head pose, smoothed
    private var motionShown: Float = 0               // how much of the head's own motion is on (eases in and out)
    private var restStamp = -1
    private var lightingShown = -1
    // The last second's frames, for inputs.frameStats.
    private var framesCounted = 0, stepSeconds = 0.0, gpuSeconds = 0.0, gpuCounted = 0
    private var countedSince = CACurrentMediaTime()
    var onProblem: ((String?) -> Void)?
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

    /// Draws the avatar anew though nothing the caller names has changed (its files have: the hero made again).
    func again() { if renderer != nil { rebuild() } }

    func show(avatarFolder: URL, scene: String, style: String, framing: Double) {
        guard avatarFolder != self.avatarFolder || scene != self.scene || style != self.style || framing != self.framing || renderer == nil else { return }
        // The camera's distance is in the job the renderer is built from, so a new distance means a new renderer
        // (the avatar loaded again, about a third of a second). While the distance slider is dragged that happened at
        // every step: 27 frames a second and the app's memory up to 705 MB (14 Dec 2026). Only the distance
        // changing: build once it has stood still for a quarter of a second.
        let onlyFraming = renderer != nil && avatarFolder == self.avatarFolder && scene == self.scene && style == self.style
        if scene != self.scene { inputs.lighting = nil }     // another scene: its own light until the panel says otherwise
        self.avatarFolder = avatarFolder
        self.scene = scene
        self.style = style                                  // the job takes it from the avatar's folder (AvatarScene.style)
        self.framing = framing
        pendingRebuild?.cancel()
        if onlyFraming {
            let work = DispatchWorkItem { [weak self] in self?.rebuild() }
            pendingRebuild = work
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.25, execute: work)
        } else {
            rebuild()
        }
    }
    private var pendingRebuild: DispatchWorkItem?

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
        let isHero = style == Hero.style
        let fresh: any AvatarDrawing = isHero ? HeroFilament(layer: metal, width: Int32(w), height: Int32(h)) : AvatarFilament(layer: metal, width: Int32(w), height: Int32(h))
        var problem: String?
        do {
            problem = fresh.loadJob(isHero ? try AvatarScene.heroJob(avatarFolder: avatarFolder, scene: scene, width: w, height: h, framing: framing)
                                           : try AvatarScene.jobText(avatarFolder: avatarFolder, scene: scene, width: w, height: h, framing: framing))
        } catch {
            problem = error.localizedDescription
        }
        onProblem?(problem)
        guard problem == nil else { return }
        renderer = fresh
        // How far each shape parts this avatar's lips, for lips bared over shut teeth in the live face.
        let shapes = AvatarScene.blendshapeNames.count
        var lipOpening = [Float](repeating: 0, count: shapes)
        controller.setLiveLipOpening(Int(fresh.lipOpening(into: &lipOpening, shapes: Int32(shapes))) == shapes ? lipOpening : [])
        // And how much of its upper teeth each shape uncovers, to show as much of them as the person does.
        var upperTeeth = [Float](repeating: 0, count: shapes), upperRest: Float = 0
        let measured = Int(fresh.upperTeeth(into: &upperTeeth, shapes: Int32(shapes), rest: &upperRest)) == shapes
        controller.setLiveUpperTeeth(measured ? upperTeeth : [], rest: upperRest)
        started = CACurrentMediaTime()
        restStamp = -1
        var own = [Float](repeating: 0, count: 9)
        fresh.lighting(into: &own)
        onLighting?(own)
        lightingShown = -1                              // the light set by hand, if any, again on the new renderer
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
        }
    }

    @objc private func step() {
        guard let renderer else { return }
        let began = CACurrentMediaTime()
        defer { count(began, renderer) }
        let t = CACurrentMediaTime() - started
        if inputs.speech !== speechShown {
            speechShown = inputs.speech
            controller.setSpeech(speechShown?.take)
        }
        let live = inputs.live
        if let live, live.restStamp != restStamp {           // the person's resting face was measured (anew)
            restStamp = live.restStamp
            controller.setLiveGains(LiveCamera.avatarGains.merging(LiveCamera.lidGains(names: live.names, rest: live.rest)) { $1 },
                                    mirror: false)
            controller.setLiveSeal(LiveCamera.avatarLipSeal, most: LiveCamera.avatarLipSealMost, mirror: false)
            controller.setLiveRest(names: live.names, values: live.rest, mirror: false)
        }
        if let live, live.tracking, live.stamp != liveStamp {
            liveStamp = live.stamp
            controller.setLiveBrows(live.browRise, mirror: false)      // which brow is up, from the picture's points
            controller.setLiveLips(live.lipOpening)                    // how far the lips are apart, from the same points
            controller.setLiveTeeth(live.teeth)                        // and the teeth, from the picture's colours
            controller.setLive(names: live.names, values: live.values, mirror: false)
        }
        if inputs.lightingStamp != lightingShown {
            lightingShown = inputs.lightingStamp
            if let light = inputs.lighting, light.count == 9 { renderer.setLighting(light) }
        }
        var w = controller.weights(now: t, heard: speechShown?.currentSeconds)
        if !inputs.manual.isEmpty {
            if inputs.manualOnly { w = [Float](repeating: 0, count: w.count) }
            for (k, value) in inputs.manual where k < w.count { w[k] = value }
        }
        inputs.note(w)
        renderer.setWeights(w, count: Int32(w.count))
        // The slow sway gives way to the person's own head turn while the camera follows their face: the avatar turns its
        // head on its neck as the person does (or, with followHead off, the camera goes round it as on the phones).
        let followed = live?.tracking == true ? controller.liveActivity : 0
        let sway: Float = inputs.sway ? Float(12 * sin(t * 0.4)) : 0
        var person: [Float] = [0, 0, 0]
        if let live, live.tracking {
            let limits: [Float] = [80, 50, 40]
            for k in 0..<3 {
                let wanted = min(max(live.head[k] - live.restHead[k], -limits[k]), limits[k])
                headShown[k] += 0.5 * (wanted - headShown[k])        // the landmarks shake a little from picture to picture
                person[k] = headShown[k] * followed
            }
        }
        // The head's own motion: full while it speaks, a third while it is silent, none while the person's face leads.
        let speaking = speechShown?.isPlaying == true
        let wantedMotion: Float = inputs.headMotion ? inputs.headMotionAmount * (speaking ? 1 : 0.35) : 0
        motionShown += 0.03 * (wantedMotion - motionShown)
        let s = t, m = motionShown * (1 - followed)
        let own: [Float] = [
            Float(40 * sin(2 * .pi * s / 7.3 + 0.6) * (0.6 + 0.4 * sin(2 * .pi * s / 17.0))) * m,
            Float(18 * sin(2 * .pi * s / 5.1 + 1.9)) * m,
            Float(12 * sin(2 * .pi * s / 6.7 + 0.3)) * m,
        ]
        let hand = inputs.manualHead
        if inputs.followHead {
            renderer.setYaw(sway * (1 - followed) + inputs.manualYaw)
            renderer.setHeadYaw(person[0] + own[0] + hand[0], pitch: person[1] + own[1] + hand[1], roll: person[2] + own[2] + hand[2])
        } else {
            let turn = min(max(-(live?.yaw ?? 0), -40), 40)
            renderer.setYaw(sway * (1 - followed) + turn * followed + inputs.manualYaw)
            renderer.setHeadYaw(own[0] + hand[0], pitch: own[1] + hand[1], roll: own[2] + hand[2])
        }
        _ = renderer.draw()
    }

    /// One frame drawn: how long the processor took for it, and how long the GPU took to finish the last one known.
    private func count(_ began: CFTimeInterval, _ renderer: any AvatarDrawing) {
        let now = CACurrentMediaTime()
        framesCounted += 1
        stepSeconds += now - began
        var late = [Double](repeating: -1, count: 4)
        renderer.lateness(into: &late)
        if late[2] >= 0 { gpuSeconds += late[2]; gpuCounted += 1 }
        guard now - countedSince >= 1 else { return }
        inputs.frameStats = FrameStats(fps: Double(framesCounted) / (now - countedSince),
                                       stepMS: stepSeconds / Double(framesCounted) * 1000,
                                       gpuMS: gpuCounted > 0 ? gpuSeconds / Double(gpuCounted) * 1000 : 0)
        framesCounted = 0; stepSeconds = 0; gpuSeconds = 0; gpuCounted = 0
        countedSince = now
    }
}

struct AvatarCanvas: NSViewRepresentable {
    let avatarFolder: URL
    let scene: String
    let style: String
    var stamp = 0                     // counted up when the avatar's files were made anew
    var framing = 1.25
    let inputs: FaceInputs
    var onProblem: (String?) -> Void = { _ in }
    var onLighting: ([Float]) -> Void = { _ in }

    func makeNSView(context: Context) -> AvatarNSView {
        let view = AvatarNSView()
        view.inputs = inputs
        return view
    }

    func updateNSView(_ view: AvatarNSView, context: Context) {
        view.inputs = inputs
        view.onProblem = onProblem
        view.onLighting = onLighting
        view.show(avatarFolder: avatarFolder, scene: scene, style: style, framing: framing)
        if view.stamp != stamp { view.stamp = stamp; view.again() }
    }
}
