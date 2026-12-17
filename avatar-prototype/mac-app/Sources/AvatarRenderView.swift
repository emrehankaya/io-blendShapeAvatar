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
    /// The head moves with the speech while a sound file plays, in this style (the shared controller's head pose: nods on
    /// the stresses, turns and tilts, livelier from calm to super excited), times `headMotionAmount`; nil for a still head.
    /// While it is silent the mood's waiting moves the head instead.
    var headStyle: HeadStyle? = .happy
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
    var meshView = MeshView.off       // the avatar as it looks, or its mesh
    /// The feeling on the face and its idle life (the shared controller's mood), nil for none; applied when `moodStamp`
    /// changes.
    var mood: Mood? = .neutral
    var moodIntensity: Float = 1
    /// How slowly and how unevenly the face goes over from one feeling to another (FaceController.setMoodFeel).
    var moodPace: Float = 1
    var moodNoise: Float = 1
    var moodStamp = 0
    /// Where the waiting is (seconds into its two-minute round, and the round), nil without a mood; and what the round of
    /// the feeling shown does (FaceController.idleBeats), for the mood card. Set by the view as it draws.
    fileprivate(set) var idleClock: (seconds: Double, round: Int)?
    fileprivate(set) var idleBeats: [FaceController.IdleBeat] = []
    fileprivate(set) var idleBeatsOf: (mood: Int, round: Int)?
    /// The weights drawn last, for the panel that shows them.
    private(set) var lastWeights: [Float] = []
    /// How the avatar was drawn over the last second, for the performance card.
    var frameStats = FrameStats()
    fileprivate func note(_ w: [Float]) { lastWeights = w }
}

/// How the head moves while the avatar talks (AVC_HEAD_*, core/include/avatar_core_control.h).
enum HeadStyle: Int, CaseIterable, Identifiable {
    case calm = 0, happy, excited, superExcited
    var id: Int { rawValue }
    var name: String {
        switch self {
        case .calm: "Calm"
        case .happy: "Happy"
        case .excited: "Excited"
        case .superExcited: "Super Excited"
        }
    }
    var turkish: String {
        switch self {
        case .calm: "Sakin"
        case .happy: "Neşeli"
        case .excited: "Heyecanlı"
        case .superExcited: "Çok heyecanlı"
        }
    }
    var symbol: String {
        switch self {
        case .calm: "leaf"
        case .happy: "sun.max"
        case .excited: "bolt"
        case .superExcited: "flame"
        }
    }
    /// What the head does in this style, for the card's note.
    var note: String {
        switch self {
        case .calm: "Baş neredeyse sabit, hafif öne eğik; vurgularda küçük başı sallamalar, en çok 6° dönüş."
        case .happy: "Baş yana daha çok eğilir, çene hafif yukarıda; vurgularda belirgin başı sallama, 12°'ye kadar dönüş."
        case .excited: "Daha geniş ve hızlı: 19°'ye kadar dönüş, hecelerle birlikte hafif zıplama."
        case .superExcited: "En canlısı: 28°'ye kadar hızlı dönüşler, hecelerle zıplama, güçlü vurgularda kısa baş sallamaları."
        }
    }
    /// 1...4, for the card's little bars.
    var level: Int { rawValue + 1 }
    var tint: Color {
        switch self {
        case .calm: Color(red: 0.35, green: 0.75, blue: 0.62)
        case .happy: Color(red: 0.98, green: 0.76, blue: 0.22)
        case .excited: Color(red: 0.98, green: 0.55, blue: 0.20)
        case .superExcited: Color(red: 0.94, green: 0.30, blue: 0.35)
        }
    }
}

/// The feelings the shared controller can put on the face (AVC_MOOD_*, core/include/avatar_core_control.h).
enum Mood: Int, CaseIterable, Identifiable {
    case neutral = 0, happy, sad, angry, surprised
    var id: Int { rawValue }
    var name: String {
        switch self {
        case .neutral: "Neutral"
        case .happy: "Happy"
        case .sad: "Sad"
        case .angry: "Angry"
        case .surprised: "Surprised"
        }
    }
    var turkish: String {
        switch self {
        case .neutral: "Nötr"
        case .happy: "Mutlu"
        case .sad: "Üzgün"
        case .angry: "Kızgın"
        case .surprised: "Şaşkın"
        }
    }
    /// What the face does in this mood, for the card's note.
    var note: String {
        switch self {
        case .neutral: "İfade yok; sakin bekler: çoğu zaman size bakar, ara sıra etrafa göz atar, arada hafifçe gülümser ya da dudaklarını bastırır."
        case .happy: "Gülümser; yanaklar kalkar, gözler kısılır. Size dönerken sık sık gülümser, kaş kaldırır; baş dik ve daha eğik."
        case .sad: "Kaşların içi kalkar, ağız köşeleri düşer, göz kapakları ağırlaşır; çoğunlukla aşağı bakar, yavaş kırpar, iç çeker."
        case .angry: "Kaşlar çatılır, gözler kısılıp dikleşir, dudaklar bastırılır; uzun uzun dik bakar, az kırpar, kısa kaçamak bakışlar."
        case .surprised: "Kaşlar kalkar, gözler açılır, çene biraz düşer; etrafa sık ve hızlı bakar, kaşları tekrar tekrar kalkar."
        }
    }
    var tint: Color {
        switch self {
        case .neutral: Color(red: 0.62, green: 0.66, blue: 0.72)
        case .happy: Color(red: 0.98, green: 0.76, blue: 0.22)
        case .sad: Color(red: 0.36, green: 0.58, blue: 0.95)
        case .angry: Color(red: 0.94, green: 0.36, blue: 0.32)
        case .surprised: Color(red: 0.70, green: 0.48, blue: 0.96)
        }
    }
}

