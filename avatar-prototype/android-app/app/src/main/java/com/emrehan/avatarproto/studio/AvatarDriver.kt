package com.emrehan.avatarproto.studio

import android.os.Debug
import com.emrehan.avatarproto.LiveFace
import com.emrehan.avatarproto.Native
import com.emrehan.avatarproto.StreamPlayback
import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.sin

/**
 * Moves the avatar for one picture: reads what the cards and the speech ask for (FaceInputs), has the shared controller
 * give the face and the head for the moment, and hands them to the renderer. Step by step the Mac and iPhone apps'
 * AvatarDriver.swift, so that what is set on one looks the same on the others. Use from the drawing thread.
 */
class AvatarDriver(shapeNames: Array<String>, private val resources: String) {
    private var face = Native.createFace(shapeNames)
    val weights = FloatArray(shapeNames.size)
    /** The camera's turn round the head for the picture, degrees. */
    var yaw = 0f
        private set
    private var speechShown: Speech? = null
    private var streamShown: StreamPlayback? = null
    private var streamTaken = 0                         // values of the stream's frames already given to the controller
    private var liveStamp = -1
    private var restStamp = -1
    private var liveYaw = 0f
    private val headShown = FloatArray(3)               // the person's head pose, smoothed
    private val ownShown = FloatArray(3)                // the head's own motion with the speech, eased (it stops at once with the sound)
    private val pose = FloatArray(6)
    private val round = IntArray(1)
    private var lightingShown = -1
    private var meshShown = MeshView.OFF
    private var moodShown = -1
    // The body's weights as drawn: they follow the ones asked for in about a tenth of a second, so that a pose picked from
    // the card is a movement and not a jump.
    private var bodyNames = emptyArray<String>()
    private var bodyShown = FloatArray(0)
    private var bodyAt = -1.0
    private val bodyHead = FloatArray(3)                // what the body's own movement turns the head by
    // The last second's frames, for inputs.frameStats.
    private var framesCounted = 0
    private var stepNanos = 0L
    private var gpuMs = 0.0
    private var gpuCounted = 0
    private var countedSince = System.nanoTime()
    private val late = FloatArray(4)

    /** What the mesh is made of, when it is first shown for this avatar. */
    @Volatile var onMesh: ((List<MeshPart>) -> Unit)? = null

    /** A renderer was built for an avatar: everything set is set again. */
    fun loaded(renderer: Long) {
        Native.setFaceTeeth(face, renderer)
        restStamp = -1
        meshShown = MeshView.OFF
        bodyNames = if (Native.hasBody(renderer)) BodyGuide.names(resources) else emptyArray()
        bodyAt = -1.0
        bodyHead.fill(0f)
        lightingShown = -1                              // the light set by hand, if any, again on the new renderer
    }

    fun close() {
        if (face != 0L) Native.destroyFace(face)
        face = 0L
    }

