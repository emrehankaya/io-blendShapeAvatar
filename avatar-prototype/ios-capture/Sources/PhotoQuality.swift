import Foundation
import ImageIO
import MediaPipeTasksVision
import UIKit

/// What a photo scored (core/include/avatar_core_quality.h says what each number means).
struct PhotoMeasure: Codable {
    let sharpness: Float
    let eyesOpen: Float
    let mouthOpen: Float
    let score: Float
    let faceWidth: Int
}

/// What was taken at one pose and which photo was kept: one entry of a session's quality.json.
struct BurstRecord: Codable {
    let shot: String                    // the kept photo's name, e.g. "01_on"
    let kept: Int                       // which of the candidates it was, from 0
    let candidates: [PhotoMeasure?]     // in the order taken; null where no face was found
    let seconds: Double                 // from the first exposure being asked for to the last photo arriving
}

struct QualityFile: Codable {
    var shots: [BurstRecord]
}

/// Measures a photo as it will be used: upright and at the size the pipeline works on, with the face
/// landmarks found in it, by the shared code's avc_measure_photo. The capture takes a few photos at
/// each pose and keeps the one that scores highest.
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

    /// Which candidate to keep: the highest score, the earliest among equals; the first when no face was found in any.
    static func best(_ measures: [PhotoMeasure?]) -> Int {
        var best = 0
        for (i, m) in measures.enumerated() {
            guard let m else { continue }
            if measures[best] == nil || m.score > measures[best]!.score { best = i }
        }
        return best
    }

    /// Adds one pose's record to the session's quality.json.
    static func record(_ burst: BurstRecord, in folder: URL) {
        let url = folder.appendingPathComponent("quality.json")
        var file = (try? JSONDecoder().decode(QualityFile.self, from: Data(contentsOf: url))) ?? QualityFile(shots: [])
        file.shots.removeAll { $0.shot == burst.shot }
        file.shots.append(burst)
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        try? encoder.encode(file).write(to: url)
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
