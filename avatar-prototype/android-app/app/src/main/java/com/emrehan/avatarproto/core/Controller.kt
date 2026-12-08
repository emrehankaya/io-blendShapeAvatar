// Layered blendshape control, in Kotlin: the twin of core/src/control.cpp (its interface is described in
// core/include/avatar_core_control.h).
//
// What the avatar's face does at a given moment: a stack of layers that each say something about
// some blendshapes, blended in order into one row of weights for the renderer. Independent of where a
// layer's numbers come from (a lip-sync model's take, a timer, the app itself).
//
//   val c = FaceLayers(names)                                  // the avatar's shapes, in drawing order
//   val speech = c.addClip(FaceLayers.BLEND_REPLACE)           // a take, played against the audio's clock
//   val blink = c.addBlink(3.2, 0.16)                          // on top: eyes close now and then
//   ...
//   c.setClip(speech, take.avatarFrames, take.frameCount, 30.0)
//   every screen refresh:
//       c.setClipTime(speech, secondsOfAudioHeard)             // negative while nothing plays
//       c.evaluate(secondsSinceStart, weights)
//
// A controller is not thread safe: use it from one thread (the one that draws).
package com.emrehan.avatarproto.core

import kotlin.math.ceil
import kotlin.math.exp
import kotlin.math.floor
import kotlin.math.sin
import kotlin.math.sqrt

// std::min and std::max as the C++ has them (the first value unless the second is smaller, or larger), so
// that a NaN or a -0 goes the same way in both.
private fun lower(a: Double, b: Double): Double = if (b < a) b else a
private fun higher(a: Double, b: Double): Double = if (a < b) b else a
private fun lower(a: Float, b: Float): Float = if (b < a) b else a
private fun higher(a: Float, b: Float): Float = if (a < b) b else a

// "eyeBlink_L" (ARKit's spelling) -> "eyeBlinkLeft"; with mirror, left and right change places.
private fun avatarName(given: String, mirror: Boolean): String {
    var name = given
    if (name.endsWith("_L")) name = name.substring(0, name.length - 2) + "Left"
    else if (name.endsWith("_R")) name = name.substring(0, name.length - 2) + "Right"
    if (mirror) {
        if (name.endsWith("Left")) name = name.substring(0, name.length - 4) + "Right"
        else if (name.endsWith("Right")) name = name.substring(0, name.length - 5) + "Left"
    }
    return name
}

// The brows in a picture (Brows.heights), as a fraction of the distance between the eyes: a rise below
// BROW_NONE is the measurement's own unrest; a brow raised as far as it goes rises by BROW_FULL_OUTER at its
// outer half and BROW_FULL_INNER at its inner half (one person, both brows up: 0.103 and 0.149 where ARKit
// said 0.89 and 0.94).
private const val BROW_NONE = 0.015f
private const val BROW_FULL_OUTER = 0.115f
private const val BROW_FULL_INNER = 0.16f

private fun smoothstep(value: Float): Float {
    val x = lower(higher(value, 0.0f), 1.0f)
    return x * x * (3 - 2 * x)
}

/** avc_controller. Each add* returns the layer's number (layers are applied in the order they were added), or -1. */
class FaceLayers(shapeNames: List<String>) {
    private class Layer(val kind: Int, val blend: Int) {
        var strength = 1f
        // Clip
        var frames = FloatArray(0)      // the first frameCount * shapes values are the clip
        var frameCount = 0
        var fps = 30.0
        var time = -1.0
        // Blink
        var period = 3.2
        var duration = 0.16
        // Values
        var values = FloatArray(0)
        var set = BooleanArray(0)
        // Live: `values` is where the tracker says the face is; `shown` follows it; `activity` fades the layer in and out.
        var smooth = 0.05
        var shown = FloatArray(0)
        var activity = 0f
        var fresh = false               // fed since the last evaluate
        var fedAt = -1e9
        var seenAt = -1e9
        var rest = FloatArray(0)        // Live: the tracker's value for each shape while the person's face rests
        var gain = FloatArray(0)        // Live: what a shape's value is multiplied by after its rest is taken off
        var innerRest = 0f              // the same two for the tracker's one value for both inner brows
        var innerGain = 1f
        var seal = FloatArray(0)        // Live: mouthClose to add per unit of a shape whose avatar version parts the lips too far
        var sealMost = 0f               // and the most of it
        var browsSeen = false           // Live: a picture of the face says how far each brow is up
        val browRise = floatArrayOf(0f, 0f, 0f, 0f)     // that rise, for the avatar's left brow (outer half, inner half) and its right
        var yieldsTo = -1               // a layer that silences this one in proportion to its activity (blinks under a live face)
    }

