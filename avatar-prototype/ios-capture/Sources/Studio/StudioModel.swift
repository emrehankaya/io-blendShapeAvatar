import SwiftUI
#if os(macOS)
import AppKit
#else
import UIKit
#endif

/// What the cards beside the avatar set: the scene and its light, the camera, the head, the shapes set by hand and the
/// mesh. The Mac app and the iPhone app show the same cards over this one model; what the drawing reads of it is in `inputs`.
final class StudioModel: ObservableObject {
    let inputs = FaceInputs()

    /// The scene an avatar opens in. The Mac: the one last picked. The phone: always the gallery, whatever was picked before
    /// (`-scene <key>` on the command line opens another, for the checks).
    private static var openingScene: String {
        #if os(macOS)
        let asked = UserDefaults.standard.string(forKey: "scene"), usual = "ofis"
        #else
        let asked = UserDefaults.standard.volatileDomain(forName: UserDefaults.argumentDomain)["scene"] as? String, usual = "galeri"
        #endif
        return asked.flatMap { key in (AvatarScene.scenes + AvatarScene.places).contains { $0.key == key } ? key : nil } ?? usual
    }
    @Published var scene = StudioModel.openingScene {
        didSet {
            UserDefaults.standard.set(scene, forKey: "scene")
            if AvatarScene.isPlace(scene) && bodyView == .off { bodyView = .whole }      // a head alone would hang in the room
        }
    }
    /// The camera's distance from the head; 1 is the scene's own, close view.
    @Published var framing = 1.25
    /// The body under the head: how much of the person is in the picture (kept for the next time), and its joints' weights.
    @Published var bodyView: BodyView = {
        #if os(macOS)
        let usual = BodyView.whole
        #else
        let usual = BodyView.off                        // (half the phone's screen is the avatar's: the head alone, but in a place)
        #endif
        let kept = BodyView(rawValue: UserDefaults.standard.string(forKey: "bodyView") ?? "") ?? usual
        return kept == .off && AvatarScene.isPlace(StudioModel.openingScene) ? .whole : kept
    }() {
        didSet { UserDefaults.standard.set(bodyView.rawValue, forKey: "bodyView") }
    }
    @Published var body: [String: Double] = [:] { didSet { inputs.body = body.mapValues { Float($0) } } }
    /// Walking about and jumping.
    @Published var bodyMotion = BodyMotionInputs() { didSet { inputs.bodyMotion = bodyMotion } }
    @Published var sway = true { didSet { inputs.sway = sway } }
    @Published var turn = 0.0 { didSet { inputs.manualYaw = Float(turn) } }

    /// The head turned on the neck by hand, degrees (AvatarFilament setHeadYaw).
    @Published var headYaw = 0.0 { didSet { headTurned() } }
    @Published var headPitch = 0.0 { didSet { headTurned() } }
    @Published var headRoll = 0.0 { didSet { headTurned() } }
    @Published var followHead = true { didSet { inputs.followHead = followHead } }
    @Published var headStyle: HeadStyle? = .happy

    /// The feeling, as the mood card and the strip over the phone's avatar set it (the two always show the same).
    @Published var feeling = Feeling() {
        didSet {
            guard feeling != oldValue else { return }
            inputs.mood = feeling.shown
            inputs.moodIntensity = Float(feeling.intensity)
            inputs.moodPace = Float(feeling.pace * (feeling.quick ? Feeling.quickly : 1))
            inputs.moodNoise = Float(feeling.noise)
            inputs.moodStamp += 1
        }
    }

    /// Chosen while the avatar is watched: the face goes over in half the time.
    func pickQuickly(_ mood: Mood) {
        var next = feeling
        next.mood = mood
        next.alive = true
        next.quick = true
        feeling = next
    }

    /// The feelings the playing sound has been heard with so far, from its beginning.
    @Published private(set) var moodMarks: [MoodMark] = []
    func soundBegan() { moodMarks = [MoodMark(seconds: 0, mood: feeling.shown)] }
    /// Another feeling, so many seconds into the sound.
    func markMood(at seconds: Double) { moodMarks = MoodMark.adding(feeling.shown, at: seconds, to: moodMarks) }

    /// The shapes given a weight by hand in the blendshape card.
    @Published var manual = ManualShapes() {
        didSet {
            inputs.manual = manual.weights
            inputs.manualOnly = manual.only
        }
    }
    @Published var meshView = MeshView.off { didSet { inputs.meshView = meshView } }
    @Published var meshParts: [MeshPart] = []

    /// The light in the light card, the scene file's own light (as the renderer read it) and that light's numbers.
    @Published private(set) var light: SceneLight?
    @Published private(set) var sceneLight: SceneLight?
    @Published private(set) var copied = false
    private var sceneLightValues: [Float] = []

    private func headTurned() { inputs.manualHead = [Float(headYaw), Float(headPitch), Float(headRoll)] }

    var sceneLabel: String { AvatarScene.label(scene) }

    // MARK: the light

    /// The scene's light was read as the avatar was loaded: the card shows the light kept for this scene, or the scene's own.
    func sceneLoaded(_ own: [Float]) {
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

    var lightChanged: Bool { light != nil && light != sceneLight }

    /// A control's binding to one of the light's numbers: a change is drawn at once and kept for this scene.
    func lightValue<T>(_ path: WritableKeyPath<SceneLight, T>) -> Binding<T> {
        Binding(get: { (self.light ?? SceneLight())[keyPath: path] },
                set: { value in
                    var changed = self.light ?? SceneLight()
                    changed[keyPath: path] = value
                    self.light = changed
                    SceneLight.save(changed, scene: self.scene)
                    self.inputs.lighting = changed.values
                    self.inputs.lightingStamp += 1
                    self.copied = false
                })
    }

    /// Back to the light of the scene's file.
    func resetLight() {
        light = sceneLight
        SceneLight.save(nil, scene: scene)
        inputs.lighting = sceneLightValues
        inputs.lightingStamp += 1
    }

    func copyLight() {
        guard let light else { return }
        Clipboard.copy("# \(scene)\n" + light.sceneLines)
        copied = true
    }
}

/// The feeling on the face and how it comes there.
struct Feeling: Equatable {
    var mood = Mood.neutral
    var intensity = 1.0
    var pace = 1.0                    // times the usual time of going over from one feeling to another
    var noise = 1.0
    var alive = true                  // off: speech and blinks alone
    var quick = false                 // chosen on the strip: `quickly` times the pace
    static let quickly = 0.5
    var shown: Mood? { alive ? mood : nil }
}

/// From this moment of the sound on it was heard with this feeling.
struct MoodMark: Equatable {
    let seconds: Double
    let mood: Mood?

    static func adding(_ mood: Mood?, at seconds: Double, to marks: [MoodMark]) -> [MoodMark] {
        var kept = marks.filter { $0.seconds < seconds - 0.1 }         // (two touches at once are one)
        if kept.last?.mood != mood || kept.isEmpty { kept.append(MoodMark(seconds: kept.isEmpty ? 0 : seconds, mood: mood)) }
        return kept
    }
}

enum Clipboard {
    static func copy(_ text: String) {
        #if os(macOS)
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(text, forType: .string)
        #else
        UIPasteboard.general.string = text
        #endif
    }
}
