package com.emrehan.avatarproto

import android.content.Context
import android.graphics.Bitmap
import java.io.File
import java.nio.ByteBuffer
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * The capture sessions in the app's folder and their avatars (the same arrangement as the iPhone
 * app's AvatarLibrary.swift): every avatar lives in its own session's folder, capture_…/avatar/,
 * and stays there until the session is deleted, so every avatar that was made can be shown again.
 */
class AvatarLibrary(private val context: Context, val root: File) {
    /** One capture session, with or without a finished avatar. */
    class Entry(val folder: File, val date: Date, val photos: List<File>, val avatar: File?, val thumbnail: File?) {
        val id: String get() = folder.name
        /** What stands for this entry in a list: the avatar's own picture, or the front photo until there is one. */
        val picture: File? get() = thumbnail ?: photos.firstOrNull()
        val summary: String get() = "${photos.size} fotoğraf"
    }

    var entries: List<Entry> = emptyList()
        private set

    private val settings = context.getSharedPreferences("library", Context.MODE_PRIVATE)

    /** The avatar the person chose; remembered between launches. */
    var selectedId: String?
        get() = settings.getString("selected", null)
        set(value) = settings.edit().putString("selected", value).apply()

    val avatars: List<Entry> get() = entries.filter { it.avatar != null }
    val unfinished: List<Entry> get() = entries.filter { it.avatar == null }
    /** The avatar on the home screen: the chosen one, otherwise the newest. */
    val current: Entry? get() = avatars.firstOrNull { it.id == selectedId } ?: avatars.firstOrNull()

    init {
        adoptOldAvatar()
        reload()
    }

    fun reload() {
        val stamp = SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US)
        entries = (root.listFiles { f -> f.isDirectory && f.name.startsWith("capture_") } ?: emptyArray()).mapNotNull { folder ->
            val files = folder.listFiles() ?: return@mapNotNull null
            if (files.isEmpty()) {              // a capture that was opened and never shot
                folder.delete()
                return@mapNotNull null
            }
            val photos = files.filter { it.name.endsWith(".jpg", ignoreCase = true) }.sortedBy { it.name }
            if (photos.isEmpty()) return@mapNotNull null
            val avatar = File(folder, "avatar").takeIf { File(it, "avatar.job").exists() }
            val date = runCatching { stamp.parse(folder.name.removePrefix("capture_")) }.getOrNull() ?: Date(folder.lastModified())
            Entry(folder, date, photos, avatar, avatar?.let { File(it, "thumb.png") }?.takeIf { it.exists() })
        }.sortedByDescending { it.date }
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

    companion object {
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
