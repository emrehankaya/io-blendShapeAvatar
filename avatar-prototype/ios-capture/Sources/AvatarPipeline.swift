import CoreGraphics
import CoreML
import Foundation
import ImageIO
import MediaPipeTasksVision
import SwiftUI
import UIKit

/// Turns a capture session (the photos of VideoFrames, or of a session photographed before) into a fitted head, on the device.
///
/// Mirrors the Mac prototype step by step: avatarproto/capture.py (upright image, intrinsics,
/// depth), avatarproto/landmarks.py (MediaPipe face landmarks and skin mask),
/// avatarproto/normals.py (the DAViD normal model, converted to Core ML by
/// tools/convert_david_coreml.py) and avatarproto/fit.py (the fitting core in ../core).
final class AvatarPipeline {
    struct StageTime: Identifiable {
        let id = UUID()
        let name: String
        let seconds: Double
    }

    struct Outcome {
        var stages: [StageTime] = []
        var shots = 0
        var leftOut: [String] = []      // shots in which no face was found; the avatar is made from the others
        var textureReach = 0.0          // metres from a face landmark up to which the texture is taken from the photos
        var withDepth = false
        var withNormals = false
        var textureCoverage = 0.0
        var hair = "yok"                // what was made of the person's hair: "yok", "kabuk" or "kabuk ve perde"
        var avatarFolder: URL?
        var vertexCount = 0
        var coefficientRMS = 0.0
        var savedTo: URL?
    }

    enum Failure: LocalizedError {
        case message(String)
        var errorDescription: String? {
            if case .message(let text) = self { return text }
            return nil
        }
    }

    /// One shot, upright and scaled as the fit wants it.
    private struct Shot {
        let name: String
        let width: Int
        let height: Int
        let image: CGImage
        let K: [Double]          // fx, fy, cx, cy of `image`
        var depth: [Float]?      // row-major, metres, 0 where not measured
        var depthWidth = 0
        var depthHeight = 0
        var depthK: [Double] = []
        var landmarks: [Float] = []   // 478 x 2, pixels
        let rgba: [UInt8]             // the upright image's pixels, row-major, 4 bytes each
        // Surface normals for a square around the face (normalSide x normalSide x 3, camera axes)
        // and how far to trust each pixel; map pixel = (photo pixel - origin) * scale.
        var normals: [Float]?
        var normalMask: [Float] = []
        var normalOrigin: (x: Double, y: Double) = (0, 0)
        var normalScale = 1.0
        // How surely each pixel is facial skin (the segmenter's own resolution, stretched over the photo).
        var skin: [Float] = []
        var skinWidth = 0
        var skinHeight = 0
        // How surely each pixel is hair of the head (not a beard, not brows): kept out of the skin texture.
        var hair: [Float] = []
        var hairWidth = 0
        var hairHeight = 0
        // How surely each pixel is skin of the body (the neck); same size as `skin`. For the texture it counts as skin
        // only when the texture is taken from further round the face than the face itself (wideReach); the hair
        // always takes it (bare skin is bare skin).
        var body: [Float] = []
    }

    /// How far from a face landmark the skin texture is taken from the photos; beyond it the skin is the person's
    /// skin tone. The face itself is 24 mm (`faceReach`), and that was the reach of three photos at first: the sides
    /// of the face then stayed plain skin, the beard stopped half way along the jaw, and between the face and the
    /// hair above the ear lay a bare band (the user: the mask has to reach the ears, so that the hair can sit there).
    /// Three photos, the side ones turned 35 degrees, see the cheek and the jaw back to the ear: 65 mm
    /// (`sideReach`; on nine captures the beard and the cheek's skin then run to the front of the ear, and neither
    /// the ears nor the neck came out smeared; README, "Maske kulağa kadar"). The capture of five (the head also
    /// turned further to each side) keeps its 50 mm (`wideReach`): from about 65 mm on its far side photos brought
    /// the ears in, smeared (README, "Kaç fotoğraf?"). Beyond the face itself the skin under the jaw counts as skin
    /// and nothing is taken from lower than 5 mm under the jaw line. `-reach <millimetres>` at launch sets it by
    /// hand, for trying on a saved session.
    static let faceReach = 0.024, sideReach = 0.065, wideReach = 0.05, belowChin = 0.005
    static func textureReach(shots: Int) -> Double {
        let asked = UserDefaults.standard.double(forKey: "reach")
        if asked > 0 { return asked / 1000 }
        return shots > 3 ? wideReach : sideReach
    }

    /// With more than three photos the texture is blended in two bands (avc_texture_options.detail_sigma): the photos
    /// never lie on the head to a hair's width, and the plain mean of five of them left the beard a pale blur
    /// (the second trial, README "Kaç fotoğraf?"). `-detail <texels>` at launch sets the blur by hand (0: one band).
    static let detailBlur = 8.0
    static func textureDetail(shots: Int) -> Double {
        if UserDefaults.standard.object(forKey: "detail") != nil { return UserDefaults.standard.double(forKey: "detail") }
        return shots > 3 ? detailBlur : 0
    }

