// From a prepared capture to a drawable avatar in one call: fit, texture, eye colour, avatar files.
// Kotlin twin of core/src/capture.cpp; core/include/avatar_core_capture.h describes the interface.
//
// The capture comes as one pack file (see avatarproto/pack.py for the container) that the
// phone app writes after it has made the photos upright and found the face in them:
//   view_count              int32 [1]
//   v{i}_size               int32 [2]        photo width, height
//   v{i}_K                  float32 [4]      fx, fy, cx, cy
//   v{i}_landmarks          float32 [478,2]  MediaPipe face landmarks, pixels
//   v{i}_image              uint8 [h,w,3|4]  the photo, red green blue first
//   v{i}_skin_mask          float32 [mh,mw]  optional: how surely a pixel is facial skin
//   v{i}_hair_mask          float32 [hh,hw]  optional: how surely a pixel is hair of the head (kept out of the skin texture)
//   v{i}_normals, v{i}_normal_mask, v{i}_normal_rect   optional: surface normals (see FitView)
//   v{i}_depth, v{i}_depth_K                           optional: measured depth
//   texture_reach           float32 [1]      optional: TextureOptions.reach, metres (0.024 when absent)
//   texture_below_chin      float32 [1]      optional: TextureOptions.belowChin, metres (no limit when absent)
//   texture_detail_sigma    float32 [1]      optional: TextureOptions.detailSigma, texels (0, one band, when absent)
//   texture_detail_power    float32 [1]      optional: TextureOptions.detailPower (8 when absent)
// The same file can be copied to the Mac and run there (capture_cli) to check a phone's result.
package com.emrehan.avatarproto.core

import java.io.FileOutputStream
import java.io.IOException
import kotlin.math.sqrt

/** What a run did and how long each part took (avc_capture_report). */
class CaptureReport(
    val viewCount: Int, val withDepth: Boolean, val withNormals: Boolean,
    val secondsRead: Double, val secondsFit: Double, val secondsRefine: Double, val secondsTexture: Double, val secondsWrite: Double,
    val coefficientRms: Double,
    val textureCoverage: Float,
)

private fun since(t: Long): Double = (System.nanoTime() - t) / 1e9

/** std::map::at: the array of that name, or the error the C++ gives when it is missing. */
private fun at(pack: Pack, name: String): PackArray = pack[name] ?: throw CoreException("map::at:  key not found")

object Capture {
    /**
     * resultPackPath may be null; otherwise the fit's inputs (without the images) and results are
     * written there in the layout tools/compare_device.py reads. Twin of avc_avatar_from_capture.
     */
    fun avatarFromCapture(templatePath: String, capturePackPath: String, staticDir: String, outDir: String, resultPackPath: String?): CaptureReport {
        val t0 = System.nanoTime()
        val tpl = HeadTemplate.load(templatePath)
        val input = readPack(capturePackPath)
        val count = at(input, "view_count").ints()[0]
        val views = ArrayList<FitView>(count)
        var anyDepth = false
        var anyNormals = false
        for (i in 0 until count) {
            val p = "v${i}_"
            val size = at(input, p + "size").ints()
            val K = at(input, p + "K").floats()
            val v = FitView(size[0], size[1], K[0].toDouble(), K[1].toDouble(), K[2].toDouble(), K[3].toDouble(), at(input, p + "landmarks").floats())
            v.normalScale = 1.0
            input[p + "normals"]?.let { n ->
                v.normals = n.floats()
                v.nh = n.shape[0]
                v.nw = n.shape[1]
                input[p + "normal_mask"]?.let { v.normalMask = it.floats() }
                input[p + "normal_rect"]?.let {
                    val r = it.floats()
                    v.normalOriginX = r[0].toDouble(); v.normalOriginY = r[1].toDouble(); v.normalScale = r[2].toDouble()
                }
                anyNormals = true
            }
            input[p + "depth"]?.let { d ->
                val DK = at(input, p + "depth_K").floats()
                v.depth = d.floats()
                v.dh = d.shape[0]
                v.dw = d.shape[1]
                v.dfx = DK[0].toDouble(); v.dfy = DK[1].toDouble(); v.dcx = DK[2].toDouble(); v.dcy = DK[3].toDouble()
                anyDepth = true
            }
            views.add(v)
        }
        val secondsRead = since(t0)

        val fit = Fit.fit(tpl, views, FitOptions())
        if (resultPackPath != null) {
            try {
                Fixture.saveCapture(resultPackPath, views, fit)
            } catch (e: Exception) {
                // As in the C++, which does not look at what saving the pack returns: the avatar is made all the same.
            }
        }

        val photos = ArrayList<TextureView>(count)
        for (i in 0 until count) {
            val p = "v${i}_"
            val img = at(input, p + "image")
            val view = views[i]
            if (img.shape[0] != view.height || img.shape[1] != view.width) throw CoreException("a photo's size does not match its entry")
            val v = TextureView(
                view.width, view.height, view.fx, view.fy, view.cx, view.cy,
                fit.rotations.copyOfRange(9 * i, 9 * i + 9), fit.translations.copyOfRange(3 * i, 3 * i + 3),
                img.bytes(), img.shape[2], view.landmarks,
            )
            input[p + "skin_mask"]?.let { m ->
                v.skinMask = m.floats()
                v.mh = m.shape[0]
                v.mw = m.shape[1]
            }
            input[p + "hair_mask"]?.let { hair ->
                v.hairMask = hair.floats()
                v.hh = hair.shape[0]
                v.hw = hair.shape[1]
            }
            photos.add(v)
        }
        val textureOptions = TextureOptions()
        input["texture_reach"]?.let { textureOptions.reach = it.floats()[0].toDouble() }
        input["texture_below_chin"]?.let { textureOptions.belowChin = it.floats()[0].toDouble() }
        input["texture_detail_sigma"]?.let { textureOptions.detailSigma = it.floats()[0].toDouble() }
        input["texture_detail_power"]?.let { textureOptions.detailPower = it.floats()[0].toDouble() }
        val texture = Texture.bake(tpl, fit.points, photos, textureOptions)

        val t1 = System.nanoTime()
        val iris = AvatarFiles.irisColor(photos)
        AvatarFiles.write(tpl, fit.points, texture.rgb, texture.size, texture.skinTone, iris, staticDir, outDir)
        AvatarFiles.addEyes(tpl, fit.points, photos, outDir)
        try {                                                   // for comparing textures across devices
            FileOutputStream("$outDir/texture.rgb").use { it.write(texture.rgb) }
        } catch (e: IOException) {
            // left out when it cannot be written, as in the C++
        }
        var sum = 0.0
        for (c in fit.coefficients) sum += c * c
        val modes = fit.coefficients.size
        return CaptureReport(
            viewCount = count, withDepth = anyDepth, withNormals = anyNormals,
            secondsRead = secondsRead, secondsFit = fit.secondsFit, secondsRefine = fit.secondsRefine, secondsTexture = texture.seconds,
            secondsWrite = since(t1),
            coefficientRms = sqrt(sum / (if (modes > 0) modes else 1)),
            textureCoverage = texture.coverage,
        )
    }
}