    private val names = ArrayList<String>(shapeNames)
    private val index = HashMap<String, Int>()
    private val layers = ArrayList<Layer>()
    private val blinkLeft: Int
    private val blinkRight: Int
    private val innerLeft: Int      // the brows' shapes, where the avatar has them
    private val innerRight: Int
    private val outerLeft: Int
    private val outerRight: Int
    private val mouthClose: Int
    private val two = FloatArray(2)     // what `pair` gives: the left and the right

    init {
        for (i in names.indices) if (!index.containsKey(names[i])) index[names[i]] = i
        blinkLeft = shapeIndex("eyeBlinkLeft")
        blinkRight = shapeIndex("eyeBlinkRight")
        innerLeft = shapeIndex("browInnerUpLeft")
        innerRight = shapeIndex("browInnerUpRight")
        outerLeft = shapeIndex("browOuterUpLeft")
        outerRight = shapeIndex("browOuterUpRight")
        mouthClose = shapeIndex("mouthClose")
    }

    private fun layerOf(i: Int, kind: Int): Layer? = if (i >= 0 && i < layers.size && layers[i].kind == kind) layers[i] else null

    private fun add(kind: Int, blend: Int): Int {
        layers.add(Layer(kind, blend))
        return layers.size - 1
    }

    val shapeCount: Int get() = names.size

    /** -1 when the avatar has no such shape. */
    fun shapeIndex(name: String?): Int = if (name == null) -1 else index[name] ?: -1

    /**
     * A table of weights over time (one row per frame, in the avatar's order), e.g. a speech take.
     * It contributes nothing until it has frames and its time is zero or more.
     */
    fun addClip(blend: Int): Int = add(CLIP, blend)

    /** Copies the frames in (from frames[offset] on). frameCount 0 empties the layer. Returns 0 on success. */
    fun setClip(layer: Int, frames: FloatArray?, frameCount: Int, fps: Double, offset: Int = 0): Int {
        val l = layerOf(layer, CLIP)
        if (l == null || frameCount < 0 || (frameCount > 0 && (frames == null || !(fps > 0)))) return 1
        l.frames = if (frames == null) FloatArray(0) else frames.copyOfRange(offset, offset + frameCount * shapeCount)
        l.frameCount = frameCount
        l.fps = fps
        return 0
    }

    /** More frames at the end of the clip, for a take that is still being made (streamed speech). Returns 0 on success. */
    fun appendClip(layer: Int, frames: FloatArray?, frameCount: Int, fps: Double, offset: Int = 0): Int {
        val l = layerOf(layer, CLIP)
        if (l == null || frameCount < 0 || (frameCount > 0 && (frames == null || !(fps > 0)))) return 1
        if (frameCount == 0) return 0
        val held = l.frameCount * shapeCount
        val more = frameCount * shapeCount
        if (held + more > l.frames.size) l.frames = l.frames.copyOf(maxOf(2 * l.frames.size, held + more))
        System.arraycopy(frames!!, offset, l.frames, held, more)
        l.frameCount += frameCount
        l.fps = fps
        return 0
    }

    /** Where in the clip to be: frame floor(seconds * fps), held at the last frame beyond the end; negative = not playing. */
    fun setClipTime(layer: Int, seconds: Double) {
        layerOf(layer, CLIP)?.time = seconds
    }

