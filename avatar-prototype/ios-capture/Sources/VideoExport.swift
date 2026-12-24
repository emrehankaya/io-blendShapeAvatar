import AVFoundation
import Accelerate
import CoreVideo
import Foundation

/// Writes the avatar speaking a clip to a video file, on the phone: every frame is drawn off screen
/// by the same renderer that draws the screen, with the face the shared controller gives for that
/// frame's moment of the audio, and encoded together with the clip's sound (H.264 + AAC in an .mp4).
///
/// Nothing here follows a clock: frame i is drawn for audio time i / fps however long drawing
/// takes, so the lips are on the sound in the file even on a slow phone.
///
/// `run` does all its work on the calling thread (the renderer must be used from one thread) and
/// blocks until the file is finished; call it from a thread of its own.
enum VideoExport {
    enum Shape: String, CaseIterable, Identifiable {
        case portrait, square, landscape

        var id: String { rawValue }
        var size: (width: Int, height: Int) {
            switch self {
            case .portrait: return (1080, 1920)
            case .square: return (1080, 1080)
            case .landscape: return (1920, 1080)
            }
        }
        var label: String {
            switch self {
            case .portrait: return "Dikey"
            case .square: return "Kare"
            case .landscape: return "Yatay"
            }
        }
        var ratio: String {
            switch self {
            case .portrait: return "9:16"
            case .square: return "1:1"
            case .landscape: return "16:9"
            }
        }
        /// For file names.
        var slug: String {
            switch self {
            case .portrait: return "dikey"
            case .square: return "kare"
            case .landscape: return "yatay"
            }
        }
    }

    struct Outcome {
        let url: URL
        let width: Int
        let height: Int
        let frames: Int
        let fps: Double
        let seconds: Double             // length of the video
        let took: Double                // wall time of the whole export
        let secondsDrawing: Double      // of which: drawing the frames and reading them back
        let secondsEncoding: Double     // of which: handing frames and sound to the encoder, and finishing the file
        let bytes: Int
    }

    struct Failure: LocalizedError {
        let errorDescription: String?
        init(_ text: String) { errorDescription = text }
    }

    struct Cancelled: Error {}

    /// How the avatar is shown in the video: the camera's distance, the head's motion with the speech and the light, as the
    /// cards set them. The defaults are the scene's own view and light, and a still head.
    struct Look {
        var framing = 1.0
        var head: (style: HeadStyle, amount: Float)?
        var lighting: [Float]?
        /// The body under the head, how its joints are set, and whether it stands alive and talks with its hands. (He stands: where he
        /// was led on the screen is not in the video.)
        var body = BodyView.off
        var pose: [String: Float] = [:]
        var motion = BodyMotionInputs()
        /// Where the camera was led by hand; from there it no longer sways.
        var camera = OrbitCamera.View()
    }

    /// Where finished videos are kept (visible in the Files app under the app's name).
    static var folder: URL {
        FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("Videolar")
    }

    /// Where the drawn frames asked for with `dumpFrames` go (Documents/Videolar holds only videos).
    static var checkFolder: URL { FileManager.default.temporaryDirectory.appendingPathComponent("video_check") }

    /// The file a video of this avatar, clip, scene and shape is written to; making it again replaces it.
    static func fileURL(avatarFolder: URL, clipName: String, scene: String, shape: Shape) -> URL {
        let avatar = avatarFolder.deletingLastPathComponent().lastPathComponent.replacingOccurrences(of: "capture_", with: "")
        let clip = clipName.map { $0.isLetter || $0.isNumber || $0 == "-" ? $0 : "_" }
        return folder.appendingPathComponent("\(String(clip))_\(scene)_\(shape.slug)_\(avatar).mp4")
    }

    /// The camera's slow sway, the same as on screen (AvatarMetalView).
    static func sway(at t: Double) -> Float { Float(12 * sin(t * 0.4)) }

