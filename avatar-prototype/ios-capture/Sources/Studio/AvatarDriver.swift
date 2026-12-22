import Foundation
import QuartzCore

/// Moves the avatar for one picture: reads what the cards and the speech ask for (FaceInputs), has the shared controller
/// give the face and the head for the moment, and hands them to the renderer. The views of the Mac app and the iPhone app
/// both draw through this, so that what is set on one looks the same on the other. Use from the drawing thread.
final class AvatarDriver {
    private let controller = FaceController(shapeNames: AvatarScene.blendshapeNames)
    private var speechShown: SpeechPlayback?
    private var liveStamp = -1, restStamp = -1
    private var headShown: [Float] = [0, 0, 0]       // the person's head pose, smoothed
    private var ownShown: [Float] = [0, 0, 0]        // the head's own motion with the speech, eased (it stops at once with the sound)
    private var lightingShown = -1
    private var meshShown = MeshView.off
    private var moodShown = -1
    #if os(iOS)
    private var streamShown: StreamPlayback?
    private var streamTaken = 0                      // values of the stream's frames already given to the controller
    #endif
    // The last second's frames, for inputs.frameStats.
    private var framesCounted = 0, stepSeconds = 0.0, gpuSeconds = 0.0, gpuCounted = 0
    private var countedSince = CACurrentMediaTime()

    /// What the mesh is made of, when it is first shown for this avatar.
    var onMesh: (([MeshPart]) -> Void)?

    /// A renderer was built for an avatar: what the live face needs to know of it, and everything set is set again.
    func loaded(_ renderer: AvatarFilament) {
        #if os(macOS)
        // How far each shape parts this avatar's lips, for lips bared over shut teeth in the live face.
        let shapes = AvatarScene.blendshapeNames.count
        var lipOpening = [Float](repeating: 0, count: shapes)
        controller.setLiveLipOpening(Int(renderer.lipOpening(into: &lipOpening, shapes: Int32(shapes))) == shapes ? lipOpening : [])
        // And how much of its upper teeth each shape uncovers, to show as much of them as the person does.
        var upperTeeth = [Float](repeating: 0, count: shapes), upperRest: Float = 0
        let measured = Int(renderer.upperTeeth(into: &upperTeeth, shapes: Int32(shapes), rest: &upperRest)) == shapes
        controller.setLiveUpperTeeth(measured ? upperTeeth : [], rest: upperRest)
        #endif
        restStamp = -1
        meshShown = .off
        lightingShown = -1                              // the light set by hand, if any, again on the new renderer
    }

    /// Sets the avatar's face, head, light and camera for the moment `t` (seconds on the view's own clock). Returns the weights.
    func pose(_ renderer: AvatarFilament, inputs: FaceInputs, at t: Double) -> [Float] {
        let heard = takeSpeech(inputs)
        let live = inputs.live
        takeLive(live)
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
        var w = controller.weights(now: t, heard: heard)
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
        // head on its neck as the person does (or, with followHead off, the camera goes round it).
        let followed = controller.liveActivity           // (it fades when the face is lost, and so does its head turn)
        let sway: Float = inputs.sway ? Float(12 * sin(t * 0.4)) : 0
        var person: [Float] = [0, 0, 0]
        if let live, live.tracking {
            let limits: [Float] = [80, 50, 40]
            for k in 0..<3 {
                let wanted = min(max(live.head[k] - live.restHead[k], -limits[k]), limits[k])
                headShown[k] += 0.5 * (wanted - headShown[k])        // the measurement shakes a little from picture to picture
            }
        }
        for k in 0..<3 { person[k] = headShown[k] * followed }
        // The head's own motion with the speech (none while it is silent or the person's face leads). The controller's pose
        // eases in and out at the clip's ends; a sound stopped halfway would stop it at once, so it is eased here too.
        var wantedOwn: [Float] = [0, 0, 0]
        if let style = inputs.headStyle, inputs.talking {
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
            // The camera goes the other way round the head than the head would turn (the iPhone's yaw counts to the
            // person's own left, the Mac's to the picture's right).
            #if os(macOS)
            let turn = min(max(-(live?.yaw ?? 0), -40), 40)
            #else
            let turn = min(max(live?.yaw ?? 0, -40), 40)
            #endif
            renderer.setYaw(sway * (1 - followed) + turn * followed + inputs.manualYaw)
            renderer.setHeadYaw(own[0] + hand[0], pitch: own[1] + hand[1], roll: own[2] + hand[2])
        }
        return w
    }

