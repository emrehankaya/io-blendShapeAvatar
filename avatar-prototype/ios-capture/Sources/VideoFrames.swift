import AVFoundation
import CoreImage
import MediaPipeTasksVision
import UIKit

/// What the app keeps beside a session's video: where it came from, the lens it was filmed with, and what was filmed when.
struct FilmInfo: Codable {
    struct Part: Codable { let name: String; let from: Double; let to: Double }      // seconds in the video

    static let partNames = ["on", "yan", "oburYan", "alt", "tepe", "dis"]            // AVC_FILM_FRONT ... AVC_FILM_TEETH

    var source: String                  // "camera": filmed in the app; "library": picked
    var file: String
    var original: String?               // the picked file's own name
    var seconds: Double
    var width: Int, height: Int         // upright
    var focal: Double?                  // pixels of the upright picture; nil when it is not known
    var parts: [Part]
    var device: String
    var created: String

    /// A session's video and what belongs to it live in <session>/video.
    static func folder(_ session: URL) -> URL { session.appendingPathComponent("video") }

    static func load(_ session: URL) -> FilmInfo? {
        (try? Data(contentsOf: folder(session).appendingPathComponent("film.json"))).flatMap { try? JSONDecoder().decode(FilmInfo.self, from: $0) }
    }

    func save(_ session: URL) throws {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        try encoder.encode(self).write(to: Self.folder(session).appendingPathComponent("film.json"), options: .atomic)
    }

    func url(_ session: URL) -> URL { Self.folder(session).appendingPathComponent(file) }

    static func device() -> String {
        var info = utsname()
        uname(&info)
        return withUnsafePointer(to: &info.machine) { $0.withMemoryRebound(to: CChar.self, capacity: 1) { String(cString: $0) } }
    }

    /// Takes a picked video into a new session. Off the main thread. `source` may be deleted afterwards.
    static func bring(_ source: URL, to documents: URL) throws -> URL {
        let session = documents.appendingPathComponent(newName())
        let folder = folder(session)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        do {
            let file = "film." + (source.pathExtension.isEmpty ? "mov" : source.pathExtension.lowercased())
            let video = folder.appendingPathComponent(file)
            try FileManager.default.copyItem(at: source, to: video)
            let reader = try VideoReader(video)
            guard reader.seconds >= 4 else { throw AvatarPipeline.Failure.message("Video çok kısa: \(Int(reader.seconds.rounded())) sn. En az 10 saniyelik bir video seçin.") }
            guard reader.seconds <= 240 else { throw AvatarPipeline.Failure.message("Video çok uzun: \(Format.clock(reader.seconds)). En çok 4 dakikalık bir video seçin.") }
            try FilmInfo(source: "library", file: file, original: source.lastPathComponent, seconds: reader.seconds, width: Int(reader.size.width),
                         height: Int(reader.size.height), focal: nil, parts: [], device: device(), created: ISO8601DateFormatter().string(from: Date())).save(session)
            // Called after its file, as on the Mac, when that is more than a number (Android's gallery hands over only a number).
            let stem = source.deletingPathExtension().lastPathComponent
            if stem.contains(where: \.isLetter) { try JSONSerialization.data(withJSONObject: ["name": stem]).write(to: session.appendingPathComponent("info.json")) }
            if let first = try reader.picture(at: min(0.5, reader.seconds / 2), width: 480) { try VideoFrames.jpeg(first, quality: 0.8).write(to: folder.appendingPathComponent("poster.jpg")) }
            return session
        } catch {
            try? FileManager.default.removeItem(at: session)
            throw error
        }
    }

    static func newName() -> String {
        let f = DateFormatter()
        f.locale = Locale(identifier: "en_US_POSIX")
        f.dateFormat = "yyyyMMdd_HHmmss"
        return "capture_" + f.string(from: Date())
    }
}

/// Reads a video's pictures upright, at the size and as often as asked, in plain Rec. 709 colours (an HDR video from the
/// phone's own camera is brought down to them).
final class VideoReader {
    let seconds: Double
    let size: CGSize                        // upright
    private let asset: AVURLAsset
    private let track: AVAssetTrack
    private let upright: CGAffineTransform