    /** Blinks: every `period` seconds of the controller's clock both eyes close and open within `duration` seconds. */
    fun addBlink(period: Double, duration: Double): Int {
        if (!(period > 0) || !(duration > 0)) return -1
        val i = add(BLINK, BLEND_MAX)
        layers[i].period = period
        layers[i].duration = duration
        return i
    }

    /**
     * Values the app sets by hand, by shape name (an expression, a test pose). Only the shapes that
     * were set take part.
     */
    fun addValues(blend: Int): Int {
        val i = add(VALUES, blend)
        layers[i].values = FloatArray(shapeCount)
        layers[i].set = BooleanArray(shapeCount)
        return i
    }

    /** Returns 0 when the avatar has that shape. */
    fun setValue(layer: Int, shapeName: String?, value: Float): Int {
        val l = layerOf(layer, VALUES)
        val i = shapeIndex(shapeName)
        if (l == null || i < 0) return 1
        l.values[i] = value
        l.set[i] = true
        return 0
    }

    fun clearValues(layer: Int) {
        layerOf(layer, VALUES)?.set?.fill(false)
    }

    /**
     * A layer fed live, by a face tracker for one: every update gives the whole face anew, and the layer
     * follows it with a short lag (smoothSeconds, e.g. 0.05) so that a jittery tracker does not make the
     * face tremble. It counts only while it is being fed: after about 0.4 s without an update it fades out.
     */
    fun addLive(blend: Int, smoothSeconds: Double): Int {
        val i = add(LIVE, blend)
        val l = layers[i]
        l.smooth = higher(smoothSeconds, 0.0)
        l.values = FloatArray(shapeCount)
        l.shown = FloatArray(shapeCount)
        l.rest = FloatArray(shapeCount)
        l.gain = FloatArray(shapeCount) { 1.0f }
        l.seal = FloatArray(shapeCount)
        return i
    }

    /**
     * The tracker's values while the person's face is at rest: every value given to setLive afterwards counts from
     * its rest: (value - rest) / (1 - rest), not below 0, so that rest is 0 and full is still 1. Same names and
     * mirror as setLive. A rest above 0.6 is taken as 0.6. count 0 forgets the rest.
     */
    fun setLiveRest(layer: Int, names: List<String?>?, values: FloatArray?, mirror: Boolean, count: Int = names?.size ?: 0) {
        val l = layerOf(layer, LIVE) ?: return
        l.rest.fill(0.0f)
        l.innerRest = 0f
        if (names == null || values == null) return
        for (k in 0 until count) {
            val given = names[k] ?: continue
            val name = avatarName(given, mirror)
            // A face that was not at rest when it was measured must not take most of a shape's range away.
            val rest = lower(higher(values[k], 0.0f), 0.6f)
            if (name == "browInnerUp") l.innerRest = rest
            val i = index[name]
            if (i != null) l.rest[i] = rest
        }
    }

    /**
     * How strongly the avatar answers the tracker, per value: what setLive is given (after its rest is taken off)
     * is multiplied by the gain before it becomes the shape's weight; a weight may then pass 1. The lids are the
     * exception: eyeBlinkLeft and eyeBlinkRight stop at 1, a shut eye, whatever their gain. Same names and mirror as
     * setLive; values not named keep a gain of 1. count 0 puts every gain back to 1.
     */
    fun setLiveGains(layer: Int, names: List<String?>?, gains: FloatArray?, mirror: Boolean, count: Int = names?.size ?: 0) {
        val l = layerOf(layer, LIVE) ?: return
        l.gain.fill(1.0f)
        l.innerGain = 1f
        if (names == null || gains == null) return
        for (k in 0 until count) {
            val given = names[k] ?: continue
            val name = avatarName(given, mirror)
            val gain = higher(gains[k], 0.0f)
            if (name == "browInnerUp") l.innerGain = gain
            val i = index[name]
            if (i != null) l.gain[i] = gain
        }
    }

