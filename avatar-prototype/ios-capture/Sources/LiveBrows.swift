import CoreImage
import Foundation
import MediaPipeTasksVision
import NativeCore
import QuartzCore

/// How high each of the person's brows stands, measured in the camera's own picture.
///
/// ARKit's brow values do not tell the two brows apart on every phone: on an iPhone 13 it gave both outer brows
/// the same value whichever brow the person raised, and missed some one-brow raises altogether (a recording of
/// 7 December 2026, README "Kaşlar görüntüden"). So while a face is followed live, the camera's picture goes
/// through MediaPipe's face landmarker about thirty times a second, off the main thread, and the shared core
/// (avc_brow_heights) turns the 478 points into the height of each brow above its own eye. The avatar's
/// controller is given how far that is above the brow's resting height (avc_controller_set_live_brows).
///
/// Everything but the measuring itself happens on the main thread.
final class LiveBrows {
    /// Four heights, in the order of avc_brow_heights: the person's own left brow's outer half, its inner half, the
    /// right brow's outer half, its inner half; each the distance from the eye's corners to the middle of that half
    /// of the brow, as a fraction of the distance between the eyes.
    typealias Heights = [Float]

    /// The latest heights (smoothed a little), and when they were measured (CACurrentMediaTime).
    private(set) var heights: Heights?
    private(set) var measuredAt = 0.0
    /// The heights at which the brows rest; nil for the first second of a session.
    private(set) var rest: Heights?
    /// Goes up with every measurement.
    private(set) var stamp = 0

    /// How far each half of each brow is above where it rests, or nil when the picture has nothing to say right
    /// now (no face found for a third of a second, or the resting heights are not known yet).
    var rise: Heights? {
        guard let heights, let rest, CACurrentMediaTime() - measuredAt < 0.35 else { return nil }
        return zip(heights, rest).map { $0 - $1 }
    }

    private let queue = DispatchQueue(label: "live.brows", qos: .userInteractive)
    private var busy = false
    private var meter: Meter?           // made and used on `queue` only

    // Where the brows rest is not measured at one moment (whatever the brows were doing then would become the
    // rest: in one session a brow's rest came out 0.04 too high, a third of its whole rise) but found from the
    // session itself: the height the brow has been at most often during the last 45 seconds, raises left out
    // (avc_resting_value). Only pictures in which the face is turned to the phone count, ten a second at most.
    private var history: [[Float]] = [[], [], [], []]
    private var historyAt: [Double] = []
    private var restAt = 0.0

    /// Forgets what was measured: the session ended, or the person says that this is their resting face now
    /// ("Nötrle"), and the rest is found anew from here on.
    func reset() {
        heights = nil
        rest = nil
        history = [[], [], [], []]
        historyAt = []
    }

    /// The camera's picture as ARKit gives it (lying on its side); frontal: the face is turned to the phone.
    /// Returns at once; a picture that arrives while the last one is still being measured is dropped.
    func offer(_ picture: CVPixelBuffer, frontal: Bool) {
        guard !busy else { return }
        busy = true
        queue.async { [weak self] in
            guard let self else { return }
            if self.meter == nil { self.meter = Meter() }
            let found = self.meter?.measure(CIImage(cvPixelBuffer: picture))
            DispatchQueue.main.async {
                self.busy = false
                if let found { self.took(found, frontal: frontal) }
            }
        }
    }

    private func took(_ found: Heights, frontal: Bool) {
        let now = CACurrentMediaTime()
        if let last = heights, now - measuredAt < 0.35 {
            // The points tremble by a few thousandths from one picture to the next; follow them with a lag of 0.06 s.
            let k = Float(1 - exp(-(now - measuredAt) / 0.06))
            heights = zip(last, found).map { $0 + k * ($1 - $0) }
        } else {
            heights = found
        }
        measuredAt = now
        stamp &+= 1
        if frontal, now - (historyAt.last ?? 0) >= 0.1 {
            historyAt.append(now)
            for k in 0..<4 { history[k].append(found[k]) }
            while let first = historyAt.first, now - first > 45 {
                historyAt.removeFirst()
                for k in 0..<4 { history[k].removeFirst() }
            }
        }
        if historyAt.count >= 10, rest == nil || now - restAt >= 1 {
            let found = history.map { CoreChoice.swift ? restingValue($0) : avc_resting_value($0, Int32($0.count)) }
            // Half of the way to the new value each second, so that the avatar's brows do not jump.
            rest = rest.map { zip($0, found).map { $0 + 0.5 * ($1 - $0) } } ?? found
            restAt = now
        }
    }

    /// MediaPipe's face landmarker on one picture after another, and the brows' heights from its points.
    final class Meter {
        private let landmarker: FaceLandmarker?
        private let context = CIContext()
        private var buffer: CVPixelBuffer?
        private var clock = 0
        /// The picture last handed to the landmarker (upright, 480 wide), for checking.
        private(set) var lastPicture: CIImage?

