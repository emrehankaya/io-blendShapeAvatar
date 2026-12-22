package com.emrehan.avatarproto

import com.emrehan.avatarproto.ui.Ui
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

/**
 * How long making an avatar took: its steps and the parts of each, in the order they ran. Kept with the avatar as
 * timings.json, in the Mac app's form (tools/mac_make_avatar.py), so an avatar brought from the Mac shows its own.
 */
class MakingTimings(val seconds: Double, val done: Boolean, val steps: List<Step>, val tasks: List<Task>) {
    class Step(val step: Int, val what: String, val seconds: Double?)
    class Task(val step: Int, val tool: String, val what: String, val seconds: Double?, val ok: Boolean)

    fun save(folder: File) {
        val json = JSONObject().put("done", done).put("seconds", seconds)
            .put("steps", JSONArray(steps.map { JSONObject().put("step", it.step).put("what", it.what).put("seconds", it.seconds) }))
            .put("tasks", JSONArray(tasks.map { JSONObject().put("step", it.step).put("tool", it.tool).put("what", it.what).put("seconds", it.seconds).put("ok", it.ok) }))
        runCatching { File(folder, "timings.json").writeText(json.toString(1)) }
    }

    /** The table as text, for pasting into a report. */
    fun text(name: String): String = (listOf("$name: ${Ui.duration(seconds)}" + if (done) "" else " (bitmedi)") + steps.flatMap { step ->
        listOf("${step.step}. ${step.what}: ${step.seconds?.let(Ui::duration) ?: "–"}") +
            tasks.filter { it.step == step.step }.map { "   - ${it.what}: ${it.seconds?.let(Ui::duration) ?: "–"}" + if (it.ok) "" else " (olmadı)" }
    }).joinToString("\n")

    companion object {
        /** null for an avatar made before the times were kept. */
        fun load(folder: File): MakingTimings? = runCatching {
            val o = JSONObject(File(folder, "timings.json").readText())
            fun <T> each(name: String, read: (JSONObject) -> T): List<T> = o.optJSONArray(name)?.let { a -> List(a.length()) { read(a.getJSONObject(it)) } } ?: emptyList()
            fun seconds(x: JSONObject) = if (x.isNull("seconds")) null else x.getDouble("seconds")
            MakingTimings(o.getDouble("seconds"), o.optBoolean("done", true), each("steps") { Step(it.getInt("step"), it.getString("what"), seconds(it)) },
                each("tasks") { Task(it.getInt("step"), it.optString("tool"), it.getString("what"), seconds(it), it.optBoolean("ok", true)) })
        }.getOrNull()

        private val videoWork = setOf("yüz modeli yükleme", "merceği bulma", "en iyi kareleri seçme")       // VideoFrames.prepare's, with "videoyu tarama"

        /** Of a making on the phone: its steps, what preparing the photos took, and the shared code's report (native.cpp avatarFromCapture). */
        fun of(total: Double, steps: List<Pair<String, Double>>, photos: List<Pair<String, Double>>, core: String, video: Boolean = false): MakingTimings {
            val words = listOf("fit" to "Yüz oturtma", "free surface" to "Yüzey düzeltmesi", "texture" to "Doku", "write" to "Avatar dosyaları", "hair" to "Saç")
            val parts = words.mapNotNull { (key, what) ->
                Regex("(?:^|, )" + Regex.escape(key) + " (\\d+) ms").find(core)?.let { Task(if (video) 3 else 2, "core", what, it.groupValues[1].toDouble() / 1000, true) }
            }
            return MakingTimings(total, true, steps.mapIndexed { i, s -> Step(i + 1, s.first, s.second) },
                photos.map { val ofVideo = video && (it.first in videoWork || it.first.startsWith("videoyu")); Task(if (video && !ofVideo) 2 else 1, if (ofVideo) "VideoFrames" else "CapturePipeline", it.first, it.second, true) } + parts)
        }
    }
}