    init(_ url: URL) throws {
        asset = AVURLAsset(url: url, options: [AVURLAssetPreferPreciseDurationAndTimingKey: true])
        // The loading calls are async; this class is used on worker threads, which wait for them.
        let asset = asset
        let loaded: (AVAssetTrack, CMTime, CGSize, CGAffineTransform)? = Self.wait {
            guard let track = try await asset.loadTracks(withMediaType: .video).first else { return nil }
            let (size, transform) = try await track.load(.naturalSize, .preferredTransform)
            return (track, try await asset.load(.duration), size, transform)
        }
        guard let (track, duration, natural, transform) = loaded else { throw AvatarPipeline.Failure.message("Video açılamadı: dosyada okunabilir bir görüntü yok.") }
        self.track = track
        seconds = duration.seconds
        let box = CGRect(origin: .zero, size: natural).applying(transform)
        size = CGSize(width: box.width.rounded(), height: box.height.rounded())
        upright = transform.concatenating(CGAffineTransform(translationX: -box.minX, y: -box.minY))
    }

    private static func wait<T>(_ work: @escaping () async throws -> T?) -> T? {
        let done = DispatchSemaphore(value: 0)
        var result: T?
        Task.detached { result = try? await work(); done.signal() }
        done.wait()
        return result
    }

    /// width: of the pictures (nil: as filmed). rate: pictures a second (nil: every one there is). each returns false to stop.
    func read(from: Double = 0, to: Double? = nil, width: Int? = nil, rate: Double? = nil, each: (CVPixelBuffer, Double) throws -> Bool) throws {
        let scale = width.map { min(CGFloat($0) / size.width, 1) } ?? 1
        let composition = AVMutableVideoComposition()
        composition.renderSize = CGSize(width: (size.width * scale / 2).rounded() * 2, height: (size.height * scale / 2).rounded() * 2)
        composition.colorPrimaries = AVVideoColorPrimaries_ITU_R_709_2
        composition.colorTransferFunction = AVVideoTransferFunction_ITU_R_709_2
        composition.colorYCbCrMatrix = AVVideoYCbCrMatrix_ITU_R_709_2
        if let rate {
            composition.frameDuration = CMTime(value: 600, timescale: CMTimeScale(600 * rate))
        } else {
            composition.sourceTrackIDForFrameTiming = track.trackID
            composition.frameDuration = CMTime(value: 1, timescale: 60)
        }
        let layer = AVMutableVideoCompositionLayerInstruction(assetTrack: track)
        layer.setTransform(upright.concatenating(CGAffineTransform(scaleX: scale, y: scale)), at: .zero)
        let instruction = AVMutableVideoCompositionInstruction()
        instruction.timeRange = CMTimeRange(start: .zero, duration: CMTime(seconds: seconds + 1, preferredTimescale: 600))
        instruction.layerInstructions = [layer]
        composition.instructions = [instruction]

        let reader = try AVAssetReader(asset: asset)
        let output = AVAssetReaderVideoCompositionOutput(videoTracks: [track], videoSettings: [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA,
                                                                                              kCVPixelBufferIOSurfacePropertiesKey as String: [:] as [String: Any]])
        output.videoComposition = composition
        output.alwaysCopiesSampleData = false
        reader.add(output)
        let start = max(from, 0), end = min(to ?? seconds, seconds)
        reader.timeRange = CMTimeRange(start: CMTime(seconds: start, preferredTimescale: 600), end: CMTime(seconds: end, preferredTimescale: 600))
        guard reader.startReading() else { throw AvatarPipeline.Failure.message("Video okunamadı: \(reader.error?.localizedDescription ?? "bilinmeyen hata")") }
        defer { reader.cancelReading() }
        var stopped = false
        while !stopped, let sample = output.copyNextSampleBuffer() {
            try autoreleasepool {
                guard let picture = CMSampleBufferGetImageBuffer(sample) else { return }
                stopped = try !each(picture, CMSampleBufferGetPresentationTimeStamp(sample).seconds)
            }
        }
        if !stopped, reader.status == .failed { throw AvatarPipeline.Failure.message("Video okunamadı: \(reader.error?.localizedDescription ?? "bilinmeyen hata")") }
    }

    /// The first picture at or after `time`.
    func picture(at time: Double, width: Int? = nil) throws -> CVPixelBuffer? {
        var found: CVPixelBuffer?
        try read(from: time, to: time + 1, width: width) { picture, _ in found = picture; return false }
        return found
    }
}

