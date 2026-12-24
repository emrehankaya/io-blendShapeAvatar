import CoreGraphics
import Foundation
import MediaPipeTasksVision

/// An avatar from the whole of a session's video (avatar_core_make.h; README, "3B model telefonda"): some fifty of its frames,
/// spread over the head's directions, are read in full with their landmarks and masks, and the shared code finds the
/// camera in each, measures the head's surface and makes the avatar from them, with its hair. The hair's top comes from the frames
/// in which the head is bent down; the landmarks are not needed in those. Frames that show the teeth, when the video has any,
/// tell how much of them the gums leave bare. No Mac and no Object Capture.
enum HeadMaker {
    static let frames = 48
    static let topFrames = 40
    static let teethFrames = 24, lidFrames = 16
    static let linkFrames = 200                         // between those of the head turned away: only points of detail are kept of them
    private static let lanes = 3                        // frames read side by side, each with its own reader and models
    private static let mostSide = 1080.0                // a frame's shorter side at most

    private final class Told { let step: (AvatarPipeline.Step) -> Void; init(_ step: @escaping (AvatarPipeline.Step) -> Void) { self.step = step } }

    static func make(session: URL, film: FilmInfo, looked: VideoFrames.Looked, progress: ((AvatarPipeline.Step) -> Void)?) throws -> AvatarPipeline.Outcome {
        var outcome = AvatarPipeline.Outcome()
        var clock = CFAbsoluteTimeGetCurrent()
        func lap(_ name: String) {
            let now = CFAbsoluteTimeGetCurrent()
            outcome.stages.append(.init(name: name, seconds: now - clock))
            clock = now
        }
        progress?(.photos)

        // 1. Which frames. Those filmed for the teeth are not of a resting face.
        var all = looked.frames
        for part in film.parts where part.name == FilmInfo.partNames[Int(AVC_FILM_TEETH)] {
            for i in all.indices where all[i].seconds >= part.from - 0.3 && all[i].seconds <= part.to + 0.3 { all[i].found = 0 }
        }
        var chosen = [Int32](repeating: 0, count: frames)
        let count = Int(avc_film_choose_round(all, Int32(all.count), Int32(frames), &chosen))
        guard count >= 12 else { throw AvatarPipeline.Failure.message("başın çevresini gören \(count) kare var") }
        var above = [Int32](repeating: 0, count: topFrames)
        let aboveCount = Int(avc_film_choose_top(looked.frames, Int32(looked.frames.count), chosen, Int32(count), Int32(topFrames), &above))
        let taken = Array(chosen.prefix(count)) + Array(above.prefix(aboveCount))
        var between = [Int32](repeating: 0, count: linkFrames)
        between.removeLast(linkFrames - Int(avc_film_choose_links(looked.frames, Int32(looked.frames.count), taken, Int32(taken.count), Int32(linkFrames), &between)))
        let picks = (chosen.prefix(count).map { (frame: all[Int($0)], top: false) } + above.prefix(aboveCount).map { (frame: looked.frames[Int($0)], top: true) })
            .sorted { $0.frame.seconds < $1.frame.seconds }
        // Of these one picture each: the face from straight on, for how far the eyes are open, and the teeth bared.
        var ahead = [Int32](repeating: 0, count: lidFrames), bare = [Int32](repeating: 0, count: teethFrames)
        ahead.removeLast(lidFrames - Int(avc_film_choose_ahead(all, Int32(all.count), Int32(lidFrames), &ahead)))
        bare.removeLast(teethFrames - Int(avc_film_choose_teeth(looked.frames, Int32(looked.frames.count), Int32(teethFrames), &bare)))

        // 2. Those frames in full. About each moment the sharpest picture is taken.
        let reader = try VideoReader(film.url(session))
        let scale = min(1, mostSide / min(reader.size.width, reader.size.height))
        let width = Int(reader.size.width * scale)
        let focal = (film.focal ?? 0) * Double(width) / Double(reader.size.width)
        guard let maker = avc_maker_create(focal) else { throw AvatarPipeline.Failure.message("bellek yetmedi") }
        defer { avc_maker_free(maker) }
        // The session's own three photos, as the older way leaves them: the list, the details and that way itself use them.
        let photos: [Int: (label: String, turn: Float)] = Dictionary([("on", Float(0)), ("sol", VideoFrames.sideTurn), ("sag", -VideoFrames.sideTurn)].compactMap { label, turn in
            picks.indices.filter { !picks[$0].top }.min { cost(picks[$0].frame, turn) < cost(picks[$1].frame, turn) }.map { ($0, (label, turn)) }
        }, uniquingKeysWith: { a, _ in a })
        let state = Reading(maker: maker)
        DispatchQueue.concurrentPerform(iterations: lanes) { lane in
            do {
                let tools = try state.locked { try Tools() }                // one after another: made at once they got in each other's way on Android
                for n in stride(from: lane, to: picks.count, by: lanes) where !state.failed {
                    try autoreleasepool {
                        let ready = try tools.read(reader: reader, at: picks[n].frame.seconds, top: picks[n].top, width: width)
                        guard let ready else { return }
                        if let photo = photos[n] { state.keep(photo.label, try VideoFrames.jpeg(ready.picture, quality: 0.95), CVPixelBufferGetWidth(ready.picture), CVPixelBufferGetHeight(ready.picture)) }
                        state.hand(ready)
                    }
                }
                let single = ahead.map { ($0, false) } + bare.map { ($0, true) }
                for n in stride(from: lane, to: single.count, by: lanes) where !state.failed {
                    try autoreleasepool { try tools.glance(reader: reader, at: looked.frames[Int(single[n].0)].seconds, teeth: single[n].1, width: width, to: maker) }
                }
                for n in stride(from: lane, to: between.count, by: lanes) where !state.failed {
                    try autoreleasepool {
                        guard let ready = try tools.read(reader: reader, at: looked.frames[Int(between[n])].seconds, top: true, width: width, about: 0.03) else { return }
                        state.link(ready)
                    }
                }
            } catch { state.fail(error) }
        }
        if let error = state.error { throw error }
        lap("Kareleri okuma (\(state.added)/\(picks.count))")

        // 3. The avatar.
        guard let templatePath = Bundle.main.path(forResource: "template_ict", ofType: "pack"), let resources = Bundle.main.resourcePath else { throw AvatarPipeline.Failure.message("template_ict.pack uygulama paketinde yok.") }
        var error = [CChar](repeating: 0, count: 256)
        guard let template = avc_template_load(templatePath, &error, error.count) else { throw AvatarPipeline.Failure.message("Şablon okunamadı: \(String(cString: error))") }
        defer { avc_template_free(template) }
        let folder = session.appendingPathComponent("avatar")
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        var options = avc_make_default_options()
        let told = Told { progress?($0) }
        options.user = Unmanaged.passUnretained(told).toOpaque()
        options.progress = { user, step in
            let steps: [AvatarPipeline.Step] = [.cameras, .surface, .shape, .texture, .hair]
            if let user, steps.indices.contains(Int(step)) { Unmanaged<Told>.fromOpaque(user).takeUnretainedValue().step(steps[Int(step)]) }
        }
        var report = avc_make_report()
        let failed = withExtendedLifetime(told) { avc_maker_make(maker, template, resources, folder.path, &options, nil, &report, &error, error.count) }
        guard failed == 0 else { throw AvatarPipeline.Failure.message(String(cString: error)) }
        for (name, seconds) in zip(["Kameranın yerini bulma (\(report.placed) kare)", "Başın yüzeyini ölçme (\(report.surface_views) kare)", "Yüz şeklini oturtma", "Cilt dokusu (\(report.skin_views) kare)",
                                    report.top_placed > 0 ? "Saç (tepe ve arka için \(report.top_placed) kare)" : "Saç"],
                                   [report.seconds.0, report.seconds.1, report.seconds.2, report.seconds.3, report.seconds.4]) { outcome.stages.append(.init(name: name, seconds: seconds)) }
        clock = CFAbsoluteTimeGetCurrent()
        print(String(format: "HEAD %d of %d frames placed, %.2f px, focal %.0f; surface from %d, %d vertices; face %.2f mm from it, ears %.2f and %.2f; skin from %d, %.0f%% covered",
                     report.placed, report.frames, report.camera_error, report.focal, report.surface_views, report.surface_vertices, report.surface_mm, report.ears_mm.0, report.ears_mm.1,
                     report.skin_views, 100 * report.coverage))
        print(String(format: "HAIR %@, %d triangles; %d of %d frames without a face placed, %.2f px (%d of the head turned away)", report.hair == 2 ? "whole" : report.hair == 1 ? "without a cap" : "none",
                     report.hair_triangles, report.top_placed, report.top_frames, report.top_error, report.away_placed))
        print(String(format: "LIDS %.3f open in %d frames (%d look into the lens), the avatar's %.3f: %.2f of the blink at rest; TEETH in %d frames, bare %.1f and %.1f mm", report.eyes_person, report.eye_frames,
                     report.looking, report.eyes_avatar, report.lids, report.teeth_frames, report.teeth_mm.0, report.teeth_mm.1))
        try state.save(to: session, film: film, focal: report.focal)
        try? FileManager.default.removeItem(at: session.appendingPathComponent("device_fit.pack"))      // of an avatar made from three frames
        lap("Kareleri kaydetme")

        outcome.avatarFolder = folder
        outcome.shots = Int(report.placed)
        outcome.textureCoverage = report.coverage
        outcome.vertexCount = Int(avc_template_vertex_count(template))
        return outcome
    }

