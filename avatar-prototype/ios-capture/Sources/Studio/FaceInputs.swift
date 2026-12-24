import SwiftUI

/// What the face does at each moment, for the view to draw: the inputs of the shared controller. Both apps' (AvatarDriver).
final class FaceInputs {
    var speech: SpeechPlayback?
    #if os(macOS)
    var live: LiveCamera?
    #else
    var live: LiveFace?
    /// Speech that arrives piece by piece; while set, it takes the clip's place.
    var stream: StreamPlayback?
    #endif
    /// Sound is coming out right now.
    var talking: Bool {
        #if os(iOS)
        if let stream { return stream.isActive }
        #endif
        return speech?.isPlaying == true
    }
    var sway = true                   // the camera turns slowly round the head while nothing else moves it
    var manualYaw: Float = 0          // degrees, added to the camera's turn
    let orbit = OrbitCamera()         // the camera led round him by hand
    /// The head turned on the neck by hand (yaw, pitch, roll in degrees; AvatarFilament setHeadYaw), added to the
    /// person's own head pose while the camera follows their face.
    var manualHead: [Float] = [0, 0, 0]
    /// The body's controls that are not at rest (BodyGuide's names → weight, -1 to 1), as the face's shapes are weights.
    var body: [String: Float] = [:]
    /// What the body does by itself: it walks about the room or not, and how (BodyCard, "Hareket").
    var bodyMotion = BodyMotionInputs()
    /// The body led about by hand (the Mac's W A S D): to the picture's right and into it, together at most 1; and at a brisk pace.
    var steer = SIMD2<Float>(0, 0)
    var steerFast = false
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
    var idleClock: (seconds: Double, round: Int)?
    var idleBeats: [FaceController.IdleBeat] = []
    var idleBeatsOf: (mood: Int, round: Int)?
    /// The weights drawn last, for the panel that shows them.
    private(set) var lastWeights: [Float] = []
    /// How the avatar was drawn over the last second, for the performance card.
    var frameStats = FrameStats()
    func note(_ w: [Float]) { lastWeights = w }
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

/// How the avatar is being drawn, over the last second (AvatarDriver counts it as it draws).
struct FrameStats: Equatable {
    var fps: Double = 0
    var stepMS: Double = 0          // the processor's time per frame: controller, weights, renderer's draw call
    var gpuMS: Double = 0           // from asking for a frame to the GPU having finished it (avatar::Renderer::lateness)
}