    private static let normalSide = 512          // the normal model's input and output size
    private static let normalMargin = 2.2        // crop side relative to the landmarks' extent

    /// How many quarter turns counter-clockwise make the stored pixels upright (as np.rot90 counts them).
    private static let turnsForExif: [Int: Int] = [1: 0, 3: 2, 6: 3, 8: 1]
    private static let maxSide = 1600
    private static let maxDepthMetres: Float = 5.0

    /// The steps as the user sees them (the processing screen lists these); `run` reports each as it starts.
    /// A video goes HeadMaker's way (`video`, `cameras`, `surface`), a session that was photographed the older one. `hair` only
    /// there: the avatars made from a video have none for now.
    enum Step: Int, CaseIterable {
        case video, photos, face, cameras, surface, shape, texture, hair, avatar

        static func of(_ session: URL) -> [Step] {
            FilmInfo.load(session) == nil ? [.photos, .face, .shape, .texture, .hair, .avatar] : [.video, .photos, .cameras, .surface, .shape, .texture, .hair]
        }

        var title: String {
            switch self {
            case .video: return "Video inceleniyor"
            case .photos: return "Kareler hazırlanıyor"
            case .face: return "Yüz bulunuyor"
            case .cameras: return "Kameranın yolu bulunuyor"
            case .surface: return "Başın yüzeyi ölçülüyor"
            case .shape: return "Yüz şekli oturtuluyor"
            case .texture: return "Cilt dokusu hazırlanıyor"
            case .hair: return "Saç hazırlanıyor"
            case .avatar: return "Avatar hazırlanıyor"
            }
        }

        /// The same step once it is over.
        var doneTitle: String {
            switch self {
            case .video: return "Video incelendi"
            case .photos: return "Kareler hazırlandı"
            case .face: return "Yüz bulundu"
            case .cameras: return "Kameranın yolu bulundu"
            case .surface: return "Başın yüzeyi ölçüldü"
            case .shape: return "Yüz şekli oturtuldu"
            case .texture: return "Cilt dokusu hazırlandı"
            case .hair: return "Saç hazırlandı"
            case .avatar: return "Avatar hazır"
            }
        }

        /// Roughly how long the step takes on an iPhone 13 (seconds), for the progress bar: as measured with
        /// three photos, and scaled for more (reading, finding the face and baking go by the photo).
        func expectedSeconds(shots: Int = 3, video: Double = 0) -> Double {
            let more = Double(max(shots, 2)) / 3
            if video > 0 {
                switch self {
                case .video: return 2 + 0.12 * video
                case .photos: return 18
                case .cameras: return 12
                case .surface: return 20
                case .shape: return 2
                case .hair: return 25
                default: return 10
                }
            }
            switch self {
            case .cameras, .surface, .video: return 0
            case .photos: return 0.9 * more
            case .face: return 0.6 * more
            case .shape: return 0.4 * (0.5 + 0.5 * more)
            case .texture: return (shots > 3 ? 3.5 : 5.0) * more          // three photos: taken 65 mm round the face (5.1 s measured); more: 50 mm, in two bands
            case .hair: return 1.2 * more
            case .avatar: return 0.1
            }
        }
    }

    /// useNormals: also predict surface normals from each photo with the DAViD model and give them to the fit.
    /// Off, and the model is not in the app: with a depth map for every shot the normals add nothing that could
    /// be measured (README, "Derinlik varken DAViD gerekli mi?"), and the model is 216 MB and 1.7 s. It only
    /// has an effect in a build that bundles david_normal.mlpackage again.
    static func run(folder: URL, useNormals: Bool = false, useDepth: Bool = true, bakeTexture: Bool = true,
                    renderCheck: Bool = false, videoProgress: ((Double) -> Void)? = nil, progress: ((Step) -> Void)? = nil) throws -> Outcome {
        var outcome = Outcome()
        let filmed = FilmInfo.load(folder) != nil
        if filmed {
            progress?(.video)
            let looked = try VideoFrames.look(session: folder, progress: videoProgress)
            if let film = FilmInfo.load(folder), !UserDefaults.standard.bool(forKey: "threeframes") {
                do {
                    var made = try HeadMaker.make(session: folder, film: film, looked: looked, progress: progress)
                    made.stages = looked.report.stages.map { StageTime(name: $0.name, seconds: $0.seconds) } + made.stages
                    return made
                } catch {
                    // Kept with the avatar (timings.json): on a phone no one sees what is printed, and why an avatar came out without hair could not be told.
                    outcome.stages.append(StageTime(name: "Bütün videodan olmadı: \(error.localizedDescription)", seconds: 0))
                    print("HEAD not from the whole video (\(error.localizedDescription)); from three frames instead")
                }
            }
            let report = try VideoFrames.choose(session: folder, from: looked)
            outcome.stages = report.stages.map { StageTime(name: $0.name, seconds: $0.seconds) } + outcome.stages
            print(String(format: "FILM %d pictures looked at, %d with a face; focal %.0f (%@); %@", report.looked, report.withFace, report.focal, report.lens, report.photos.joined(separator: ", ")))
        }
        progress?(.photos)
        var clock = CFAbsoluteTimeGetCurrent()
        func lap(_ name: String) {
            let now = CFAbsoluteTimeGetCurrent()
            outcome.stages.append(StageTime(name: name, seconds: now - clock))
            clock = now
        }

        // 1. Read the session.
        let files = try FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil)
        let metas = files.filter { $0.pathExtension == "json" }.sorted { $0.lastPathComponent < $1.lastPathComponent }
        var shots: [Shot] = []
        for meta in metas {
            guard let info = try? JSONDecoder().decode(ShotInfo.self, from: Data(contentsOf: meta)) else { continue }
            shots.append(try load(info: info, name: meta.deletingPathExtension().lastPathComponent, folder: folder))
        }
        guard shots.count >= 2 else { throw Failure.message("En az iki çekim gerekli (\(shots.count) bulundu).") }
        lap("Çekimleri okuma")