    /// - Parameters:
    ///   - take: the clip's blendshape weights (SpeechDriver.prepare).
    ///   - wav: the clip's sound; any file AVFoundation reads.
    ///   - progress: called on this thread after every frame with (frames written, frames in all); return false to give up.
    ///   - dumpFrames: frame numbers whose drawn picture is also saved as PNG in `checkFolder` (frame_<n>.png), for checking the file against what was drawn.
    static func run(avatarFolder: URL, scene: String, take: SpeechDriver.Take, wav: URL, shape: Shape, look: Look = Look(), to url: URL,
                    dumpFrames: Set<Int> = [], progress: (Int, Int) -> Bool = { _, _ in true }) throws -> Outcome {
        let started = CFAbsoluteTimeGetCurrent()
        let (width, height) = shape.size
        let fps = take.fps
        guard fps > 0, !take.frames.isEmpty else { throw Failure("Ses için yüz hareketi üretilemedi.") }

        // The sound: read as plain samples, written as AAC.
        let asset = AVURLAsset(url: wav)
        let loaded = try blocking { () -> (AVAssetTrack, CMTime, Int) in
            guard let track = try await asset.loadTracks(withMediaType: .audio).first else { throw Failure("Dosyada ses yok.") }
            let duration = try await asset.load(.duration)
            let formats = try await track.load(.formatDescriptions)
            let channels = formats.first.flatMap { CMAudioFormatDescriptionGetStreamBasicDescription($0)?.pointee.mChannelsPerFrame } ?? 1
            return (track, duration, channels >= 2 ? 2 : 1)
        }
        let (track, duration, channels) = loaded
        let frameCount = max(take.frames.count, Int((duration.seconds * fps).rounded(.up)))
        let sampleRate = 44_100.0
        let reader = try AVAssetReader(asset: asset)
        let samples: [String: Any] = [AVFormatIDKey: kAudioFormatLinearPCM, AVSampleRateKey: sampleRate, AVNumberOfChannelsKey: channels,
                                      AVLinearPCMBitDepthKey: 16, AVLinearPCMIsFloatKey: false, AVLinearPCMIsBigEndianKey: false,
                                      AVLinearPCMIsNonInterleaved: false]
        let audioOut = AVAssetReaderTrackOutput(track: track, outputSettings: samples)
        guard reader.canAdd(audioOut) else { throw Failure("Ses okunamadı.") }
        reader.add(audioOut)

        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        try? FileManager.default.removeItem(at: url)
        let writer = try AVAssetWriter(outputURL: url, fileType: .mp4)
        writer.shouldOptimizeForNetworkUse = true
        // The renderer's picture is sRGB; BT.709 is how video carries that.
        let colour: [String: Any] = [AVVideoColorPrimariesKey: AVVideoColorPrimaries_ITU_R_709_2,
                                     AVVideoTransferFunctionKey: AVVideoTransferFunction_ITU_R_709_2,
                                     AVVideoYCbCrMatrixKey: AVVideoYCbCrMatrix_ITU_R_709_2]
        let bitRate = Int(Double(width * height) * fps * 0.13)
        let compression: [String: Any] = [AVVideoAverageBitRateKey: bitRate,
                                          AVVideoExpectedSourceFrameRateKey: Int(fps.rounded()),
                                          AVVideoMaxKeyFrameIntervalKey: Int((fps * 2).rounded()),
                                          AVVideoProfileLevelKey: AVVideoProfileLevelH264HighAutoLevel]
        let videoSettings: [String: Any] = [AVVideoCodecKey: AVVideoCodecType.h264, AVVideoWidthKey: width, AVVideoHeightKey: height,
                                            AVVideoColorPropertiesKey: colour, AVVideoCompressionPropertiesKey: compression]
        let video = AVAssetWriterInput(mediaType: .video, outputSettings: videoSettings)
        video.expectsMediaDataInRealTime = false
        let frameMemory: [String: Any] = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA,
                                          kCVPixelBufferWidthKey as String: width, kCVPixelBufferHeightKey as String: height]
        let adaptor = AVAssetWriterInputPixelBufferAdaptor(assetWriterInput: video, sourcePixelBufferAttributes: frameMemory)
        let sound: [String: Any] = [AVFormatIDKey: kAudioFormatMPEG4AAC, AVSampleRateKey: sampleRate, AVNumberOfChannelsKey: channels,
                                    AVEncoderBitRateKey: channels == 1 ? 96_000 : 128_000]
        let audio = AVAssetWriterInput(mediaType: .audio, outputSettings: sound)
        audio.expectsMediaDataInRealTime = false
        guard writer.canAdd(video), writer.canAdd(audio) else { throw Failure("Video yazıcı bu ayarları kabul etmedi.") }
        writer.add(video)
        writer.add(audio)

