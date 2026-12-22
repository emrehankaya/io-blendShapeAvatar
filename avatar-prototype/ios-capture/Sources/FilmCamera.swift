import AVFoundation
import SwiftUI
import UIKit

/// Films the person with the front camera while the shared guide (core/include/avatar_core_film.h) leads them round: every
/// picture goes into the video, and about ten times a second one is looked at for where the face is.
///
/// `-filmtest <file in Documents>` at launch puts a video that was filmed before in the camera's place, played at its own
/// speed: the screen, the guide and the writing of the video can then be tried without the camera.
final class FilmCamera: NSObject, ObservableObject, AVCaptureVideoDataOutputSampleBufferDelegate {
    enum Phase: Equatable {
        case preparing
        case framing                    // the camera runs, nothing is kept
        case filming
        case saving
        case done(URL)                  // the session's folder
        case failed(String)
    }

    @Published private(set) var phase: Phase = .preparing
    @Published private(set) var state = avc_film_state()
    @Published private(set) var turned = [Bool](repeating: false, count: Int(AVC_FILM_TURNS))
    @Published private(set) var dim = false         // too little light for sharp pictures
    @Published private(set) var denied = false      // the person has not let the app use the camera

    static let standIn: URL? = {
        guard let i = CommandLine.arguments.firstIndex(of: "-filmtest"), i + 1 < CommandLine.arguments.count else { return nil }
        return FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent(CommandLine.arguments[i + 1])
    }()

    let session = AVCaptureSession()
    let standInLayer = AVSampleBufferDisplayLayer()

    static let longest = 120.0                      // seconds; then the filming ends by itself
    private static let tail = 0.3                   // filmed on after the last part
    private static let looksPerSecond = 10.0

    private let control = DispatchQueue(label: "film.control")
    private let pictures = DispatchQueue(label: "film.pictures")        // the camera's pictures and the writer
    private let looking = DispatchQueue(label: "film.looking")          // the landmarks and the guide
    private let output = AVCaptureVideoDataOutput()
    private var device: AVCaptureDevice?
    private var configured = false

    // On `pictures`.
    private var wanted = false                      // filming was asked for; it begins with the next picture
    private var ending = false
    private var writer: AVAssetWriter?
    private var input: AVAssetWriterInput?
    private var folder: URL?
    private var firstTime = 0.0, lastTime = 0.0
    private var lastLook = 0.0
    private var focal: Double?
    private var pictureSize = CGSize.zero
    private var closed = false

    // On `looking`.
    private let guide = avc_filming_create()!
    private lazy var reader = FaceReader(following: true)
    private var scaler = CIContext()
    private var small: CVPixelBuffer?
    private var guideBegan = false
    private var doneAt: Double?
    private var poster: Data?
    private var said = (part: Int32(-1), advice: Int32(-1))
    private var busy = false                        // on `pictures`: a picture is being looked at