        // 2. Face landmarks.
        progress?(.face)
        guard let model = Bundle.main.path(forResource: "face_landmarker", ofType: "task") else {
            throw Failure.message("face_landmarker.task uygulama paketinde yok.")
        }
        let options = FaceLandmarkerOptions()
        options.baseOptions.modelAssetPath = model
        options.runningMode = .image
        options.numFaces = 1
        options.minFaceDetectionConfidence = 0.3
        options.minFacePresenceConfidence = 0.3
        let landmarker = try FaceLandmarker(options: options)
        lap("Yüz modeli yükleme")
        // A shot in which the face is not found (turned too far, cut off by the frame) is left out rather than
        // stopping everything: the others still make the avatar, as long as two are left.
        var found: [Shot] = []
        for var shot in shots {
            let result = try landmarker.detect(image: MPImage(uiImage: UIImage(cgImage: shot.image)))
            guard let face = result.faceLandmarks.first, face.count == Int(AVC_LANDMARKS) else {
                outcome.leftOut.append(shot.name)
                print("\(shot.name): no face found, left out")
                continue
            }
            shot.landmarks = face.flatMap { [$0.x * Float(shot.width), $0.y * Float(shot.height)] }
            found.append(shot)
        }
        guard found.count >= 2 else {
            throw Failure.message("\(outcome.leftOut.joined(separator: ", ")): yüz bulunamadı.")
        }
        lap("Yüz noktaları (\(shots.count) çekim)")
        shots = found
        let reach = textureReach(shots: shots.count)
        let wide = reach > faceReach + 0.001
        outcome.textureReach = reach

        // 3. Facial skin in each photo: no hair, glasses, clothing or background.
        if let maskModel = Bundle.main.path(forResource: "selfie_multiclass", ofType: "tflite") {
            let maskOptions = ImageSegmenterOptions()
            maskOptions.baseOptions.modelAssetPath = maskModel
            maskOptions.runningMode = .image
            maskOptions.shouldOutputConfidenceMasks = true
            maskOptions.shouldOutputCategoryMask = false
            let segmenter = try ImageSegmenter(options: maskOptions)
            for i in shots.indices {
                if let masks = try segmenter.segment(image: MPImage(uiImage: UIImage(cgImage: shots[i].image))).confidenceMasks, masks.count > 3 {
                    let m = masks[3]                 // 0 background, 1 hair, 2 body skin, 3 face skin, 4 clothes, 5 others
                    shots[i].skin = Array(UnsafeBufferPointer(start: m.float32Data, count: m.width * m.height))
                    shots[i].skinWidth = m.width
                    shots[i].skinHeight = m.height
                    let hair = masks[1]
                    shots[i].hair = Array(UnsafeBufferPointer(start: hair.float32Data, count: hair.width * hair.height))
                    shots[i].hairWidth = hair.width
                    shots[i].hairHeight = hair.height
                    let body = masks[2]
                    if body.width == m.width, body.height == m.height {
                        shots[i].body = Array(UnsafeBufferPointer(start: body.float32Data, count: body.width * body.height))
                    }
                }
            }
            lap("Cilt maskesi (\(shots.count) çekim)")
        }

        // 4. Surface normals of the face in each photo (only when asked for and the model is in the app).
        var usedNormals = false
        progress?(.shape)
        if useNormals, let modelURL = Bundle.main.url(forResource: "david_normal", withExtension: "mlmodelc") {
            let configuration = MLModelConfiguration()
            configuration.computeUnits = .all
            let normalModel = try MLModel(contentsOf: modelURL, configuration: configuration)
            lap("Normal modelini yükleme")
            for i in shots.indices { try estimateNormals(&shots[i], model: normalModel) }
            usedNormals = true
            lap("Yüzey normalleri (\(shots.count) çekim)")
        }

        // 5. Fit.
        guard let templatePath = Bundle.main.path(forResource: "template_ict", ofType: "pack") else {
            throw Failure.message("template_ict.pack uygulama paketinde yok.")
        }
        var error = [CChar](repeating: 0, count: 256)
        guard let template = avc_template_load(templatePath, &error, error.count) else {
            throw Failure.message("Şablon okunamadı: \(String(cString: error))")
        }
        defer { avc_template_free(template) }
        lap("Şablonu yükleme")