        // The avatar, off screen, and the face controller the screen uses too.
        let renderer = AvatarFilament(offscreenWithWidth: Int32(width), height: Int32(height))
        do {
            if let problem = renderer.loadJob(try AvatarScene.jobText(avatarFolder: avatarFolder, scene: scene, width: width, height: height, framing: look.framing * look.camera.zoom, body: look.body)) {
                throw Failure("Çizim hazırlanamadı: \(problem)")
            }
        }
        let controller = FaceController(shapeNames: AvatarScene.blendshapeNames)
        controller.fitSpeech(to: renderer)
        controller.setSpeech(take)
        if let light = look.lighting, light.count == 9 { renderer.setLighting(light) }

        guard writer.startWriting() else { throw Failure("Video yazılamadı: \(writer.error?.localizedDescription ?? "bilinmeyen hata")") }
        guard reader.startReading() else {
            writer.cancelWriting()
            throw Failure("Ses okunamadı: \(reader.error?.localizedDescription ?? "bilinmeyen hata")")
        }
        writer.startSession(atSourceTime: .zero)
        func giveUp(_ error: Error) -> Error {
            reader.cancelReading()
            writer.cancelWriting()
            try? FileManager.default.removeItem(at: url)
            return error
        }

        // Sound and picture are handed over side by side: the writer holds one back while it waits for the other.
        var audioDone = false
        var pending: CMSampleBuffer?
        func feedAudio(upTo limit: Double) {
            while !audioDone, audio.isReadyForMoreMediaData {
                if pending == nil { pending = audioOut.copyNextSampleBuffer() }
                guard let buffer = pending else {
                    audioDone = true
                    audio.markAsFinished()
                    return
                }
                if CMSampleBufferGetPresentationTimeStamp(buffer).seconds > limit { return }
                audio.append(buffer)
                pending = nil
            }
        }

        let joints = renderer.hasBody() ? BodyGuide.names.map { look.pose[$0] ?? 0 } : []
        var bodyHead: [Float] = [0, 0, 0]
        var secondsDrawing = 0.0
        for i in 0..<frameCount {
            let t = Double(i) / fps
            let picture: Data? = autoreleasepool {
                let clock = CFAbsoluteTimeGetCurrent()
                // Frame i of the take covers audio time [i / fps, (i + 1) / fps): ask for the middle of it.
                let weights = controller.weights(now: t, heard: (Double(i) + 0.5) / fps)
                renderer.setWeights(weights, count: Int32(weights.count))
                renderer.setYaw(sway(at: t) * Float(1 - look.camera.led) + Float(look.camera.yaw))
                renderer.setOrbitPitch(Float(look.camera.pitch), towardsFace: Float(OrbitCamera.towardsFace(look.camera.zoom, body: look.body)), orbits: look.camera.led > 0)
                if !joints.isEmpty {
                    let m = look.motion
                    renderer.moveBodyWalking(false, speed: Float(m.speed), step: Float(m.step), jumps: 0, jumpHeight: Float(m.jumpHeight), home: 0, steerRight: 0, ahead: 0,
                                             alive: m.alive, talk: m.handsTalk ? 0.8 : 0, gesture: -1, gestures: 0, weights: joints, count: Int32(joints.count),
                                             seconds: i == 0 ? 0 : Float(1 / fps), head: &bodyHead)
                }
                let pose = look.head.map { controller.headPose(style: Int32($0.style.rawValue), amount: $0.amount) } ?? [0, 0, 0]
                if look.head != nil || !joints.isEmpty { renderer.setHeadYaw(pose[0] + bodyHead[0], pitch: pose[1] + bodyHead[1], roll: pose[2] + bodyHead[2]) }
                let data = renderer.drawAndReadRGBA()
                secondsDrawing += CFAbsoluteTimeGetCurrent() - clock
                return data
            }
            guard let picture, picture.count == width * height * 4 else { throw giveUp(Failure("Kare okunamadı (\(i)).")) }
            if dumpFrames.contains(i) {
                try? FileManager.default.createDirectory(at: checkFolder, withIntermediateDirectories: true)
                AvatarScene.savePNG(rgba: [UInt8](picture), width: width, height: height, to: checkFolder.appendingPathComponent("frame_\(i).png"))
            }
            guard let pool = adaptor.pixelBufferPool else { throw giveUp(Failure("Video yazıcı kare belleği vermedi.")) }
            var made: CVPixelBuffer?
            CVPixelBufferPoolCreatePixelBuffer(nil, pool, &made)
            guard let pixels = made else { throw giveUp(Failure("Kare belleği ayrılamadı.")) }
            fill(pixels, rgba: picture, width: width, height: height)

            var waited = 0
            while !video.isReadyForMoreMediaData {
                if writer.status != .writing { throw giveUp(Failure("Video yazılamadı: \(writer.error?.localizedDescription ?? "bilinmeyen hata")")) }
                feedAudio(upTo: .infinity)          // the writer may be waiting for sound before it takes more picture
                usleep(1000)
                waited += 1
                if waited > 20_000 { throw giveUp(Failure("Video yazıcı yanıt vermiyor.")) }
            }
            let stamp = CMTime(value: Int64(i) * 1000, timescale: Int32((fps * 1000).rounded()))
            guard adaptor.append(pixels, withPresentationTime: stamp) else {
                throw giveUp(Failure("Kare yazılamadı: \(writer.error?.localizedDescription ?? "bilinmeyen hata")"))
            }
            feedAudio(upTo: t + 0.5)
            if !progress(i + 1, frameCount) { throw giveUp(Cancelled()) }
        }
        video.markAsFinished()
        var waited = 0
        while !audioDone {
            feedAudio(upTo: .infinity)
            if audioDone { break }
            if writer.status != .writing { throw giveUp(Failure("Ses yazılamadı: \(writer.error?.localizedDescription ?? "bilinmeyen hata")")) }
            usleep(1000)
            waited += 1
            if waited > 20_000 { throw giveUp(Failure("Video yazıcı yanıt vermiyor.")) }
        }
        let length = Double(frameCount) / fps
        writer.endSession(atSourceTime: CMTime(value: Int64(frameCount) * 1000, timescale: Int32((fps * 1000).rounded())))
        let finished = DispatchSemaphore(value: 0)
        writer.finishWriting { finished.signal() }
        finished.wait()
        guard writer.status == .completed else { throw giveUp(Failure("Video tamamlanamadı: \(writer.error?.localizedDescription ?? "bilinmeyen hata")")) }

