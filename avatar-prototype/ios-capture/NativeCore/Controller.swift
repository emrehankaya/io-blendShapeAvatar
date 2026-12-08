// Layered blendshape control: what the avatar's face does at a given moment.
// Swift twin of core/src/control.cpp (the interface is described in core/include/avatar_core_control.h).
//
// A stack of layers that each say something about some blendshapes, blended in order into one row of
// weights for the renderer, independent of where a layer's numbers come from (a lip-sync model's take,
// a timer, the app itself).
//
//   let face = FaceLayers.face(shapeNames: names)                       // speech clip, live face, blinks on top
//   face.setClip(FaceLayers.speechLayer, frames: take.avatarFrames, frameCount: take.frameCount, fps: 30)
//   every screen refresh:
//       face.setClipTime(FaceLayers.speechLayer, seconds: secondsOfAudioHeard)     // negative while nothing plays
//       let weights = face.evaluate(now: secondsSinceStart)
//
// A FaceLayers is not thread safe: use it from one thread (the one that draws).
import Foundation

// std::max and std::min: which of two equal values comes back (the sign of a zero) is as in the C++.
@inline(__always) fileprivate func cppMax<T: Comparable>(_ a: T, _ b: T) -> T { a < b ? b : a }
@inline(__always) fileprivate func cppMin<T: Comparable>(_ a: T, _ b: T) -> T { b < a ? b : a }

/// How a layer's value meets what is below it.
public enum LayerBlend: Int {
    case replace = 0        // the layer's value takes the place of what is below (faded by its strength)
    case add = 1            // added to what is below
    case max = 2            // the larger of the two
}

// The brows in a picture (browHeights), as a fraction of the distance between the eyes: a rise below
// browNone is the measurement's own unrest; a brow raised as far as it goes rises by browFullOuter at its
// outer half and browFullInner at its inner half (one person, both brows up: 0.103 and 0.149 where ARKit
// said 0.89 and 0.94).
fileprivate let browNone: Float = 0.015, browFullOuter: Float = 0.115, browFullInner: Float = 0.16

fileprivate func controlSmoothstep(_ value: Float) -> Float {
    let x = cppMin(cppMax(value, 0.0), 1.0)
    return x * x * (3 - 2 * x)
}

// "eyeBlink_L" (ARKit's spelling) -> "eyeBlinkLeft"; with mirror, left and right change places.
fileprivate func controlAvatarName(_ given: String, _ mirror: Bool) -> String {
    var name = Array(given.utf8)
    func ends(_ tail: String) -> Bool {
        let t = tail.utf8
        return name.count >= t.count && name[(name.count - t.count)...].elementsEqual(t)
    }
    func replace(_ count: Int, _ with: String) {
        name.removeLast(count)
        name.append(contentsOf: with.utf8)
    }
    if ends("_L") { replace(2, "Left") } else if ends("_R") { replace(2, "Right") }
    if mirror {
        if ends("Left") { replace(4, "Right") } else if ends("Right") { replace(5, "Left") }
    }
    return String(decoding: name, as: UTF8.self)
}

public final class FaceLayers {
    // The stack the apps use (see face(shapeNames:)).
    public static let speechLayer = 0, liveLayer = 1, blinkLayer = 2

    private enum Kind { case clip, blink, values, live }

