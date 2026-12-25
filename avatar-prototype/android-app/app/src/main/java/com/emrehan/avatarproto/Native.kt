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
    /** The avatar's upper lip and teeth, as its renderer measured them: the lip comes down over the teeth while it speaks (avc_controller_set_speech_teeth). */
    @JvmStatic external fun setFaceTeeth(handle: Long, renderer: Long)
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

    // The video an avatar is made from (core/include/avatar_core_film.h; see native.cpp for what the arrays hold).
    @JvmStatic external fun pictureFromYuv(y: java.nio.ByteBuffer, yRow: Int, u: java.nio.ByteBuffer, uRow: Int, uStep: Int, v: java.nio.ByteBuffer, vRow: Int, vStep: Int,
                                           left: Int, top: Int, width: Int, height: Int, turn: Int, mirror: Boolean, bt709: Boolean, full: Boolean, bitmap: android.graphics.Bitmap): Boolean
    @JvmStatic external fun readFace(points: FloatArray, pose: FloatArray?, width: Int, height: Int, out: FloatArray): Boolean
    @JvmStatic external fun filmingCreate(): Long
    @JvmStatic external fun filmingFree(handle: Long)
    @JvmStatic external fun filmingReset(handle: Long)
    @JvmStatic external fun filmingStart(handle: Long, now: Double)
    @JvmStatic external fun filmingReading(handle: Long, now: Double, reading: FloatArray?)
    @JvmStatic external fun filmingSkip(handle: Long, now: Double)
    @JvmStatic external fun filmingState(handle: Long, out: FloatArray)
    @JvmStatic external fun filmingPart(handle: Long, part: Int, out: DoubleArray): Boolean
    @JvmStatic external fun filmTitle(part: Int): String
    @JvmStatic external fun filmWords(advice: Int): String
    @JvmStatic external fun chooseView(frames: FloatArray, turn: Float, near: Double, most: Int): IntArray
    @JvmStatic external fun filmSteady(frames: FloatArray, index: Int): Boolean
    @JvmStatic external fun chooseSpread(frames: FloatArray, most: Int): IntArray
    @JvmStatic external fun chooseRound(frames: FloatArray, most: Int): IntArray
    /** The frames without a face, for the hair: of the head bent down, which show its top, and of the head turned away; taken: chooseRound's. */
    @JvmStatic external fun chooseTop(frames: FloatArray, taken: IntArray, most: Int): IntArray
    /** Frames between those of the head turned away, by which the camera is followed round it; taken: chooseRound's and chooseTop's. */
    @JvmStatic external fun chooseLinks(frames: FloatArray, taken: IntArray, most: Int): IntArray
    /** Frames that see the face from straight on with the eyes open. */
    @JvmStatic external fun chooseAhead(frames: FloatArray, most: Int): IntArray
    /** The frames in which the teeth are bared. */
    @JvmStatic external fun chooseTeeth(frames: FloatArray, most: Int): IntArray
    @JvmStatic external fun sharpness(picture: android.graphics.Bitmap): Float

    // An avatar from the frames of a whole video (core/include/avatar_core_make.h; HeadMaker). masks: floats, direct buffers.
    @JvmStatic external fun makerCreate(focal: Double): Long
    @JvmStatic external fun makerAdd(handle: Long, picture: android.graphics.Bitmap, landmarks: FloatArray?, hair: java.nio.ByteBuffer, body: java.nio.ByteBuffer, face: java.nio.ByteBuffer, clothes: java.nio.ByteBuffer, others: java.nio.ByteBuffer,
                                     maskWidth: Int, maskHeight: Int, sharpness: Float, seconds: Double, eyes: FloatArray?): Boolean
    /** A frame between two without a face (chooseLinks): only its points of detail are kept. */
    @JvmStatic external fun makerAddLink(handle: Long, picture: android.graphics.Bitmap, hair: java.nio.ByteBuffer, body: java.nio.ByteBuffer, face: java.nio.ByteBuffer, clothes: java.nio.ByteBuffer, others: java.nio.ByteBuffer,
                                         maskWidth: Int, maskHeight: Int, seconds: Double): Boolean
    /** A further frame from straight on, for the lids. eyes: FaceReader.Look's. */
    @JvmStatic external fun makerAddLook(handle: Long, landmarks: FloatArray, eyes: FloatArray?)
    /** A frame in which the teeth may show; true when they do. jawOpen: MediaPipe's. */
    @JvmStatic external fun makerAddTeeth(handle: Long, picture: android.graphics.Bitmap, landmarks: FloatArray, jawOpen: Float): Boolean
    /** What went wrong, or null. report: see native.cpp. */
    @JvmStatic external fun makerMake(handle: Long, templatePath: String, staticDir: String, outDir: String, progress: HeadMaker.Progress, report: DoubleArray): String?
    @JvmStatic external fun makerFree(handle: Long)
    @JvmStatic external fun headMask(hair: java.nio.ByteBuffer, body: java.nio.ByteBuffer, face: java.nio.ByteBuffer, maskWidth: Int, maskHeight: Int, width: Int, height: Int, out: ByteArray, offset: Int)
    @JvmStatic external fun findFocal(templatePath: String, pixels: ByteArray, masks: ByteArray, landmarks: FloatArray,
                                      count: Int, width: Int, height: Int, threads: Int, out: DoubleArray): String?

    @JvmStatic external fun faceLiveActivity(handle: Long): Float
    /** The feeling on the face and its idle life; mood: 0 neutral, happy, sad, angry, 4 surprised, or negative for none. See native.cpp. */
    @JvmStatic external fun setFaceMood(handle: Long, mood: Int, intensity: Float, pace: Float, noise: Float)
    /** The head at the moment of the last faceWeights, six values: its motion with the speech (style 0..3, negative: none), then the waiting's. */
    @JvmStatic external fun faceHead(handle: Long, style: Int, amount: Float, out: FloatArray)
    /** Seconds into the waiting's round (negative without a mood); round[0] receives the round. */
    @JvmStatic external fun faceIdleTime(handle: Long, round: IntArray): Double
    /** What a feeling's round of the waiting does: start, length and kind of each moment, one after the other. */
    @JvmStatic external fun faceIdleBeats(handle: Long, mood: Int, round: Int): FloatArray
    @JvmStatic external fun destroyFace(handle: Long)

    // On-screen drawing: every call must come from the thread that called createRenderer.
    @JvmStatic external fun createRenderer(surface: android.view.Surface, width: Int, height: Int): Long
    @JvmStatic external fun loadAvatar(handle: Long, avatarDir: String, resources: String, scene: String, width: Int, height: Int, extra: String): String?
    @JvmStatic external fun resizeRenderer(handle: Long, width: Int, height: Int)
    @JvmStatic external fun drawFrame(handle: Long, weights: FloatArray, yaw: Float, force: Boolean): Boolean
    /** The head turned on the neck, degrees: to the picture's right, down, towards its right shoulder. */
    @JvmStatic external fun setHeadPose(handle: Long, yaw: Float, pitch: Float, roll: Float)
    /** The camera led round him by hand: degrees down on top of the scene's own, 0..1 from his middle to his face, and off the walls smoothly. */
    @JvmStatic external fun setOrbit(handle: Long, pitch: Float, towardsFace: Float, orbits: Boolean)
    /** The camera's distance, without loading anything again: from the face in metres, and times the views of the body's own (studio/Scenes.kt). */
    @JvmStatic external fun setDistance(handle: Long, metres: Float, shotTimes: Float)
    /** Which share of the picture's width was drawn last (the job's `adapt`; 1: all of it). */
    @JvmStatic external fun resolution(handle: Long): Float
    /** The body's controls, or the gestures he can make, in the renderer's order; empty where `folder` has no body. */
    @JvmStatic external fun bodyNames(folder: String, gestures: Boolean): Array<String>
    @JvmStatic external fun hasBody(handle: Long): Boolean
    /** The body living, talking with its hands, making gestures, `seconds` on; weights: set by hand, a value a control. See native.cpp. */
    @JvmStatic external fun moveBody(handle: Long, alive: Boolean, talk: Float, gesture: Int, gestures: Int, weights: FloatArray, seconds: Float, head: FloatArray)
    /** The scene's light as nine numbers (studio/SceneLight.kt), as the scene or the last setLighting has it. */
    @JvmStatic external fun lighting(handle: Long, out: FloatArray)
    @JvmStatic external fun setLighting(handle: Long, light: FloatArray)
    /** 0: the avatar; 1: its mesh over it; 2: the mesh; 3: its vertices. */
    @JvmStatic external fun setMeshView(handle: Long, view: Int): Boolean
    /** What the mesh is made of, a line a part: name, vertices, points, triangles, moved, red, green, blue. */
    @JvmStatic external fun meshParts(handle: Long): String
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
