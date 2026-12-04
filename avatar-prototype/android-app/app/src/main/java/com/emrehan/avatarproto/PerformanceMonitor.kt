package com.emrehan.avatarproto

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.os.Build
import android.os.Debug
import android.os.PowerManager
import android.util.Log
import java.io.File

/**
 * The work plan's performance check on Android: the animated avatar on screen for `seconds`,
 * counting the frames actually drawn each second and watching the phone's thermal status,
 * battery temperature and memory. Called from the drawing thread at every screen refresh.
 * Prints PERF lines to logcat (tag AvatarProto), writes perf.json next to the avatar, then closes the app.
 */
class PerformanceMonitor(private val activity: Activity, private val seconds: Int) {
    private val perSecond = ArrayList<Int>()
    private val thermal = ArrayList<Int>()
    private val memoryMB = ArrayList<Double>()
    private var skipped = 0
    private var worstGapNs = 0L
    private var lastDrawn = 0L
    private var began = 0L
    private var finished = false
    private val power = activity.getSystemService(Context.POWER_SERVICE) as PowerManager
    private val batteryStart = batteryTemperature()

    private fun batteryTemperature(): Double {
        val intent = activity.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
        return (intent?.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0) ?: 0) / 10.0
    }

    private fun thermalName(status: Int) = when (status) {
        PowerManager.THERMAL_STATUS_NONE -> "none"
        PowerManager.THERMAL_STATUS_LIGHT -> "light"
        PowerManager.THERMAL_STATUS_MODERATE -> "moderate"
        PowerManager.THERMAL_STATUS_SEVERE -> "severe"
        else -> "critical+"
    }

    fun frame(drawn: Boolean, timeNs: Long) {
        if (finished) return
        if (began == 0L) {
            began = timeNs
            lastDrawn = if (drawn) timeNs else 0L
            return
        }
        val second = ((timeNs - began) / 1_000_000_000L).toInt()
        if (second >= seconds) return finish()
        while (perSecond.size <= second) {
            perSecond.add(0)
            thermal.add(power.currentThermalStatus)
            memoryMB.add(Debug.getPss() / 1024.0)
            if (perSecond.size % 30 == 0) {
                val recent = perSecond.dropLast(1).takeLast(30)
                Log.i("AvatarProto", "PERF %3d s: last 30 s mean %.1f fps, min %d fps; thermal %s; memory %.0f MB".format(
                    perSecond.size, recent.average(), recent.minOrNull() ?: 0, thermalName(thermal.last()), memoryMB.last()))
            }
        }
        if (drawn) {
            perSecond[second] += 1
            if (lastDrawn != 0L) worstGapNs = maxOf(worstGapNs, timeNs - lastDrawn)
            lastDrawn = timeNs
        } else {
            skipped += 1
        }
    }

    private fun finish() {
        finished = true
        val sorted = perSecond.sorted()
        val refresh = activity.display?.refreshRate ?: 0f
        val size = activity.resources.displayMetrics
        Log.i("AvatarProto", ("PERF RESULT %s %s, %d s on screen (%dx%d), %.0f Hz display: mean %.1f fps, min %d fps, 1%% low %d fps, " +
            "seconds under 30 fps: %d, refreshes without a frame: %d, longest gap %.0f ms").format(
            Build.MANUFACTURER, Build.MODEL, perSecond.size, size.widthPixels, size.heightPixels, refresh, perSecond.average(),
            sorted.first(), sorted[((sorted.size - 1) * 0.01).toInt()], perSecond.count { it < 30 }, skipped, worstGapNs / 1e6))
        Log.i("AvatarProto", "PERF RESULT thermal: start %s, end %s, worst %s; battery %.1f -> %.1f C; memory start %.0f MB, end %.0f MB, peak %.0f MB".format(
            thermalName(thermal.first()), thermalName(thermal.last()), thermalName(thermal.max()), batteryStart, batteryTemperature(),
            memoryMB.first(), memoryMB.last(), memoryMB.max()))
        val json = "{\"device\": \"${Build.MODEL}\", \"refresh_hz\": $refresh, \"fps_per_second\": $perSecond, \"thermal_per_second\": $thermal, " +
            "\"memory_mb_per_second\": ${memoryMB.map { Math.round(it) }}, \"skipped_refreshes\": $skipped, \"longest_gap_ms\": ${worstGapNs / 1e6}}"
        File(activity.getExternalFilesDir(null), "perf.json").writeText(json)
        Log.i("AvatarProto", "PERF done")
        activity.runOnUiThread { activity.finish() }
    }
}