    private final class Layer {
        var kind = Kind.clip
        var blend = LayerBlend.replace
        var strength: Float = 1
        // Clip
        var frames: [Float] = []
        var frameCount = 0
        var fps = 30.0, time = -1.0
        // Blink
        var period = 3.2, duration = 0.16
        // Values
        var values: [Float] = []
        var set: [Bool] = []
        // Live: `values` is where the tracker says the face is; `shown` follows it; `activity` fades the layer in and out.
        var smooth = 0.05
        var shown: [Float] = []
        var activity: Float = 0
        var fresh = false                   // fed since the last evaluate
        var fedAt = -1e9, seenAt = -1e9
        var rest: [Float] = []              // Live: the tracker's value for each shape while the person's face rests
        var gain: [Float] = []              // Live: what a shape's value is multiplied by after its rest is taken off
        var innerRest: Float = 0, innerGain: Float = 1      // the same two for the tracker's one value for both inner brows
        var seal: [Float] = []              // Live: mouthClose to add per unit of a shape whose avatar version parts the lips too far
        var sealMost: Float = 0             // and the most of it
        var browsSeen = false               // Live: a picture of the face says how far each brow is up
        var browRise: [Float] = [0, 0, 0, 0]        // that rise, for the avatar's left brow (outer half, inner half) and its right
        var yieldsTo = -1                   // a layer that silences this one in proportion to its activity (blinks under a live face)
    }

    private var names: [String] = []
    private var index: [String: Int] = [:]
    private var layers: [Layer] = []
    private var blinkLeft = -1, blinkRight = -1
    private var innerLeft = -1, innerRight = -1, outerLeft = -1, outerRight = -1      // the brows' shapes, where the avatar has them
    private var mouthClose = -1

    private var count: Int { names.count }

    private func layer(_ i: Int, _ kind: Kind) -> Layer? {
        i >= 0 && i < layers.count && layers[i].kind == kind ? layers[i] : nil
    }

    private func add(_ kind: Kind, _ blend: LayerBlend) -> Int {
        let l = Layer()
        l.kind = kind
        l.blend = blend
        layers.append(l)
        return layers.count - 1
    }

    /// shapeNames: the avatar's shapes, in drawing order.
    public init(shapeNames: [String]) {
        for (i, name) in shapeNames.enumerated() {
            names.append(name)
            if index[name] == nil { index[name] = i }       // of two shapes with one name the first counts
        }
        blinkLeft = shapeIndex("eyeBlinkLeft")
        blinkRight = shapeIndex("eyeBlinkRight")
        innerLeft = shapeIndex("browInnerUpLeft")
        innerRight = shapeIndex("browInnerUpRight")
        outerLeft = shapeIndex("browOuterUpLeft")
        outerRight = shapeIndex("browOuterUpRight")
        mouthClose = shapeIndex("mouthClose")
    }

    /// The stack the apps use: a speech clip (layer speechLayer), the person's own face followed live
    /// (liveLayer), and blinks on top (blinkLayer: every 3.2 s, 0.16 s long). While the live layer is fed it
    /// takes the face over, blinks included; when it is no longer fed the face goes back to the speech clip
    /// and the timed blinks.
    public static func face(shapeNames: [String]) -> FaceLayers {
        let c = FaceLayers(shapeNames: shapeNames)
        _ = c.addClip(blend: .replace)                                  // speechLayer
        let live = c.addLive(blend: .replace, smoothSeconds: 0.05)      // liveLayer
        let blink = c.addBlink(period: 3.2, duration: 0.16)             // blinkLayer
        c.layers[blink].yieldsTo = live         // a face that is followed live blinks when the person does
        return c
    }

    public var shapeCount: Int { count }

    /// -1 when the avatar has no such shape.
    public func shapeIndex(_ name: String) -> Int { index[name] ?? -1 }

    // Each add... returns the layer's number (layers are applied in the order they were added), or -1.

    /// A table of weights over time (one row per frame, in the avatar's order), e.g. a speech take.
    /// It contributes nothing until it has frames and its time is zero or more.
    public func addClip(blend: LayerBlend) -> Int { add(.clip, blend) }

    /// Copies the frames in. frameCount 0 empties the layer. True on success (where the C++ returns 0).
    @discardableResult
    public func setClip(_ layer: Int, frames: [Float], frameCount: Int, fps: Double) -> Bool {
        guard let l = self.layer(layer, .clip) else { return false }
        if frameCount < 0 || (frameCount > 0 && !(fps > 0)) || frames.count < frameCount * count { return false }
        l.frames = Array(frames[0..<(frameCount * count)])
        l.frameCount = frameCount
        l.fps = fps
        return true
    }