        init() {
            guard let model = Bundle.main.path(forResource: "face_landmarker", ofType: "task") else {
                print("LIVE brows: face_landmarker.task is not in the app")
                landmarker = nil
                return
            }
            let options = FaceLandmarkerOptions()
            options.baseOptions.modelAssetPath = model
            options.runningMode = .video        // follows the face from one picture to the next: faster and steadier
            options.numFaces = 1
            options.minFaceDetectionConfidence = 0.3
            options.minFacePresenceConfidence = 0.3
            options.minTrackingConfidence = 0.3
            landmarker = try? FaceLandmarker(options: options)
            if landmarker == nil { print("LIVE brows: the face landmarker could not be made") }
        }

        /// picture: as the front camera's sensor gives it, lying on its side. nil when no face is found.
        func measure(_ picture: CIImage) -> Heights? {
            guard let landmarker else { return nil }
            // Upright and 480 wide: the landmarker looks for an upright face, and needs no more.
            var upright = picture.oriented(.right)
            let scale = 480 / upright.extent.width
            upright = upright.transformed(by: CGAffineTransform(scaleX: scale, y: scale))
            upright = upright.transformed(by: CGAffineTransform(translationX: -upright.extent.minX, y: -upright.extent.minY))
            let width = 480, height = Int(upright.extent.height.rounded())
            if buffer == nil || CVPixelBufferGetHeight(buffer!) != height {
                var made: CVPixelBuffer?
                let attributes: [CFString: Any] = [kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary,
                                                   kCVPixelBufferCGImageCompatibilityKey: true, kCVPixelBufferCGBitmapContextCompatibilityKey: true]
                CVPixelBufferCreate(kCFAllocatorDefault, width, height, kCVPixelFormatType_32BGRA, attributes as CFDictionary, &made)
                buffer = made
            }
            guard let buffer else { return nil }
            context.render(upright, to: buffer, bounds: CGRect(x: 0, y: 0, width: width, height: height), colorSpace: CGColorSpaceCreateDeviceRGB())
            lastPicture = upright
            clock += 33                         // the landmarker only wants its pictures' times to go up
            guard let image = try? MPImage(pixelBuffer: buffer),
                  let result = try? landmarker.detect(videoFrame: image, timestampInMilliseconds: clock),
                  let face = result.faceLandmarks.first, face.count == 478 else { return nil }
            // x, y and z in pixels (MediaPipe gives z in the picture's widths).
            var points = [Float](repeating: 0, count: 478 * 3)
            for (i, p) in face.enumerated() {
                points[3 * i] = p.x * Float(width)
                points[3 * i + 1] = p.y * Float(height)
                points[3 * i + 2] = p.z * Float(width)
            }
            if CoreChoice.swift { return browHeights(landmarksXYZ: points) }
            var out: [Float] = [0, 0, 0, 0]
            guard avc_brow_heights(points, &out) == 0 else { return nil }
            return out
        }
    }

    /// `-browcheck <recording folder | latest>`: measures the brows in the camera pictures of a saved recording
    /// (Documents/Kayitlar/canli_…/pictures), with the code the live face uses and without the camera, and writes
    /// brows_check.json (seconds, the four heights, milliseconds per picture) and the first picture as the landmarker
    /// was given it into the recording's folder, for comparing with the Mac.
    static func check(recording name: String) {
        let root = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("Kayitlar")
        var folder = root.appendingPathComponent(name)
        if name == "latest" {
            let all = ((try? FileManager.default.contentsOfDirectory(atPath: root.path)) ?? []).filter { $0.hasPrefix("canli_") }.sorted()
            guard let last = all.last(where: { FileManager.default.fileExists(atPath: root.appendingPathComponent($0).appendingPathComponent("pictures").path) }) else {
                print("BROWCHECK no recording with pictures in Documents/Kayitlar")
                return
            }
            folder = root.appendingPathComponent(last)
        }
        guard let meta = (try? JSONSerialization.jsonObject(with: Data(contentsOf: folder.appendingPathComponent("meta.json")))) as? [String: Any],
              let pictures = meta["pictures"] as? [String: Any], let seconds = pictures["seconds"] as? [Double] else {
            print("BROWCHECK \(folder.lastPathComponent) has no pictures")
            return
        }
        let meter = Meter()
        var rows: [[String: Any]] = []
        var found = 0, spent = 0.0
        for (i, t) in seconds.enumerated() {
            guard let picture = CIImage(contentsOf: folder.appendingPathComponent("pictures").appendingPathComponent(String(format: "p_%04d.jpg", i))) else { continue }
            let began = CACurrentMediaTime()
            let heights = meter.measure(picture)
            let took = CACurrentMediaTime() - began
            if i > 0 { spent += took }
            if heights != nil { found += 1 }
            rows.append(["seconds": t, "heights": heights.map { $0.map(Double.init) } ?? [], "ms": took * 1000])
            if i == 0, let shown = meter.lastPicture,
               let jpeg = CIContext().jpegRepresentation(of: shown, colorSpace: CGColorSpaceCreateDeviceRGB()) {
                try? jpeg.write(to: folder.appendingPathComponent("brows_check.jpg"))
            }
        }
        try? JSONSerialization.data(withJSONObject: ["rows": rows]).write(to: folder.appendingPathComponent("brows_check.json"))
        print(String(format: "BROWCHECK %@: a face in %d of %d pictures, %.1f ms a picture after the first; wrote brows_check.json",
                     folder.lastPathComponent, found, seconds.count, spent * 1000 / Double(max(seconds.count - 1, 1))))
    }
}
