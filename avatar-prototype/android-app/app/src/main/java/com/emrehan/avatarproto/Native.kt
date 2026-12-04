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

    // The face: the shared layered controller (a speech clip, the person's own face followed live, blinks on top).
    // Use a face from one thread.
    @JvmStatic external fun createFace(shapeNames: Array<String>): Long
    @JvmStatic external fun setFaceSpeech(handle: Long, frames: FloatArray, fps: Double)
    @JvmStatic external fun faceWeights(handle: Long, now: Double, heard: Double, weights: FloatArray)
    @JvmStatic external fun setFaceLive(handle: Long, names: Array<String>, values: FloatArray, mirror: Boolean)
    @JvmStatic external fun faceLiveActivity(handle: Long): Float
    @JvmStatic external fun destroyFace(handle: Long)

    // On-screen drawing: every call must come from the thread that called createRenderer.
    @JvmStatic external fun createRenderer(surface: android.view.Surface, width: Int, height: Int): Long
    @JvmStatic external fun loadAvatar(handle: Long, avatarDir: String, resources: String, scene: String, width: Int, height: Int, extra: String): String?
    @JvmStatic external fun resizeRenderer(handle: Long, width: Int, height: Int)
    @JvmStatic external fun drawFrame(handle: Long, weights: FloatArray, yaw: Float, force: Boolean): Boolean
    @JvmStatic external fun destroyRenderer(handle: Long)
}