    /** Sets the avatar's face, head, light and camera for the moment `t` (seconds on the view's own clock); the weights and the yaw are for Native.drawFrame. */
    fun pose(renderer: Long, inputs: FaceInputs, t: Double) {
        val heard = takeSpeech(inputs, t)
        val live = inputs.live?.latest
        takeLive(live)
        val mesh = inputs.meshView
        if (mesh != meshShown) {
            if (meshShown == MeshView.OFF) onMesh?.invoke(MeshPart.read(Native.meshParts(renderer)))
            meshShown = mesh
            Native.setMeshView(renderer, mesh.ordinal)
        }
        val mood = inputs.mood
        if (inputs.moodStamp != moodShown) {
            moodShown = inputs.moodStamp
            Native.setFaceMood(face, mood?.ordinal ?: -1, inputs.moodIntensity, inputs.moodPace, inputs.moodNoise)
        }
        if (inputs.lightingStamp != lightingShown) {
            lightingShown = inputs.lightingStamp
            inputs.lighting?.let { if (it.size == 9) Native.setLighting(renderer, it) }
        }
        Native.faceWeights(face, t, heard, weights)
        val manual = inputs.manual
        if (manual.isNotEmpty()) {
            if (inputs.manualOnly) weights.fill(0f)
            for ((k, value) in manual) if (k < weights.size) weights[k] = value
        }
        inputs.lastWeights = weights.copyOf()
        if (bodyNames.isNotEmpty()) moveBody(renderer, inputs, t)
        // The waiting: where it is, and its round's plan when another feeling or round begins.
        val seconds = Native.faceIdleTime(face, round)
        inputs.idleClock = if (seconds < 0) null else IdleClock(seconds, round[0])
        if (seconds >= 0 && mood != null && inputs.idlePlan.let { it == null || it.mood != mood.ordinal || it.round != round[0] }) {
            val flat = Native.faceIdleBeats(face, mood.ordinal, round[0])
            inputs.idlePlan = IdlePlan(mood.ordinal, round[0], List(flat.size / 3) { IdleBeat(flat[3 * it], flat[3 * it + 1], flat[3 * it + 2].toInt()) })
        }
        // The slow sway gives way to the person's own head turn while the camera follows their face: the avatar turns its
        // head on its neck as the person does (or, with followHead off, the camera goes round it).
        val followed = Native.faceLiveActivity(face)    // (it fades when the face is lost, and so does its head turn)
        val led = inputs.orbit.step(t)
        val sway = if (inputs.sway) (12 * sin(t * 0.4) * (1 - led.led)).toFloat() else 0f
        Native.setOrbit(renderer, led.pitch.toFloat(), OrbitCamera.towardsFace(led.zoom, inputs.orbit.body).toFloat(), led.led > 0)
        val turned = inputs.manualYaw + led.yaw.toFloat()
        if (live != null) {
            for (k in 0 until 3) {
                val wanted = (live.head[k] - live.restHead[k]).coerceIn(-LIMITS[k], LIMITS[k])
                headShown[k] += 0.5f * (wanted - headShown[k])          // the measurement shakes a little from picture to picture
            }
            liveYaw = live.yaw
        }
        // The head's own motion with the speech, eased here too (a sound stopped halfway would stop it at once), and the
        // waiting's while a mood is set. Both give way to the person's own head.
        val style = inputs.headStyle?.takeIf { inputs.talking }
        Native.faceHead(face, style?.ordinal ?: -1, inputs.headMotionAmount, pose)
        val hand = inputs.manualHead
        val head = FloatArray(3)
        for (k in 0 until 3) {
            ownShown[k] += 0.3f * (pose[k] - ownShown[k])
            head[k] = (ownShown[k] + pose[k + 3]) * (1 - followed) + hand[k] + bodyHead[k]
        }
        if (inputs.followHead) {
            yaw = sway * (1 - followed) + turned
            Native.setHeadPose(renderer, head[0] + headShown[0] * followed, head[1] + headShown[1] * followed, head[2] + headShown[2] * followed)
        } else {
            // The camera goes the other way round the head than the head would turn.
            yaw = sway * (1 - followed) + (-liveYaw).coerceIn(-40f, 40f) * followed + turned
            Native.setHeadPose(renderer, head[0], head[1], head[2])
        }
    }

    /** The body a picture further: the weights of the card, eased, and what he does by himself. */
    private fun moveBody(renderer: Long, inputs: FaceInputs, t: Double) {
        val asked = inputs.body
        val first = bodyShown.size != bodyNames.size
        if (first) bodyShown = FloatArray(bodyNames.size)
        val since = if (bodyAt < 0) 0.0 else t - bodyAt
        val near = (1 - exp(-since.coerceIn(0.0, 0.1) / 0.09)).toFloat()
        bodyAt = t
        for (k in bodyNames.indices) {
            val wanted = asked[bodyNames[k]] ?: 0f
            bodyShown[k] += (if (first) 1f else near) * (wanted - bodyShown[k])
            if (abs(wanted - bodyShown[k]) < 0.0005f) bodyShown[k] = wanted
        }
        val m = inputs.bodyMotion
        Native.moveBody(renderer, m.alive, if (m.handsTalk && inputs.talking) 0.8f else 0f, m.gesture, m.gestures, bodyShown, since.toFloat(), bodyHead)
    }

