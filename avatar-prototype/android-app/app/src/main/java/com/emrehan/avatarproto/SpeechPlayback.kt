package com.emrehan.avatarproto

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTimestamp
import android.media.AudioTrack

/**
 * Plays a speech clip and tells how far into it the sound coming out of the phone is, so the
 * avatar can show the frame that belongs to that moment (frame = floor(seconds * 30), as on iOS).
 *
 * The clip sits in memory as a whole (a static AudioTrack). The time comes from the audio
 * system's own timestamps (which sample was presented when), not from how much has been handed
 * over, so the output delay of the phone is already taken out.
 */
class SpeechPlayback(samples: FloatArray, private val sampleRate: Int, volume: Float = 1f) {
    private val total = samples.size
    private val track = AudioTrack.Builder()
        .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build())
        .setAudioFormat(AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_FLOAT).setSampleRate(sampleRate).setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build())
        .setTransferMode(AudioTrack.MODE_STATIC)
        .setBufferSizeInBytes(samples.size * 4)
        .build()
    private val stamp = AudioTimestamp()
    @Volatile private var startedAt = 0L        // System.nanoTime() of the last play() or resume(); 0 = not running
    private var goodFrames = 0L                 // the last timestamp the audio system gave
    private var goodNanos = 0L
    @Volatile private var heldAt = 0.0          // seconds the clip was at when it was paused (or resumed, until fresh timestamps arrive)

    @Volatile var isPaused = false
        private set
    val isPlaying: Boolean get() = startedAt != 0L && !isPaused && seconds() != null
    val duration: Double get() = total.toDouble() / sampleRate

    init {
        track.write(samples, 0, samples.size, AudioTrack.WRITE_BLOCKING)
        track.setVolume(volume)
    }

    /** Starts the clip from its beginning. */
    @Synchronized fun play() {
        if (track.playState != AudioTrack.PLAYSTATE_STOPPED) track.stop()
        track.reloadStaticData()
        isPaused = false
        heldAt = 0.0
        startedAt = System.nanoTime()
        track.play()
    }

    @Synchronized fun pause() {
        val at = seconds() ?: return
        heldAt = at
        isPaused = true
        track.pause()
    }

    @Synchronized fun resume() {
        if (!isPaused) return
        isPaused = false
        startedAt = System.nanoTime()
        track.play()
    }

    @Synchronized fun stop() {
        isPaused = false
        startedAt = 0L
        if (track.playState != AudioTrack.PLAYSTATE_STOPPED) track.stop()
    }

    /**
     * Seconds of the clip that have been heard: where the sound is while it plays, where it was
     * paused while it is paused, null when it is not running (not started, stopped, or over).
     */
    @Synchronized fun seconds(): Double? {
        val began = startedAt
        if (began == 0L) return null
        if (isPaused) return heldAt
        val now = System.nanoTime()
        // A timestamp taken before this play() or resume() belongs to the time before it. When the
        // audio system has none to give for a moment, the last good one is carried forward, so the
        // clock does not jump between two ways of telling the time.
        if (track.getTimestamp(stamp) && stamp.nanoTime >= began) {
            goodFrames = stamp.framePosition
            goodNanos = stamp.nanoTime
        }
        val frames = if (goodNanos >= began) {
            goodFrames + (now - goodNanos) * sampleRate / 1_000_000_000.0
        } else if (now - began > 300_000_000L) {
            track.playbackHeadPosition.toDouble()       // no timestamps on this phone: what was handed over (runs ahead by the output delay)
        } else {
            heldAt * sampleRate                         // nothing new has reached the speaker yet
        }
        if (frames >= total) {
            startedAt = 0L
            return null
        }
        return frames / sampleRate
    }

    @Synchronized fun release() {
        startedAt = 0L
        track.release()
    }
}
