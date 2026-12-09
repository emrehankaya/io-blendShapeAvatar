package com.emrehan.avatarproto

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.BitmapFactory
import android.graphics.ImageFormat
import android.hardware.camera2.CameraCaptureSession
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraDevice
import android.hardware.camera2.CameraManager
import android.hardware.camera2.CaptureFailure
import android.hardware.camera2.CaptureRequest
import android.hardware.camera2.params.OutputConfiguration
import android.hardware.camera2.params.SessionConfiguration
import android.media.ExifInterface
import android.media.Image
import android.media.ImageReader
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.util.Range
import android.util.Size
import android.view.Surface
import android.view.SurfaceHolder
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import java.util.concurrent.Executor
import kotlin.math.abs
import kotlin.math.atan
import kotlin.math.max

/**
 * The front camera: a preview and full-size photos, each saved with a small record of what the
 * fit needs to know about it (the same .json the iPhone capture app writes, without depth).
 *
 * The lens values (focal length and optical centre in pixels) come from the camera's own
 * calibration when the phone reports one, otherwise from its focal length and sensor size.
 * Callbacks arrive on the main thread.
 *
 * For following a face many times a second there is a second, light kind of session (openLive): a
 * small preview and the same small pictures handed over as the sensor makes them, and no photos.
 * The photo session is too heavy for that: with its large preview and its full-size photo output
 * running, and the pictures copied back from the screen, the Galaxy A56 measured a face 12 times a
 * second and drew the avatar 13 times a second, where the measuring alone leaves the drawing at 40.
 */
class FrontCamera(context: Context) {
    private val manager = context.getSystemService(Context.CAMERA_SERVICE) as CameraManager
    private val thread = HandlerThread("camera").apply { start() }
    private val handler = Handler(thread.looper)
    private val main = Handler(Looper.getMainLooper())

    private val id: String? = manager.cameraIdList.firstOrNull {
        manager.getCameraCharacteristics(it).get(CameraCharacteristics.LENS_FACING) == CameraCharacteristics.LENS_FACING_FRONT
    }
    private val traits = id?.let { manager.getCameraCharacteristics(it) }
    private val sensorOrientation = traits?.get(CameraCharacteristics.SENSOR_ORIENTATION) ?: 270