    /**
     * Lips that part further than the tracker means. closePerUnit: per named value, how much mouthClose undoes that
     * per unit of the value; setLive adds the sum, weighted by the values it has just been given (rest taken off, gain
     * applied), to the avatar's mouthClose, but never more than `most`. Same names and mirror as setLive. count 0
     * forgets them. Nothing happens on an avatar without mouthClose.
     */
    fun setLiveSeal(layer: Int, names: List<String?>?, closePerUnit: FloatArray?, most: Float, mirror: Boolean, count: Int = names?.size ?: 0) {
        val l = layerOf(layer, LIVE) ?: return
        l.seal.fill(0.0f)
        l.sealMost = higher(most, 0.0f)
        if (names == null || closePerUnit == null) return
        for (k in 0 until count) {
            val given = names[k] ?: continue
            val i = index[avatarName(given, mirror)]
            if (i != null && i != mouthClose) l.seal[i] = higher(closePerUnit[k], 0.0f)
        }
    }

    // One pair of halves (the two outer, or the two inner): the tracker's values for the left and the right, and
    // what each becomes (in `two`).
    private fun pair(riseLeft: Float, riseRight: Float, full: Float, trackedLeft: Float, trackedRight: Float) {
        val left = higher(riseLeft - BROW_NONE, 0.0f)
        val right = higher(riseRight - BROW_NONE, 0.0f)
        val top = higher(left, right)
        val seen = smoothstep(top / 0.03f)
        val shareLeft = if (top > 0) 1 - seen * (1 - smoothstep(left / top / 0.8f)) else 1.0f
        val shareRight = if (top > 0) 1 - seen * (1 - smoothstep(right / top / 0.8f)) else 1.0f
        val ownLeft = lower(left / (full - BROW_NONE), 1.0f)
        val ownRight = lower(right / (full - BROW_NONE), 1.0f)
        two[0] = higher(trackedLeft * shareLeft, ownLeft)
        two[1] = higher(trackedRight * shareRight, ownRight)
    }

    /**
     * The face as the tracker sees it now. names: the tracker's own names for its values, either as the
     * avatar spells them ("eyeBlinkLeft") or as ARKit does ("eyeBlink_L"); values the avatar has no shape
     * for are ignored, shapes the tracker does not give rest at 0. mirror swaps left and right, for an
     * avatar that faces the person like a mirror.
     */
    fun setLive(layer: Int, names: List<String?>?, values: FloatArray?, mirror: Boolean, count: Int = names?.size ?: 0) {
        val l = layerOf(layer, LIVE)
        if (l == null || names == null || values == null) return
        l.values.fill(0.0f)
        val twoInnerBrows = innerLeft >= 0 && innerRight >= 0
        var inner = -1f         // one value for both inner brows
        var outerLeftValue = 0f // the outer brows, before their gain
        var outerRightValue = 0f
        var sidesGiven = false
        for (k in 0 until count) {
            val given = names[k] ?: continue
            val name = avatarName(given, mirror)
            if (twoInnerBrows && name == "browInnerUp") {
                inner = fromRest(values[k], l.innerRest)
                continue
            }
            val i = index[name] ?: continue
            val value = fromRest(values[k], l.rest[i])
            if (i == innerLeft || i == innerRight) sidesGiven = true
            if (i == outerLeft) outerLeftValue = value
            if (i == outerRight) outerRightValue = value
            var weight = value * l.gain[i]
            // A lid cannot shut further than shut, whatever its gain says.
            if (i == blinkLeft || i == blinkRight) weight = lower(weight, 1.0f)
            l.values[i] = weight
        }
        if (l.browsSeen) {
            // The picture says which brow is up and how far; the tracker's value counts on the side that is up.
            pair(l.browRise[0], l.browRise[2], BROW_FULL_OUTER, outerLeftValue, outerRightValue)
            var left = two[0]
            var right = two[1]
            if (outerLeft >= 0) l.values[outerLeft] = left * l.gain[outerLeft]
            if (outerRight >= 0) l.values[outerRight] = right * l.gain[outerRight]
            if (twoInnerBrows) {
                if (sidesGiven) {      // back to before the gain
                    val gl = l.gain[innerLeft]
                    val gr = l.gain[innerRight]
                    pair(l.browRise[1], l.browRise[3], BROW_FULL_INNER, if (gl > 0) l.values[innerLeft] / gl else 0f, if (gr > 0) l.values[innerRight] / gr else 0f)
                    left = two[0]
                    right = two[1]
                    l.values[innerLeft] = left * gl
                    l.values[innerRight] = right * gr
                } else {
                    val both = higher(inner, 0.0f)
                    pair(l.browRise[1], l.browRise[3], BROW_FULL_INNER, both, both)
                    left = two[0]
                    right = two[1]
                    l.values[innerLeft] = left * l.innerGain
                    l.values[innerRight] = right * l.innerGain
                }
            }
        } else if (inner >= 0 && !sidesGiven) {
            // The tracker cannot tell which inner brow went up; the outer brows can. The higher side gets all of it.
            val top = higher(outerLeftValue, outerRightValue) + 0.15f
            l.values[innerLeft] = inner * l.innerGain * lower((outerLeftValue + 0.15f) / top, 1.0f)
            l.values[innerRight] = inner * l.innerGain * lower((outerRightValue + 0.15f) / top, 1.0f)
        }
        if (mouthClose >= 0) {
            // Shapes that part the avatar's lips further than the tracker means: shut the difference.
            var close = 0f
            for (k in l.values.indices) close += l.values[k] * l.seal[k]
            l.values[mouthClose] += lower(close, l.sealMost)
        }
        l.fresh = true
    }