/// MediaPipe's face landmarks in the pictures of one film, one after the other.
final class FaceReader {
    private let landmarker: FaceLandmarker
    private var clock = 0

    /// following: the face is followed from picture to picture (faster and steadier); otherwise it is found anew in each.
    init?(following: Bool) {
        guard let model = Bundle.main.path(forResource: "face_landmarker", ofType: "task") else { return nil }
        let options = FaceLandmarkerOptions()
        options.baseOptions.modelAssetPath = model
        options.runningMode = following ? .video : .image
        options.numFaces = 1
        options.minFaceDetectionConfidence = 0.3
        options.minFacePresenceConfidence = 0.3
        options.minTrackingConfidence = 0.3
        options.outputFacialTransformationMatrixes = true
        options.outputFaceBlendshapes = !following      // of the frames an avatar is made from: where the eyes look, how far the jaw is open
        guard let made = try? FaceLandmarker(options: options) else { return nil }
        landmarker = made
        self.following = following
    }
    private let following: Bool

    struct Look {
        var face: avc_face_reading
        var points: [Float]             // 478 x 2, pixels of the picture
        var eyes: [Float]?              // eyeLookDown, eyeLookUp and eyeBlink, each the mean of both eyes'; nil while following
        var jawOpen: Float?
    }

    /// picture: upright, BGRA. nil when it shows no face.
    func look(_ picture: CVPixelBuffer) -> Look? {
        guard let image = try? MPImage(pixelBuffer: picture) else { return nil }
        clock += 100                    // the landmarker only wants its pictures' times to go up
        guard let result = following ? try? landmarker.detect(videoFrame: image, timestampInMilliseconds: clock) : try? landmarker.detect(image: image),
              let found = result.faceLandmarks.first, found.count == Int(AVC_LANDMARKS) else { return nil }
        let width = CVPixelBufferGetWidth(picture), height = CVPixelBufferGetHeight(picture)
        let raw = found.flatMap { [$0.x, $0.y, $0.z] }
        var face = avc_face_reading()
        let pose = result.facialTransformationMatrixes.first
        let read: Int32
        if let pose, pose.rows == 4, pose.columns == 4 {
            read = avc_read_face(raw, pose.data, Int32(width), Int32(height), &face)
        } else {
            read = avc_read_face(raw, nil, Int32(width), Int32(height), &face)
        }
        guard read == 1 else { return nil }
        var look = Look(face: face, points: found.flatMap { [$0.x * Float(width), $0.y * Float(height)] })
        if let shapes = result.faceBlendshapes.first?.categories {
            let of = Dictionary(shapes.compactMap { c in c.categoryName.map { ($0, c.score) } }, uniquingKeysWith: { a, _ in a })
            look.eyes = ["eyeLookDown", "eyeLookUp", "eyeBlink"].map { ((of[$0 + "Left"] ?? 0) + (of[$0 + "Right"] ?? 0)) / 2 }
            look.jawOpen = of["jawOpen"]
        }
        return look
    }
}

/// From a session's video to the photos its avatar is made from: the sharpest frames that show the face from the front and
/// from about 35 degrees on each side, upright, with the lens they were filmed with. The photos are written beside the
/// video as the camera screen of earlier versions wrote them (01_on.jpg with 01_on.json, ...), and the rest of the making goes on from them.
enum VideoFrames {
    static let sideTurn: Float = 35
    private static let lookWidth = 480                  // what the whole video is looked through at...
    private static let looksPerSecond = 10.0            // ...and how often
    private static let lensFrames = 36                  // for finding an unknown lens

    struct Report {
        var stages: [(name: String, seconds: Double)] = []
        var looked = 0, withFace = 0
        var focal = 0.0
        var lens = ""                                   // where the focal length came from
        var photos: [String] = []
    }

    static func jpeg(_ picture: CVPixelBuffer, quality: Double) throws -> Data {
        let image = CIImage(cvPixelBuffer: picture)
        guard let space = CGColorSpace(name: CGColorSpace.sRGB), let made = context.createCGImage(image, from: image.extent, format: .RGBA8, colorSpace: space),
              let data = UIImage(cgImage: made).jpegData(compressionQuality: quality) else { throw AvatarPipeline.Failure.message("Kare yazılamadı.") }
        return data
    }
    private static let context = CIContext()

