package com.emrehan.avatarproto

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTimestamp
import android.media.AudioTrack
import android.os.Build
import android.util.Log
import java.io.File
import kotlin.concurrent.thread

/**
 * Speech that arrives piece by piece (a voice being generated or sent over a network while the
 * avatar is already speaking), turned into the avatar's blendshape weights as it comes. The iPhone
 * app's SpeechStream.swift.
 *
 * The work is the shared C++ code's (core/src/speech.cpp, avc_speech_stream_*): pushed whole or in
 * pieces of any size, a clip gives the same frames as Native.speechFromWav. A frame needs the sound
 * up to `lookahead` seconds after its own moment, so the frames trail the sound that has arrived by
 * that much. Use from one thread at a time.
 */
class SpeechStream(resources: String, sampleRate: Double, shapeNames: Array<String>, closures: File? = null) {
    val fps: Double
    val lookahead: Double
    val width: Int                      // values per frame: the avatar's shapes, in drawing order
    private var handle: Long

    init {
        val info = DoubleArray(3)
        handle = Native.createSpeechStream("$resources/speech_model.pack", "$resources/speech_model.txt", "$resources/rig.txt",
            closures?.takeIf { it.exists() }?.absolutePath ?: "", sampleRate, shapeNames, info)
        if (handle == 0L) throw IllegalStateException("Ses akışı başlatılamadı")
        fps = info[0]
        lookahead = info[1]
        width = info[2].toInt()
    }

    /** More sound. Returns the frames it made possible, row after row (often none, for a short piece). */
    fun push(samples: FloatArray): FloatArray = Native.pushSpeechStream(handle, samples)

    /** No more sound will come. Returns the frames the clip's end allows. */
    fun finish(): FloatArray = Native.finishSpeechStream(handle)

    fun close() {
        if (handle != 0L) Native.destroySpeechStream(handle)
        handle = 0L
    }
}

/**
 * Plays sound that arrives piece by piece and tells which moment of it is being heard, so the
 * avatar can show the frame that belongs to that moment.
 *
 * Playing starts once frames exist for the first moments of the sound (about a third of a second
 * after the first piece arrived). If the sound stops arriving, playing waits where it is instead of
 * running ahead of the face, and goes on when more has come.
 *
 * The sound that has arrived is kept here and handed to the audio system a little at a time (it
 * holds a quarter of a second), so a pause takes hold at once. The time comes from the audio
 * system's own timestamps (which sample was presented when), as in SpeechPlayback. The pieces
 * arrive on one thread, the avatar's drawing thread asks for the time on another and the screen
 * reads the numbers on a third: every entry is synchronized.
 */
