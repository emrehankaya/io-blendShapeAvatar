import Foundation
import ImageIO
import MediaPipeTasksVision
import UIKit

/// One photo of a session, beside its .jpg: what the fit needs to know of it. (Sessions made before 21 December 2026 were
/// photographed, with a depth map each; since then the photos are frames of a video, VideoFrames.)
struct ShotInfo: Codable {
    let label: String
    let image: String              // JPEG file name
    let depth: String?             // raw Float32 little-endian, row-major, metres; NaN where nothing was measured
    let depthWidth: Int
    let depthHeight: Int
    let intrinsics: [Float]        // fx, fy, cx, cy for the reference dimensions below
    let referenceWidth: Float
    let referenceHeight: Float
    let photoWidth: Int
    let photoHeight: Int
    let depthAccuracy: String      // "absolute" or "relative"
    let depthFiltered: Bool
    let exifOrientation: Int       // as tagged by the camera; pixel data and depth share the sensor's orientation
    let device: String
    let timestamp: String
}

/// What a photo scored (core/include/avatar_core_quality.h says what each number means).
struct PhotoMeasure: Codable {
    let sharpness: Float
    let eyesOpen: Float
    let mouthOpen: Float
    let score: Float
    let faceWidth: Int
}

/// Measures a photo as it will be used: upright and at the size the pipeline works on, with the face
/// landmarks found in it, by the shared code's avc_measure_photo, which also chooses the
/// frames of a video (VideoFrames).
final class PhotoMeter {
    private let landmarker: FaceLandmarker

    init?() {
        guard let model = Bundle.main.path(forResource: "face_landmarker", ofType: "task") else { return nil }
        let options = FaceLandmarkerOptions()
        options.baseOptions.modelAssetPath = model
        options.runningMode = .image
        options.numFaces = 1
        options.minFaceDetectionConfidence = 0.3
        options.minFacePresenceConfidence = 0.3
        guard let made = try? FaceLandmarker(options: options) else { return nil }
        landmarker = made
    }

    /// nil when the photo cannot be read or no face is found in it.
    func measure(jpeg: Data, exifOrientation: Int) -> PhotoMeasure? {
        guard let source = CGImageSourceCreateWithData(jpeg as CFData, nil),
              let stored = CGImageSourceCreateImageAtIndex(source, 0, nil),      // pixel data as stored, no EXIF turn
              let photo = try? AvatarPipeline.uprightPhoto(stored, exifOrientation: exifOrientation),
              let image = try? MPImage(uiImage: UIImage(cgImage: photo.image)),
              let face = try? landmarker.detect(image: image).faceLandmarks.first, face.count == Int(AVC_LANDMARKS) else { return nil }
        let landmarks = face.flatMap { [$0.x * Float(photo.width), $0.y * Float(photo.height)] }
        var quality = avc_photo_quality()
        var error = [CChar](repeating: 0, count: 256)
        guard avc_measure_photo(photo.rgba, Int32(photo.width), Int32(photo.height), 4, landmarks, &quality, &error, error.count) == 0 else { return nil }
        return PhotoMeasure(sharpness: quality.sharpness, eyesOpen: quality.eyes_open, mouthOpen: quality.mouth_open,
                            score: quality.score, faceWidth: Int(quality.face_width))
    }

    /// `-quality <session>` at launch: measures every photo of a session already on the phone and prints the
    /// numbers, to compare with what the Mac gives for the same photos (tools/eval_quality.py). No camera.
    static func printSession(_ session: String) {
        let folder = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent(session)
        guard let meter = PhotoMeter() else { return print("QUALITY error: the face model is missing") }
        let metas = ((try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil)) ?? [])
            .filter { $0.pathExtension == "json" }.sorted { $0.lastPathComponent < $1.lastPathComponent }
        for meta in metas {
            guard let info = try? JSONDecoder().decode(ShotInfo.self, from: Data(contentsOf: meta)),
                  let jpeg = try? Data(contentsOf: folder.appendingPathComponent(info.image)) else { continue }
            let started = CFAbsoluteTimeGetCurrent()
            if let m = meter.measure(jpeg: jpeg, exifOrientation: info.exifOrientation) {
                print(String(format: "QUALITY %@: sharpness %.3f, eyes %.3f, mouth %.3f, score %.3f (face %d px wide; %.0f ms)", info.image,
                             m.sharpness, m.eyesOpen, m.mouthOpen, m.score, m.faceWidth, (CFAbsoluteTimeGetCurrent() - started) * 1000))
            } else {
                print("QUALITY \(info.image): no face found")
            }
        }
        print("QUALITY done")
    }
}
