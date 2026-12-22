package com.emrehan.avatarproto

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Matrix
import com.google.mediapipe.framework.image.BitmapImageBuilder
import com.google.mediapipe.framework.image.ByteBufferExtractor
import com.google.mediapipe.tasks.core.BaseOptions
import com.google.mediapipe.tasks.vision.core.RunningMode
import com.google.mediapipe.tasks.vision.facelandmarker.FaceLandmarker
import com.google.mediapipe.tasks.vision.imagesegmenter.ImageSegmenter
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Prepares a capture session for the shared C++ code: upright photos, the face's landmarks and
 * the facial-skin mask, all written to one pack file (core/include/avatar_core_capture.h).
 *
 * A session is a folder of shots, three files each, as VideoFrames takes them from a video
 * (or as earlier versions photographed them):
 * NN_label.jpg, NN_label.json (sizes, lens values, how to turn the photo upright) and, when
 * the phone measured depth, NN_label.depth. The steps mirror avatarproto/capture.py and
 * avatarproto/landmarks.py on the Mac and AvatarPipeline.swift on the iPhone.
 */
object CapturePipeline {
    private const val MAX_SIDE = 1600
    private const val MAX_DEPTH_M = 5f
    private const val LANDMARKS = 478

    // The skin texture is taken from further round the face than the face itself (24 mm from a face landmark), so
    // that it reaches the ears: 65 mm with three photos, 50 mm with more than three (the head also turned further to
    // each side). The skin under the jaw then counts as skin and nothing is taken from lower than 5 mm under the jaw
    // line. With more than three photos they are also blended in two bands. The values and the reasons are the
    // iPhone pipeline's (AvatarPipeline.swift: sideReach, wideReach, belowChin, detailBlur).
    private const val SIDE_REACH_M = 0.065f
    private const val WIDE_REACH_M = 0.05f
    private const val BELOW_CHIN_M = 0.005f
    private const val DETAIL_BLUR_TEXELS = 8f

    // EXIF orientation -> quarter turns counter-clockwise that make the stored pixels upright.
    private val exifTurns = mapOf(1 to 0, 3 to 2, 6 to 3, 8 to 1)

    /** Quarter turns counter-clockwise that make a photo with this EXIF orientation upright. */
    fun turnsFor(exifOrientation: Int) = exifTurns[exifOrientation] ?: 0

    /**
     * A photo as the pipeline takes it in: `bitmap` is upright and at most MAX_SIDE on its long side.
     * fullWidth: the file's own width; storedWidth x storedHeight: what the decoder handed over, before the turn.
     */
    class Upright(val bitmap: Bitmap, val fullWidth: Int, val storedWidth: Int, val storedHeight: Int)

    /**
     * Reads a photo upright (`turns` quarter turns counter-clockwise) and at most MAX_SIDE on its long side.
     * The decoder halves it first (averaging, inside the JPEG decoder) so that the last step shrinks by less than two.
     * Also what a photo is measured on when the best of several is chosen at capture (PhotoMeter).
     */
    fun upright(file: File, turns: Int): Upright {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(file.path, bounds)
        if (bounds.outWidth <= 0) throw IllegalStateException("${file.name} okunamadı")
        var sample = 1
        while (maxOf(bounds.outWidth, bounds.outHeight) / (sample * 2) >= MAX_SIDE) sample *= 2
        val stored = BitmapFactory.decodeFile(file.path, BitmapFactory.Options().apply {
            inSampleSize = sample
            inPreferredConfig = Bitmap.Config.ARGB_8888
        }) ?: throw IllegalStateException("${file.name} okunamadı")       // pixel data as stored: no EXIF turn
        val w = if (turns % 2 == 0) stored.width else stored.height
        val h = if (turns % 2 == 0) stored.height else stored.width
        val scale = minOf(1.0, MAX_SIDE.toDouble() / maxOf(w, h)).toFloat()
        val matrix = Matrix().apply {
            postRotate(-90f * turns)                               // positive angles turn clockwise on screen
            postScale(scale, scale)
        }
        val turned = Bitmap.createBitmap(stored, 0, 0, stored.width, stored.height, matrix, true)
        val storedWidth = stored.width
        val storedHeight = stored.height
        if (turned !== stored) stored.recycle()
        return Upright(turned, bounds.outWidth, storedWidth, storedHeight)
    }

