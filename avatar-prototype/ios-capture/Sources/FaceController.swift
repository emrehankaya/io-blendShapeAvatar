import Foundation
import NativeCore

/// The avatar's face at a given moment, from the layered controller: a speech take played against the audio's
/// clock, the person's own face followed live when a tracker feeds it, and blinks on top. The Android app
/// builds the same stack. The layers are this app's own Swift (NativeCore's FaceLayers) or the shared C++
/// code's (core/include/avatar_core_control.h), as chosen at launch (CoreChoice).
/// Use from one thread (the one that draws).
final class FaceController {
    private let handle: OpaquePointer?      // the shared C++ controller, or
    private let layers: FaceLayers?         // this app's own
    private var speechLayer: Int32 = 0
    let shapeCount: Int

    init(shapeNames: [String]) {
        shapeCount = shapeNames.count
        if CoreChoice.swift {
            layers = FaceLayers.face(shapeNames: shapeNames)
            handle = nil
            return
        }
        layers = nil
        let strings = shapeNames.map { strdup($0) }
        defer { strings.forEach { free($0) } }
        let pointers = strings.map { UnsafePointer<CChar>($0) }
        var layer: Int32 = 0
        handle = avc_controller_create_face(pointers, Int32(pointers.count), &layer)
        speechLayer = layer
    }

    deinit {
        livePointers.forEach { free(UnsafeMutablePointer(mutating: $0)) }
        if let handle { avc_controller_free(handle) }
    }

    /// The take the speech layer plays; nil or an empty take silences the layer.
    func setSpeech(_ take: SpeechDriver.Take?) {
        let flat = take?.frames.flatMap { $0 } ?? []
        let count = take.map { $0.frames.count } ?? 0
        if let layers {
            layers.setClip(FaceLayers.speechLayer, frames: flat, frameCount: count, fps: take?.fps ?? 30)
            return
        }
        avc_controller_set_clip(handle, speechLayer, flat, Int32(count), take?.fps ?? 30)
    }

    /// More frames at the end of what the speech layer plays (row after row), for speech that is still arriving.
    func appendSpeech(_ frames: [Float], fps: Double) {
        guard shapeCount > 0, !frames.isEmpty else { return }
        if let layers {
            layers.appendClip(FaceLayers.speechLayer, frames: frames, frameCount: frames.count / shapeCount, fps: fps)
            return
        }
        avc_controller_append_clip(handle, speechLayer, frames, Int32(frames.count / shapeCount), fps)
    }

    private var liveNames: [String] = []
    private var livePointers: [UnsafePointer<CChar>?] = []

    /// The person's face as a tracker sees it now (names in the tracker's own spelling); mirror swaps
    /// left and right, for an avatar that faces the person like a reflection.
    func setLive(names: [String], values: [Float], mirror: Bool) {
        guard !names.isEmpty, names.count == values.count else { return }
        if let layers {
            layers.setLive(FaceLayers.liveLayer, names: names, values: values, mirror: mirror)
            return
        }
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
        if let layers {
            layers.setLiveRest(FaceLayers.liveLayer, names: names, values: values, mirror: mirror)
            return
        }
        let strings = names.map { strdup($0) }
        defer { strings.forEach { free($0) } }
        let pointers = strings.map { UnsafePointer<CChar>($0) }
        avc_controller_set_live_rest(handle, Int32(AVC_FACE_LIVE), pointers, values, Int32(values.count), mirror ? 1 : 0)
    }

    /// How strongly the avatar answers each of the tracker's values (same names and mirror as setLive); 1 where none is given.
    func setLiveGains(_ gains: [String: Float], mirror: Bool) {
        let names = Array(gains.keys)
        if let layers {
            layers.setLiveGains(FaceLayers.liveLayer, names: names, gains: names.map { gains[$0] ?? 1 }, mirror: mirror)
            return
        }
        let strings = names.map { strdup($0) }
        defer { strings.forEach { free($0) } }
        let pointers = strings.map { UnsafePointer<CChar>($0) }
        avc_controller_set_live_gains(handle, Int32(AVC_FACE_LIVE), pointers, names.map { gains[$0] ?? 1 }, Int32(names.count), mirror ? 1 : 0)
    }

    /// How much mouthClose to add per unit of a value whose avatar shape parts the lips further than the tracker
    /// means (same names and mirror as setLive), and the most of it that may be added.
    func setLiveSeal(_ closePerUnit: [String: Float], most: Float, mirror: Bool) {
        let names = Array(closePerUnit.keys)
        if let layers {
            layers.setLiveSeal(FaceLayers.liveLayer, names: names, closePerUnit: names.map { closePerUnit[$0] ?? 0 }, most: most, mirror: mirror)
            return
        }
        let strings = names.map { strdup($0) }
        defer { strings.forEach { free($0) } }
        let pointers = strings.map { UnsafePointer<CChar>($0) }
        avc_controller_set_live_seal(handle, Int32(AVC_FACE_LIVE), pointers, names.map { closePerUnit[$0] ?? 0 }, Int32(names.count), most, mirror ? 1 : 0)
    }

    /// How far each of the person's brows is above where it rests, as the camera's picture shows it (LiveBrows);
    /// nil when the picture has nothing to say, and the tracker's own brow values count as they are.
    func setLiveBrows(_ rise: LiveBrows.Heights?, mirror: Bool) {
        if let layers {
            layers.setLiveBrows(FaceLayers.liveLayer, rise: rise ?? [0, 0, 0, 0], seen: rise?.count == 4, mirror: mirror)
            return
        }
        avc_controller_set_live_brows(handle, Int32(AVC_FACE_LIVE), rise ?? [0, 0, 0, 0], rise?.count == 4 ? 1 : 0, mirror ? 1 : 0)
    }

    /// 0...1: how much the live face counts right now (0 when no tracker is feeding it).
    var liveActivity: Float {
        if let layers { return layers.liveActivity(FaceLayers.liveLayer) }
        return avc_controller_live_activity(handle, Int32(AVC_FACE_LIVE))
    }

    /// Weights for this moment. now: seconds on the view's own clock (drives the blinks);
    /// heard: seconds into the speech clip, nil while nothing is playing.
    func weights(now: Double, heard: Double?) -> [Float] {
        if let layers {
            layers.setClipTime(FaceLayers.speechLayer, seconds: heard ?? -1)
            return layers.evaluate(now: now)
        }
        var out = [Float](repeating: 0, count: shapeCount)
        avc_controller_set_clip_time(handle, speechLayer, heard ?? -1)
        avc_controller_evaluate(handle, now, &out)
        return out
    }
}