    /// More frames at the end of the clip, for a take that is still being made (streamed speech). True on success.
    @discardableResult
    public func appendClip(_ layer: Int, frames: [Float], frameCount: Int, fps: Double) -> Bool {
        guard let l = self.layer(layer, .clip) else { return false }
        if frameCount < 0 || (frameCount > 0 && !(fps > 0)) || frames.count < frameCount * count { return false }
        if frameCount == 0 { return true }
        l.frames.append(contentsOf: frames[0..<(frameCount * count)])
        l.frameCount += frameCount
        l.fps = fps
        return true
    }

    /// Where in the clip to be: frame floor(seconds * fps), held at the last frame beyond the end; negative = not playing.
    public func setClipTime(_ layer: Int, seconds: Double) {
        if let l = self.layer(layer, .clip) { l.time = seconds }
    }

    /// Blinks: every `period` seconds of the controller's clock both eyes close and open within `duration` seconds.
    public func addBlink(period: Double, duration: Double) -> Int {
        if !(period > 0) || !(duration > 0) { return -1 }
        let i = add(.blink, .max)
        layers[i].period = period
        layers[i].duration = duration
        return i
    }

    /// Values the app sets by hand, by shape name (an expression, a test pose). Only the shapes that
    /// were set take part.
    public func addValues(blend: LayerBlend) -> Int {
        let i = add(.values, blend)
        layers[i].values = [Float](repeating: 0.0, count: count)
        layers[i].set = [Bool](repeating: false, count: count)
        return i
    }

    /// True when the avatar has that shape (where the C++ returns 0).
    @discardableResult
    public func setValue(_ layer: Int, shape shapeName: String, value: Float) -> Bool {
        let i = shapeIndex(shapeName)
        guard let l = self.layer(layer, .values), i >= 0 else { return false }
        l.values[i] = value
        l.set[i] = true
        return true
    }

    public func clearValues(_ layer: Int) {
        if let l = self.layer(layer, .values) {
            for i in 0..<l.set.count { l.set[i] = false }
        }
    }

    /// A layer fed live, by a face tracker for one: every update gives the whole face anew, and the layer
    /// follows it with a short lag (smoothSeconds, e.g. 0.05) so that a jittery tracker does not make the
    /// face tremble. It counts only while it is being fed: after about 0.4 s without an update it fades out.
    public func addLive(blend: LayerBlend, smoothSeconds: Double) -> Int {
        let i = add(.live, blend)
        let l = layers[i]
        l.smooth = cppMax(smoothSeconds, 0.0)
        l.values = [Float](repeating: 0.0, count: count)
        l.shown = [Float](repeating: 0.0, count: count)
        l.rest = [Float](repeating: 0.0, count: count)
        l.gain = [Float](repeating: 1.0, count: count)
        l.seal = [Float](repeating: 0.0, count: count)
        return i
    }

    /// The tracker's values while the person's face is at rest. With the rest known, every value given to
    /// setLive afterwards counts from its rest: (value - rest) / (1 - rest), not below 0, so that rest is 0
    /// and full is still 1. Same names and mirror as setLive. A rest above 0.6 is taken as 0.6. No names
    /// forgets the rest.
    public func setLiveRest(_ layer: Int, names: [String], values: [Float], mirror: Bool) {
        guard let l = self.layer(layer, .live) else { return }
        for i in 0..<l.rest.count { l.rest[i] = 0.0 }
        l.innerRest = 0
        for k in 0..<cppMin(names.count, values.count) {
            let name = controlAvatarName(names[k], mirror)
            // A face that was not at rest when it was measured must not take most of a shape's range away.
            let rest = cppMin(cppMax(values[k], 0.0), 0.6)
            if name == "browInnerUp" { l.innerRest = rest }
            if let i = index[name] { l.rest[i] = rest }
        }
    }

