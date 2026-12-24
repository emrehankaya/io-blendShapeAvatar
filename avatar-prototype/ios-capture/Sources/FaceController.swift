import Foundation

/// The avatar's face at a given moment, from the shared layered controller (core/include/avatar_core_control.h):
/// a speech take played against the audio's clock, the person's own face followed live when a tracker
/// feeds it, and blinks on top. The Android app builds the same stack.
/// Use from one thread (the one that draws).
final class FaceController {
    private let handle: OpaquePointer
    private var speechLayer: Int32 = 0
    let shapeCount: Int

    init(shapeNames: [String]) {
        let strings = shapeNames.map { strdup($0) }
        defer { strings.forEach { free($0) } }
        let pointers = strings.map { UnsafePointer<CChar>($0) }
        shapeCount = shapeNames.count
        var layer: Int32 = 0
        handle = avc_controller_create_face(pointers, Int32(pointers.count), &layer)
        speechLayer = layer
    }

    deinit {
        livePointers.forEach { free(UnsafeMutablePointer(mutating: $0)) }
        avc_controller_free(handle)
    }

    /// The take the speech layer plays; nil or an empty take silences the layer.
    func setSpeech(_ take: SpeechDriver.Take?) {
        let flat = take?.frames.flatMap { $0 } ?? []
        let count = take.map { $0.frames.count } ?? 0
        avc_controller_set_clip(handle, speechLayer, flat, Int32(count), take?.fps ?? 30)
    }

    /// More frames at the end of what the speech layer plays (row after row), for speech that is still arriving.
    func appendSpeech(_ frames: [Float], fps: Double) {
        guard shapeCount > 0, !frames.isEmpty else { return }
        avc_controller_append_clip(handle, speechLayer, frames, Int32(frames.count / shapeCount), fps)
    }

    private var liveNames: [String] = []
    private var livePointers: [UnsafePointer<CChar>?] = []

    /// The person's face as a tracker sees it now (names in the tracker's own spelling); mirror swaps
    /// left and right, for an avatar that faces the person like a reflection.
    func setLive(names: [String], values: [Float], mirror: Bool) {
        guard !names.isEmpty, names.count == values.count else { return }
        if names != liveNames {             // the names do not change from one measurement to the next
            livePointers.forEach { free(UnsafeMutablePointer(mutating: $0)) }
            liveNames = names
            livePointers = names.map { UnsafePointer(strdup($0)) }
        }
        avc_controller_set_live(handle, Int32(AVC_FACE_LIVE), livePointers, values, Int32(values.count), mirror ? 1 : 0)
    }

    /// The tracker's values while the person's face is at rest (same names and mirror as setLive): from then on
    /// the live face counts from there, so that a resting face gives a resting avatar. Empty arrays forget it.
    func setLiveRest(names: [String], values: [Float], mirror: Bool) {
        guard names.count == values.count else { return }
        let strings = names.map { strdup($0) }
        defer { strings.forEach { free($0) } }
        let pointers = strings.map { UnsafePointer<CChar>($0) }
        avc_controller_set_live_rest(handle, Int32(AVC_FACE_LIVE), pointers, values, Int32(values.count), mirror ? 1 : 0)
    }

    /// How strongly the avatar answers each of the tracker's values (same names and mirror as setLive); 1 where none is given.
    func setLiveGains(_ gains: [String: Float], mirror: Bool) {
        let names = Array(gains.keys)
        let strings = names.map { strdup($0) }
        defer { strings.forEach { free($0) } }
        let pointers = strings.map { UnsafePointer<CChar>($0) }
        avc_controller_set_live_gains(handle, Int32(AVC_FACE_LIVE), pointers, names.map { gains[$0] ?? 1 }, Int32(names.count), mirror ? 1 : 0)
    }