    /// How far a frame is from showing the head turned by `turn`, and well.
    private static func cost(_ f: avc_film_frame, _ turn: Float) -> Float { abs(f.face.yaw - turn) + 0.5 * abs(f.face.pitch + 4) + (f.eyes_open < 0.15 ? 15 : 0) }

    private static func sharpness(_ picture: CVPixelBuffer) -> Float {
        CVPixelBufferLockBaseAddress(picture, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(picture, .readOnly) }
        guard let base = CVPixelBufferGetBaseAddress(picture) else { return 0 }
        return avc_film_sharpness(base.assumingMemoryBound(to: UInt8.self), Int32(CVPixelBufferGetWidth(picture)), Int32(CVPixelBufferGetHeight(picture)), 4, Int32(CVPixelBufferGetBytesPerRow(picture)))
    }

    /// A frame with all the maker asks of it; points: none of the bent head.
    private struct Ready { let picture: CVPixelBuffer; let points: [Float]?; let eyes: [Float]?; let masks: [Mask]; let score: Float; let seconds: Double }

    /// One lane's models.
    private final class Tools {
        let faces: FaceReader
        let segmenter: ImageSegmenter

        init() throws {
            guard let faces = FaceReader(following: false), let model = Bundle.main.path(forResource: "selfie_multiclass", ofType: "tflite") else { throw AvatarPipeline.Failure.message("Yüz modelleri uygulama paketinde yok.") }
            self.faces = faces
            let options = ImageSegmenterOptions()
            options.baseOptions.modelAssetPath = model
            options.runningMode = .image
            options.shouldOutputConfidenceMasks = true
            options.shouldOutputCategoryMask = false
            segmenter = try ImageSegmenter(options: options)
        }