    /// How strongly the avatar answers the tracker, per value: what setLive is given (after its rest is taken
    /// off) is multiplied by the gain before it becomes the shape's weight; a weight may then pass 1. The lids
    /// are the exception: eyeBlinkLeft and eyeBlinkRight stop at 1, a shut eye, whatever their gain.
    /// Same names and mirror as setLive; values not named keep a gain of 1. No names puts every gain back to 1.
    public func setLiveGains(_ layer: Int, names: [String], gains: [Float], mirror: Bool) {
        guard let l = self.layer(layer, .live) else { return }
        for i in 0..<l.gain.count { l.gain[i] = 1.0 }
        l.innerGain = 1
        for k in 0..<cppMin(names.count, gains.count) {
            let name = controlAvatarName(names[k], mirror)
            let gain = cppMax(gains[k], 0.0)
            if name == "browInnerUp" { l.innerGain = gain }
            if let i = index[name] { l.gain[i] = gain }
        }
    }

    /// Lips that part further than the tracker means. closePerUnit: per named value, how much mouthClose
    /// undoes that per unit of the value; setLive adds the sum, weighted by the values it has just been given
    /// (rest taken off, gain applied), to the avatar's mouthClose, but never more than `most`: this is for a
    /// mouth that is shut. Same names and mirror as setLive. No names forgets them. Nothing happens on an
    /// avatar without mouthClose.
    public func setLiveSeal(_ layer: Int, names: [String], closePerUnit: [Float], most: Float, mirror: Bool) {
        guard let l = self.layer(layer, .live) else { return }
        for i in 0..<l.seal.count { l.seal[i] = 0.0 }
        l.sealMost = cppMax(most, 0.0)
        for k in 0..<cppMin(names.count, closePerUnit.count) {
            if let i = index[controlAvatarName(names[k], mirror)], i != mouthClose { l.seal[i] = cppMax(closePerUnit[k], 0.0) }
        }
    }