    /// The picture's bytes without the rows' padding, `channels` of its four (blue, green, red first) turned to red, green, blue.
    private static func rgb(_ picture: CVPixelBuffer) -> [UInt8] {
        CVPixelBufferLockBaseAddress(picture, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(picture, .readOnly) }
        let width = CVPixelBufferGetWidth(picture), height = CVPixelBufferGetHeight(picture), row = CVPixelBufferGetBytesPerRow(picture)
        guard let base = CVPixelBufferGetBaseAddress(picture)?.assumingMemoryBound(to: UInt8.self) else { return [] }
        return [UInt8](unsafeUninitializedCapacity: width * height * 3) { out, count in
            for y in 0..<height {
                var from = base + y * row, to = out.baseAddress! + y * width * 3
                for _ in 0..<width { to[0] = from[2]; to[1] = from[1]; to[2] = from[0]; from += 4; to += 3 }
            }
            count = width * height * 3
        }
    }

    static func measure(_ picture: CVPixelBuffer, _ points: [Float]) -> avc_photo_quality? {
        let pixels = rgb(picture)
        var quality = avc_photo_quality()
        var error = [CChar](repeating: 0, count: 256)
        guard avc_measure_photo(pixels, Int32(CVPixelBufferGetWidth(picture)), Int32(CVPixelBufferGetHeight(picture)), 3, points, &quality, &error, error.count) == 0 else { return nil }
        return quality
    }

    /// What came of looking through the whole video, small.
    struct Looked {
        struct Kept { var frame: Int; var sharpness: Float; var rgb: [UInt8]; var points: [Float] }
        var report = Report()
        var frames: [avc_film_frame] = []
        var kept: [Int: Kept] = [:]                     // for an unknown lens: the sharpest picture of every direction
        var small = (width: 0, height: 0)
    }

    /// The photos an earlier making took from the video.
    static func clearPhotos(_ session: URL) {
        for old in (try? FileManager.default.contentsOfDirectory(at: session, includingPropertiesForKeys: nil)) ?? []
        where ["jpg", "json"].contains(old.pathExtension) && old.lastPathComponent.range(of: #"^0\d_"#, options: .regularExpression) != nil {
            try? FileManager.default.removeItem(at: old)
        }
    }

    static func prepare(session: URL, progress: ((Double) -> Void)? = nil) throws -> Report { try choose(session: session, from: look(session: session, progress: progress)) }

    /// progress: 0...1. Throws with a message for the person when the video cannot be used.
    static func look(session: URL, progress: ((Double) -> Void)? = nil) throws -> Looked {
        guard let film = FilmInfo.load(session) else { throw AvatarPipeline.Failure.message("Çekimin videosu bulunamadı.") }
        var report = Report()
        var clock = CFAbsoluteTimeGetCurrent()
        func lap(_ name: String) {
            let now = CFAbsoluteTimeGetCurrent()
            report.stages.append((name, now - clock))
            clock = now
        }
        let reader = try VideoReader(film.url(session))
        guard let follower = FaceReader(following: true) else { throw AvatarPipeline.Failure.message("face_landmarker.task uygulama paketinde yok.") }
        lap("Yüz modeli yükleme")

        // 1. The whole video, small: where the face is, which way it looks and how sharp it is, ten times a second.
        // For an unknown lens the sharpest picture of every direction is kept, too.
        let needsLens = film.focal == nil
        var frames: [avc_film_frame] = []
        var kept: [Int: Looked.Kept] = [:]
        var small = (width: 0, height: 0)
        try reader.read(width: lookWidth, rate: looksPerSecond) { picture, time in
            var frame = avc_film_frame()
            frame.seconds = time
            if let look = follower.look(picture), let quality = measure(picture, look.points) {
                frame.found = 1
                frame.face = look.face
                frame.sharpness = quality.sharpness; frame.eyes_open = quality.eyes_open; frame.mouth_open = quality.mouth_open
                if needsLens {
                    let cell = Int((look.face.yaw / 5).rounded()) * 100 + Int((look.face.pitch / 10).rounded())
                    if kept[cell].map({ quality.sharpness > $0.sharpness }) ?? true {
                        kept[cell] = Looked.Kept(frame: frames.count, sharpness: quality.sharpness, rgb: rgb(picture), points: look.points)
                    }
                    small = (CVPixelBufferGetWidth(picture), CVPixelBufferGetHeight(picture))
                }
            }
            frames.append(frame)
            progress?(min(time / max(reader.seconds, 0.1), 1) * 0.98)
            return true
        }
        report.looked = frames.count
        report.withFace = frames.filter { $0.found == 1 }.count
        lap("Videoyu tarama (\(report.looked) kare)")
        return Looked(report: report, frames: frames, kept: kept, small: small)
    }