        /// One picture of a moment, for the maker to measure the lids in, or the teeth.
        func glance(reader: VideoReader, at: Double, teeth: Bool, width: Int, to maker: OpaquePointer) throws {
            try reader.read(from: at, to: at + 0.05, width: width) { picture, _ in
                guard let look = faces.look(picture) else { return false }
                if !teeth { avc_maker_add_look(maker, look.points, look.eyes); return false }
                CVPixelBufferLockBaseAddress(picture, .readOnly)
                defer { CVPixelBufferUnlockBaseAddress(picture, .readOnly) }
                guard let base = CVPixelBufferGetBaseAddress(picture)?.assumingMemoryBound(to: UInt8.self) else { return false }
                _ = avc_maker_add_teeth(maker, base, Int32(CVPixelBufferGetWidth(picture)), Int32(CVPixelBufferGetHeight(picture)), -4, Int32(CVPixelBufferGetBytesPerRow(picture)), look.points, look.jawOpen ?? 1)
                return false
            }
        }

        func read(reader: VideoReader, at: Double, top: Bool, width: Int, about: Double = 0.05) throws -> Ready? {
            var best: (picture: CVPixelBuffer, points: [Float]?, eyes: [Float]?, score: Float, seconds: Double)?
            try reader.read(from: at - about, to: at + about, width: width) { picture, seconds in
                if top {
                    let sharp = HeadMaker.sharpness(picture)
                    if sharp > (best?.score ?? -1) { best = (picture, nil, nil, sharp, seconds) }
                } else if let look = faces.look(picture), let quality = VideoFrames.measure(picture, look.points), quality.score > (best?.score ?? -1) { best = (picture, look.points, look.eyes, quality.score, seconds) }
                return true
            }
            guard let best, let masks = try segmenter.segment(image: MPImage(pixelBuffer: best.picture)).confidenceMasks, masks.count > 5 else { return nil }
            return Ready(picture: best.picture, points: best.points, eyes: best.eyes, masks: masks, score: best.score, seconds: best.seconds)
        }
    }