    /// The face as the tracker sees it now. names: the tracker's own names for its values, either as the
    /// avatar spells them ("eyeBlinkLeft") or as ARKit does ("eyeBlink_L"); values the avatar has no shape
    /// for are ignored, shapes the tracker does not give rest at 0. mirror swaps left and right, for an
    /// avatar that faces the person like a mirror.
    public func setLive(_ layer: Int, names: [String], values: [Float], mirror: Bool) {
        guard let l = self.layer(layer, .live) else { return }
        for i in 0..<l.values.count { l.values[i] = 0.0 }
        // From the value at rest (0) to the tracker's full value (1).
        func fromRest(_ value: Float, _ rest: Float) -> Float { rest > 0 ? cppMax((value - rest) / (1 - rest), 0.0) : value }
        let twoInnerBrows = innerLeft >= 0 && innerRight >= 0
        var inner: Float = -1, outerLeftValue: Float = 0, outerRightValue: Float = 0       // one value for both inner brows; the outer brows, before their gain
        var sidesGiven = false
        for k in 0..<cppMin(names.count, values.count) {
            let name = controlAvatarName(names[k], mirror)
            if twoInnerBrows && name == "browInnerUp" {
                inner = fromRest(values[k], l.innerRest)
                continue
            }
            guard let i = index[name] else { continue }
            let value = fromRest(values[k], l.rest[i])
            if i == innerLeft || i == innerRight { sidesGiven = true }
            if i == outerLeft { outerLeftValue = value }
            if i == outerRight { outerRightValue = value }
            var weight = value * l.gain[i]
            // A lid cannot shut further than shut, whatever its gain says.
            if i == blinkLeft || i == blinkRight { weight = cppMin(weight, 1.0) }
            l.values[i] = weight
        }
        if l.browsSeen {
            // The picture says which brow is up and how far; the tracker's value counts on the side that is up.
            // One pair of halves (the two outer, or the two inner): the tracker's values for the left and the right, and
            // what each becomes.
            func pair(_ riseLeft: Float, _ riseRight: Float, _ full: Float, _ trackedLeft: Float, _ trackedRight: Float) -> (left: Float, right: Float) {
                let left = cppMax(riseLeft - browNone, 0.0), right = cppMax(riseRight - browNone, 0.0)
                let top = cppMax(left, right), seen = controlSmoothstep(top / 0.03)
                func share(_ rise: Float) -> Float { top > 0 ? 1 - seen * (1 - controlSmoothstep(rise / top / 0.8)) : 1.0 }
                func own(_ rise: Float) -> Float { cppMin(rise / (full - browNone), 1.0) }
                return (cppMax(trackedLeft * share(left), own(left)), cppMax(trackedRight * share(right), own(right)))
            }
            var both = pair(l.browRise[0], l.browRise[2], browFullOuter, outerLeftValue, outerRightValue)
            if outerLeft >= 0 { l.values[outerLeft] = both.left * l.gain[outerLeft] }
            if outerRight >= 0 { l.values[outerRight] = both.right * l.gain[outerRight] }
            if twoInnerBrows {
                let il = innerLeft, ir = innerRight
                if sidesGiven {     // back to before the gain
                    let gl = l.gain[il], gr = l.gain[ir]
                    both = pair(l.browRise[1], l.browRise[3], browFullInner, gl > 0 ? l.values[il] / gl : 0, gr > 0 ? l.values[ir] / gr : 0)
                    l.values[il] = both.left * gl
                    l.values[ir] = both.right * gr
                } else {
                    let one = cppMax(inner, 0.0)
                    both = pair(l.browRise[1], l.browRise[3], browFullInner, one, one)
                    l.values[il] = both.left * l.innerGain
                    l.values[ir] = both.right * l.innerGain
                }
            }
        } else if inner >= 0 && !sidesGiven {
            // The tracker cannot tell which inner brow went up; the outer brows can. The higher side gets all of it.
            let top = cppMax(outerLeftValue, outerRightValue) + 0.15
            l.values[innerLeft] = inner * l.innerGain * cppMin((outerLeftValue + 0.15) / top, 1.0)
            l.values[innerRight] = inner * l.innerGain * cppMin((outerRightValue + 0.15) / top, 1.0)
        }
        if mouthClose >= 0 {
            // Shapes that part the avatar's lips further than the tracker means: shut the difference.
            var close: Float = 0
            for k in 0..<l.values.count { close += l.values[k] * l.seal[k] }
            l.values[mouthClose] += cppMin(close, l.sealMost)
        }
        l.fresh = true
    }

    /// How far each half of each brow is above where it rests (browHeights now, less its resting height), in
    /// the order of browHeights, for every setLive from now on; seen false = the picture says nothing (no face
    /// found, or not yet), and setLive shares the tracker's one inner value by the outer brows. With it,
    /// setLive gives each side max(the tracker's value * that side's share, the picture's own value) * gain.
    /// mirror as in setLive.
    public func setLiveBrows(_ layer: Int, rise: [Float], seen: Bool, mirror: Bool) {
        guard let l = self.layer(layer, .live) else { return }
        l.browsSeen = seen && rise.count >= 4 && rise[0].isFinite && rise[1].isFinite && rise[2].isFinite && rise[3].isFinite
        if !l.browsSeen { return }
        for k in 0..<4 { l.browRise[k] = rise[mirror ? (k + 2) % 4 : k] }       // mirrored: the person's left is the avatar's right
    }

    /// 0..1: how much the live layer counts right now (0 when it is not being fed).
    public func liveActivity(_ layer: Int) -> Float {
        if layer < 0 || layer >= layers.count { return 0 }
        let l = layers[layer]
        return l.kind == .live ? l.activity : 0
    }

    /// How strongly a layer counts, 0..1 (1 when added); for fading a layer in and out.
    public func setStrength(_ layer: Int, _ strength: Float) {
        if layer >= 0 && layer < layers.count { layers[layer].strength = cppMin(cppMax(strength, 0.0), 1.0) }
    }