    /// The older way, which three frames are enough for: they are written into the session as photos of it, and AvatarPipeline goes on
    /// from those. What a video gets that HeadMaker can do nothing with.
    static func choose(session: URL, from looked: Looked) throws -> Report {
        guard let film = FilmInfo.load(session) else { throw AvatarPipeline.Failure.message("Çekimin videosu bulunamadı.") }
        var report = looked.report
        let frames = looked.frames, kept = looked.kept, small = looked.small
        var clock = CFAbsoluteTimeGetCurrent()
        func lap(_ name: String) {
            let now = CFAbsoluteTimeGetCurrent()
            report.stages.append((name, now - clock))
            clock = now
        }
        let reader = try VideoReader(film.url(session))
        guard let finder = FaceReader(following: false) else { throw AvatarPipeline.Failure.message("face_landmarker.task uygulama paketinde yok.") }

        // 2. The lens.
        let long = Double(max(reader.size.width, reader.size.height))
        if let focal = film.focal {
            report.focal = focal
            report.lens = "kameradan"
        } else {
            report.focal = 0.92 * long                  // what a phone's front camera films with, when it cannot be found
            report.lens = "varsayılan"
            let order = kept.values.filter { avc_film_steady(frames, Int32(frames.count), Int32($0.frame)) == 1 }.sorted { $0.frame < $1.frame }
            if let found = try? findLens(order.map { frames[$0.frame] }, order.map(\.rgb), order.map(\.points), width: small.width, height: small.height) {
                report.focal = found.focal * Double(reader.size.width) / Double(small.width)
                report.lens = "videodan, \(found.placed) kareyle"
            }
            lap("Merceği bulma")
        }
        // 3. The photos: round each of a view's best moments every frame is looked at in full, and the best is kept.
        clearPhotos(session)
        let device = film.device, stamp = film.created
        var number = 0
        var front = -1.0
        for (label, turn) in [("on", Float(0)), ("sol", sideTurn), ("sag", -sideTurn)] {
            var chosen = [Int32](repeating: 0, count: 2)
            let count = Int(avc_film_choose_view(frames, Int32(frames.count), turn, front, Int32(chosen.count), &chosen))
            guard count > 0 else {
                if turn == 0 { throw AvatarPipeline.Failure.message("önden: yüz bulunamadı") }
                continue
            }
            if turn == 0 { front = frames[Int(chosen[0])].seconds }
            var best: (picture: Data, score: Float, width: Int, height: Int)?
            for k in chosen.prefix(count) {
                let at = frames[Int(k)].seconds
                try reader.read(from: at - 0.06, to: at + 0.06) { picture, _ in
                    guard let look = finder.look(picture), let quality = measure(picture, look.points) else { return true }
                    if quality.score > (best?.score ?? -1) {
                        best = (try jpeg(picture, quality: 0.95), quality.score, CVPixelBufferGetWidth(picture), CVPixelBufferGetHeight(picture))
                    }
                    return true
                }
            }
            guard let best else { continue }
            number += 1
            let base = String(format: "%02d_%@", number, label)
            try best.picture.write(to: session.appendingPathComponent(base + ".jpg"))
            let f = Float(report.focal)
            let info = ShotInfo(label: label, image: base + ".jpg", depth: nil, depthWidth: 0, depthHeight: 0,
                                intrinsics: [f, f, Float(best.width) / 2, Float(best.height) / 2], referenceWidth: Float(best.width), referenceHeight: Float(best.height),
                                photoWidth: best.width, photoHeight: best.height, depthAccuracy: "none", depthFiltered: false, exifOrientation: 1, device: device, timestamp: stamp)
            let encoder = JSONEncoder()
            encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
            try encoder.encode(info).write(to: session.appendingPathComponent(base + ".json"))
            report.photos.append(String(format: "%@ (%.1f sn, %.0f°)", label, frames[Int(chosen[0])].seconds, frames[Int(chosen[0])].face.yaw))
        }
        guard number >= 2 else { throw AvatarPipeline.Failure.message("yan görünüm yok") }
        lap("En iyi kareleri seçme")
        return report
    }