class StreamPlayback(private val sampleRate: Int, val fps: Double, private val width: Int, volume: Float = 1f) {
    private val bufferFrames = maxOf(sampleRate / 4,
        AudioTrack.getMinBufferSize(sampleRate, AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_FLOAT) / 4)
    private val track = AudioTrack.Builder()
        .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build())
        .setAudioFormat(AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_FLOAT).setSampleRate(sampleRate).setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build())
        .setTransferMode(AudioTrack.MODE_STREAM)
        .setBufferSizeInBytes(bufferFrames * 4)
        .build()
    private val stamp = AudioTimestamp()
    private val created = System.nanoTime()
    private var sound = FloatArray(sampleRate * 8)  // every sample that has arrived (and, at the end, the silence that pushes the last ones out)
    private var soundCount = 0
    private var handed = 0                          // samples of `sound` given to the audio system
    private var arrived = 0                         // samples of real sound that have arrived
    private var values = FloatArray(0)              // every frame made so far, row after row
    private var valueCount = 0
    private var playing = false                     // the player is running right now (not waiting for more)
    private var resumedAt = 0L                      // System.nanoTime() of the last play()
    private var goodFrames = 0L                     // the last timestamp the audio system gave
    private var goodNanos = 0L
    private var last = 0.0                          // seconds heard, as of the last look
    private var lastLog = 0L
    private var firstArrival = 0L

    /** Seconds of sound that have arrived. */
    val arrivedSeconds: Double @Synchronized get() = arrived.toDouble() / sampleRate
    /** Seconds of the sound for which frames exist. */
    val readySeconds: Double @Synchronized get() = frameCount / fps
    val frameCount: Int @Synchronized get() = if (width > 0) valueCount / width else 0
    /** The stream has said that no more sound will come. */
    var complete = false
        @Synchronized get
        private set
    /** Everything has been heard, or the stream was stopped. */
    var ended = false
        @Synchronized get
        private set
    /** Seconds from the first piece's arrival to the first sound; null before it. */
    var startedAfter: Double? = null
        @Synchronized get
        private set
    /** How often playing had to wait for more sound to arrive. */
    var waits = 0
        @Synchronized get
        private set
    /** The player is waiting for more sound to arrive. */
    val isWaiting: Boolean @Synchronized get() = !ended && !playing && startedAfter != null
    val isActive: Boolean get() = !ended
    /** Seconds heard so far (for the screen; does not move anything). */
    val position: Double @Synchronized get() = last
    /** Called once, when everything has been heard or the stream was stopped; on the thread that noticed it. */
    @Volatile var onEnd: (() -> Unit)? = null

    // How much face has to exist beyond the moment being heard before playing starts, and before it
    // goes on after a wait (more then, so that a slow connection does not make it stop and go).
    private val margin = 0.12
    private val marginAfterWait = 0.4

    init {
        track.setVolume(volume)
        // Play what there is: without this the audio system waits for a full buffer before the first sound.
        if (Build.VERSION.SDK_INT >= 31) track.setStartThresholdInFrames(maxOf(sampleRate / 50, 1))
    }

    /** A piece of sound and the frames that became possible with it. at: when the piece arrived (System.nanoTime()). */
    @Synchronized
    fun receive(samples: FloatArray, fresh: FloatArray, at: Long = System.nanoTime()) {
        if (ended) return
        if (firstArrival == 0L) firstArrival = at
        keep(samples)
        arrived += samples.size
        take(fresh)
        consider()
        feed()
    }

    /** No more sound will come; `fresh` are the last frames. */
    @Synchronized
    fun finish(fresh: FloatArray) {
        if (ended) return
        take(fresh)
        complete = true
        // Silence behind the last sound, so that the audio system plays the last piece out however little it is.
        keep(FloatArray(bufferFrames + sampleRate / 10))
        consider()
        feed()
    }

    /** The values of the frames from value number `from` on (the drawing takes the ones it has not seen). */
    @Synchronized
    fun framesFrom(from: Int): FloatArray = if (from < valueCount) values.copyOfRange(from, valueCount) else FloatArray(0)

    private fun keep(samples: FloatArray) {
        if (soundCount + samples.size > sound.size) sound = sound.copyOf(maxOf(sound.size * 2, soundCount + samples.size))
        samples.copyInto(sound, soundCount)
        soundCount += samples.size
    }

    private fun take(fresh: FloatArray) {
        if (fresh.isEmpty()) return
        if (valueCount + fresh.size > values.size) values = values.copyOf(maxOf(values.size * 2, valueCount + fresh.size, width * 256))
        fresh.copyInto(values, valueCount)
        valueCount += fresh.size
    }

    /** Hands the audio system as much of the waiting sound as it will take. */
    private fun feed() {
        if (ended || handed >= soundCount) return
        val written = track.write(sound, handed, soundCount - handed, AudioTrack.WRITE_NON_BLOCKING)
        if (written > 0) handed += written
    }

    /** Starts or resumes playing when enough face exists beyond the moment being heard. */
    private fun consider() {
        if (ended || playing) return
        if (!complete && frameCount / fps < last + (if (waits > 0) marginAfterWait else margin)) return
        val now = System.nanoTime()
        if (startedAfter == null) startedAfter = (now - (if (firstArrival != 0L) firstArrival else created)) / 1e9
        resumedAt = now
        track.play()
        playing = true
    }

    /**
     * Call once for every picture drawn. Seconds of the sound the face should show now: what is
     * being heard while it plays, where it stands while it waits for more, null before the first
     * sound and after the last.
     */
    fun advance(): Double? {
        var over = false
        val at: Double?
        synchronized(this) {
            if (ended || startedAfter == null) return null
            feed()
            val now = System.nanoTime()
            if (playing) {
                // A timestamp taken before this play() belongs to the time before it; until a fresh one comes the
                // sound stands where it was. What the audio system has not been given cannot have been heard.
                if (track.getTimestamp(stamp) && stamp.nanoTime >= resumedAt) {
                    goodFrames = stamp.framePosition
                    goodNanos = stamp.nanoTime
                }
                val frames = when {
                    goodNanos >= resumedAt -> goodFrames + (now - goodNanos) * sampleRate / 1_000_000_000.0
                    now - resumedAt > 300_000_000L -> (track.playbackHeadPosition.toLong() and 0xFFFFFFFFL).toDouble()  // no timestamps on this phone
                    else -> last * sampleRate
                }
                val heard = minOf(frames, handed.toDouble()) / sampleRate
                last = maxOf(last, minOf(heard, arrived.toDouble() / sampleRate))
                if (complete && heard >= arrived.toDouble() / sampleRate) {
                    over = true
                } else if (!complete && last >= frameCount / fps - 2 / fps) {
                    // The face is about to run out while more sound is still to come: wait here. (Two frames early:
                    // this is looked at once per picture drawn.)
                    track.pause()
                    playing = false
                    waits += 1
                }
            }
            if (now - lastLog >= 1_000_000_000L) {      // once a second, for checking from a computer (adb logcat)
                lastLog = now
                Log.i("AvatarProto", "STREAM heard %.2f s, face ready to %.2f s, arrived %.2f s, waits %d%s".format(
                    last, frameCount / fps, arrived.toDouble() / sampleRate, waits, if (playing) "" else " (waiting)"))
            }
            at = last
        }
        if (over) {
            stop()
            return null
        }
        return at
    }

    fun stop() {
        synchronized(this) {
            if (ended) return
            ended = true
            playing = false
            runCatching { track.pause(); track.flush() }
            track.release()
            Log.i("AvatarProto", "STREAM ended: heard %.2f of %.2f s, first sound after %.2f s, waits %d".format(
                last, arrived.toDouble() / sampleRate, startedAfter ?: -1.0, waits))
        }
        onEnd?.invoke()
    }
}