    /// The weights for this moment: `now` is the controller's own clock in seconds (it drives the blinks).
    public func evaluate(now: Double) -> [Float] {
        var weights = [Float](repeating: 0.0, count: count)
        evaluate(now: now, into: &weights)
        return weights
    }

    /// The same into an array that is kept between calls; it is given shapeCount values.
    public func evaluate(now: Double, into weights: inout [Float]) {
        let n = count
        if weights.count != n { weights = [Float](repeating: 0.0, count: n) }
        weights.withUnsafeMutableBufferPointer { w in
            for i in 0..<n { w[i] = 0.0 }
            for l in layers {
                var strength = l.strength
                if l.yieldsTo >= 0 { strength *= 1 - layers[l.yieldsTo].activity }
                let blend = l.blend
                switch l.kind {
                case .clip:
                    if l.frameCount == 0 || l.time < 0 { break }
                    let frame = FaceLayers.whole(cppMin((l.time * l.fps).rounded(.down), Double(l.frameCount - 1)))
                    l.frames.withUnsafeBufferPointer { frames in
                        let row = frame * n
                        for i in 0..<n { FaceLayers.blend(blend, strength, &w[i], frames[row + i]) }
                    }
                case .blink:
                    let phase = fmod(cppMax(now, 0.0), l.period)
                    let closed: Float = phase < l.duration ? Float(sin(phase / l.duration * 3.14159265358979323846)) : 0.0
                    if blinkLeft >= 0 { FaceLayers.blend(blend, strength, &w[blinkLeft], closed) }
                    if blinkRight >= 0 { FaceLayers.blend(blend, strength, &w[blinkRight], closed) }
                case .values:
                    for i in 0..<n where l.set[i] { FaceLayers.blend(blend, strength, &w[i], l.values[i]) }
                case .live:
                    if l.fresh {
                        l.fresh = false
                        l.fedAt = now
                    }
                    // Time since the last look (none on the first, and none if the clock went back).
                    let dt = l.seenAt > -1e8 ? cppMin(cppMax(now - l.seenAt, 0.0), 0.25) : 0.0
                    l.seenAt = now
                    let fed = now - l.fedAt < 0.4 && now >= l.fedAt
                    // In and out over about a fifth of a second.
                    let step = Float(dt / 0.2)
                    l.activity = fed ? cppMin(l.activity + step, 1.0) : cppMax(l.activity - step, 0.0)
                    let follow: Float = l.smooth > 0 ? Float(1 - exp(-dt / l.smooth)) : 1.0
                    if l.activity <= 0 && !fed {
                        l.shown = l.values          // start from where the tracker is when it comes back
                        break
                    }
                    strength *= l.activity
                    l.values.withUnsafeBufferPointer { values in
                        l.shown.withUnsafeMutableBufferPointer { shown in
                            for i in 0..<n {
                                shown[i] += follow * (values[i] - shown[i])
                                FaceLayers.blend(blend, strength, &w[i], shown[i])
                            }
                        }
                    }
                }
            }
        }
    }

    @inline(__always) private static func blend(_ mode: LayerBlend, _ strength: Float, _ w: inout Float, _ value: Float) {
        switch mode {
        case .add: w += strength * value
        case .max: w = cppMax(w, strength * value)
        case .replace: w += strength * (value - w)
        }
    }

    /// int(x) as the C++ does it on arm64: toward zero; the nearest end of the range beyond it; 0 for not-a-number.
    @inline(__always) private static func whole(_ x: Double) -> Int {
        if x.isNaN { return 0 }
        if x >= 2147483647.0 { return 2147483647 }
        if x <= -2147483648.0 { return -2147483648 }
        return Int(x)
    }
}