        let took = CFAbsoluteTimeGetCurrent() - started
        let bytes = ((try? FileManager.default.attributesOfItem(atPath: url.path))?[.size] as? NSNumber)?.intValue ?? 0
        return Outcome(url: url, width: width, height: height, frames: frameCount, fps: fps, seconds: length, took: took,
                       secondsDrawing: secondsDrawing, secondsEncoding: took - secondsDrawing, bytes: bytes)
    }

    /// The renderer's picture (RGBA, top row first) into a video frame (BGRA).
    private static func fill(_ buffer: CVPixelBuffer, rgba: Data, width: Int, height: Int) {
        CVPixelBufferLockBaseAddress(buffer, [])
        defer { CVPixelBufferUnlockBaseAddress(buffer, []) }
        guard let base = CVPixelBufferGetBaseAddress(buffer) else { return }
        rgba.withUnsafeBytes { raw in
            var source = vImage_Buffer(data: UnsafeMutableRawPointer(mutating: raw.baseAddress!), height: vImagePixelCount(height),
                                       width: vImagePixelCount(width), rowBytes: width * 4)
            var target = vImage_Buffer(data: base, height: vImagePixelCount(height), width: vImagePixelCount(width),
                                       rowBytes: CVPixelBufferGetBytesPerRow(buffer))
            let order: [UInt8] = [2, 1, 0, 3]
            vImagePermuteChannels_ARGB8888(&source, &target, order, vImage_Flags(kvImageNoFlags))
        }
    }

    private final class Box<T> { var value: Result<T, Error>? }

    /// Waits for a piece of async work from a thread that is not part of Swift's own pool of threads.
    private static func blocking<T>(_ work: @escaping () async throws -> T) throws -> T {
        let box = Box<T>()
        let done = DispatchSemaphore(value: 0)
        Task.detached {
            do { box.value = .success(try await work()) } catch { box.value = .failure(error) }
            done.signal()
        }
        done.wait()
        return try box.value!.get()
    }
}