/// The avatar, drawn live by the shared Filament renderer into a Metal layer, one frame per screen refresh. The same
/// steps as the iPhone app's AvatarMetalView: the shared controller gives the face for the moment (the speech take at
/// the sound's time, the person's own face while the camera follows it, blinks on top), the renderer draws it.
final class AvatarNSView: NSView {
    private var renderer: AvatarFilament?
    private var link: CADisplayLink?
    private var started = CACurrentMediaTime()
    private var avatarFolder: URL?
    private var scene = "ofis"
    private var framing = 1.25
    private let controller = FaceController(shapeNames: AvatarScene.blendshapeNames)
    var inputs = FaceInputs()
    private var speechShown: SpeechPlayback?
    private var liveStamp = -1
    private var headShown: [Float] = [0, 0, 0]       // the person's head pose, smoothed
    private var ownShown: [Float] = [0, 0, 0]        // the head's own motion with the speech, eased (it stops at once with the sound)
    private var restStamp = -1
    private var lightingShown = -1
    private var meshShown = MeshView.off
    private var moodShown = -1
    // The last second's frames, for inputs.frameStats.
    private var framesCounted = 0, stepSeconds = 0.0, gpuSeconds = 0.0, gpuCounted = 0
    private var countedSince = CACurrentMediaTime()
    var onProblem: ((String?) -> Void)?
    /// What the mesh is made of, when it is first shown for this avatar.
    var onMesh: (([MeshPart]) -> Void)?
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

    func show(avatarFolder: URL, scene: String, framing: Double) {
        guard avatarFolder != self.avatarFolder || scene != self.scene || framing != self.framing || renderer == nil else { return }
        // The camera's distance is in the job the renderer is built from, so a new distance means a new renderer
        // (the avatar loaded again, about a third of a second). While the distance slider is dragged that happened at
        // every step: 27 frames a second and the app's memory up to 705 MB (14 Dec 2026). Only the distance
        // changing: build once it has stood still for a quarter of a second.
        let onlyFraming = renderer != nil && avatarFolder == self.avatarFolder && scene == self.scene
        if scene != self.scene { inputs.lighting = nil }     // another scene: its own light until the panel says otherwise
        self.avatarFolder = avatarFolder
        self.scene = scene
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
        let fresh = AvatarFilament(layer: metal, width: Int32(w), height: Int32(h))
        var problem: String?
        do {
            problem = fresh.loadJob(try AvatarScene.jobText(avatarFolder: avatarFolder, scene: scene, width: w, height: h, framing: framing))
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
        meshShown = .off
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
        if inputs.meshView != meshShown {
            if meshShown == .off { onMesh?(renderer.meshParts().compactMap { MeshPart($0) }) }
            meshShown = inputs.meshView
            renderer.setMeshView(Int32(meshShown.rawValue))
        }
        if inputs.moodStamp != moodShown {
            moodShown = inputs.moodStamp
            controller.setMoodFeel(pace: inputs.moodPace, noise: inputs.moodNoise)
            controller.setMood(inputs.mood.map { Int32($0.rawValue) }, intensity: inputs.moodIntensity)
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
        // The waiting: where it is, and its round's plan when another feeling or round begins.
        let clock = controller.idleTime()
        inputs.idleClock = clock
        if let clock, let mood = inputs.mood, inputs.idleBeatsOf?.mood != mood.rawValue || inputs.idleBeatsOf?.round != clock.round {
            inputs.idleBeats = controller.idleBeats(mood: Int32(mood.rawValue), round: clock.round)
            inputs.idleBeatsOf = (mood.rawValue, clock.round)
        }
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
        // The head's own motion with the speech (none while it is silent or the person's face leads). The controller's pose
        // eases in and out at the clip's ends; a sound stopped halfway would stop it at once, so it is eased here too.
        var wantedOwn: [Float] = [0, 0, 0]
        if let style = inputs.headStyle, speechShown?.isPlaying == true {
            wantedOwn = controller.headPose(style: Int32(style.rawValue), amount: inputs.headMotionAmount)
        }
        // And the waiting's head while a mood is set (it turns after the eyes, settles new ways, sways and breathes; it
        // goes back to rest while the speech plays), already smooth.
        let waiting = controller.idleHeadPose()
        var own: [Float] = [0, 0, 0]
        for k in 0..<3 {
            ownShown[k] += 0.3 * (wantedOwn[k] - ownShown[k])
            own[k] = (ownShown[k] + waiting[k]) * (1 - followed)
        }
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
    private func count(_ began: CFTimeInterval, _ renderer: AvatarFilament) {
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
    var framing = 1.25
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
        view.show(avatarFolder: avatarFolder, scene: scene, framing: framing)
    }
}
