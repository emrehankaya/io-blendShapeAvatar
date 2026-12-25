package com.emrehan.avatarproto

import android.content.Context
import android.graphics.Bitmap
import com.emrehan.avatarproto.ui.Ui
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.nio.ByteBuffer
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * The capture sessions in the app's folder and their avatars (the same arrangement as the iPhone
 * app's AvatarLibrary.swift): every avatar lives in its own session's folder, capture_…/avatar/,
 * and stays there until the session is deleted, so every avatar that was made can be shown again.
 * An avatar the Mac app made from a video can be put here too: its folder, named mac_..., with the avatar/ folder and
 * info.json (tools/mac_make_avatar.py). It has no photographs of its own, so it cannot be made again on the phone.
 */
class AvatarLibrary(private val context: Context, val root: File) {
    /** One capture session, with or without a finished avatar. */
    class Entry(val folder: File, val date: Date, val photos: List<File>, val avatar: File?, val thumbnail: File?, val name: String? = null,
                val film: FilmInfo? = null,        // the video it is made from (since 21 December 2026; photographed before)
                val ready: Boolean = false) {      // it came with the app (bringReady)
        val id: String get() = folder.name
        val fromMac get() = folder.name.startsWith("mac_")
        /** What the entry is called: its name, or the day it was made. */
        val title: String get() = name ?: Ui.day(date)
        /** What stands for this entry in a list: the avatar's own picture, or the front photo until there is one. */
        val picture: File? get() = thumbnail ?: photos.firstOrNull() ?: film?.let { FilmInfo.poster(folder) }
        val summary: String get() = if (ready) "Uygulamayla gelen avatar" else if (fromMac) "Mac'te videodan · " + Ui.day(date)
            else (if (name == null) "" else Ui.day(date) + " · ") +
                (film?.let { (if (it.filmed) "telefonda çekilen videodan · " else "galerideki videodan · ") + Ui.clock(it.seconds) } ?: "${photos.size} fotoğraf")
    }

    var entries: List<Entry> = emptyList()
        private set

    private val settings = context.getSharedPreferences("library", Context.MODE_PRIVATE)

    /** The avatar the person chose; remembered between launches. */
    var selectedId: String?
        get() = settings.getString("selected", null)
        set(value) = settings.edit().putString("selected", value).apply()

    /** The avatars in the order the person put them in (their ids); empty until something was moved. */
    private var order: List<String>
        get() = settings.getString("order", null)?.split('\n')?.filter { it.isNotEmpty() } ?: emptyList()
        set(value) = settings.edit().putString("order", value.joinToString("\n")).apply()

    /** Every finished avatar, in the person's own order; those made since come first. Newest first until something was moved. */
    val avatars: List<Entry> get() {
        val place = order.withIndex().associate { (at, id) -> id to at }
        val (placed, new) = entries.filter { it.avatar != null }.partition { it.id in place }
        return new + placed.sortedBy { place[it.id] }
    }

    /** Puts the avatars in this order (ids). */
    fun arrange(ids: List<String>) { order = ids }

    val unfinished: List<Entry> get() = entries.filter { it.avatar == null }
    /** The avatar on the home screen: the chosen one, otherwise the first of the list. */
    val current: Entry? get() = avatars.firstOrNull { it.id == selectedId } ?: avatars.firstOrNull()

    init {
        adoptOldAvatar()
        reload()
    }