        // The C views point into Swift arrays; keep those alive and pinned for the call.
        let landmarkBuffers = shots.map { UnsafeMutablePointer<Float>.allocate(capacity: $0.landmarks.count) }
        let depthBuffers: [UnsafeMutablePointer<Float>?] = shots.map { shot in
            guard useDepth, let depth = shot.depth else { return nil }
            let p = UnsafeMutablePointer<Float>.allocate(capacity: depth.count)
            p.initialize(from: depth, count: depth.count)
            return p
        }
        func pinned(_ values: [Float]?) -> UnsafeMutablePointer<Float>? {
            guard let values, !values.isEmpty else { return nil }
            let p = UnsafeMutablePointer<Float>.allocate(capacity: values.count)
            p.initialize(from: values, count: values.count)
            return p
        }
        let normalBuffers = shots.map { pinned($0.normals) }
        let maskBuffers = shots.map { $0.normals == nil ? nil : pinned($0.normalMask) }
        defer {
            landmarkBuffers.forEach { $0.deallocate() }
            depthBuffers.forEach { $0?.deallocate() }
            normalBuffers.forEach { $0?.deallocate() }
            maskBuffers.forEach { $0?.deallocate() }
        }
        var views: [avc_view] = []
        for (i, shot) in shots.enumerated() {
            landmarkBuffers[i].initialize(from: shot.landmarks, count: shot.landmarks.count)
            var v = avc_view()
            v.width = Int32(shot.width)
            v.height = Int32(shot.height)
            v.fx = shot.K[0]; v.fy = shot.K[1]; v.cx = shot.K[2]; v.cy = shot.K[3]
            v.landmarks = UnsafePointer(landmarkBuffers[i])
            v.n_scale = 1
            if let normals = normalBuffers[i] {
                v.normals = UnsafePointer(normals)
                v.normal_mask = maskBuffers[i].map { UnsafePointer($0) }
                v.nw = Int32(normalSide)
                v.nh = Int32(normalSide)
                v.n_origin_x = shot.normalOrigin.x
                v.n_origin_y = shot.normalOrigin.y
                v.n_scale = shot.normalScale
            }
            if let depth = depthBuffers[i] {
                v.depth = UnsafePointer(depth)
                v.dw = Int32(shot.depthWidth)
                v.dh = Int32(shot.depthHeight)
                v.dfx = shot.depthK[0]; v.dfy = shot.depthK[1]; v.dcx = shot.depthK[2]; v.dcy = shot.depthK[3]
            }
            views.append(v)
        }
        var fitOptions = avc_default_options()
        var result = avc_result()
        let status = avc_fit(template, &views, Int32(views.count), &fitOptions, &result, &error, error.count)
        guard status == 0 else { throw Failure.message("Oturtma başarısız: \(String(cString: error))") }
        defer { avc_result_free(&result) }
        outcome.stages.append(StageTime(name: "Oturtma", seconds: result.seconds_fit))
        if result.seconds_refine > 0 {
            outcome.stages.append(StageTime(name: "Yüzey düzeltmesi (derinlik)", seconds: result.seconds_refine))
        }
        clock = CFAbsoluteTimeGetCurrent()

        // 6. Keep inputs and result next to the capture, for checking on the Mac.
        let saved = folder.appendingPathComponent(useDepth ? "device_fit.pack" : "device_fit_photo.pack")
        if avc_save_capture(saved.path, &views, Int32(views.count), &result, &error, error.count) == 0 {
            outcome.savedTo = saved
        }
        lap("Sonucu kaydetme")