    // From the value at rest (0) to the tracker's full value (1).
    private fun fromRest(value: Float, rest: Float): Float = if (rest > 0) higher((value - rest) / (1 - rest), 0.0f) else value

    /**
     * How far each half of each brow is above where it rests (Brows.heights now, less its resting height), in the
     * order of Brows.heights, for every setLive from now on; seen false = the picture says nothing (no face found,
     * or not yet). mirror as in setLive.
     */
    fun setLiveBrows(layer: Int, rise: FloatArray?, seen: Boolean, mirror: Boolean) {
        val l = layerOf(layer, LIVE) ?: return
        l.browsSeen = seen && rise != null && rise[0].isFinite() && rise[1].isFinite() && rise[2].isFinite() && rise[3].isFinite()
        if (!l.browsSeen) return
        for (k in 0 until 4) l.browRise[k] = rise!![if (mirror) (k + 2) % 4 else k]       // mirrored: the person's left is the avatar's right
    }

    /** 0..1: how much the live layer counts right now (0 when it is not being fed). */
    fun liveActivity(layer: Int): Float {
        if (layer < 0 || layer >= layers.size) return 0f
        val l = layers[layer]
        return if (l.kind == LIVE) l.activity else 0f
    }

    /** How strongly a layer counts, 0..1 (1 when added); for fading a layer in and out. */
    fun setStrength(layer: Int, strength: Float) {
        if (layer >= 0 && layer < layers.size) layers[layer].strength = lower(higher(strength, 0.0f), 1.0f)
    }

    private fun blend(weights: FloatArray, shape: Int, value: Float, mode: Int, strength: Float) {
        val w = weights[shape]
        weights[shape] = when (mode) {
            BLEND_ADD -> w + strength * value
            BLEND_MAX -> higher(w, strength * value)
            else -> w + strength * (value - w)
        }
    }