    override init() {
        super.init()
        NotificationCenter.default.addObserver(self, selector: #selector(interrupted), name: AVCaptureSession.wasInterruptedNotification, object: session)
        NotificationCenter.default.addObserver(self, selector: #selector(resumed), name: AVCaptureSession.interruptionEndedNotification, object: session)
    }

    deinit { avc_filming_free(guide) }

    // MARK: - Starting and stopping

    func open() {
        if let file = Self.standIn {
            pictures.async { self.closed = false }
            return DispatchQueue.global(qos: .userInitiated).async { self.play(file) }
        }
        AVCaptureDevice.requestAccess(for: .video) { granted in
            guard granted else {
                return self.publish {
                    self.denied = true
                    self.phase = .failed("Çekim için kamera izni gerekir")
                }
            }
            self.control.async {
                self.pictures.sync { self.closed = false }
                if !self.configured { self.configure() }
                if self.configured && !self.session.isRunning { self.session.startRunning() }
            }
        }
    }

    /// Lets the camera go. A video that is still being filmed is thrown away.
    func close() {
        control.async { if self.session.isRunning { self.session.stopRunning() } }
        pictures.async {
            self.closed = true
            self.discard()
        }
    }

    /// Filming begins with the next picture.
    func start() {
        guard phase == .framing else { return }
        lockLight(true)
        pictures.async { self.wanted = true }
    }

    /// Ends the filming here: the parts that were filmed are kept.
    func finish() {
        guard phase == .filming else { return }
        pictures.async { self.end() }
    }

    func skipPart() {
        looking.async { avc_filming_skip(self.guide, self.lastLooked) }
    }

    /// Back to the start: the video that was filmed is deleted.
    func again() {
        if case .done(let session) = phase { try? FileManager.default.removeItem(at: session) }
        pictures.async { self.discard() }
        looking.async {
            self.guideBegan = false
            self.doneAt = nil
            self.said = (-1, -1)
            self.resetGuide()
        }
        lockLight(false)
        turned = [Bool](repeating: false, count: Int(AVC_FILM_TURNS))
        phase = .framing
    }

    /// After a failure.
    func retry() {
        again()
        if !configured || Self.standIn != nil { phase = .preparing }
        open()
    }

    private func resetGuide() {
        avc_filming_reset(guide)
        publishState()
    }

    // MARK: - The camera

    private func configure() {
        guard let device = AVCaptureDevice.default(.builtInWideAngleCamera, for: .video, position: .front),
              let source = try? AVCaptureDeviceInput(device: device), session.canAddInput(source), session.canAddOutput(output) else {
            return publish { self.phase = .failed("Bu telefonda ön kamera bulunamadı") }
        }
        self.device = device
        session.beginConfiguration()
        session.sessionPreset = .inputPriority
        session.automaticallyConfiguresCaptureDeviceForWideColor = false
        session.addInput(source)
        // 1920 x 1080, as the videos the method was made on; sixty pictures a second, so that none is exposed for longer
        // than a sixtieth: a slower shutter smears a turning head.
        func rate(_ format: AVCaptureDevice.Format) -> Double { min(format.videoSupportedFrameRateRanges.map(\.maxFrameRate).max() ?? 0, 60) }
        let formats = device.formats.filter {
            let size = CMVideoFormatDescriptionGetDimensions($0.formatDescription)
            return size.width == 1920 && size.height == 1080 && CMFormatDescriptionGetMediaSubType($0.formatDescription) == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange
        }
        if let format = formats.max(by: { rate($0) < rate($1) }), (try? device.lockForConfiguration()) != nil {
            device.activeFormat = format
            let fastest = rate(format)
            device.activeVideoMinFrameDuration = CMTime(value: 1, timescale: CMTimeScale(fastest))
            device.activeVideoMaxFrameDuration = CMTime(value: 1, timescale: CMTimeScale(fastest))
            if format.isVideoHDRSupported { device.automaticallyAdjustsVideoHDREnabled = false; device.isVideoHDREnabled = false }
            device.unlockForConfiguration()
        }
        output.videoSettings = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange]
        output.alwaysDiscardsLateVideoFrames = true
        output.setSampleBufferDelegate(self, queue: pictures)
        session.addOutput(output)
        if let connection = output.connection(with: .video) {
            if connection.isVideoRotationAngleSupported(90) { connection.videoRotationAngle = 90 }      // upright pictures
            if connection.isVideoMirroringSupported {
                connection.automaticallyAdjustsVideoMirroring = false
                connection.isVideoMirrored = false          // the person as others see them, so that left is their left
            }
        }
        session.commitConfiguration()
        // The lens, from the format's field of view (across the sensor's long side).
        let across = Double(device.activeFormat.videoFieldOfView) * .pi / 180
        let long = Double(CMVideoFormatDescriptionGetDimensions(device.activeFormat.formatDescription).width)
        let measured = across > 0.1 ? long / 2 / tan(across / 2) : nil
        print(String(format: "FILM camera %.0f x %d at %.0f a second, focal %.0f", long, CMVideoFormatDescriptionGetDimensions(device.activeFormat.formatDescription).height,
                     rate(device.activeFormat), measured ?? 0))
        pictures.async { self.focal = measured }
        configured = true
        publish { self.phase = .framing }
    }

    /// While the head turns, the light and the colours stay as they were at the start: the pictures are laid over one another.
    private func lockLight(_ lock: Bool) {
        control.async {
            guard let device = self.device, (try? device.lockForConfiguration()) != nil else { return }
            let exposure: AVCaptureDevice.ExposureMode = lock ? .locked : .continuousAutoExposure
            if device.isExposureModeSupported(exposure) { device.exposureMode = exposure }
            let balance: AVCaptureDevice.WhiteBalanceMode = lock ? .locked : .continuousAutoWhiteBalance
            if device.isWhiteBalanceModeSupported(balance) { device.whiteBalanceMode = balance }
            device.unlockForConfiguration()
        }
    }

    @objc private func interrupted(_ note: Notification) {
        pictures.async {
            guard self.writer != nil else { return }
            self.discard()
            self.publish { self.phase = .failed("Çekim yarıda kesildi. Baştan başlayın.") }
        }
    }

    @objc private func resumed(_ note: Notification) {}

    // MARK: - The stand-in

    private func play(_ file: URL) {
        guard let source = try? VideoReader(file) else { return publish { self.phase = .failed("\(file.lastPathComponent) açılamadı") } }
        publish { self.phase = .framing }
        let began = CACurrentMediaTime()
        try? source.read { picture, time in
            let ahead = time - (CACurrentMediaTime() - began)
            if ahead > 0 { Thread.sleep(forTimeInterval: ahead) }
            var format: CMVideoFormatDescription?
            CMVideoFormatDescriptionCreateForImageBuffer(allocator: nil, imageBuffer: picture, formatDescriptionOut: &format)
            var timing = CMSampleTimingInfo(duration: .invalid, presentationTimeStamp: CMTime(seconds: time, preferredTimescale: 600), decodeTimeStamp: .invalid)
            var sample: CMSampleBuffer?
            guard let format else { return true }
            CMSampleBufferCreateReadyWithImageBuffer(allocator: nil, imageBuffer: picture, formatDescription: format, sampleTiming: &timing, sampleBufferOut: &sample)
            guard let sample else { return true }
            if let attachments = CMSampleBufferGetSampleAttachmentsArray(sample, createIfNecessary: true) as? [NSMutableDictionary] {
                attachments.first?[kCMSampleAttachmentKey_DisplayImmediately as String] = true
            }
            self.standInLayer.sampleBufferRenderer.enqueue(sample)
            return self.pictures.sync {
                self.took(sample)
                return !self.closed
            }
        }
        print("FILM the stand-in video is over")
    }

    // MARK: - Pictures

    func captureOutput(_ output: AVCaptureOutput, didOutput sampleBuffer: CMSampleBuffer, from connection: AVCaptureConnection) { took(sampleBuffer) }

    /// Called on `pictures` for every picture, upright.
    private func took(_ sample: CMSampleBuffer) {
        guard !closed, let picture = CMSampleBufferGetImageBuffer(sample) else { return }
        let stamp = CMSampleBufferGetPresentationTimeStamp(sample), time = stamp.seconds
        if wanted, writer == nil { begin(picture, stamp) }
        if let input, let writer, !ending {
            if writer.status == .writing {
                if input.isReadyForMoreMediaData { input.append(sample) }
                lastTime = time
                if time - firstTime > Self.longest { end() }
            } else if writer.status == .failed {
                let why = writer.error?.localizedDescription ?? "bilinmeyen hata"
                discard()
                publish { self.phase = .failed("Video yazılamadı: \(why)") }
            }
        }
        guard !busy, time - lastLook >= 1 / Self.looksPerSecond - 0.005 else { return }
        lastLook = time
        busy = true
        let filming = writer != nil && !ending, began = firstTime
        looking.async {
            self.look(picture, time, filming: filming, began: began)
            self.pictures.async { self.busy = false }
        }
        if let device, !filming {           // sixty pictures a second in poor light come out as noise
            let poor = device.iso > device.activeFormat.minISO + 0.6 * (device.activeFormat.maxISO - device.activeFormat.minISO)
            if poor != dim { publish { self.dim = poor } }
        }
    }

    private func begin(_ picture: CVPixelBuffer, _ stamp: CMTime) {
        wanted = false
        let width = CVPixelBufferGetWidth(picture), height = CVPixelBufferGetHeight(picture)
        do {
            let session = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent(FilmInfo.newName())
            let place = FilmInfo.folder(session)
            try FileManager.default.createDirectory(at: place, withIntermediateDirectories: true)
            folder = session
            let made = try AVAssetWriter(outputURL: place.appendingPathComponent("film.mov"), fileType: .mov)
            let settings: [String: Any] = [AVVideoCodecKey: AVVideoCodecType.hevc, AVVideoWidthKey: width, AVVideoHeightKey: height,
                                           AVVideoColorPropertiesKey: [AVVideoColorPrimariesKey: AVVideoColorPrimaries_ITU_R_709_2,
                                                                       AVVideoTransferFunctionKey: AVVideoTransferFunction_ITU_R_709_2,
                                                                       AVVideoYCbCrMatrixKey: AVVideoYCbCrMatrix_ITU_R_709_2],
                                           AVVideoCompressionPropertiesKey: [AVVideoAverageBitRateKey: 24_000_000, AVVideoExpectedSourceFrameRateKey: 60,
                                                                             AVVideoMaxKeyFrameIntervalDurationKey: 0.5]]
            let track = AVAssetWriterInput(mediaType: .video, outputSettings: settings)
            track.expectsMediaDataInRealTime = true
            guard made.canAdd(track) else { throw AvatarPipeline.Failure.message("biçim desteklenmiyor") }
            made.add(track)
            guard made.startWriting() else { throw made.error ?? AvatarPipeline.Failure.message("başlatılamadı") }
            made.startSession(atSourceTime: stamp)
            writer = made
            input = track
            ending = false
            firstTime = stamp.seconds
            lastTime = firstTime
            pictureSize = CGSize(width: width, height: height)
            publish { self.phase = .filming }
        } catch {
            discard()
            publish { self.phase = .failed("Video başlatılamadı: \(error.localizedDescription)") }
        }
    }

    /// Closes the video and keeps the session. On `pictures`.
    private func end() {
        guard let writer, let input, let folder, !ending else { return }
        ending = true
        publish { self.phase = .saving }
        let seconds = lastTime - firstTime, size = pictureSize, focal = focal
        input.markAsFinished()
        writer.finishWriting {
            let parts: [FilmInfo.Part] = self.looking.sync {
                (0..<Int(AVC_FILM_PARTS)).compactMap { k in
                    var from = 0.0, to = 0.0
                    return avc_filming_part(self.guide, Int32(k), &from, &to) == 1 ? .init(name: FilmInfo.partNames[k], from: from, to: to) : nil
                }
            }
            self.pictures.async {
                guard !self.closed, self.writer === writer else { return }
                let ok = writer.status == .completed
                let why = writer.error?.localizedDescription ?? "bilinmeyen hata"
                do {
                    guard ok else { throw AvatarPipeline.Failure.message(why) }
                    try FilmInfo(source: "camera", file: "film.mov", original: Self.standIn?.lastPathComponent, seconds: seconds, width: Int(size.width), height: Int(size.height),
                                 focal: focal, parts: parts, device: FilmInfo.device(), created: ISO8601DateFormatter().string(from: Date())).save(folder)
                    if let poster = self.looking.sync(execute: { self.poster }) { try poster.write(to: FilmInfo.folder(folder).appendingPathComponent("poster.jpg")) }
                    self.writer = nil; self.input = nil; self.folder = nil; self.ending = false
                    let bytes = (try? FileManager.default.attributesOfItem(atPath: FilmInfo.folder(folder).appendingPathComponent("film.mov").path)[.size] as? Int) ?? 0
                    print(String(format: "FILM saved %@: %.1f s, %.0f x %.0f, %.1f MB; %@", folder.lastPathComponent, seconds, size.width, size.height, Double(bytes) / 1_048_576,
                                 parts.map { String(format: "%@ %.1f-%.1f", $0.name, $0.from, $0.to) }.joined(separator: ", ")))
                    self.publish { self.phase = .done(folder) }
                } catch {
                    self.discard()
                    self.publish { self.phase = .failed("Video kaydedilemedi: \(error.localizedDescription)") }
                }
            }
        }
    }

    /// Throws away what is being filmed. On `pictures`.
    private func discard() {
        if let writer, writer.status == .writing, !ending { input?.markAsFinished(); writer.cancelWriting() }
        if let folder { try? FileManager.default.removeItem(at: folder) }
        writer = nil; input = nil; folder = nil
        wanted = false; ending = false
    }

    // MARK: - Looking

    private var lastLooked = 0.0

    /// Upright and small, as the landmarks want it.
    private func shrink(_ picture: CVPixelBuffer) -> CVPixelBuffer? {
        let width = 480, height = (480 * CVPixelBufferGetHeight(picture) / max(CVPixelBufferGetWidth(picture), 1)) / 2 * 2
        if small == nil || CVPixelBufferGetHeight(small!) != height {
            var made: CVPixelBuffer?
            CVPixelBufferCreate(nil, width, height, kCVPixelFormatType_32BGRA, [kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary] as CFDictionary, &made)
            small = made
        }
        guard let small else { return nil }
        let scale = CGFloat(width) / CGFloat(CVPixelBufferGetWidth(picture))
        scaler.render(CIImage(cvPixelBuffer: picture).transformed(by: CGAffineTransform(scaleX: scale, y: scale)), to: small,
                      bounds: CGRect(x: 0, y: 0, width: width, height: height), colorSpace: CGColorSpaceCreateDeviceRGB())
        return small
    }

    private func look(_ picture: CVPixelBuffer, _ time: Double, filming: Bool, began: Double) {
        guard let little = shrink(picture), let reader else { return }
        lastLooked = time
        if filming, !guideBegan {
            guideBegan = true
            doneAt = nil
            poster = nil
            avc_filming_start(guide, began)
        }
        let found = reader.look(little)
        if var face = found?.face { avc_filming_reading(guide, time, &face) } else { avc_filming_reading(guide, time, nil) }
        var now = avc_film_state()
        avc_filming_state(guide, &now)
        if filming, poster == nil, Int(now.part) > Int(AVC_FILM_FRONT) { poster = try? VideoFrames.jpeg(little, quality: 0.8) }
        if (now.part, now.advice) != said {
            said = (now.part, now.advice)
            print(String(format: "FILMGUIDE %.1f s part %d %.0f%% turn %.0f: %@ | %@", now.seconds, now.part, now.progress * 100, now.turn,
                         String(cString: avc_film_title(now.part)), String(cString: avc_film_words(now.advice))))
        }
        publishState()
        if filming, Int(now.part) == Int(AVC_FILM_DONE) {
            if doneAt == nil { doneAt = time }
            if time - doneAt! >= Self.tail { pictures.async { self.end() } }
        }
    }

    /// On `looking`.
    private func publishState() {
        var now = avc_film_state()
        avc_filming_state(guide, &now)
        var marks = [UInt8](repeating: 0, count: Int(AVC_FILM_TURNS))
        avc_filming_turns(guide, &marks)
        publish {
            self.state = now
            let turned = marks.map { $0 == 1 }
            if turned != self.turned { self.turned = turned }
        }
    }

    private func publish(_ change: @escaping () -> Void) { DispatchQueue.main.async(execute: change) }
}