    /** The largest 4:3 photo the camera makes (the largest of any shape if it has none). */
    val photoSize: Size = run {
        val sizes = traits?.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)?.getOutputSizes(ImageFormat.JPEG) ?: emptyArray()
        sizes.filter { it.width * 3 == it.height * 4 }.maxByOrNull { it.width.toLong() * it.height }
            ?: sizes.maxByOrNull { it.width.toLong() * it.height } ?: Size(0, 0)
    }

    /** A preview of the same shape as the photo, no larger than needed for a phone screen. */
    val previewSize: Size = run {
        val sizes = traits?.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)?.getOutputSizes(SurfaceHolder::class.java) ?: emptyArray()
        val sameShape = sizes.filter { abs(it.width.toLong() * photoSize.height - it.height.toLong() * photoSize.width) <= max(it.width, it.height) }
        (sameShape.ifEmpty { sizes.toList() }).filter { it.width <= 1920 && it.height <= 1440 }.maxByOrNull { it.width.toLong() * it.height }
            ?: sizes.firstOrNull() ?: Size(0, 0)
    }

    val available get() = id != null && photoSize.width > 0 && previewSize.width > 0

    /** The size of the pictures for following a face (640 x 480, which every camera has), or null without it. */
    val liveSize: Size? = run {
        val map = traits?.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)
        val wanted = Size(640, 480)
        wanted.takeIf { map?.getOutputSizes(ImageFormat.YUV_420_888)?.contains(it) == true && map.getOutputSizes(SurfaceHolder::class.java)?.contains(it) == true }
    }

    /** How many degrees clockwise the sensor's picture has to be turned to stand upright on the (upright) phone. */
    val sensorTurn get() = sensorOrientation

    private var device: CameraDevice? = null
    private var session: CameraCaptureSession? = null
    private var reader: ImageReader? = null

    /** Starts the preview on `preview` (a surface of previewSize). onReady gets null, or what went wrong. */
    fun open(preview: Surface, onReady: (String?) -> Unit) =
        begin(preview, { ImageReader.newInstance(photoSize.width, photoSize.height, ImageFormat.JPEG, 2) }, follow = false, 30, onReady)

    /**
     * Starts the light session: the preview on `preview` (a surface of liveSize), and every picture the sensor makes
     * (liveSize, YUV, as the sensor holds it: not turned, not mirrored) to onPicture on `on`'s thread; the newest only,
     * when they come faster than they are taken. onPicture closes the image. capture does not work in this session.
     * Either may be left out (null), for measuring what each costs; rate: pictures a second.
     */
    fun openLive(preview: Surface?, on: Handler, onPicture: ((Image) -> Unit)?, rate: Int = 30, onReady: (String?) -> Unit) {
        val size = liveSize ?: return onReady("Bu kamerada küçük görüntü yok")
        begin(preview, onPicture?.let { take ->
            {
                ImageReader.newInstance(size.width, size.height, ImageFormat.YUV_420_888, 2).apply {
                    setOnImageAvailableListener({ source -> runCatching { source.acquireLatestImage() }.getOrNull()?.let(take) }, on)
                }
            }
        }, follow = true, rate, onReady)
    }

    /** second: the session's other output (photos, or the pictures for following a face: follow). */
    @SuppressLint("MissingPermission")
    private fun begin(preview: Surface?, second: (() -> ImageReader)?, follow: Boolean, rate: Int, onReady: (String?) -> Unit) {
        val cameraId = id ?: return onReady("Ön kamera bulunamadı")
        fun report(message: String?) = main.post { onReady(message) }
        try {
            manager.openCamera(cameraId, object : CameraDevice.StateCallback() {
                override fun onOpened(camera: CameraDevice) {
                    device = camera
                    val photos = second?.invoke()
                    reader = photos
                    try {
                        val outputs = listOfNotNull(preview?.let { OutputConfiguration(it) }, photos?.let { OutputConfiguration(it.surface) })
                        camera.createCaptureSession(SessionConfiguration(SessionConfiguration.SESSION_REGULAR, outputs, Executor { handler.post(it) },
                            object : CameraCaptureSession.StateCallback() {
                                override fun onConfigured(configured: CameraCaptureSession) {
                                    session = configured
                                    try {
                                        val request = camera.createCaptureRequest(CameraDevice.TEMPLATE_PREVIEW)
                                        preview?.let { request.addTarget(it) }
                                        if (follow) {
                                            photos?.let { request.addTarget(it.surface) }
                                            // Thirty pictures a second in dim light too, if the camera can: a slower shutter blurs a moving face.
                                            traits?.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES)
                                                ?.filter { it.upper == rate }?.maxByOrNull { it.lower }
                                                ?.let { request.set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE, Range(it.lower, it.upper)) }
                                        }
                                        focusContinuously(request)
                                        configured.setRepeatingRequest(request.build(), null, handler)
                                        report(null)
                                    } catch (e: Exception) {
                                        report("Önizleme başlatılamadı: ${e.message}")
                                    }
                                }

                                override fun onConfigureFailed(failed: CameraCaptureSession) = Unit.also { report("Kamera oturumu kurulamadı") }
                            }))
                    } catch (e: Exception) {
                        report("Kamera oturumu kurulamadı: ${e.message}")
                    }
                }

                override fun onDisconnected(camera: CameraDevice) {
                    camera.close()
                    device = null
                }

                override fun onError(camera: CameraDevice, error: Int) {
                    camera.close()
                    device = null
                    report("Kamera hatası ($error)")
                }
            }, handler)
        } catch (e: Exception) {
            report("Kamera açılamadı: ${e.message}")
        }
    }

    private fun focusContinuously(request: CaptureRequest.Builder) {
        val modes = traits?.get(CameraCharacteristics.CONTROL_AF_AVAILABLE_MODES) ?: return
        if (CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_PICTURE in modes) request.set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_PICTURE)
    }

    /**
     * Takes `count` photos one after the other, of which the caller keeps the best (PhotoMeter): they are saved
     * as `folder/adaylar/name_0.jpg`, `name_1.jpg`, ... onTaken is told after each how many have arrived;
     * onDone gets the files that were saved (fewer than `count` when one failed after others had arrived),
     * or an empty list and what went wrong.
     */
    fun captureBurst(folder: File, name: String, count: Int, onTaken: (Int) -> Unit, onDone: (List<File>, String?) -> Unit) {
        val camera = device
        val current = session
        val photos = reader
        if (camera == null || current == null || photos == null) return onDone(emptyList(), "Kamera hazır değil")
        val saved = ArrayList<File>()
        val candidates = File(folder, "adaylar")
        fun finish(error: String?) = main.post { if (saved.isEmpty()) onDone(emptyList(), error ?: "Çekim başarısız") else onDone(saved, null) }
        fun next() {
            try {
                photos.setOnImageAvailableListener({ source ->
                    try {
                        val image = source.acquireNextImage() ?: return@setOnImageAvailableListener
                        val bytes = ByteArray(image.planes[0].buffer.remaining()).also { image.planes[0].buffer.get(it) }
                        image.close()
                        candidates.mkdirs()
                        val file = File(candidates, "${name}_${saved.size}.jpg")
                        file.writeBytes(bytes)
                        saved += file
                        val arrived = saved.size
                        main.post { onTaken(arrived) }
                        if (arrived < count) next() else finish(null)
                    } catch (e: Exception) {
                        finish("Fotoğraf kaydedilemedi: ${e.message}")
                    }
                }, handler)
                val request = camera.createCaptureRequest(CameraDevice.TEMPLATE_STILL_CAPTURE)
                request.addTarget(photos.surface)
                focusContinuously(request)
                // The activity is fixed upright, so the sensor's own mounting angle is what makes the photo upright.
                request.set(CaptureRequest.JPEG_ORIENTATION, sensorOrientation)
                request.set(CaptureRequest.JPEG_QUALITY, 95.toByte())
                current.capture(request.build(), object : CameraCaptureSession.CaptureCallback() {
                    override fun onCaptureFailed(s: CameraCaptureSession, r: CaptureRequest, failure: CaptureFailure) {
                        finish("Çekim başarısız (${failure.reason})")
                    }
                }, handler)
            } catch (e: Exception) {
                finish("Çekim başarısız: ${e.message}")
            }
        }
        handler.post { next() }
    }

    fun close() {
        handler.post {
            try { session?.close() } catch (_: Exception) {}
            try { device?.close() } catch (_: Exception) {}
            try { reader?.close() } catch (_: Exception) {}
            session = null
            device = null
            reader = null
            thread.quitSafely()
        }
    }

    /** What the fit needs to know about a saved photo: its size, how to turn it upright and its lens values. */
    fun describe(file: File, label: String): JSONObject {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(file.path, bounds)
        val w = bounds.outWidth
        val h = bounds.outHeight
        val exif = ExifInterface(file.path).getAttributeInt(ExifInterface.TAG_ORIENTATION, ExifInterface.ORIENTATION_NORMAL)
        // A camera either tags the photo with the turn it needs or turns the pixels itself (then the tag says "upright").
        val turnedByCamera = exif == ExifInterface.ORIENTATION_NORMAL && sensorOrientation != 0
        val sensorW = if (turnedByCamera && sensorOrientation % 180 != 0) h else w
        val sensorH = if (turnedByCamera && sensorOrientation % 180 != 0) w else h
        val (lens, source) = sensorIntrinsics(sensorW, sensorH)
        var k = lens
        if (turnedByCamera) {
            var kw = sensorW
            var kh = sensorH
            repeat(((360 - sensorOrientation) / 90) % 4) {       // quarter turns counter-clockwise
                k = doubleArrayOf(k[1], k[0], k[3], kw - k[2])
                kw = kh.also { kh = kw }
            }
        }
        val stamp = SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.US).apply { timeZone = TimeZone.getTimeZone("UTC") }.format(Date())
        return JSONObject()
            .put("label", label)
            .put("image", file.name)
            .put("depthWidth", 0)
            .put("depthHeight", 0)
            .put("intrinsics", JSONArray(k.map { it }))
            .put("intrinsicsSource", source)
            .put("referenceWidth", w)
            .put("referenceHeight", h)
            .put("photoWidth", w)
            .put("photoHeight", h)
            .put("exifOrientation", exif)
            .put("sensorOrientation", sensorOrientation)
            .put("fieldOfViewAcrossSensorWidthDegrees", Math.toDegrees(2 * atan(sensorW / 2.0 / lens[0])))
            .put("device", "${Build.MANUFACTURER} ${Build.MODEL}")
            .put("timestamp", stamp)
    }

    /**
     * fx, fy, cx, cy for a photo of w x h pixels in the sensor's own orientation, and where they came from.
     * The photo is the sensor's active area, cropped around its centre to the photo's shape and scaled.
     */
    private fun sensorIntrinsics(w: Int, h: Int): Pair<DoubleArray, String> {
        val active = traits?.get(CameraCharacteristics.SENSOR_INFO_ACTIVE_ARRAY_SIZE)
        val calibration = traits?.get(CameraCharacteristics.LENS_INTRINSIC_CALIBRATION)
        val focal = traits?.get(CameraCharacteristics.LENS_INFO_AVAILABLE_FOCAL_LENGTHS)?.firstOrNull()
        val physical = traits?.get(CameraCharacteristics.SENSOR_INFO_PHYSICAL_SIZE)
        val pixels = traits?.get(CameraCharacteristics.SENSOR_INFO_PIXEL_ARRAY_SIZE)
        if (active == null || active.width() <= 0) return Pair(doubleArrayOf(w.toDouble(), w.toDouble(), w / 2.0, h / 2.0), "none (guessed)")
        val scale = max(w.toDouble() / active.width(), h.toDouble() / active.height())
        // A calibration whose optical centre is far from the middle of the sensor is not believed
        // (the emulator, for one, reports the centre of a different picture size).
        if (calibration != null && calibration.size >= 4 && calibration[0] > 0 && calibration[1] > 0 &&
            abs(calibration[2] - active.width() / 2f) < 0.1f * active.width() && abs(calibration[3] - active.height() / 2f) < 0.1f * active.height()) {
            return Pair(doubleArrayOf(calibration[0] * scale, calibration[1] * scale,
                (calibration[2] - active.width() / 2.0) * scale + w / 2.0, (calibration[3] - active.height() / 2.0) * scale + h / 2.0), "camera calibration")
        }
        if (focal != null && physical != null && pixels != null && physical.width > 0 && physical.height > 0) {
            val fx = focal / physical.width * pixels.width * scale
            val fy = focal / physical.height * pixels.height * scale
            return Pair(doubleArrayOf(fx, fy, w / 2.0, h / 2.0), "focal length and sensor size")
        }
        return Pair(doubleArrayOf(w.toDouble(), w.toDouble(), w / 2.0, h / 2.0), "none (guessed)")
    }
}
