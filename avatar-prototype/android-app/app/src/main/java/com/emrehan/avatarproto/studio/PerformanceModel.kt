package com.emrehan.avatarproto.studio

import android.os.Debug
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.os.Process
import java.util.Locale

/**
 * What the app costs the phone right now, once a second, from the system's own figures (Mac and iPhone:
 * PerformanceModel.swift): memory is what Android counts to the app in all (total PSS, the graphics' memory with it), the
 * processor is the share of one core used since the last reading. Nothing is measured inside the avatar's own code.
 */
class PerformanceModel(private val inputs: FaceInputs) {
    var megabytes = 0.0
        private set
    var cpu = 0.0                           // percent of one core
        private set
    var frames = FrameStats()
        private set
    var memoryHistory = emptyList<Float>()  // MB, the last minute
        private set
    var fpsHistory = emptyList<Float>()
        private set
    /** New figures are in; main thread. */
    var onChange: () -> Unit = {}

    private var thread: HandlerThread? = null
    private val main = Handler(Looper.getMainLooper())

    fun start() {
        if (thread != null) return
        val own = HandlerThread("performance", Process.THREAD_PRIORITY_BACKGROUND).apply { start() }
        thread = own
        val handler = Handler(own.looper)
        var cpuAt = Process.getElapsedCpuTime()
        var at = System.nanoTime()
        handler.postDelayed(object : Runnable {
            override fun run() {
                val info = Debug.MemoryInfo()
                Debug.getMemoryInfo(info)
                val mb = info.totalPss / 1024.0
                val cpuNow = Process.getElapsedCpuTime()
                val now = System.nanoTime()
                val share = (cpuNow - cpuAt) * 1e8 / maxOf(now - at, 1L)
                cpuAt = cpuNow
                at = now
                main.post {
                    if (thread !== own) return@post
                    megabytes = mb
                    cpu = share
                    frames = inputs.frameStats
                    memoryHistory = (memoryHistory + mb.toFloat()).takeLast(60)
                    fpsHistory = (fpsHistory + frames.fps.toFloat()).takeLast(60)
                    onChange()
                }
                handler.postDelayed(this, 1000)
            }
        }, 500)
    }

    fun stop() {
        thread?.quit()
        thread = null
    }

    companion object {
        fun megabytes(mb: Double): String = if (mb >= 1024) "%.2f GB".format(Locale.US, mb / 1024) else "%.0f MB".format(Locale.US, mb)
    }
}
