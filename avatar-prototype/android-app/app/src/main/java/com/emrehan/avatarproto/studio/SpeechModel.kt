package com.emrehan.avatarproto.studio

import android.os.Handler
import android.os.Looper
import android.util.Log
import com.emrehan.avatarproto.ClipStreamer
import com.emrehan.avatarproto.Native
import com.emrehan.avatarproto.SpeechPlayback
import com.emrehan.avatarproto.SpeechStream
import com.emrehan.avatarproto.StreamPlayback
import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.concurrent.thread

/**
 * The speech card's state (the Mac and iPhone apps' SpeechModel.swift): the clips, which network turns them into
 * blendshapes, what plays. The phones' speech code is the shared C++ (core/src/speech.cpp); Android has no other.
 * Main thread only. volume 0 plays without sound; dump, when not empty, receives every take as a pack for
 * tools/compare_speech.py; stall: a streamed clip stops arriving for a second and a half, three seconds in.
 */
class SpeechModel(
    private val inputs: FaceInputs,
    private val res: String,
    private val shapeNames: Array<String>,
    folders: List<File>,
    private val volume: Float = 1f,
    private val dump: String = "",
    private val stall: Boolean = false,
) {
    class Clip(val id: String, val wav: File, val seconds: Double) {
        /** The M/B/P timings beside the sound, when there are (tools/align_bilabials.py). */
        val closures: File? get() = File(wav.parentFile, "$id.closures.json").takeIf { it.exists() }
    }

    /** Which network: the apps' own (README, "Yeni konuşma modeli: tcb3"), or one of the two before it, kept to hear and see them on the same clip and avatar. */
    enum class Network(val title: String, val file: String, val note: String) {
        CURRENT("Yeni ağ (tcb3)", "speech_model", "23 Aralık 2026'dan beri uygulamaların ağı; dudakları kendisi kapatır, 50 ms ileriyi duyar"),
        DECEMBER("17 Aralık ağı", "speech_model_v2", "17–23 Aralık arasındaki ağ"),
        PREVIOUS("İlk ağ (v1)", "speech_model_v1", "17 Aralık'a dek kullanılan ağ"),
    }

    companion object {
        const val ENGINE = "Ortak C++"
        const val ENGINE_NOTE = "core/src/speech.cpp: iPhone ve Mac'in de çalıştırdığı kod"

        /** A WAV's length from its header, or 0. */
        fun length(wav: File): Double = runCatching {
            RandomAccessFile(wav, "r").use { f ->
                val head = ByteArray(minOf(f.length(), 65536L).toInt())
                f.readFully(head)
                val b = ByteBuffer.wrap(head).order(ByteOrder.LITTLE_ENDIAN)
                var at = 12
                var rate = 0
                while (at + 8 <= head.size) {
                    val name = String(head, at, 4, Charsets.US_ASCII)
                    val size = b.getInt(at + 4)
                    if (name == "fmt ") rate = b.getInt(at + 16)                    // bytes a second
                    if (name == "data" && rate > 0) return@use minOf(size.toLong() and 0xffffffffL, f.length() - at - 8).toDouble() / rate
                    at += 8 + size + (size and 1)
                }
                0.0
            }
        }.getOrDefault(0.0)

        /** The words and weights of a clip, worked out by the shared C++ with a network. info: see native.cpp (7 values). */
        fun take(res: String, network: Network, wav: File, closures: File?, dump: String, info: DoubleArray): Take? =
            Native.speechFromWav("$res/${network.file}.pack", wav.absolutePath, closures?.absolutePath ?: "", "$res/blendshapes.txt", "$res/rig.txt",
                "$res/${network.file}.txt", dump, info)?.let { Take(it, info[0].toInt(), info[1].toInt()) }
    }

    /** Something the screen shows has changed. */
    var onChange: () -> Unit = {}
    var network = Network.CURRENT
        set(value) { field = value; takes.clear(); onChange() }
    /** The clip is handed over piece by piece, as a voice service would send it; always with today's network. */
    var streamed = false
        set(value) { if (field != value) { field = value; stop(); problem = null; onChange() } }
    /** One's own sounds first, then the sample clips. */
    var clips: List<Clip> = folders.flatMap { dir ->
        (dir.listFiles { f -> f.isFile && f.name.endsWith(".wav", ignoreCase = true) } ?: emptyArray()).sortedBy { it.name }
            .map { Clip(it.nameWithoutExtension, it, length(it)) }
    }.distinctBy { it.id }
        private set
    var playing: Clip? = null
        private set
    var preparing: Clip? = null
        private set
    var problem: String? = null
        private set
    var lastTiming: String? = null
        private set
    /** The clip the video is made of: the one played last, the first one until then. */
    var chosen: Clip? = clips.firstOrNull()
        private set

    private val main = Handler(Looper.getMainLooper())
    private val takes = HashMap<String, Pair<Take, FloatArray>>()
    private val rates = HashMap<String, Int>()
    private var voice: SpeechPlayback? = null
    private var streamer: ClipStreamer? = null
    private var streamLength = 0.0          // of the clip being streamed (the stand-in for a network knows it; a real stream would not)
    private var asked = 0                   // goes up with every play and stop: work that was overtaken is dropped
    private var closed = false

    val paused get() = voice?.isPaused ?: false
    val position get() = inputs.stream?.position ?: voice?.seconds() ?: 0.0
    val duration get() = if (inputs.stream != null) streamLength else voice?.duration ?: playing?.seconds ?: 0.0
    /** Seconds of a streamed clip that have arrived. */
    val arrived get() = inputs.stream?.arrivedSeconds

    fun add(file: File) {
        val clip = Clip(file.nameWithoutExtension, file, length(file))
        clips = listOf(clip) + clips.filter { it.id != clip.id }
        takes.remove(network.name + clip.id)
        play(clip)
    }

    /** The clip the next video is made of, without playing it. */
    fun choose(name: String) { clips.firstOrNull { it.id == name }?.let { chosen = it; onChange() } }

    fun play(name: String) {
        val clip = clips.firstOrNull { it.id == name }
        if (clip != null) return play(clip)
        problem = "'$name' adında bir ses yok"
        Log.i("AvatarProto", "SPEECH error: $problem")
        onChange()
    }

    fun play(clip: Clip) {
        stop()
        problem = null
        chosen = clip
        preparing = clip
        val turn = asked
        onChange()
        if (streamed) return playStream(clip, turn)
        val key = network.name + clip.id
        val network = network
        val known = takes[key]
        thread(name = "speech-take") {
            val info = DoubleArray(7)
            val began = System.nanoTime()
            val rate = IntArray(1)
            val take = known?.first ?: take(res, network, clip.wav, clip.closures, dump, info)
            val samples = known?.second ?: take?.let { Native.wavSamples(clip.wav.absolutePath, rate) }
            if (known == null && take != null) Log.i("AvatarProto", "SPEECH %s (%s): %.2f s ses, %d kare, çene kazancı %.3f, %d kapanma; mel %.0f ms, model %.0f ms, toplam %.0f ms".format(
                clip.id, network.title, info[6], take.count, info[2], info[3].toInt(), info[4] * 1000, info[5] * 1000, (System.nanoTime() - began) / 1e6))
            main.post {
                if (closed || turn != asked) return@post
                preparing = null
                if (take == null || samples == null) {
                    problem = "Ses işlenemedi"
                    Log.i("AvatarProto", "SPEECH error: ${clip.id} could not be prepared (see the lines above)")
                    return@post onChange()
                }
                if (known == null) {
                    takes[key] = take to samples
                    rates[clip.id] = rate[0]
                    lastTiming = "%d kare, mel %.0f ms, model %.0f ms".format(take.count, info[4] * 1000, info[5] * 1000)
                }
                val sound = SpeechPlayback(samples, rates[clip.id] ?: 16000, volume)
                voice = sound
                inputs.speech = Speech(take, sound)
                sound.play()
                playing = clip
                onChange()
            }
        }
    }

    /** The clip as a stream: pieces of a tenth of a second, a little faster than they are heard. */
    private fun playStream(clip: Clip, turn: Int) {
        thread(name = "speech-stream") {
            val rate = IntArray(1)
            val samples = Native.wavSamples(clip.wav.absolutePath, rate)
            val source = samples?.let { runCatching { SpeechStream(res, rate[0].toDouble(), shapeNames, clip.closures) }.getOrNull() }
            main.post {
                if (closed || turn != asked) {
                    source?.close()
                    return@post
                }
                preparing = null
                if (samples == null || source == null) {
                    source?.close()
                    problem = "Ses akışı başlatılamadı"
                    Log.i("AvatarProto", "STREAM error: ${clip.id} could not be started (see the lines above)")
                    return@post onChange()
                }
                val player = StreamPlayback(rate[0], source.fps, source.width, volume)
                val sender = ClipStreamer()
                streamLength = samples.size.toDouble() / rate[0]
                streamer = sender
                inputs.stream = player
                playing = clip
                Log.i("AvatarProto", "STREAM %s: %.2f s of sound in pieces; frames trail the sound by %.2f s".format(clip.id, streamLength, source.lookahead))
                sender.start(samples, rate[0], source, player, stallAt = if (stall) 3.0 else null)
                onChange()
            }
        }
    }

    /** Call a few times a second: notices that the clip is over. */
    fun tick() {
        if (playing == null) return
        val stream = inputs.stream
        if (if (stream != null) !stream.isActive else voice?.seconds() == null) stop()
    }

    /** Holds the clip where it is, or goes on from there. (A stream cannot be held.) */
    fun togglePause() {
        val sound = voice ?: return
        if (sound.isPaused) sound.resume() else sound.pause()
        onChange()
    }

    fun stop() {
        asked += 1
        streamer?.cancel()
        streamer = null
        val stream = inputs.stream
        inputs.stream = null
        stream?.stop()
        inputs.speech = null
        voice?.release()
        voice = null
        val was = playing != null || preparing != null
        playing = null
        preparing = null
        if (was) onChange()
    }

    fun close() {
        closed = true
        stop()
    }
}