        // 7. Skin texture from the photos.
        if bakeTexture {
            progress?(.texture)
            let pixelBuffers = shots.map { shot -> UnsafeMutablePointer<UInt8> in
                let p = UnsafeMutablePointer<UInt8>.allocate(capacity: shot.rgba.count)
                p.initialize(from: shot.rgba, count: shot.rgba.count)
                return p
            }
            // Further round the face than the face itself, the neck (the segmenter's "body skin") is skin too.
            let skinBuffers = shots.map { shot -> UnsafeMutablePointer<Float>? in
                guard wide, shot.body.count == shot.skin.count, !shot.skin.isEmpty else { return pinned(shot.skin) }
                return pinned(zip(shot.skin, shot.body).map { min($0 + $1, 1) })
            }
            let hairBuffers = shots.map { pinned($0.hair) }
            defer {
                pixelBuffers.forEach { $0.deallocate() }
                skinBuffers.forEach { $0?.deallocate() }
                hairBuffers.forEach { $0?.deallocate() }
            }
            var textureViews: [avc_texture_view] = []
            for (i, shot) in shots.enumerated() {
                var tv = avc_texture_view()
                tv.width = Int32(shot.width)
                tv.height = Int32(shot.height)
                tv.fx = shot.K[0]; tv.fy = shot.K[1]; tv.cx = shot.K[2]; tv.cy = shot.K[3]
                tv.R = UnsafePointer(result.rotations + 9 * i)
                tv.t = UnsafePointer(result.translations + 3 * i)
                tv.pixels = UnsafePointer(pixelBuffers[i])
                tv.channels = 4
                tv.landmarks = UnsafePointer(landmarkBuffers[i])
                if let skin = skinBuffers[i] {
                    tv.skin_mask = UnsafePointer(skin)
                    tv.mw = Int32(shot.skinWidth)
                    tv.mh = Int32(shot.skinHeight)
                }
                if let hair = hairBuffers[i] {
                    tv.hair_mask = UnsafePointer(hair)
                    tv.hw = Int32(shot.hairWidth)
                    tv.hh = Int32(shot.hairHeight)
                }
                textureViews.append(tv)
            }
            var textureOptions = avc_default_texture_options()
            textureOptions.reach = reach
            if wide { textureOptions.below_chin = belowChin }
            textureOptions.detail_sigma = textureDetail(shots: shots.count)
            var texture = avc_texture()
            guard avc_bake_texture(template, result.points, &textureViews, Int32(textureViews.count), &textureOptions, &texture,
                                   &error, error.count) == 0 else {
                throw Failure.message("Doku pişirilemedi: \(String(cString: error))")
            }
            defer { avc_texture_free(&texture) }
            outcome.textureCoverage = Double(texture.coverage)
            lap("Doku pişirme")
            let size = Int(texture.size)
            let data = Data(bytes: texture.rgb, count: size * size * 3)
            if let provider = CGDataProvider(data: data as CFData),
               let image = CGImage(width: size, height: size, bitsPerComponent: 8, bitsPerPixel: 24, bytesPerRow: size * 3,
                                   space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.none.rawValue),
                                   provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent) {
                let url = folder.appendingPathComponent(useDepth ? "device_texture.png" : "device_texture_photo.png")
                if let destination = CGImageDestinationCreateWithURL(url as CFURL, "public.png" as CFString, 1, nil) {
                    CGImageDestinationAddImage(destination, image, nil)
                    CGImageDestinationFinalize(destination)
                }
            }
            lap("Dokuyu kaydetme")

            // 8. The avatar as the renderer draws it: positions, normals, texture and its job lines. (The hair's step
            // begins here on the screen: the hair is added to these files, and writing them takes a tenth of a second.)
            let wantsHair = !filmed && (UserDefaults.standard.object(forKey: "hair") == nil || UserDefaults.standard.bool(forKey: "hair"))
                && shots.allSatisfy { !$0.hair.isEmpty && !$0.skin.isEmpty }
            progress?(wantsHair ? .hair : .avatar)
            let avatarFolder = folder.appendingPathComponent(useDepth ? "avatar" : "avatar_photo")
            try FileManager.default.createDirectory(at: avatarFolder, withIntermediateDirectories: true)
            var iris = [Float](repeating: 0, count: 3)
            avc_iris_color(&textureViews, Int32(textureViews.count), &iris)
            var tone = [texture.skin_tone.0, texture.skin_tone.1, texture.skin_tone.2]
            guard let resources = Bundle.main.resourcePath,
                  avc_write_avatar(template, result.points, texture.rgb, texture.size, &tone, &iris, resources, avatarFolder.path,
                                   &error, error.count) == 0 else {
                throw Failure.message("Avatar yazılamadı: \(String(cString: error))")
            }
            // The person's own iris and the colour of the white of their eyes, from the front photo.
            var irisRead: Int32 = 0
            guard avc_add_eyes(template, result.points, &textureViews, Int32(textureViews.count), avatarFolder.path, &irisRead,
                               &error, error.count) == 0 else {
                throw Failure.message("Gözler yazılamadı: \(String(cString: error))")
            }
            print("eyes: \(irisRead == 1 ? "iris read from the photo" : "too little of the eyes shows; an iris is painted")")
            lap("Avatar dosyalarını yazma")

            // 8a. The person's own skin grain where no photo reached: the neck, the shoulders, the back of the head
            // (avatar_core_avatar.h, avc_add_skin_grain). The avatar does not depend on it: when it fails, that skin
            // keeps its flat tone.
            var grainReport = avc_skin_grain_report()
            if avc_add_skin_grain(&texture, nil, resources, avatarFolder.path, &grainReport, &error, error.count) == 0 {
                print(grainReport.laid == 1
                      ? String(format: "skin grain: from %d texels of plain forehead skin, %d patches, over %d + %d texels in %.2f s",
                               grainReport.plain_texels, grainReport.patches, grainReport.face_texels, grainReport.back_texels, grainReport.seconds)
                      : "skin grain: too little plain forehead skin; the flat tone stays")
            } else {
                print("skin grain: \(String(cString: error))")
            }
            lap("Deri dokusu")

