package com.emrehan.avatarproto.studio

import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.round

/**
 * The camera led round the avatar by hand (the Mac and iPhone apps' OrbitCamera.swift, number for number): a finger's drag
 * turns it all the way round him and over him, two fingers bring it nearer or further, and let go it runs on a little and
 * comes to rest. What the hand asks for is followed softly, so nothing jumps.
 * The fingers are the main thread's and the pictures the drawing thread's: every call takes the lock.
 */
class OrbitCamera {
    /** yaw: degrees round him, on top of the card's turn; pitch: degrees down, on top of the scene's own view; zoom: times the
     *  card's distance; led, 0..1: how far the camera is the hand's (its own slow sway gives way). */
    data class View(val yaw: Double = 0.0, val pitch: Double = 0.0, val zoom: Double = 1.0, val led: Double = 0.0)

    /** How near and how far it may come: the head alone, or a body's views, whose nearest is his face. */
    @get:Synchronized
    var body = BodyView.OFF
        @Synchronized set(value) { if (value != field) { field = value; reset(wanted) } }
    @get:Synchronized
    var shown = View()
        private set
    private var wanted = View()
    private var speedYaw = 0.0                          // degrees a second, after the finger has left
    private var speedPitch = 0.0
    private var held = false
    private var last = Double.NaN

    private val headOnly get() = body == BodyView.OFF || body == BodyView.FACE
    private val nearest get() = when (body) { BodyView.OFF, BodyView.FACE -> 0.55; BodyView.HALF -> 0.42; BodyView.WHOLE -> 0.2 }
    private val furthest get() = if (headOnly) 1.6 else 1.3

    /** The finger moved: by how much, as shares of the view's width. He turns with the finger. */
    @Synchronized fun drag(dx: Double, dy: Double) {
        held = true
        speedYaw = 0.0; speedPitch = 0.0
        wanted = wanted.copy(led = 1.0, yaw = wanted.yaw - dx * 220, pitch = bounded(wanted.pitch + dy * 130))
    }

    /** The finger left, so fast (shares of the width a second). */
    @Synchronized fun release(dx: Double, dy: Double) {
        held = false
        speedYaw = (-dx * 220).coerceIn(-540.0, 540.0)
        speedPitch = (dy * 130).coerceIn(-200.0, 200.0)
    }

    @Synchronized fun pinch(scale: Double) {
        if (scale <= 0) return
        wanted = wanted.copy(led = 1.0, zoom = (wanted.zoom / scale).coerceIn(nearest, furthest))
        wanted = wanted.copy(pitch = bounded(wanted.pitch))
    }

    /** Back to where the scene has it, the short way round. */
    @Synchronized fun reset() = reset(View())

    private fun reset(view: View) {
        speedYaw = 0.0; speedPitch = 0.0
        val turns = round(shown.yaw / 360) * 360
        shown = shown.copy(yaw = shown.yaw - turns)
        val led = view.led > 0
        wanted = View(if (led) view.yaw - turns else 0.0, 0.0, 1.0, view.led)
        if (led) wanted = wanted.copy(pitch = bounded(view.pitch))
    }

    /** Looking up from below only from near: from afar the floor would be in the way. */
    private fun bounded(pitch: Double) = pitch.coerceIn(-4 - 22 * (if (headOnly) 0.7 else towardsFace(wanted.zoom, body)), 62.0)

    /** The camera at `time`, seconds. */
    @Synchronized fun step(time: Double): View {
        val dt = if (last.isNaN()) 0.0 else (time - last).coerceIn(0.0, 0.1)
        last = time
        if (!held && (speedYaw != 0.0 || speedPitch != 0.0)) {
            wanted = wanted.copy(yaw = wanted.yaw + speedYaw * dt, pitch = bounded(wanted.pitch + speedPitch * dt))
            val slower = exp(-dt / 0.38)
            speedYaw *= slower; speedPitch *= slower
            if (abs(speedYaw) + abs(speedPitch) < 0.5) { speedYaw = 0.0; speedPitch = 0.0 }
        }
        val near = 1 - exp(-dt / if (held) 0.055 else 0.13)
        shown = View(shown.yaw + near * (wanted.yaw - shown.yaw), shown.pitch + near * (wanted.pitch - shown.pitch),
            shown.zoom + (1 - exp(-dt / 0.09)) * (wanted.zoom - shown.zoom), shown.led + (1 - exp(-dt / 0.35)) * (wanted.led - shown.led))
        return shown
    }

    companion object {
        /** How far the camera looks from his middle to his face. */
        fun towardsFace(zoom: Double, body: BodyView): Double {
            val (from, to) = when (body) { BodyView.OFF, BodyView.FACE -> return 0.0; BodyView.HALF -> 0.95 to 0.45; BodyView.WHOLE -> 0.9 to 0.3 }
            val x = ((from - zoom) / (from - to)).coerceIn(0.0, 1.0)
            return x * x * (3 - 2 * x)
        }
    }
}