    class Stage(val name: String, val seconds: Double)
    class Prepared(val shots: Int, val withDepth: Boolean, val withNormals: Boolean, val stages: List<Stage>)

    private class Entry(val name: String, val type: Int, val shape: IntArray, val data: ByteBuffer)      // type: 0 float32, 1 int32, 2 uint8

    private fun floats(values: FloatArray): ByteBuffer =
        ByteBuffer.allocate(values.size * 4).order(ByteOrder.LITTLE_ENDIAN).apply { asFloatBuffer().put(values) }

    private fun ints(vararg values: Int): ByteBuffer =
        ByteBuffer.allocate(values.size * 4).order(ByteOrder.LITTLE_ENDIAN).apply { asIntBuffer().put(values) }

    /**
     * Reads the session in `folder` and writes the pack; throws with a readable message when a shot cannot be used.
     * With a normal model file, each photo's surface normals are estimated too (NormalModel).
     * progress is told which photo is being worked on (its index, and how many there are).
     */
    fun prepare(context: Context, folder: File, pack: File, useDepth: Boolean, normalModel: File? = null, threads: Int = 4, provider: String = "cpu",
                progress: ((Int, Int) -> Unit)? = null): Prepared {
        val seconds = LinkedHashMap<String, Double>()
        fun <T> timed(name: String, work: () -> T): T {
            val started = System.nanoTime()
            val result = work()
            seconds[name] = (seconds[name] ?: 0.0) + (System.nanoTime() - started) / 1e9
            return result
        }
        val metas = (folder.listFiles { f -> f.name.endsWith(".json") } ?: emptyArray()).sortedBy { it.name }
            .map { JSONObject(it.readText()) }.filter { it.has("image") && it.has("intrinsics") }
        if (metas.isEmpty()) throw IllegalStateException("${folder.name} içinde çekim yok")

        val landmarker = timed("modelleri yükleme") {
            FaceLandmarker.createFromOptions(context, FaceLandmarker.FaceLandmarkerOptions.builder()
                .setBaseOptions(Models.options(context, Models.FACE).build())
                .setRunningMode(RunningMode.IMAGE).setNumFaces(1)
                .setMinFaceDetectionConfidence(0.3f).setMinFacePresenceConfidence(0.3f).build())
        }
        val segmenter = timed("modelleri yükleme") {
            ImageSegmenter.createFromOptions(context, ImageSegmenter.ImageSegmenterOptions.builder()
                .setBaseOptions(Models.options(context, Models.SEGMENTER).build())
                .setRunningMode(RunningMode.IMAGE).setOutputConfidenceMasks(true).setOutputCategoryMask(false).build())
        }
        val normals = normalModel?.let { file -> timed("normal modelini yükleme") { NormalModel(file, threads, provider) } }
        val entries = ArrayList<Entry>()
        var anyDepth = false
        val wide = metas.size > 3
        try {
            entries += Entry("view_count", 1, intArrayOf(1), ints(metas.size))
            // The avatars made from a video have no hair for now (its mask still keeps the hair out of the skin's texture).
            if (FilmInfo.load(folder) != null) entries += Entry("hair", 1, intArrayOf(1), ints(0))
            entries += Entry("texture_reach", 0, intArrayOf(1), floats(floatArrayOf(if (wide) WIDE_REACH_M else SIDE_REACH_M)))
            entries += Entry("texture_below_chin", 0, intArrayOf(1), floats(floatArrayOf(BELOW_CHIN_M)))
            if (wide) entries += Entry("texture_detail_sigma", 0, intArrayOf(1), floats(floatArrayOf(DETAIL_BLUR_TEXELS)))
            for ((index, info) in metas.withIndex()) {
                progress?.invoke(index, metas.size)
                val p = "v${index}_"
                val file = info.getString("image")
                val turns = exifTurns[info.optInt("exifOrientation", 1)] ?: 0
                val lens = info.getJSONArray("intrinsics").let { a -> DoubleArray(4) { a.getDouble(it) } }
                val reference = info.optDouble("referenceWidth", 0.0)

                // 1. The photo, upright and at most MAX_SIDE on its long side.
                val (upright, K) = timed("fotoğrafları açma") {
                    val photo = upright(File(folder, file), turns)
                    var w = photo.storedWidth
                    var h = photo.storedHeight
                    val full = if (reference > 0) reference else photo.fullWidth.toDouble()
                    var k = DoubleArray(4) { lens[it] * photo.fullWidth / full * w / photo.fullWidth }
                    for (i in 0 until turns) {
                        k = doubleArrayOf(k[1], k[0], k[3], w - k[2])
                        w = h.also { h = w }
                    }
                    val kx = photo.bitmap.width.toDouble() / w
                    val ky = photo.bitmap.height.toDouble() / h
                    Pair(photo.bitmap, doubleArrayOf(k[0] * kx, k[1] * ky, k[2] * kx, k[3] * ky))
                }
                val width = upright.width
                val height = upright.height
                // The pixel values exactly as stored (copyPixelsToBuffer does not convert between colour
                // spaces, getPixels would), like the Mac and the iPhone read them.
                val pixels = ByteBuffer.allocate(width * height * 4)
                upright.copyPixelsToBuffer(pixels)
                pixels.rewind()
                entries += Entry(p + "size", 1, intArrayOf(2), ints(width, height))
                entries += Entry(p + "K", 0, intArrayOf(4), floats(FloatArray(4) { K[it].toFloat() }))
                entries += Entry(p + "image", 2, intArrayOf(height, width, 4), pixels)

                // 2. Where the face is.
                val image = BitmapImageBuilder(upright).build()
                val points = timed("yüz noktaları") {
                    val found = landmarker.detect(image).faceLandmarks()
                    if (found.isEmpty() || found[0].size < LANDMARKS) throw IllegalStateException("$file: yüz bulunamadı")
                    FloatArray(LANDMARKS * 2) { i -> if (i % 2 == 0) found[0][i / 2].x() * width else found[0][i / 2].y() * height }
                }
                entries += Entry(p + "landmarks", 0, intArrayOf(LANDMARKS, 2), floats(points))

                // 3. Which pixels are facial skin (0 background, 1 hair, 2 body skin, 3 face skin, 4 clothes, 5 others).
                var skin: ByteBuffer? = null
                var skinWidth = 0
                var skinHeight = 0
                timed("cilt maskesi") {
                    val masks = segmenter.segment(image).confidenceMasks().orElse(null)
                    if (masks != null && masks.size > 3) {
                        val source = ByteBufferExtractor.extract(masks[3])
                        source.rewind()
                        val copy = ByteBuffer.allocate(masks[3].width * masks[3].height * 4)
                        copy.put(source)
                        copy.rewind()
                        skin = copy
                        skinWidth = masks[3].width
                        skinHeight = masks[3].height
                        var forTexture = copy
                        if (masks[2].width == skinWidth && masks[2].height == skinHeight) {
                            // Further round the face than the face itself, the neck (the segmenter's "body skin") is skin too.
                            val face = copy.duplicate().order(ByteOrder.nativeOrder()).asFloatBuffer()
                            val body = ByteBufferExtractor.extract(masks[2]).apply { rewind() }.order(ByteOrder.nativeOrder()).asFloatBuffer()
                            forTexture = floats(FloatArray(skinWidth * skinHeight) { minOf(face.get(it) + body.get(it), 1f) })
                        }
                        entries += Entry(p + "skin_mask", 0, intArrayOf(skinHeight, skinWidth), forTexture)
                        // For the person's hair (core/src/hair.cpp): the skin of the body, always, and the facial skin alone
                        // where the mask above counts the neck too.
                        if (masks[2].width == skinWidth && masks[2].height == skinHeight) {
                            val bodySource = ByteBufferExtractor.extract(masks[2])
                            bodySource.rewind()
                            val body = ByteBuffer.allocate(skinWidth * skinHeight * 4)
                            body.put(bodySource)
                            body.rewind()
                            entries += Entry(p + "body_mask", 0, intArrayOf(skinHeight, skinWidth), body)
                        }
                        if (forTexture !== copy) entries += Entry(p + "face_mask", 0, intArrayOf(skinHeight, skinWidth), copy.duplicate())
                        // The hair of the head (not a beard, not brows): the shared code keeps it out of the skin texture.
                        val hairSource = ByteBufferExtractor.extract(masks[1])
                        hairSource.rewind()
                        val hair = ByteBuffer.allocate(masks[1].width * masks[1].height * 4)
                        hair.put(hairSource)
                        hair.rewind()
                        entries += Entry(p + "hair_mask", 0, intArrayOf(masks[1].height, masks[1].width), hair)
                    }
                }
                upright.recycle()

                // 3b. Which way the skin faces at each pixel around the face.
                if (normals != null) {
                    timed("yüzey normalleri") {
                        val mask = skin?.duplicate()?.order(ByteOrder.nativeOrder())?.asFloatBuffer()
                        val r = normals.estimate(pixels, width, height, points, mask, skinWidth, skinHeight)
                        val n = NormalModel.SIDE
                        entries += Entry(p + "normals", 0, intArrayOf(n, n, 3), floats(r.normals))
                        entries += Entry(p + "normal_mask", 0, intArrayOf(n, n), floats(r.mask))
                        entries += Entry(p + "normal_rect", 0, intArrayOf(3), floats(floatArrayOf(r.originX, r.originY, r.scale)))
                    }
                }

                // 4. Measured depth, when the session has it: turned the same way as the photo.
                val depthFile = info.optString("depth", "")
                var dw = info.optInt("depthWidth", 0)
                var dh = info.optInt("depthHeight", 0)
                if (useDepth && depthFile.isNotEmpty() && dw > 0 && dh > 0 && File(folder, depthFile).length() >= dw.toLong() * dh * 4) {
                    timed("derinliği okuma") {
                        var depth = FloatArray(dw * dh)
                        ByteBuffer.wrap(File(folder, depthFile).readBytes()).order(ByteOrder.LITTLE_ENDIAN).asFloatBuffer().get(depth)
                        // Unmeasured pixels come as NaN, zero or a huge sentinel value: all become 0.
                        for (i in depth.indices) if (!(depth[i].isFinite() && depth[i] > 0 && depth[i] <= MAX_DEPTH_M)) depth[i] = 0f
                        val full = if (reference > 0) reference else dw.toDouble()
                        var dk = DoubleArray(4) { lens[it] * dw / full }
                        for (t in 0 until turns) {
                            // One quarter turn counter-clockwise: new[i][j] = old[j][oldWidth - 1 - i].
                            val next = FloatArray(depth.size)
                            for (i in 0 until dw) for (j in 0 until dh) next[i * dh + j] = depth[j * dw + (dw - 1 - i)]
                            depth = next
                            dk = doubleArrayOf(dk[1], dk[0], dk[3], dw - dk[2])
                            dw = dh.also { dh = dw }
                        }
                        entries += Entry(p + "depth", 0, intArrayOf(dh, dw), floats(depth))
                        entries += Entry(p + "depth_K", 0, intArrayOf(4), floats(FloatArray(4) { dk[it].toFloat() }))
                        anyDepth = true
                    }
                }
            }
        } finally {
            landmarker.close()
            segmenter.close()
            normals?.close()
        }

        timed("paketi yazma") {
            FileOutputStream(pack).channel.use { out ->
                out.write(ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN).put("AVPK".toByteArray()).putInt(entries.size).apply { flip() })
                for (e in entries) {
                    val name = e.name.toByteArray()
                    val head = ByteBuffer.allocate(2 + name.size + 2 + 4 * e.shape.size).order(ByteOrder.LITTLE_ENDIAN)
                    head.putShort(name.size.toShort()).put(name).put(e.type.toByte()).put(e.shape.size.toByte())
                    e.shape.forEach { head.putInt(it) }
                    head.flip()
                    out.write(head)
                    e.data.rewind()
                    while (e.data.hasRemaining()) out.write(e.data)
                }
            }
        }
        return Prepared(metas.size, anyDepth, normals != null, seconds.map { Stage(it.key, it.value) })
    }
}