    /**
     * The weights for this moment: `now` is the controller's own clock in seconds (it drives the
     * blinks); `weights` receives shapeCount values.
     */
    fun evaluate(now: Double, weights: FloatArray) {
        val n = shapeCount
        java.util.Arrays.fill(weights, 0, n, 0.0f)
        for (at in 0 until layers.size) {
            val l = layers[at]
            var strength = l.strength
            if (l.yieldsTo >= 0) strength *= 1 - layers[l.yieldsTo].activity
            when (l.kind) {
                CLIP -> {
                    if (l.frameCount == 0 || l.time < 0) continue
                    val frame = lower(floor(l.time * l.fps), (l.frameCount - 1).toDouble()).toInt()
                    val row = frame * n
                    for (i in 0 until n) blend(weights, i, l.frames[row + i], l.blend, strength)
                }
                BLINK -> {
                    val phase = higher(now, 0.0) % l.period
                    val closed = if (phase < l.duration) sin(phase / l.duration * 3.14159265358979323846).toFloat() else 0.0f
                    if (blinkLeft >= 0) blend(weights, blinkLeft, closed, l.blend, strength)
                    if (blinkRight >= 0) blend(weights, blinkRight, closed, l.blend, strength)
                }
                VALUES -> {
                    for (i in 0 until n)
                        if (l.set[i]) blend(weights, i, l.values[i], l.blend, strength)
                }
                LIVE -> {
                    if (l.fresh) {
                        l.fresh = false
                        l.fedAt = now
                    }
                    // Time since the last look (none on the first, and none if the clock went back).
                    val dt = if (l.seenAt > -1e8) lower(higher(now - l.seenAt, 0.0), 0.25) else 0.0
                    l.seenAt = now
                    val fed = now - l.fedAt < 0.4 && now >= l.fedAt
                    // In and out over about a fifth of a second.
                    val step = (dt / 0.2).toFloat()
                    l.activity = if (fed) lower(l.activity + step, 1.0f) else higher(l.activity - step, 0.0f)
                    val follow = if (l.smooth > 0) (1 - exp(-dt / l.smooth)).toFloat() else 1.0f
                    if (l.activity <= 0 && !fed) {
                        System.arraycopy(l.values, 0, l.shown, 0, n)         // start from where the tracker is when it comes back
                        continue
                    }
                    strength *= l.activity
                    for (i in 0 until n) {
                        l.shown[i] += follow * (l.values[i] - l.shown[i])
                        blend(weights, i, l.shown[i], l.blend, strength)
                    }
                }
            }
        }
    }

    companion object {
        const val BLEND_REPLACE = 0     // the layer's value takes the place of what is below (faded by its strength)
        const val BLEND_ADD = 1         // added to what is below
        const val BLEND_MAX = 2         // the larger of the two

        const val FACE_SPEECH = 0
        const val FACE_LIVE = 1
        const val FACE_BLINK = 2

        private const val CLIP = 0
        private const val BLINK = 1
        private const val VALUES = 2
        private const val LIVE = 3

        /**
         * avc_controller_create_face: the stack the apps use: a speech clip (layer FACE_SPEECH), the person's own face
         * followed live (FACE_LIVE), and blinks on top (FACE_BLINK: every 3.2 s, 0.16 s long). While the live layer is fed
         * it takes the face over, blinks included; when it is no longer fed the face goes back to the speech clip and
         * the timed blinks.
         */
        fun face(shapeNames: List<String>): FaceLayers {
            val c = FaceLayers(shapeNames)
            c.addClip(BLEND_REPLACE)                    // FACE_SPEECH
            val live = c.addLive(BLEND_REPLACE, 0.05)   // FACE_LIVE
            val blink = c.addBlink(3.2, 0.16)           // FACE_BLINK
            c.layers[blink].yieldsTo = live      // a face that is followed live blinks when the person does
            return c
        }
    }
}

object Brows {
    // MediaPipe's numbers. "Right" is the person's own right.
    // Each half: two points of the brow's upper edge and the two below them.
    private val RIGHT_OUTER = intArrayOf(70, 63, 46, 53)
    private val RIGHT_INNER = intArrayOf(66, 107, 65, 55)
    private val LEFT_OUTER = intArrayOf(300, 293, 276, 283)
    private val LEFT_INNER = intArrayOf(296, 336, 295, 285)
    private val EYE_RIGHT = intArrayOf(33, 133)
    private val EYE_LEFT = intArrayOf(362, 263)