/**
 * Stands in for a network: hands a clip over in pieces, at a steady pace, as a voice service would
 * send it while it is still being generated. Each piece goes through the stream on a thread of its
 * own and then, with its frames, to the player.
 */
class ClipStreamer {
    @Volatile private var cancelled = false

    /**
     * pieceSeconds of sound every `every` seconds (0.1 and 0.08: a little faster than it is heard).
     * stallAt: seconds into the clip at which sending stops for `stallFor` seconds (to try a bad connection).
     * The stream is closed when the sending is over.
     */
    fun start(samples: FloatArray, sampleRate: Int, stream: SpeechStream, player: StreamPlayback,
              pieceSeconds: Double = 0.1, every: Double = 0.08, stallAt: Double? = null, stallFor: Double = 1.5) {
        val piece = maxOf((pieceSeconds * sampleRate).toInt(), 1)
        thread(name = "clip-streamer") {
            var at = 0
            var stalled = false
            var slowest = 0.0
            try {
                while (at < samples.size && !cancelled) {
                    if (stallAt != null && !stalled && at.toDouble() / sampleRate >= stallAt) {
                        stalled = true
                        Thread.sleep((stallFor * 1000).toLong())
                    }
                    val began = System.nanoTime()
                    val part = samples.copyOfRange(at, minOf(at + piece, samples.size))
                    at += part.size
                    val frames = stream.push(part)
                    val took = (System.nanoTime() - began) / 1e9
                    slowest = maxOf(slowest, took)
                    player.receive(part, frames, began)
                    Thread.sleep(maxOf(((every - took) * 1000).toLong(), 0))
                }
                if (!cancelled) {
                    val frames = stream.finish()
                    Log.i("AvatarProto", "STREAM sent %.2f s in pieces of %.0f ms; slowest piece took %.1f ms to turn into frames".format(
                        samples.size.toDouble() / sampleRate, pieceSeconds * 1000, slowest * 1000))
                    player.finish(frames)
                }
            } finally {
                stream.close()
            }
        }
    }

    fun cancel() {
        cancelled = true
    }
}