    /// How much mouthClose to add per unit of a value whose avatar shape parts the lips further than the tracker
    /// means (same names and mirror as setLive), and the most of it that may be added.
    func setLiveSeal(_ closePerUnit: [String: Float], most: Float, mirror: Bool) {
        let names = Array(closePerUnit.keys)
        let strings = names.map { strdup($0) }
        defer { strings.forEach { free($0) } }
        let pointers = strings.map { UnsafePointer<CChar>($0) }
        avc_controller_set_live_seal(handle, Int32(AVC_FACE_LIVE), pointers, names.map { closePerUnit[$0] ?? 0 }, Int32(names.count), most, mirror ? 1 : 0)
    }

    /// How far each of the person's brows is above where it rests, as the camera's picture shows it (LiveBrows);
    /// nil when the picture has nothing to say, and the tracker's own brow values count as they are.
    func setLiveBrows(_ rise: LiveBrows.Heights?, mirror: Bool) {
        avc_controller_set_live_brows(handle, Int32(AVC_FACE_LIVE), rise ?? [0, 0, 0, 0], rise?.count == 4 ? 1 : 0, mirror ? 1 : 0)
    }

    /// How far each of the avatar's shapes parts its inner lips, mm per unit, in the avatar's order (the renderer's
    /// lipOpening); empty forgets it. With setLiveLips, lips bared over shut teeth part the avatar's lips as far.
    func setLiveLipOpening(_ mmPerUnit: [Float]) {
        avc_controller_set_live_lip_opening(handle, Int32(AVC_FACE_LIVE), mmPerUnit, Int32(mmPerUnit.count))
    }

    /// How far the person's lips are apart in the camera's picture above their resting opening (avc_mouth_measure's
    /// opening, a fraction of the eyes' distance); nil while the picture says nothing.
    func setLiveLips(_ opening: Float?) {
        avc_controller_set_live_lips(handle, Int32(AVC_FACE_LIVE), opening ?? 0, opening == nil ? 0 : 1)
    }

    /// The person's teeth in the camera's picture (avc_mouth_teeth, fractions of the eyes' distance): how far the two rows
    /// are apart and how much of the upper one shows; nil while the picture says nothing. The avatar's jaw opens at least as
    /// far, and its upper lip shows as much (with setLiveUpperTeeth).
    func setLiveTeeth(_ teeth: (apart: Float, upper: Float)?) {
        avc_controller_set_live_teeth(handle, Int32(AVC_FACE_LIVE), teeth?.apart ?? 0, teeth?.upper ?? 0, teeth == nil ? 0 : 1)
    }

    /// How far each shape parts the lips of the avatar this renderer has loaded, and how much of its upper teeth each uncovers, for the speech:
    /// the lip comes down over the teeth while it speaks (avc_controller_set_speech_teeth). Returns them for the live face; empty: not measured.
    @discardableResult
    func fitSpeech(to renderer: AvatarFilament) -> (lips: [Float], upper: [Float], upperRest: Float) {
        let shapes = AvatarScene.blendshapeNames.count
        var lips = [Float](repeating: 0, count: shapes), upper = lips, rest: Float = 0
        if Int(renderer.lipOpening(into: &lips, shapes: Int32(shapes))) != shapes { lips = [] }
        if Int(renderer.upperTeeth(into: &upper, shapes: Int32(shapes), rest: &rest)) != shapes { upper = [] }
        avc_controller_set_speech_teeth(handle, Int32(AVC_FACE_SPEECH), upper, lips, Int32(min(upper.count, lips.count)), rest)
        return (lips, upper, rest)
    }

    /// How much of its upper incisors each of the avatar's shapes uncovers, mm per unit, in the avatar's order, and how much
    /// the resting lip leaves bare (the renderer's upperTeeth); empty forgets it.
    func setLiveUpperTeeth(_ mmPerUnit: [Float], rest: Float) {
        avc_controller_set_live_upper_teeth(handle, Int32(AVC_FACE_LIVE), mmPerUnit, Int32(mmPerUnit.count), rest)
    }