    /// The speech layer's clip, and the moment of it being heard.
    private func takeSpeech(_ inputs: FaceInputs) -> Double? {
        #if os(iOS)
        // Speech that arrives piece by piece: its frames are added to the face as they are made, and the face follows the
        // moment its player says is being heard. While there is one, it takes the clip's place.
        if inputs.stream !== streamShown {
            streamShown = inputs.stream
            streamTaken = 0
            controller.setSpeech(streamShown == nil ? inputs.speech?.take : nil)
            speechShown = inputs.speech
        }
        if let stream = streamShown {
            if stream.frames.count > streamTaken {
                controller.appendSpeech(Array(stream.frames[streamTaken...]), fps: stream.fps)
                streamTaken = stream.frames.count
            }
            return stream.advance()
        }
        #endif
        if inputs.speech !== speechShown {
            speechShown = inputs.speech
            controller.setSpeech(speechShown?.take)
        }
        return speechShown?.currentSeconds
    }

    #if os(macOS)
    private func takeLive(_ live: LiveCamera?) {
        guard let live else { return }
        if live.restStamp != restStamp {                     // the person's resting face was measured (anew)
            restStamp = live.restStamp
            controller.setLiveGains(LiveCamera.avatarGains.merging(LiveCamera.lidGains(names: live.names, rest: live.rest)) { $1 }, mirror: false)
            controller.setLiveSeal(LiveCamera.avatarLipSeal, most: LiveCamera.avatarLipSealMost, mirror: false)
            controller.setLiveRest(names: live.names, values: live.rest, mirror: false)
        }
        guard live.tracking, live.stamp != liveStamp else { return }
        liveStamp = live.stamp
        controller.setLiveBrows(live.browRise, mirror: false)      // which brow is up, from the picture's points
        controller.setLiveLips(live.lipOpening)                    // how far the lips are apart, from the same points
        controller.setLiveTeeth(live.teeth)                        // and the teeth, from the picture's colours
        controller.setLive(names: live.names, values: live.values, mirror: false)
    }
    #else
    private func takeLive(_ live: LiveFace?) {
        guard let live else { return }
        if live.restStamp != restStamp {                     // the person's resting face was measured (anew)
            restStamp = live.restStamp
            controller.setLiveGains(LiveFace.avatarGains, mirror: true)
            controller.setLiveSeal(LiveFace.avatarLipSeal, most: LiveFace.avatarLipSealMost, mirror: true)
            controller.setLiveRest(names: live.names, values: live.rest, mirror: true)
        }
        guard live.tracking, live.stamp != liveStamp else { return }
        liveStamp = live.stamp
        controller.setLiveBrows(live.brows.rise, mirror: true)     // which brow is up, from the camera's picture
        controller.setLive(names: live.names, values: live.values, mirror: true)
    }
    #endif

    /// One frame drawn: how long the processor took for it, and how long the GPU took to finish the last one known.
    func count(from began: CFTimeInterval, _ renderer: AvatarFilament, drawn: Bool = true, inputs: FaceInputs) {
        let now = CACurrentMediaTime()
        if drawn { framesCounted += 1 }
        stepSeconds += now - began
        var late = [Double](repeating: -1, count: 4)
        renderer.lateness(into: &late)
        if late[2] >= 0 { gpuSeconds += late[2]; gpuCounted += 1 }
        guard now - countedSince >= 1 else { return }
        inputs.frameStats = FrameStats(fps: Double(framesCounted) / (now - countedSince),
                                       stepMS: stepSeconds / Double(max(framesCounted, 1)) * 1000,
                                       gpuMS: gpuCounted > 0 ? gpuSeconds / Double(gpuCounted) * 1000 : 0)
        framesCounted = 0; stepSeconds = 0; gpuSeconds = 0; gpuCounted = 0
        countedSince = now
    }
}