    /// The focal length, in pixels of these pictures, from how the skin's detail moves between them (avatar_core_scan.h).
    private static func findLens(_ frames: [avc_film_frame], _ pictures: [[UInt8]], _ points: [[Float]], width: Int, height: Int) throws -> (focal: Double, placed: Int) {
        guard let maskModel = Bundle.main.path(forResource: "selfie_multiclass", ofType: "tflite"), let templatePath = Bundle.main.path(forResource: "template_ict", ofType: "pack") else {
            throw AvatarPipeline.Failure.message("model yok")
        }
        var chosen = [Int32](repeating: 0, count: lensFrames)
        let count = Int(avc_film_choose_spread(frames, Int32(frames.count), Int32(lensFrames), &chosen))
        guard count >= 6 else { throw AvatarPipeline.Failure.message("az kare") }
        var rgb: [UInt8] = [], landmarks: [Float] = []
        for k in chosen.prefix(count) { rgb += pictures[Int(k)]; landmarks += points[Int(k)] }
        // Where the head is in each, on three segmenters side by side.
        var masks = [UInt8](repeating: 0, count: count * width * height)
        let lanes = 3, area = width * height
        let failed = NSLock()
        var problem: Error?
        masks.withUnsafeMutableBufferPointer { out in
            let base = out.baseAddress!
            DispatchQueue.concurrentPerform(iterations: lanes) { lane in
                do {
                    let options = ImageSegmenterOptions()
                    options.baseOptions.modelAssetPath = maskModel
                    options.runningMode = .image
                    options.shouldOutputConfidenceMasks = true
                    options.shouldOutputCategoryMask = false
                    failed.lock()                   // one after another, as on Android, where two made at once got in each other's way
                    let made = Result { try ImageSegmenter(options: options) }
                    failed.unlock()
                    let segmenter = try made.get()
                    for n in stride(from: lane, to: count, by: lanes) {
                        try autoreleasepool {
                            guard let provider = CGDataProvider(data: Data(pictures[Int(chosen[n])]) as CFData),
                                  let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 24, bytesPerRow: width * 3, space: CGColorSpaceCreateDeviceRGB(),
                                                      bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.none.rawValue), provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent),
                                  let found = try segmenter.segment(image: MPImage(uiImage: UIImage(cgImage: image))).confidenceMasks, found.count > 3 else { throw AvatarPipeline.Failure.message("maske yok") }
                            avc_scan_head_mask(found[1].float32Data, found[2].float32Data, found[3].float32Data, Int32(found[1].width), Int32(found[1].height),
                                               Int32(width), Int32(height), base + n * area)
                        }
                    }
                } catch { failed.lock(); problem = error; failed.unlock() }
            }
        }
        if let problem { throw problem }
        var error = [CChar](repeating: 0, count: 256)
        guard let template = avc_template_load(templatePath, &error, error.count) else { throw AvatarPipeline.Failure.message(String(cString: error)) }
        defer { avc_template_free(template) }
        var focal = 0.0, placed: Int32 = 0
        guard avc_scan_find_focal(template, rgb, masks, landmarks, Int32(count), Int32(width), Int32(height), Int32(ProcessInfo.processInfo.activeProcessorCount),
                                  &focal, &placed, &error, error.count) == 0 else {
            print("FILM lens: \(String(cString: error))")
            throw AvatarPipeline.Failure.message(String(cString: error))
        }
        return (focal, Int(placed))
    }

    /// `-film <session>` at launch: takes a session's video apart without the screen and prints what came of it. No camera.
    static func printSession(_ name: String) {
        let session = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent(name)
        do {
            let report = try prepare(session: session)
            for stage in report.stages { print(String(format: "FILM %@: %.2f s", stage.name, stage.seconds)) }
            print(String(format: "FILM %d pictures looked at, %d with a face; focal %.0f (%@); %@", report.looked, report.withFace, report.focal, report.lens, report.photos.joined(separator: ", ")))
        } catch { print("FILM error: \(error.localizedDescription)") }
    }
}
