import AVFoundation
import SwiftUI
import Vision

/// Where the face is in the camera's live picture and which way the head is turned.
struct FaceReading: Equatable {
    let yaw: Double         // degrees; positive when the person turns to their own left (as in the saved photos)
    let pitch: Double       // degrees; positive when the phone is below eye level (the person looks down at it)
    let roll: Double        // degrees
    let height: Double      // face box height / picture height
    let centerX: Double     // 0 left ... 1 right
    let centerY: Double     // 0 top ... 1 bottom
}

/// What to tell the person before a shot.
enum GuideAdvice: Equatable {
    case unavailable            // no live measurement on this device: the oval is only a drawing
    case noFace
    case adjust(String)
    case good

    var text: String {
        switch self {
        case .unavailable: return "Yüzünüzü dairenin içine getirip elle çekin"
        case .noFace: return "Yüzünüzü dairenin içine getirin"
        case .adjust(let what): return what
        case .good: return "Böyle kalın"
        }
    }
}

/// Live guidance during capture: Apple's face detector (Vision) on the camera's video frames,
/// about eight times a second, turned into one piece of advice for the shot being taken.
///
/// The frames arrive as the photos are stored (sensor orientation, not mirrored), and Vision is
/// told so the same way; the thresholds below were chosen on saved capture photos read like that
/// (see the README). The detector's yaw can be several degrees short of the real turn.
final class FaceGuide: NSObject, ObservableObject, AVCaptureVideoDataOutputSampleBufferDelegate {
    @Published private(set) var reading: FaceReading?
    @Published private(set) var readings = 0            // counts every reading, also one equal to the last
    @Published private(set) var available = false

    private let output = AVCaptureVideoDataOutput()
    private let queue = DispatchQueue(label: "camera.guide")
    private var lastRun = 0.0
    private var lastLog = 0.0

    /// Adds the video output to a session that is being configured. False when the session cannot take it.
    func attach(to session: AVCaptureSession) -> Bool {
        guard session.canAddOutput(output) else { return false }
        output.alwaysDiscardsLateVideoFrames = true
        output.setSampleBufferDelegate(self, queue: queue)
        session.addOutput(output)
        if let connection = output.connection(with: .video), connection.isVideoMirroringSupported {
            connection.automaticallyAdjustsVideoMirroring = false
            connection.isVideoMirrored = false          // the same frame as the photo, so "left" means the same
        }
        DispatchQueue.main.async { self.available = true }
        return true
    }

    func captureOutput(_ output: AVCaptureOutput, didOutput sampleBuffer: CMSampleBuffer, from connection: AVCaptureConnection) {
        let now = CACurrentMediaTime()
        guard now - lastRun >= 0.12, let pixels = CMSampleBufferGetImageBuffer(sampleBuffer) else { return }
        lastRun = now
        let request = VNDetectFaceRectanglesRequest()
        // .right = "turn a quarter clockwise to see it upright", the tag the camera puts on its portrait photos.
        try? VNImageRequestHandler(cvPixelBuffer: pixels, orientation: .right).perform([request])
        let face = request.results?.max { $0.boundingBox.height < $1.boundingBox.height }
        let fresh = face.map { f -> FaceReading in
            func degrees(_ v: NSNumber?) -> Double { (v?.doubleValue ?? 0) * 180 / .pi }
            return FaceReading(yaw: degrees(f.yaw), pitch: degrees(f.pitch), roll: degrees(f.roll), height: f.boundingBox.height,
                               centerX: f.boundingBox.midX, centerY: 1 - f.boundingBox.midY)
        }
        if now - lastLog >= 1 {     // once a second, for checking the guidance from a Mac (devicectl --console)
            lastLog = now
            if let r = fresh {
                print(String(format: "GUIDE yaw %.0f pitch %.0f roll %.0f height %.2f centre %.2f,%.2f", r.yaw, r.pitch, r.roll, r.height, r.centerX, r.centerY))
            } else {
                print("GUIDE no face")
            }
        }
        DispatchQueue.main.async {
            self.reading = fresh
            self.readings += 1
        }
    }

    /// How still the face must be between two readings (an eighth of a second apart) to count as holding the pose.
    static func steady(_ a: FaceReading, _ b: FaceReading) -> Bool {
        abs(a.yaw - b.yaw) < 4 && abs(a.pitch - b.pitch) < 4 && abs(a.roll - b.roll) < 4 && abs(a.height - b.height) < 0.03
            && abs(a.centerX - b.centerX) < 0.04 && abs(a.centerY - b.centerY) < 0.04
    }

    /// The advice for a step (0 front, 1 one side, 2 the other side). firstSide is the sign of the yaw
    /// the first side shot was taken at (nil if unknown): the second side has to be the opposite one.
    /// Which side comes first is not checked, so nothing here depends on which way the detector counts as positive.
    static func advice(step: Int, reading: FaceReading?, available: Bool, firstSide: Double? = nil) -> GuideAdvice {
        guard available else { return .unavailable }
        guard let r = reading else { return .noFace }
        if r.height < 0.24 { return .adjust("Biraz yaklaşın") }
        if r.height > 0.50 { return .adjust("Biraz uzaklaşın") }
        if !(0.30...0.70).contains(r.centerX) || !(0.28...0.62).contains(r.centerY) { return .adjust("Yüzünüzü ortalayın") }
        if r.pitch > 18 { return .adjust("Telefonu göz hizasına kaldırın") }
        if r.pitch < -15 { return .adjust("Telefonu biraz indirin") }
        if abs(r.roll) > 15 { return .adjust("Başınızı dik tutun") }
        if step == 0 {
            return abs(r.yaw) > 8 ? .adjust("Kameraya düz bakın") : .good
        }
        var turned = abs(r.yaw)                         // how far towards the side this step asks for
        if step == 2, let firstSide {
            turned = -r.yaw * firstSide
            if turned < -8 { return .adjust("Öbür yana çevirin") }
        }
        if turned < 22 { return .adjust("Biraz daha çevirin") }
        if turned > 45 { return .adjust("Biraz geri dönün") }
        return .good
    }
}
