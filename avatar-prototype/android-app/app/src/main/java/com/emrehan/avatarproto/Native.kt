package com.emrehan.avatarproto

/** The shared C++ code (fitting core, texture baking, speech, renderer), loaded once. */
object Native {
    init {
        System.loadLibrary("avatarproto")
    }

    @JvmStatic external fun runFixture(templatePath: String, fixturePath: String, useDepth: Boolean, repeat: Int): String
    @JvmStatic external fun avatarFromFixture(templatePath: String, fixturePath: String, staticDir: String, outDir: String): String
    @JvmStatic external fun avatarFromCapture(templatePath: String, packPath: String, staticDir: String, outDir: String, resultPack: String): String
    @JvmStatic external fun renderTestSheet(avatarDir: String, resources: String, scene: String, side: Int): ByteArray?
    @JvmStatic external fun drawingSpeed(avatarDir: String, resources: String, scene: String, width: Int, height: Int, frames: Int, extra: String): String

    // Speech: a WAV to blendshape weights (frames x shapes, avatar order, 30 fps); null on failure. See native.cpp.
    @JvmStatic external fun speechFromWav(modelPath: String, wavPath: String, closuresPath: String, namesPath: String, rigPath: String, configPath: String, dumpPath: String, info: DoubleArray): FloatArray?
    @JvmStatic external fun wavSamples(wavPath: String, rate: IntArray): FloatArray?

    // Speech that arrives piece by piece (see SpeechStream.kt). info: frames per second, lookahead seconds, values per frame.
    @JvmStatic external fun createSpeechStream(modelPath: String, configPath: String, rigPath: String, closuresPath: String, sampleRate: Double,
                                               shapeNames: Array<String>, info: DoubleArray): Long
    @JvmStatic external fun pushSpeechStream(handle: Long, samples: FloatArray): FloatArray
    @JvmStatic external fun finishSpeechStream(handle: Long): FloatArray
    @JvmStatic external fun destroySpeechStream(handle: Long)

    // The face: the shared layered controller (a speech clip, the person's own face followed live, blinks on top).
    // Use a face from one thread.
    @JvmStatic external fun createFace(shapeNames: Array<String>): Long
    @JvmStatic external fun setFaceSpeech(handle: Long, frames: FloatArray, fps: Double)
    @JvmStatic external fun appendFaceSpeech(handle: Long, frames: FloatArray, fps: Double)
    @JvmStatic external fun faceWeights(handle: Long, now: Double, heard: Double, weights: FloatArray)
    @JvmStatic external fun setFaceLive(handle: Long, names: Array<String>, values: FloatArray, mirror: Boolean)
    /** which 0: the resting face's values; 1: gains; 2: mouthClose per unit, `most` the most of it. See native.cpp. */
    @JvmStatic external fun setFaceLiveTable(handle: Long, which: Int, names: Array<String>, values: FloatArray, most: Float, mirror: Boolean)
    @JvmStatic external fun setFaceLiveBrows(handle: Long, rise: FloatArray?, mirror: Boolean)
    @JvmStatic external fun browHeights(points: FloatArray, heights: FloatArray): Boolean
    @JvmStatic external fun restingValue(values: FloatArray, count: Int): Float
    /** The mouth's width and the lips' opening, of the distance between the outer eye corners, into `measure`. False: not a face. */
    @JvmStatic external fun mouthMeasure(points: FloatArray, measure: FloatArray): Boolean
    /** What the mouth's width says of mouthPucker and mouthFunnel, into `rounding` (the core's avc_lip_rounding). */
    @JvmStatic external fun lipRounding(width: Float, opening: Float, restWidth: Float, mouthLeft: Float, mouthRight: Float, trackerPucker: Float, rounding: FloatArray)
    /** How good a photo is for making the avatar from: sharpness, eyes open, mouth open, score, face width into `out` (PhotoMeter). */
    @JvmStatic external fun measurePhoto(pixels: ByteArray, width: Int, height: Int, channels: Int, landmarks: FloatArray, out: FloatArray): Boolean
    @JvmStatic external fun faceLiveActivity(handle: Long): Float
    @JvmStatic external fun destroyFace(handle: Long)

    // On-screen drawing: every call must come from the thread that called createRenderer.
    @JvmStatic external fun createRenderer(surface: android.view.Surface, width: Int, height: Int): Long
    @JvmStatic external fun loadAvatar(handle: Long, avatarDir: String, resources: String, scene: String, width: Int, height: Int, extra: String): String?
    @JvmStatic external fun resizeRenderer(handle: Long, width: Int, height: Int)
    @JvmStatic external fun drawFrame(handle: Long, weights: FloatArray, yaw: Float, force: Boolean): Boolean
    /** At most this many frames on their way to the screen at once (0: no limit); more would show every frame late. */
    @JvmStatic external fun setFramesAhead(handle: Long, frames: Int)
    /** How late the latest known frame is, in ms from its drawFrame: taken up, sent, finished by the GPU, shown; negative: unknown. */
    @JvmStatic external fun lateness(handle: Long, out: FloatArray)
    /** Where each blendshape acts in the picture as drawn now: per shape x, y (fractions of the picture) and 1 when it faces the camera. */
    @JvmStatic external fun anchors(handle: Long, out: FloatArray): Int
    // Off screen, for a video (VideoExport.kt): loadAvatar and destroyRenderer as above; the frame comes back as the
    // planes of a YUV 4:2:0 picture and, when rgba is not null, as it was drawn.
    @JvmStatic external fun createOffscreenRenderer(width: Int, height: Int): Long
    @JvmStatic external fun drawFrameYuv(handle: Long, weights: FloatArray, yaw: Float, width: Int, height: Int,
                                         y: java.nio.ByteBuffer, yRow: Int, u: java.nio.ByteBuffer, uRow: Int, uStep: Int,
                                         v: java.nio.ByteBuffer, vRow: Int, vStep: Int, rgba: ByteArray?): Boolean
    @JvmStatic external fun destroyRenderer(handle: Long)
}
