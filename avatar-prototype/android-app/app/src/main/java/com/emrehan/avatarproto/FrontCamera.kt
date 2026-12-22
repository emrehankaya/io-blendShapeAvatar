package com.emrehan.avatarproto

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.ImageFormat
import android.hardware.camera2.CameraCaptureSession
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraDevice
import android.hardware.camera2.CameraManager
import android.hardware.camera2.CaptureRequest
import android.hardware.camera2.CaptureResult
import android.hardware.camera2.TotalCaptureResult
import android.hardware.camera2.params.OutputConfiguration
import android.hardware.camera2.params.SessionConfiguration
import android.media.Image
import android.media.ImageReader
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.util.Range
import android.util.Size
import android.view.Surface
import android.view.SurfaceHolder
import java.util.concurrent.Executor
import kotlin.math.abs
import kotlin.math.max

/**
 * The front camera, in one of two kinds of session:
 *   openFilm  for filming (FilmCamera): a preview, a surface to film into, and smaller pictures to follow the face in, all of
 *             the shape of a video;
 *   openLive  for following a face many times a second beside the drawn avatar (LiveFace): a small preview and the same
 *             small pictures handed over as the sensor makes them. (The session the app took photos with until 21 December
 *             2026 was too heavy for that: with its large outputs the Galaxy A56 drew the avatar 13 times a second.)
 *
 * The lens values (focal length and optical centre in pixels) come from the camera's own calibration when the phone reports
 * one, otherwise from its focal length and sensor size. Callbacks arrive on the main thread.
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

    /** The size of the filmed picture, as the sensor holds it: 1920 x 1080 as in the videos the method was made on. */
    val filmSize: Size? = run {
        val sizes = traits?.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)?.getOutputSizes(SurfaceHolder::class.java) ?: emptyArray()
        sizes.filter { it.width * 9 == it.height * 16 && it.width <= 1920 }.maxByOrNull { it.width }
    }

    /** The pictures the face is followed in while filming: the filmed picture's shape, no larger than 1280 across. */
    private val followSize: Size? = run {
        val sizes = traits?.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)?.getOutputSizes(ImageFormat.YUV_420_888) ?: emptyArray()
        sizes.filter { it.width * 9 == it.height * 16 && it.width in 640..1280 }.maxByOrNull { it.width }
    }

    /** For a camera without the small pictures of openLive: a 4:3 preview, which is then copied from the screen (LiveFace). */
    val previewSize: Size = run {
        val sizes = traits?.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)?.getOutputSizes(SurfaceHolder::class.java) ?: emptyArray()
        (sizes.filter { it.width * 3 == it.height * 4 }.ifEmpty { sizes.toList() }).filter { it.width <= 1920 && it.height <= 1440 }.maxByOrNull { it.width.toLong() * it.height }
            ?: sizes.firstOrNull() ?: Size(0, 0)
    }

    val available get() = id != null && previewSize.width > 0
    val canFilm get() = id != null && filmSize != null && followSize != null

    /** The filmed picture's focal length, pixels. */
    val filmFocal: Double? get() = filmSize?.let { sensorIntrinsics(it.width, it.height) }?.takeIf { !it.second.startsWith("none") }?.first?.get(0)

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

    /** Only the preview (previewSize). */
    fun openPreview(preview: Surface, onReady: (String?) -> Unit) = begin(preview, null, follow = false, 30, onReady)

    private var preview: Surface? = null
    private var film: Surface? = null

    /**
     * Starts the filming session: the preview on `preview` and, while film(true), every picture into `film` (surfaces of
     * filmSize); the pictures for following the face to onPicture on `on`'s thread, which closes them. onDim: whether there is
     * too little light, whenever that changes. onReady gets null, or what went wrong.
     */
    fun openFilm(preview: Surface, film: Surface, on: Handler, onPicture: (Image) -> Unit, onDim: (Boolean) -> Unit, onReady: (String?) -> Unit) {
        val size = followSize ?: return onReady("Ön kamera bulunamadı")
        this.preview = preview
        this.film = film
        this.onDim = onDim
        begin(preview, {
            ImageReader.newInstance(size.width, size.height, ImageFormat.YUV_420_888, 3).apply {
                setOnImageAvailableListener({ source -> runCatching { source.acquireLatestImage() }.getOrNull()?.let(onPicture) }, on)
            }
        }, follow = true, 30, onReady)
    }

    private var onDim: ((Boolean) -> Unit)? = null
    private var dim = false
    private val watch = object : CameraCaptureSession.CaptureCallback() {
        override fun onCaptureCompleted(s: CameraCaptureSession, r: CaptureRequest, result: TotalCaptureResult) {
            val most = traits?.get(CameraCharacteristics.SENSOR_INFO_SENSITIVITY_RANGE)?.upper ?: return
            val poor = (result.get(CaptureResult.SENSOR_SENSITIVITY) ?: return) > most * 0.5
            if (poor != dim) { dim = poor; main.post { onDim?.invoke(poor) } }
        }
    }

    /**
     * Sends the pictures into the film surface as well, or no longer. While it does, the light and the colours stay as they
     * were at the start: the pictures are laid over one another later.
     */
    fun film(on: Boolean, then: () -> Unit = {}) {
        handler.post {
            try {
                val request = device!!.createCaptureRequest(CameraDevice.TEMPLATE_RECORD)
                request.addTarget(preview!!)
                request.addTarget(reader!!.surface)
                if (on) request.addTarget(film!!)
                steadyRate(request, 30)
                focusContinuously(request)
                request.set(CaptureRequest.CONTROL_AE_LOCK, on)
                request.set(CaptureRequest.CONTROL_AWB_LOCK, on)
                session!!.setRepeatingRequest(request.build(), if (on) null else watch, handler)
            } catch (e: Exception) {
                android.util.Log.i("AvatarProto", "FILM error: the camera's session could not be changed: ${e.message}")
            }
            then()
        }
    }

    /**
     * Starts the light session: the preview on `preview` (a surface of liveSize), and every picture the sensor makes
     * (liveSize, YUV, as the sensor holds it: not turned, not mirrored) to onPicture on `on`'s thread; the newest only,
     * when they come faster than they are taken. onPicture closes the image.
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

    /** second: the pictures for following a face. With a film surface (openFilm) the session has that as well. */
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
                        val outputs = listOfNotNull(preview?.let { OutputConfiguration(it) }, film?.let { OutputConfiguration(it) }, photos?.let { OutputConfiguration(it.surface) })
                        camera.createCaptureSession(SessionConfiguration(SessionConfiguration.SESSION_REGULAR, outputs, Executor { handler.post(it) },
                            object : CameraCaptureSession.StateCallback() {
                                override fun onConfigured(configured: CameraCaptureSession) {
                                    session = configured
                                    try {
                                        val request = camera.createCaptureRequest(CameraDevice.TEMPLATE_PREVIEW)
                                        preview?.let { request.addTarget(it) }
                                        if (follow) {
                                            photos?.let { request.addTarget(it.surface) }
                                            steadyRate(request, rate)
                                        }
                                        focusContinuously(request)
                                        configured.setRepeatingRequest(request.build(), if (film != null) watch else null, handler)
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

    /** So many pictures a second in dim light too, if the camera can: a slower shutter blurs a moving face. */
    private fun steadyRate(request: CaptureRequest.Builder, rate: Int) {
        traits?.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES)?.filter { it.upper == rate }?.maxByOrNull { it.lower }
            ?.let { request.set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE, Range(it.lower, it.upper)) }
    }

    private fun focusContinuously(request: CaptureRequest.Builder) {
        val modes = traits?.get(CameraCharacteristics.CONTROL_AF_AVAILABLE_MODES) ?: return
        if (CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_PICTURE in modes) request.set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_PICTURE)
    }

    fun close() {
        handler.post {
            try { session?.close() } catch (_: Exception) {}
            try { device?.close() } catch (_: Exception) {}
            try { reader?.close() } catch (_: Exception) {}
            session = null
            device = null
            reader = null
            film = null
            thread.quitSafely()
        }
    }

    /**
     * fx, fy, cx, cy for a picture of w x h pixels in the sensor's own orientation, and where they came from.
     * The picture is the sensor's active area, cropped around its centre to the picture's shape and scaled.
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