    /// The feeling on the face and its idle life (AVC_MOOD_NEUTRAL ... AVC_MOOD_SURPRISED; intensity 0...1); nil turns the
    /// mood off and the face goes back to speech and blinks alone. The face goes over to a new mood in about a second.
    func setMood(_ mood: Int32?, intensity: Float) {
        if let mood {
            avc_controller_set_mood(handle, Int32(AVC_FACE_MOOD), mood, intensity)
        } else {
            avc_controller_clear_mood(handle, Int32(AVC_FACE_MOOD))
        }
    }

    /// How the face goes over from one feeling to another (avc_controller_set_mood_feel): pace scales how long it takes
    /// (1 as made; 0.25...4), noise how unevenly (0: smooth and in order; 1 as made; up to 2).
    func setMoodFeel(pace: Float, noise: Float) {
        avc_controller_set_mood_feel(handle, Int32(AVC_FACE_MOOD), pace, noise)
    }

    /// The head while the speech plays, for the renderer's setHeadPose: yaw, pitch, roll in degrees (avc_controller_head_pose:
    /// nods on the stresses, turns and tilts, more and faster the livelier the style, AVC_HEAD_CALM ... AVC_HEAD_SUPER_EXCITED).
    /// 0, 0, 0 while nothing plays. Call after weights(now:heard:), which sets the speech's time.
    func headPose(style: Int32, amount: Float) -> [Float] {
        var pose: [Float] = [0, 0, 0]
        avc_controller_head_pose(handle, speechLayer, style, amount, &pose)
        return pose
    }

    /// The waiting's head while a mood is set (avc_controller_idle_head_pose: where it turns after the eyes, how it is
    /// held, its sway and breath), yaw, pitch, roll in degrees, to add to headPose; 0, 0, 0 without a mood. Call after
    /// weights(now:heard:).
    func idleHeadPose() -> [Float] {
        var pose: [Float] = [0, 0, 0]
        avc_controller_idle_head_pose(handle, Int32(AVC_FACE_MOOD), &pose)
        return pose
    }

    /// Where the waiting is: seconds into its two-minute round and which round (from 0); nil without a mood.
    func idleTime() -> (seconds: Double, round: Int)? {
        var round: Int32 = 0
        let seconds = avc_controller_idle_time(handle, Int32(AVC_FACE_MOOD), &round)
        return seconds < 0 ? nil : (seconds, Int(round))
    }

    /// One thing the waiting does in a round (avc_idle_beat): from `start` seconds for `length`, of kind AVC_IDLE_*.
    struct IdleBeat { let start: Double; let length: Double; let kind: Int32 }

    /// What a feeling's round of the waiting does: its looks elsewhere, the face's moments and the head's new ways of
    /// holding itself, in order of start.
    func idleBeats(mood: Int32, round: Int) -> [IdleBeat] {
        let count = Int(avc_controller_idle_beats(handle, Int32(AVC_FACE_MOOD), mood, Int32(round), nil, 0))
        guard count > 0 else { return [] }
        var beats = [avc_idle_beat](repeating: avc_idle_beat(), count: count)
        _ = avc_controller_idle_beats(handle, Int32(AVC_FACE_MOOD), mood, Int32(round), &beats, Int32(count))
        return beats.map { IdleBeat(start: Double($0.start), length: Double($0.length), kind: $0.kind) }
    }

    /// 0...1: how much the live face counts right now (0 when no tracker is feeding it).
    var liveActivity: Float { avc_controller_live_activity(handle, Int32(AVC_FACE_LIVE)) }

    /// Weights for this moment. now: seconds on the view's own clock (drives the blinks);
    /// heard: seconds into the speech clip, nil while nothing is playing.
    func weights(now: Double, heard: Double?) -> [Float] {
        var out = [Float](repeating: 0, count: shapeCount)
        avc_controller_set_clip_time(handle, speechLayer, heard ?? -1)
        avc_controller_evaluate(handle, now, &out)
        return out
    }
}