    /** The speech layer's clip, and the moment of it being heard (negative: nothing plays). */
    private fun takeSpeech(inputs: FaceInputs, t: Double): Double {
        // Speech that arrives piece by piece: its frames are added to the face as they are made, and the face follows the
        // moment its player says is being heard. While there is one, it takes the clip's place.
        val stream = inputs.stream
        val speech = inputs.speech
        if (stream !== streamShown) {
            streamShown = stream
            streamTaken = 0
            speechShown = null
            Native.setFaceSpeech(face, FloatArray(0), 30.0)
        }
        if (stream != null) {
            val fresh = stream.framesFrom(streamTaken)
            if (fresh.isNotEmpty()) {
                Native.appendFaceSpeech(face, fresh, stream.fps)
                streamTaken += fresh.size
            }
            return stream.advance() ?: -1.0
        }
        if (speech !== speechShown) {
            speechShown = speech
            Native.setFaceSpeech(face, speech?.take?.rows ?: FloatArray(0), speech?.take?.fps ?: 30.0)
        }
        if (speech == null || speech.take.count == 0) return -1.0
        val voice = speech.voice ?: return t % (speech.take.count / speech.take.fps)
        return voice.seconds() ?: -1.0
    }

    private fun takeLive(live: LiveFace.Frame?) {
        if (live == null) return
        // The values are named for the picture as shown, which is how the avatar faces the person: no swap (see LiveFace).
        if (live.restStamp != restStamp) {              // the person's resting face was measured (anew)
            restStamp = live.restStamp
            Native.setFaceLiveTable(face, 0, live.names, live.rest ?: FloatArray(0), 0f, false)
            val gains = LiveFace.avatarGains + LiveFace.lidGains(live.names, live.rest)
            Native.setFaceLiveTable(face, 1, gains.keys.toTypedArray(), gains.values.toFloatArray(), 0f, false)
            Native.setFaceLiveTable(face, 2, LiveFace.avatarLipSeal.keys.toTypedArray(), LiveFace.avatarLipSeal.values.toFloatArray(),
                LiveFace.avatarLipSealMost, false)
        }
        if (live.stamp == liveStamp) return
        liveStamp = live.stamp
        Native.setFaceLiveBrows(face, live.browRise, false)         // which brow is up, from the picture's points
        Native.setFaceLive(face, live.names, live.values, false)
    }

    /** One frame drawn: `spent` is the drawing thread's processor time for it; how long the GPU took to finish the last one known is asked for here. */
    fun count(renderer: Long, spent: Long, drawn: Boolean, inputs: FaceInputs) {
        val now = System.nanoTime()
        if (drawn) framesCounted += 1
        stepNanos += spent
        Native.lateness(renderer, late)
        if (late[2] >= 0) { gpuMs += late[2]; gpuCounted += 1 }
        if (now - countedSince < 1_000_000_000L) return
        inputs.frameStats = FrameStats(framesCounted * 1e9 / (now - countedSince), stepNanos / 1e6 / maxOf(framesCounted, 1),
            if (gpuCounted > 0) gpuMs / gpuCounted else 0.0)
        framesCounted = 0; stepNanos = 0; gpuMs = 0.0; gpuCounted = 0
        countedSince = now
    }

    companion object {
        private val LIMITS = floatArrayOf(80f, 50f, 40f)            // the most the avatar's head follows the person's: yaw, pitch, roll
        fun threadNanos() = Debug.threadCpuTimeNanos()
    }
}