    private fun middle(p: FloatArray, which: IntArray): DoubleArray {
        val n = which.size
        val m = DoubleArray(3)
        for (k in 0 until n) for (a in 0 until 3) m[a] += p[3 * which[k] + a].toDouble() / n
        return m
    }

    private fun height(p: FloatArray, brow: IntArray, eye: DoubleArray, up: DoubleArray, between: Double): Float {
        val b = middle(p, brow)
        return (((b[0] - eye[0]) * up[0] + (b[1] - eye[1]) * up[1] + (b[2] - eye[2]) * up[2]) / between).toFloat()
    }

    /**
     * avc_brow_heights: how high each brow stands above its own eye, from the 478 points of MediaPipe's face
     * landmarker given as x, y, z in one unit (pixels: x * width, y * height, z * width). Each brow is measured in two
     * halves, because they move apart. The four heights: the person's own left brow's outer half, its inner half,
     * the right brow's outer half, its inner half: the distance from the line of that eye's corners to the middle of
     * that half of the brow, along the face's own up (measured in three dimensions, so a turned or tilted head changes
     * it little), as a fraction of the distance between the eyes. null when the points cannot be a face.
     */
    fun heights(landmarksXyz: FloatArray): FloatArray? {
        val p = landmarksXyz
        val er = middle(p, EYE_RIGHT)
        val el = middle(p, EYE_LEFT)
        val across = doubleArrayOf(el[0] - er[0], el[1] - er[1], el[2] - er[2])
        val between = sqrt(across[0] * across[0] + across[1] * across[1] + across[2] * across[2])
        if (!(between > 1e-6) || !between.isFinite()) return null
        for (a in 0 until 3) across[a] /= between
        // Up: from under the nose (2) to between the eyes (168), two points no expression moves, less its part along the eyes' line.
        val up = doubleArrayOf(p[3 * 168].toDouble() - p[3 * 2].toDouble(), p[3 * 168 + 1].toDouble() - p[3 * 2 + 1].toDouble(), p[3 * 168 + 2].toDouble() - p[3 * 2 + 2].toDouble())
        val along = up[0] * across[0] + up[1] * across[1] + up[2] * across[2]
        for (a in 0 until 3) up[a] -= along * across[a]
        val length = sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2])
        if (!(length > 1e-6) || !length.isFinite()) return null
        for (a in 0 until 3) up[a] /= length
        val heights = floatArrayOf(
            height(p, LEFT_OUTER, el, up, between), height(p, LEFT_INNER, el, up, between),
            height(p, RIGHT_OUTER, er, up, between), height(p, RIGHT_INNER, er, up, between),
        )
        return if (heights[0].isFinite() && heights[1].isFinite() && heights[2].isFinite() && heights[3].isFinite()) heights else null
    }

    /**
     * avc_resting_value: where a value rests, from what it has been lately: the value its lower three fifths crowd
     * around most closely (the mean of the densest stretch 0.016 wide). For a brow's height: brows rest most of the
     * time; a raise is among the upper values and is left out, a frown or a grin pulls the brow down only for a while.
     * Returns 0 when count is 0.
     */
    fun restingValue(values: FloatArray, count: Int = values.size): Float {
        if (count <= 0) return 0f
        val low = values.copyOf(count)
        low.sort()
        val kept = maxOf(ceil(count * 0.6).toInt(), 1)
        // The stretch 0.016 wide that holds most of them (two pointers over the sorted values), then its mean.
        val width = 0.016f
        var bestFrom = 0
        var bestCount = 0
        var to = 0
        for (from in 0 until kept) {
            while (to < kept && low[to] - low[from] <= width) ++to
            if (to - from > bestCount) {
                bestCount = to - from
                bestFrom = from
            }
        }
        var sum = 0.0
        for (i in bestFrom until bestFrom + bestCount) sum += low[i]
        return (sum / bestCount.toDouble()).toFloat()
    }
}