    fun reload() {
        val stamp = SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US)
        entries = (root.listFiles { f -> f.isDirectory && (f.name.startsWith("capture_") || f.name.startsWith("mac_")) } ?: emptyArray()).mapNotNull { folder ->
            if (folder.name.startsWith("mac_")) return@mapNotNull fromMac(folder)
            val files = folder.listFiles() ?: return@mapNotNull null
            if (files.isEmpty()) {              // a capture that was opened and never shot
                folder.delete()
                return@mapNotNull null
            }
            val photos = files.filter { it.name.endsWith(".jpg", ignoreCase = true) }.sortedBy { it.name }
            val film = FilmInfo.load(folder)
            val info = info(folder)
            if (photos.isEmpty() && film == null && !info.optBoolean("ready")) return@mapNotNull null
            val avatar = File(folder, "avatar").takeIf { File(it, "avatar.job").exists() }
            val date = runCatching { stamp.parse(folder.name.removePrefix("capture_")) }.getOrNull() ?: Date(folder.lastModified())
            Entry(folder, date, photos, avatar, avatar?.let { File(it, "thumb.png") }?.takeIf { it.exists() }, named(info), film, info.optBoolean("ready"))
        }.sortedByDescending { it.date }
    }

    private fun info(folder: File): JSONObject = runCatching { JSONObject(File(folder, "info.json").readText()) }.getOrDefault(JSONObject())
    private fun named(info: JSONObject): String? = info.optString("name").trim().takeIf { it.isNotEmpty() }

    private fun fromMac(folder: File): Entry? {
        val avatar = File(folder, "avatar").takeIf { File(it, "avatar.job").exists() } ?: return null
        val info = info(folder)
        val made = runCatching { SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss", Locale.US).parse(info.optString("created").take(19)) }.getOrNull()
        return Entry(folder, made ?: Date(folder.lastModified()), emptyList(), avatar, File(avatar, "thumb.png").takeIf { it.exists() }, named(info) ?: folder.name.removePrefix("mac_"),
            ready = info.optBoolean("ready"))
    }

    /**
     * The name the app shows (info.json in the entry's folder; the folder keeps its own, and all else in the file stays).
     * An empty name takes it away. Returns why it could not be changed, or null.
     */
    fun rename(entry: Entry, wanted: String): String? {
        val name = wanted.split(Regex("\\s+")).filter { it.isNotEmpty() }.joinToString(" ")
        val info = info(entry.folder)
        if (name.isEmpty()) info.remove("name") else info.put("name", name)
        val problem = runCatching { File(entry.folder, "info.json").writeText(info.toString(1)) }.exceptionOrNull()
        reload()
        return problem?.let { it.message ?: "bilinmeyen hata" }
    }

    /**
     * Earlier versions kept one avatar in <app folder>/avatar and replaced it with every capture.
     * It is moved into the newest capture that has no avatar of its own (the one it was made from).
     */
    private fun adoptOldAvatar() {
        val old = File(root, "avatar")
        if (!File(old, "avatar.job").exists()) return
        val home = (root.listFiles { f -> f.isDirectory && f.name.startsWith("capture_") } ?: emptyArray())
            .filter { d -> (d.listFiles { f -> f.name.endsWith(".jpg") }?.size ?: 0) >= 2 && !File(d, "avatar/avatar.job").exists() }
            .maxByOrNull { it.name } ?: return
        old.renameTo(File(home, "avatar"))
    }

    /** Avatars that have no small picture yet (made before the list existed). */
    fun missingThumbnails(): List<File> = avatars.filter { it.thumbnail == null }.mapNotNull { it.avatar }

    /** Removes a capture with its photos and its avatar. There is no way back. */
    fun delete(entry: Entry) {
        entry.folder.deleteRecursively()
        if (selectedId == entry.id) selectedId = null
        reload()
    }

    // ---- the avatars that come with the app

    private var brought: Set<String>
        get() = settings.getStringSet("readyBrought", null) ?: emptySet()
        set(value) = settings.edit().putStringSet("readyBrought", value).apply()

    /** Those that have not been laid out on this phone yet, in the order they have there (tools/ready_avatars.py; none in a build without them). */
    fun readyWaiting(): List<String> {
        val all = runCatching { context.assets.open(READY_LIST).use { JSONArray(it.reader().readText()) } }.getOrNull() ?: return emptyList()
        val done = brought
        return List(all.length()) { all.getString(it) }.filter { it !in done }
    }

    /**
     * Lays the avatars that came with the app among the person's own, in the order they have there. Each one once: deleted, it does
     * not come back. They take some seconds (45 MB each): from a thread of its own; `progress`: how many are done, of how many.
     */
    fun bringReady(progress: (Int, Int) -> Unit) = synchronized(READY_LIST) {
        val waiting = readyWaiting()
        val half = File(root, "ready_half")
        for ((k, id) in waiting.withIndex()) {
            progress(k, waiting.size)
            val home = File(root, id)
            try {
                if (!home.exists()) {
                    half.deleteRecursively()                // whole or not at all, should the app be closed meanwhile
                    copyOut(id, half)
                    if (!half.renameTo(home)) throw java.io.IOException("$home")
                    if (id !in order) order = order + id
                }
                brought = brought + id
            } catch (e: java.io.IOException) {
                half.deleteRecursively()
                android.util.Log.i("AvatarProto", "READY $id: ${e.message}")        // tried again at the next start
            }
        }
        if (waiting.isNotEmpty()) android.util.Log.i("AvatarProto", "READY ${waiting.size} avatars laid out")
    }

    /** A folder of the package's assets, with what is in it. */
    private fun copyOut(asset: String, to: File) {
        val inside = context.assets.list(asset) ?: emptyArray()
        if (inside.isEmpty()) {
            context.assets.open(asset).use { input -> to.outputStream().use { input.copyTo(it, 1 shl 18) } }
            return
        }
        to.mkdirs()
        for (name in inside) copyOut("$asset/$name", File(to, name))
    }

    companion object {
        /** The ready avatars' order; their folders lie beside it in the package. */
        const val READY_LIST = "list.json"

        /**
         * Draws the avatar's own small picture (resting face, from the front) and keeps it next to
         * the avatar as thumb.png. Uses the drawing engine off screen: nothing else may be drawing
         * an avatar meanwhile. Returns false when it could not be drawn. sheetFile, when given,
         * receives all three test frames the engine draws for it.
         */
        fun writeThumbnail(avatar: File, resources: String, side: Int = 640, sheetFile: File? = null): Boolean {
            val sheet = Native.renderTestSheet(avatar.absolutePath, resources, "ev", side) ?: return false       // three frames side by side
            val all = Bitmap.createBitmap(side * 3, side, Bitmap.Config.ARGB_8888)
            all.copyPixelsFromBuffer(ByteBuffer.wrap(sheet))
            // The whole sheet (neutral, talking smile, blink) is what tools/render_device_avatar.py compares with the Mac's.
            sheetFile?.outputStream()?.use { all.compress(Bitmap.CompressFormat.PNG, 100, it) }
            val first = Bitmap.createBitmap(all, 0, 0, side, side)
            File(avatar, "thumb.png").outputStream().use { first.compress(Bitmap.CompressFormat.PNG, 100, it) }
            return true
        }
    }
}