            // 8b. The person's own hair, from the same photos, masks and depth maps (avatar_core_hair.h): a shell over
            // the scalp and, where the hair hangs down, a curtain round the neck. The avatar does not depend on it:
            // when it fails, the avatar stays as it is, without hair. `-hair 0` at launch leaves it out.
            if wantsHair {
                let faceBuffers = shots.map { pinned($0.skin) }
                let bodyBuffers = shots.map { pinned($0.body) }
                defer {
                    faceBuffers.forEach { $0?.deallocate() }
                    bodyBuffers.forEach { $0?.deallocate() }
                }
                var hairViews: [avc_hair_view] = []
                for (i, shot) in shots.enumerated() {
                    var hv = avc_hair_view()
                    hv.width = Int32(shot.width)
                    hv.height = Int32(shot.height)
                    hv.fx = shot.K[0]; hv.fy = shot.K[1]; hv.cx = shot.K[2]; hv.cy = shot.K[3]
                    hv.R = UnsafePointer(result.rotations + 9 * i)
                    hv.t = UnsafePointer(result.translations + 3 * i)
                    hv.pixels = UnsafePointer(pixelBuffers[i])
                    hv.channels = 4
                    hv.landmarks = UnsafePointer(landmarkBuffers[i])
                    hv.hair_mask = hairBuffers[i].map { UnsafePointer($0) }
                    hv.hw = Int32(shot.hairWidth)
                    hv.hh = Int32(shot.hairHeight)
                    hv.face_mask = faceBuffers[i].map { UnsafePointer($0) }
                    hv.fw = Int32(shot.skinWidth)
                    hv.fh = Int32(shot.skinHeight)
                    if let body = bodyBuffers[i] {
                        hv.body_mask = UnsafePointer(body)
                        hv.bw = Int32(shot.skinWidth)
                        hv.bh = Int32(shot.skinHeight)
                    }
                    if let depth = depthBuffers[i] {
                        hv.depth = UnsafePointer(depth)
                        hv.dw = Int32(shot.depthWidth)
                        hv.dh = Int32(shot.depthHeight)
                    }
                    hairViews.append(hv)
                }
                var hairOptions = avc_default_hair_options()
                var hairReport = avc_hair_report()
                if avc_add_hair(template, result.points, &hairViews, Int32(hairViews.count), &hairOptions, avatarFolder.path, &hairReport,
                                &error, error.count) == 0 {
                    outcome.hair = hairReport.made == 0 ? "yok" : hairReport.curtain == 1 ? "kabuk ve perde" : "kabuk"
                    print(String(format: "hair: %@; on %d of the head's %d vertices, measured on %d; typical %.1f mm, most %.1f mm; %d + %d triangles; %.2f s",
                                 outcome.hair, hairReport.hair_vertices, hairReport.head_vertices, hairReport.measured_vertices, hairReport.typical_mm,
                                 hairReport.most_mm, hairReport.shell_triangles, hairReport.curtain_triangles, hairReport.seconds))
                } else {
                    print("hair: failed (\(String(cString: error))); the avatar is left without hair")
                }
                lap("Saç (\(outcome.hair))")
                progress?(.avatar)
            }
            outcome.avatarFolder = avatarFolder

