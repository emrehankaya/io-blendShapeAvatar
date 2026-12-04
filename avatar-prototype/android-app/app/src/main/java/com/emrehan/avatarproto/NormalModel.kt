package com.emrehan.avatarproto

import ai.onnxruntime.OnnxTensor
import ai.onnxruntime.OrtEnvironment
import ai.onnxruntime.OrtSession
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sqrt

/**
 * Per-pixel surface normals of a face photo from Microsoft's DAViD model (MIT), run with ONNX Runtime.
 *
 * The same steps as avatarproto/normals.py on the Mac and estimateNormals in AvatarPipeline.swift on
 * the iPhone: a square around the face is resampled to the model's 512 x 512, and the answer is kept
 * for facial skin, in the camera's axes (x right, y down, z away from the camera).
 *
 * `provider` chooses how the model runs: "cpu" (default), "xnnpack" or "nnapi".
 */
class NormalModel(model: File, threads: Int, provider: String) : AutoCloseable {
    class Result(val normals: FloatArray, val mask: FloatArray, val originX: Float, val originY: Float, val scale: Float)

    private val env = OrtEnvironment.getEnvironment()
    private val session: OrtSession
    private val inputName: String

    init {
        val options = OrtSession.SessionOptions()
        options.setIntraOpNumThreads(threads)
        options.setOptimizationLevel(OrtSession.SessionOptions.OptLevel.ALL_OPT)
        when (provider) {
            "xnnpack" -> options.addXnnpack(mapOf("intra_op_num_threads" to threads.toString()))
            "nnapi" -> options.addNnapi()
        }
        session = env.createSession(model.absolutePath, options)
        inputName = session.inputNames.first()
    }

    /**
     * rgba: the upright photo, 4 bytes a pixel, row by row. landmarks: 478 x 2 in pixels.
     * skin: how surely each pixel is facial skin (any resolution, stretched over the photo), or null.
     */
    fun estimate(rgba: ByteBuffer, w: Int, h: Int, landmarks: FloatArray, skin: FloatBuffer?, skinWidth: Int, skinHeight: Int): Result {
        val n = SIDE
        var loX = Float.MAX_VALUE; var loY = Float.MAX_VALUE; var hiX = -Float.MAX_VALUE; var hiY = -Float.MAX_VALUE
        for (i in landmarks.indices step 2) {
            loX = min(loX, landmarks[i]); hiX = max(hiX, landmarks[i])
            loY = min(loY, landmarks[i + 1]); hiY = max(hiY, landmarks[i + 1])
        }
        val extent = max(hiX - loX, hiY - loY).toDouble() * MARGIN
        val x0 = Math.rint((loX + hiX).toDouble() / 2 - extent / 2)
        val y0 = Math.rint((loY + hiY).toDouble() / 2 - extent / 2)
        val side = Math.rint(extent)
        val step = side / n                          // photo pixels per model pixel

        // The crop at the model's size: plain bilinear, edge pixels repeated outside the photo.
        val input = ByteBuffer.allocateDirect(3 * n * n * 4).order(ByteOrder.nativeOrder()).asFloatBuffer()
        val inside = FloatArray(n * n)
        for (j in 0 until n) {
            val sy = (j + 0.5) * step - 0.5 + y0
            val cy = min(max(sy, 0.0), (h - 1).toDouble())
            val yA = cy.toInt(); val yB = min(yA + 1, h - 1)
            val fy = (cy - yA).toFloat()
            for (i in 0 until n) {
                val sx = (i + 0.5) * step - 0.5 + x0
                val cx = min(max(sx, 0.0), (w - 1).toDouble())
                val xA = cx.toInt(); val xB = min(xA + 1, w - 1)
                val fx = (cx - xA).toFloat()
                if (sx >= -0.5 && sx <= w - 0.5 && sy >= -0.5 && sy <= h - 0.5) inside[j * n + i] = 1f
                val p00 = (yA * w + xA) * 4; val p01 = (yA * w + xB) * 4; val p10 = (yB * w + xA) * 4; val p11 = (yB * w + xB) * 4
                for (c in 0 until 3) {               // the model wants blue, green, red, each 0..1
                    val o = 2 - c
                    val top = (rgba.get(p00 + o).toInt() and 255) * (1 - fx) + (rgba.get(p01 + o).toInt() and 255) * fx
                    val bottom = (rgba.get(p10 + o).toInt() and 255) * (1 - fx) + (rgba.get(p11 + o).toInt() and 255) * fx
                    input.put(c * n * n + j * n + i, (top * (1 - fy) + bottom * fy) / 255f)
                }
            }
        }
        val values = FloatArray(3 * n * n)
        OnnxTensor.createTensor(env, input, longArrayOf(1, 3, n.toLong(), n.toLong())).use { tensor ->
            session.run(mapOf(inputName to tensor)).use { output ->
                val buffer = (output[0] as OnnxTensor).floatBuffer
                check(buffer.remaining() == values.size) { "normal modeli beklenmeyen boyutta çıktı verdi" }
                buffer.get(values)
            }
        }

        val normals = FloatArray(n * n * 3)
        val mask = FloatArray(n * n)
        for (j in 0 until n) {
            for (i in 0 until n) {
                val k = j * n + i
                val x = values[k]; val y = values[n * n + k]; val z = values[2 * n * n + k]
                val length = sqrt(x * x + y * y + z * z)
                val d = max(length, 1e-8f)
                normals[3 * k] = x / d                // the model's axes to the camera's
                normals[3 * k + 1] = -y / d
                normals[3 * k + 2] = -z / d
                var trust = (if (length > 0.5f) 1f else 0f) * inside[k]
                if (trust > 0 && skin != null) {     // facial skin only
                    val u = ((i + 0.5) * step + x0) / w * skinWidth - 0.5
                    val v = ((j + 0.5) * step + y0) / h * skinHeight - 0.5
                    val cu = min(max(u, 0.0), (skinWidth - 1).toDouble()); val cv = min(max(v, 0.0), (skinHeight - 1).toDouble())
                    val uA = cu.toInt(); val vA = cv.toInt(); val uB = min(uA + 1, skinWidth - 1); val vB = min(vA + 1, skinHeight - 1)
                    val fu = (cu - uA).toFloat(); val fv = (cv - vA).toFloat()
                    val top = skin.get(vA * skinWidth + uA) * (1 - fu) + skin.get(vA * skinWidth + uB) * fu
                    val bottom = skin.get(vB * skinWidth + uA) * (1 - fu) + skin.get(vB * skinWidth + uB) * fu
                    trust *= top * (1 - fv) + bottom * fv
                }
                mask[k] = trust
            }
        }
        return Result(normals, mask, x0.toFloat(), y0.toFloat(), (n / side).toFloat())
    }

    override fun close() {
        session.close()
    }

    companion object {
        const val SIDE = 512
        const val MARGIN = 2.2
        const val FILE = "david_normal_vitb16_384.onnx"
    }
}