    /// What the lanes share. The maker takes the frames as they come and puts them in order itself: none waits for another here, where
    /// each holds some 60 MB (its masks are as large as the picture). When a hot phone let the waiting ones pile up, iOS ended the app.
    private final class Reading: @unchecked Sendable {
        private let lock = NSLock()
        private let maker: OpaquePointer
        private var photos: [String: (jpeg: Data, width: Int, height: Int)] = [:]
        private(set) var added = 0
        private(set) var error: Error?

        init(maker: OpaquePointer) { self.maker = maker }
        var failed: Bool { locked { error != nil } }
        func locked<T>(_ work: () throws -> T) rethrows -> T { lock.lock(); defer { lock.unlock() }; return try work() }
        func fail(_ error: Error) { locked { self.error = error } }
        func keep(_ label: String, _ jpeg: Data, _ width: Int, _ height: Int) { locked { photos[label] = (jpeg, width, height) } }

        func hand(_ ready: Ready) {
            CVPixelBufferLockBaseAddress(ready.picture, .readOnly)
            defer { CVPixelBufferUnlockBaseAddress(ready.picture, .readOnly) }
            guard let base = CVPixelBufferGetBaseAddress(ready.picture)?.assumingMemoryBound(to: UInt8.self) else { return }
            let m = ready.masks
            if avc_maker_add(maker, base, Int32(CVPixelBufferGetWidth(ready.picture)), Int32(CVPixelBufferGetHeight(ready.picture)), -4, Int32(CVPixelBufferGetBytesPerRow(ready.picture)), ready.points,
                             m[1].float32Data, m[2].float32Data, m[3].float32Data, m[4].float32Data, m[5].float32Data, Int32(m[1].width), Int32(m[1].height), ready.score, ready.seconds, ready.eyes) == 0 { locked { added += 1 } }
        }

        /// A frame between two of those that show no face: the camera is followed over it, and its picture is not kept.
        func link(_ ready: Ready) {
            CVPixelBufferLockBaseAddress(ready.picture, .readOnly)
            defer { CVPixelBufferUnlockBaseAddress(ready.picture, .readOnly) }
            guard let base = CVPixelBufferGetBaseAddress(ready.picture)?.assumingMemoryBound(to: UInt8.self) else { return }
            let m = ready.masks
            _ = avc_maker_add_link(maker, base, Int32(CVPixelBufferGetWidth(ready.picture)), Int32(CVPixelBufferGetHeight(ready.picture)), -4, Int32(CVPixelBufferGetBytesPerRow(ready.picture)),
                                   m[1].float32Data, m[2].float32Data, m[3].float32Data, m[4].float32Data, m[5].float32Data, Int32(m[1].width), Int32(m[1].height), ready.seconds)
        }

        func save(to session: URL, film: FilmInfo, focal: Double) throws {
            VideoFrames.clearPhotos(session)
            let encoder = JSONEncoder()
            encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
            for (i, label) in ["on", "sol", "sag"].enumerated() {
                guard let photo = photos[label] else { continue }
                let base = String(format: "%02d_%@", i + 1, label), f = Float(focal), w = Float(photo.width), h = Float(photo.height)
                try photo.jpeg.write(to: session.appendingPathComponent(base + ".jpg"))
                try encoder.encode(ShotInfo(label: label, image: base + ".jpg", depth: nil, depthWidth: 0, depthHeight: 0, intrinsics: [f, f, w / 2, h / 2], referenceWidth: w, referenceHeight: h,
                                            photoWidth: photo.width, photoHeight: photo.height, depthAccuracy: "none", depthFiltered: false, exifOrientation: 1, device: film.device, timestamp: film.created))
                    .write(to: session.appendingPathComponent(base + ".json"))
            }
        }
    }
}