/// The brows, one side at a time, from a picture of the face: how high each brow stands above its own eye,
/// from the 478 points of MediaPipe's face landmarker given as x, y, z in one unit (pixels: x * width,
/// y * height, z * width). Each brow is measured in two halves, because they move apart. The four heights:
/// the person's own left brow's outer half, its inner half, the right brow's outer half, its inner half: the
/// distance from the line of that eye's corners to the middle of that half of the brow, along the face's own
/// up (measured in three dimensions, so a turned or tilted head changes it little), as a fraction of the
/// distance between the eyes. nil when the points cannot be a face.
public func browHeights(landmarksXYZ p: [Float]) -> [Float]? {
    if p.count < 478 * 3 { return nil }
    // MediaPipe's numbers. "Right" is the person's own right.
    // Each half: two points of the brow's upper edge and the two below them.
    let rightOuter = [70, 63, 46, 53], rightInner = [66, 107, 65, 55]
    let leftOuter = [300, 293, 276, 283], leftInner = [296, 336, 295, 285]
    func at(_ i: Int) -> (Double, Double, Double) { (Double(p[3 * i]), Double(p[3 * i + 1]), Double(p[3 * i + 2])) }
    func middle(_ which: [Int]) -> (Double, Double, Double) {
        var m = (0.0, 0.0, 0.0)
        let n = Double(which.count)
        for k in which {
            let q = at(k)
            m.0 += q.0 / n
            m.1 += q.1 / n
            m.2 += q.2 / n
        }
        return m
    }
    let er = middle([33, 133]), el = middle([362, 263])
    var across = (el.0 - er.0, el.1 - er.1, el.2 - er.2)
    let between = (across.0 * across.0 + across.1 * across.1 + across.2 * across.2).squareRoot()
    if !(between > 1e-6) || !between.isFinite { return nil }
    across.0 /= between
    across.1 /= between
    across.2 /= between
    // Up: from under the nose (2) to between the eyes (168), two points no expression moves, less its part along the eyes' line.
    let top = at(168), bottom = at(2)
    var up = (top.0 - bottom.0, top.1 - bottom.1, top.2 - bottom.2)
    let along = up.0 * across.0 + up.1 * across.1 + up.2 * across.2
    up.0 -= along * across.0
    up.1 -= along * across.1
    up.2 -= along * across.2
    let length = (up.0 * up.0 + up.1 * up.1 + up.2 * up.2).squareRoot()
    if !(length > 1e-6) || !length.isFinite { return nil }
    up.0 /= length
    up.1 /= length
    up.2 /= length
    func height(_ brow: [Int], _ eye: (Double, Double, Double)) -> Float {
        let b = middle(brow)
        return Float(((b.0 - eye.0) * up.0 + (b.1 - eye.1) * up.1 + (b.2 - eye.2) * up.2) / between)
    }
    let heights = [height(leftOuter, el), height(leftInner, el), height(rightOuter, er), height(rightInner, er)]
    return heights[0].isFinite && heights[1].isFinite && heights[2].isFinite && heights[3].isFinite ? heights : nil
}

/// Where a value rests, from what it has been lately: the value its lower three fifths crowd around most
/// closely (the mean of the densest stretch 0.016 wide). For a brow's height: brows rest most of the time; a
/// raise is among the upper values and is left out, a frown or a grin pulls the brow down only for a while.
/// 0 when there are no values.
public func restingValue(_ values: [Float]) -> Float {
    let count = values.count
    if count <= 0 { return 0 }
    var low = values.sorted()
    low.removeSubrange(cppMax(Int((Double(count) * 0.6).rounded(.up)), 1)...)
    // The stretch 0.016 wide that holds most of them (two pointers over the sorted values), then its mean.
    let width: Float = 0.016
    var bestFrom = 0, bestCount = 0
    var to = 0
    for from in 0..<low.count {
        while to < low.count && low[to] - low[from] <= width { to += 1 }
        if to - from > bestCount {
            bestCount = to - from
            bestFrom = from
        }
    }
    var sum = 0.0
    for i in bestFrom..<(bestFrom + bestCount) { sum += Double(low[i]) }
    return Float(sum / Double(bestCount))
}