            // 9. Draw it once off screen, as a check that can be compared with the Mac's picture.
            if renderCheck {
                let sheet = try AvatarScene.testSheet(avatarFolder: avatarFolder)
                lap("Çizim (3 kare, 640 px)")
                AvatarScene.savePNG(rgba: sheet.pixels, width: sheet.width, height: sheet.height,
                                    to: folder.appendingPathComponent(useDepth ? "device_render.png" : "device_render_photo.png"))
                lap("Çizimi kaydetme")
            }
        }

        var sum = 0.0
        for m in 0..<Int(result.mode_count) { sum += result.coefficients[m] * result.coefficients[m] }
        outcome.coefficientRMS = (sum / Double(max(result.mode_count, 1))).squareRoot()
        outcome.vertexCount = Int(result.vertex_count)
        outcome.shots = shots.count
        outcome.withDepth = useDepth && shots.contains { $0.depth != nil }
        outcome.withNormals = usedNormals
        return outcome
    }

    // MARK: - Surface normals

    /// Runs the normal model on a square around the face and keeps its answer for facial skin.
    private static func estimateNormals(_ shot: inout Shot, model: MLModel) throws {
        let n = normalSide, w = shot.width, h = shot.height
        var lo = (x: Float.greatestFiniteMagnitude, y: Float.greatestFiniteMagnitude), hi = (x: -Float.greatestFiniteMagnitude, y: -Float.greatestFiniteMagnitude)
        for i in stride(from: 0, to: shot.landmarks.count, by: 2) {
            lo = (min(lo.x, shot.landmarks[i]), min(lo.y, shot.landmarks[i + 1]))
            hi = (max(hi.x, shot.landmarks[i]), max(hi.y, shot.landmarks[i + 1]))
        }
        let extent = Double(max(hi.x - lo.x, hi.y - lo.y)) * normalMargin
        let x0 = (Double(lo.x + hi.x) / 2 - extent / 2).rounded(), y0 = (Double(lo.y + hi.y) / 2 - extent / 2).rounded()
        let side = extent.rounded()
        let step = side / Double(n)                 // photo pixels per model pixel

        // The crop, resampled to the model's size: plain bilinear, edge pixels repeated outside the photo.
        let input = try MLMultiArray(shape: [1, 3, NSNumber(value: n), NSNumber(value: n)], dataType: .float32)
        let dst = input.dataPointer.bindMemory(to: Float.self, capacity: 3 * n * n)
        var inside = [Float](repeating: 0, count: n * n)
        shot.rgba.withUnsafeBufferPointer { px in
            for j in 0..<n {
                let sy = (Double(j) + 0.5) * step - 0.5 + y0
                let cy = min(max(sy, 0), Double(h - 1))
                let yA = Int(cy), yB = min(yA + 1, h - 1)
                let fy = Float(cy - Double(yA))
                for i in 0..<n {
                    let sx = (Double(i) + 0.5) * step - 0.5 + x0
                    let cx = min(max(sx, 0), Double(w - 1))
                    let xA = Int(cx), xB = min(xA + 1, w - 1)
                    let fx = Float(cx - Double(xA))
                    if sx >= -0.5 && sx <= Double(w) - 0.5 && sy >= -0.5 && sy <= Double(h) - 0.5 { inside[j * n + i] = 1 }
                    let p00 = (yA * w + xA) * 4, p01 = (yA * w + xB) * 4, p10 = (yB * w + xA) * 4, p11 = (yB * w + xB) * 4
                    for c in 0..<3 {                // the model wants blue, green, red, each 0..1
                        let top = Float(px[p00 + 2 - c]) * (1 - fx) + Float(px[p01 + 2 - c]) * fx
                        let bottom = Float(px[p10 + 2 - c]) * (1 - fx) + Float(px[p11 + 2 - c]) * fx
                        dst[c * n * n + j * n + i] = (top * (1 - fy) + bottom * fy) / 255
                    }
                }
            }
        }
        let output = try model.prediction(from: MLDictionaryFeatureProvider(dictionary: ["image": input]))
        guard let raw = output.featureValue(for: "normals")?.multiArrayValue else {
            throw Failure.message("Normal modeli çıktı vermedi.")
        }
        let values = MLShapedArray<Float>(converting: raw).scalars       // (1,3,n,n), whatever precision the model ran in
        guard values.count == 3 * n * n else { throw Failure.message("Normal modeli beklenmeyen boyutta çıktı verdi.") }

        // Facial skin only.
        let skin: (data: [Float], width: Int, height: Int)? = shot.skin.isEmpty ? nil : (shot.skin, shot.skinWidth, shot.skinHeight)
        var normals = [Float](repeating: 0, count: n * n * 3)
        var mask = [Float](repeating: 0, count: n * n)
        for j in 0..<n {
            for i in 0..<n {
                let k = j * n + i
                let x = values[k], y = values[n * n + k], z = values[2 * n * n + k]
                let length = (x * x + y * y + z * z).squareRoot()
                // The model's axes to the camera's: x right, y down, z away from the camera.
                normals[3 * k] = x / max(length, 1e-8)
                normals[3 * k + 1] = -y / max(length, 1e-8)
                normals[3 * k + 2] = -z / max(length, 1e-8)
                var trust: Float = (length > 0.5 ? 1 : 0) * inside[k]
                if trust > 0, let skin {
                    let u = ((Double(i) + 0.5) * step + x0) / Double(w) * Double(skin.width) - 0.5
                    let v = ((Double(j) + 0.5) * step + y0) / Double(h) * Double(skin.height) - 0.5
                    let cu = min(max(u, 0), Double(skin.width - 1)), cv = min(max(v, 0), Double(skin.height - 1))
                    let uA = Int(cu), vA = Int(cv), uB = min(uA + 1, skin.width - 1), vB = min(vA + 1, skin.height - 1)
                    let fu = Float(cu - Double(uA)), fv = Float(cv - Double(vA))
                    let top = skin.data[vA * skin.width + uA] * (1 - fu) + skin.data[vA * skin.width + uB] * fu
                    let bottom = skin.data[vB * skin.width + uA] * (1 - fu) + skin.data[vB * skin.width + uB] * fu
                    trust *= top * (1 - fv) + bottom * fv
                }
                mask[k] = trust
            }
        }
        shot.normals = normals
        shot.normalMask = mask
        shot.normalOrigin = (x0, y0)
        shot.normalScale = Double(n) / side
    }

    // MARK: - Loading one shot

    private static func load(info: ShotInfo, name: String, folder: URL) throws -> Shot {
        let url = folder.appendingPathComponent(info.image)
        guard let source = CGImageSourceCreateWithURL(url as CFURL, nil),
              let stored = CGImageSourceCreateImageAtIndex(source, 0, nil) else {      // pixel data as stored, no EXIF turn
            throw Failure.message("\(info.image) okunamadı.")
        }
        var w = stored.width, h = stored.height
        let reference = info.referenceWidth > 0 ? Double(info.referenceWidth) : Double(w)
        var K = info.intrinsics.map(Double.init).map { $0 * Double(w) / reference }

        var depth: [Float]?
        var dw = info.depthWidth, dh = info.depthHeight
        var depthK: [Double] = []
        if let file = info.depth, dw > 0, dh > 0,
           let data = try? Data(contentsOf: folder.appendingPathComponent(file)), data.count >= dw * dh * 4 {
            var values = [Float](repeating: 0, count: dw * dh)
            _ = values.withUnsafeMutableBytes { data.copyBytes(to: $0, count: dw * dh * 4) }
            // Unmeasured pixels come as NaN, zero or a huge sentinel value: all become 0.
            for i in values.indices where !(values[i].isFinite && values[i] > 0 && values[i] <= maxDepthMetres) { values[i] = 0 }
            depth = values
            depthK = info.intrinsics.map(Double.init).map { $0 * Double(dw) / reference }
        }

        // The camera tags how the stored pixels must be turned to stand upright.
        let turns = turnsForExif[info.exifOrientation] ?? 0
        for _ in 0..<turns {
            K = [K[1], K[0], K[3], Double(w) - K[2]]
            swap(&w, &h)
            if let current = depth {
                // One quarter turn counter-clockwise: new[i][j] = old[j][oldWidth - 1 - i].
                var turned = [Float](repeating: 0, count: current.count)
                for i in 0..<dw {
                    for j in 0..<dh { turned[i * dh + j] = current[j * dw + (dw - 1 - i)] }
                }
                depth = turned
                depthK = [depthK[1], depthK[0], depthK[3], Double(dw) - depthK[2]]
                swap(&dw, &dh)
            }
        }
        let scale = min(1.0, Double(maxSide) / Double(max(w, h)))
        let outW = Int((Double(w) * scale).rounded()), outH = Int((Double(h) * scale).rounded())
        let (upright, rgba) = try drawUpright(stored, turns: turns, width: outW, height: outH)
        let kx = Double(outW) / Double(w), ky = Double(outH) / Double(h)
        K = [K[0] * kx, K[1] * ky, K[2] * kx, K[3] * ky]
        return Shot(name: name, width: outW, height: outH, image: upright, K: K,
                    depth: depth, depthWidth: dw, depthHeight: dh, depthK: depthK, rgba: rgba)
    }

    /// The stored pixels turned upright (`turns` quarter turns counter-clockwise) and drawn `width` x `height`:
    /// as a picture and as its bytes, row by row, four a pixel.
    static func drawUpright(_ stored: CGImage, turns: Int, width outW: Int, height outH: Int) throws -> (CGImage, [UInt8]) {
        // Draw in the photo's own colour space (iPhone photos are Display P3), so the pixel values
        // stay exactly as stored. The Mac pipeline reads them the same way; neither converts to sRGB.
        let space = stored.colorSpace.flatMap { $0.model == .rgb ? $0 : nil } ?? CGColorSpaceCreateDeviceRGB()
        guard let context = CGContext(data: nil, width: outW, height: outH, bitsPerComponent: 8, bytesPerRow: 0,
                                      space: space, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else {
            throw Failure.message("Görüntü belleği ayrılamadı.")
        }
        context.interpolationQuality = .high
        let W = CGFloat(outW), H = CGFloat(outH)
        switch turns {
        case 1:
            context.translateBy(x: W, y: 0); context.rotate(by: .pi / 2)
            context.draw(stored, in: CGRect(x: 0, y: 0, width: H, height: W))
        case 2:
            context.translateBy(x: W, y: H); context.rotate(by: .pi)
            context.draw(stored, in: CGRect(x: 0, y: 0, width: W, height: H))
        case 3:
            context.translateBy(x: 0, y: H); context.rotate(by: -.pi / 2)
            context.draw(stored, in: CGRect(x: 0, y: 0, width: H, height: W))
        default:
            context.draw(stored, in: CGRect(x: 0, y: 0, width: W, height: H))
        }
        guard let upright = context.makeImage(), let base = context.data else { throw Failure.message("Görüntü çevrilemedi.") }
        var rgba = [UInt8](repeating: 0, count: outW * outH * 4)
        let rowBytes = context.bytesPerRow
        for y in 0..<outH {                                          // the context may pad its rows
            rgba.withUnsafeMutableBytes { $0.baseAddress!.advanced(by: y * outW * 4).copyMemory(from: base.advanced(by: y * rowBytes), byteCount: outW * 4) }
        }
        return (upright, rgba)
    }

    /// A photo as the pipeline takes it in: upright by its EXIF tag and at most `maxSide` on its long side.
    /// What a photo is measured on when the best of several is chosen at capture (PhotoMeter).
    static func uprightPhoto(_ stored: CGImage, exifOrientation: Int) throws -> (image: CGImage, rgba: [UInt8], width: Int, height: Int) {
        let turns = turnsForExif[exifOrientation] ?? 0
        let w = turns % 2 == 0 ? stored.width : stored.height, h = turns % 2 == 0 ? stored.height : stored.width
        let scale = min(1.0, Double(maxSide) / Double(max(w, h)))
        let outW = Int((Double(w) * scale).rounded()), outH = Int((Double(h) * scale).rounded())
        let (image, rgba) = try drawUpright(stored, turns: turns, width: outW, height: outH)
        return (image, rgba, outW, outH)
    }
}
