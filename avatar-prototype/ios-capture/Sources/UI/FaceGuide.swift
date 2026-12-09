import AVFoundation
import CoreImage
import MediaPipeTasksVision
import SwiftUI
import Vision

/// Where the face is in the camera's live picture and which way the head is turned.
struct FaceReading: Equatable {
    let yaw: Double         // degrees, from the face landmarks (TurnMeter); positive when the person turns to their own left
    let pitch: Double       // degrees; positive when the phone is below eye level (the person looks down at it)
    let roll: Double        // degrees
    let height: Double      // face box height / picture height
    let centerX: Double     // 0 left ... 1 right
    let centerY: Double     // 0 top ... 1 bottom
}

/// The three views of a capture, in the order they are taken: the face from the front, turned to one side (seen
/// from about 35 degrees, FaceGuide.targetTurn) and turned to the other side. From 7 to 9 December a capture had five: a further view
/// on each side as well (from 45 degrees or more, the ear showing), which carried the jaw's and the cheek's texture
/// back to the ear. Side by side the avatars of three and of five photos looked nearly the same, and five took
/// about twice as long to take and to make an avatar from, so the capture went back to three (README, "Üç
/// görünüme dönüş"). A sixth view with the chin raised had been tried and dropped before that.
enum CaptureStep: Int, CaseIterable {
    case front, side, otherSide

    var isSide: Bool { self != .front }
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

/// How far the head is turned, from MediaPipe's face landmarks (the pose it works out for its 478 points).
///
/// The capture used to take the turn from Apple's face detector. That reads the same turn differently on the two
/// sides: on one capture's saved photos 20, 31, -29 and -49 for a head seen from 28, 38, -31 and -44 degrees. The
/// landmarks' pose read 24, 36, -33 and -41 there, and stayed within 4 degrees (mostly within 2) of where the
/// camera stood round the head on the 16 side photos of eight other captures. And a photo in which the landmarks
/// are not found is of no use to the avatar anyway, so the guide may as well ask for them.
final class TurnMeter {
    private let landmarker: FaceLandmarker?
    private let context = CIContext()
    private var buffer: CVPixelBuffer?
    private var clock = 0

    init() {
        guard let model = Bundle.main.path(forResource: "face_landmarker", ofType: "task") else {
            print("GUIDE face_landmarker.task is not in the app")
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
        options.outputFacialTransformationMatrixes = true
        landmarker = try? FaceLandmarker(options: options)
        if landmarker == nil { print("GUIDE the face landmarker could not be made") }
    }

    /// picture: as the front camera's sensor gives it and as the photos are stored, lying on its side.
    /// The turn in degrees, positive to the person's own left; nil when no face is found.
    func turn(_ picture: CIImage) -> Double? {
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
        clock += 125                        // the landmarker only wants its pictures' times to go up
        guard let image = try? MPImage(pixelBuffer: buffer),
              let result = try? landmarker.detect(videoFrame: image, timestampInMilliseconds: clock),
              result.faceLandmarks.first?.count == 478,
              let pose = result.facialTransformationMatrixes.first, pose.rows == 4, pose.columns == 4 else { return nil }
        // The face's forward axis in the camera's axes (x to the picture's right, z towards the camera) is the
        // matrix's third column; the matrix is stored a column after another.
        let x = Double(pose.data[8]), z = Double(pose.data[10])
        return atan2(x, z) * 180 / .pi
    }
}

/// Live guidance during capture, about eight times a second on the camera's video frames: Apple's face detector
/// (Vision) for where the face is and how it is tilted, MediaPipe's face landmarks for how far it is turned
/// (TurnMeter), turned into one piece of advice for the shot being taken.
///
/// The frames arrive as the photos are stored (sensor orientation, not mirrored), and both are given them that
/// way; the limits below were chosen on saved capture photos read like that (see the README).
final class FaceGuide: NSObject, ObservableObject, AVCaptureVideoDataOutputSampleBufferDelegate {
    @Published private(set) var reading: FaceReading?
    @Published private(set) var readings = 0            // counts every reading, also one equal to the last
    @Published private(set) var available = false

    private let output = AVCaptureVideoDataOutput()
    private let queue = DispatchQueue(label: "camera.guide")
    private var lastRun = 0.0
    private var lastLog = 0.0
    private lazy var meter = TurnMeter()            // made and used on the guide's queue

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
        // Both have to find the face: the detector's box says where it is, the landmarks how far it is turned.
        let turn = face == nil ? nil : meter.turn(CIImage(cvPixelBuffer: pixels))
        var fresh: FaceReading?
        if let f = face, let turn {
            func degrees(_ v: NSNumber?) -> Double { (v?.doubleValue ?? 0) * 180 / .pi }
            fresh = FaceReading(yaw: turn, pitch: degrees(f.pitch), roll: degrees(f.roll), height: f.boundingBox.height,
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
    ///
    /// The limits are above what the detector does by itself. With a head that does not move at all (ARKit's own
    /// measurement of the same pictures: turn steady to 0.4 degrees) its numbers still step, from one picture to the
    /// next, by up to 2.5 degrees of turn, 4.6 of pitch and 7.8 of roll, 0.027 of the face's height and 0.022 of its
    /// place; more so with the head turned. The first limits (4 degrees for every angle, 0.03 for the height) were
    /// inside that, so the count before a side shot kept starting over although the person stood still.
    static func steady(_ a: FaceReading, _ b: FaceReading) -> Bool {
        abs(a.yaw - b.yaw) < 5 && abs(a.pitch - b.pitch) < 8 && abs(a.roll - b.roll) < 12 && abs(a.height - b.height) < 0.05
            && abs(a.centerX - b.centerX) < 0.05 && abs(a.centerY - b.centerY) < 0.05
    }

    /// The advice for a view. firstSide is the sign of the turn the first side shot was taken at (nil if unknown):
    /// the view after it has to be on the opposite side. Which side comes first is not checked.
    ///
    /// frontYaw: the turn read when the front photo was taken (a face that looks straight at the phone reads as
    /// one to three degrees); turns are counted from there.
    /// holding: the pose was right a moment ago and is being held. Every limit then gives a little, so that a
    /// reading that wavers about a limit does not stop the count.
    /// settled: the person has stood still at this pose for a while (CaptureScreen.settleSeconds). A side view
    /// then counts anywhere in usableTurn: whoever stops short of the gate or past it is not sent back and forth,
    /// the photo is taken where they are.
    ///
    /// The side views allow for what turning the head does to the detector's box, as seen in 30 saved side photos:
    /// it moves towards the side the face points to (centre at 0.32 to 0.66 of the width, 0.21 to 0.71 with the
    /// head turned further; 0.16 to 0.21 in a capture taken at 46 degrees), gets smaller (down to 0.27 of the
    /// height) and is read as tilted (up to 20 degrees for a head held upright).
    /// The turn a side view aims at, in degrees from where the head was at the front shot. The capture screen
    /// shows it as a gate on its ring and the head as a dot, so that everyone's side photos are taken from about
    /// the same angle without anyone having to guess how far to turn. (Until 9 December the rule was a band, 25
    /// to 38 degrees and then 25 to 45, and nothing on the screen said where in it the head was: in the first
    /// real capture of three views the person turned to 46 degrees, waited four seconds and had to come back.)
    static let targetTurn = 35.0
    /// The gate: this far to either side of the target counts as on it (27 to 43 degrees).
    static let gateTurn = 8.0
    /// What a side photo may be taken from at all, for a person who has settled somewhere else: the eight
    /// people's side photos were seen from 21 to 40 degrees, the further views of the captures of five from 45
    /// to 49, and avatars were made from all of them.
    static let usableTurn = 22.0...52.0

    static func advice(step: CaptureStep, reading: FaceReading?, available: Bool, firstSide: Double? = nil,
                       frontYaw: Double = 0, holding: Bool = false, settled: Bool = false) -> GuideAdvice {
        guard available else { return .unavailable }
        guard let r = reading else { return .noFace }
        let side = step.isSide
        let give = holding ? 1.0 : 0.0
        if r.height < (side ? 0.20 : 0.24) - 0.02 * give { return .adjust("Biraz yaklaşın") }
        if r.height > 0.50 + 0.03 * give { return .adjust("Biraz uzaklaşın") }
        // A head turned beyond 38 degrees is given more room to the side, as the further views of a capture of
        // five had: from 0.22 of the width at 38 degrees to 0.12 at 52.
        let beyond = side ? min(max((abs(r.yaw - frontYaw) - 38) / 14, 0), 1) : 0
        let across = (side ? 0.22 - 0.10 * beyond : 0.30) - 0.04 * give
        if !(across...(1 - across)).contains(r.centerX) || !((0.28 - 0.04 * give)...(0.62 + 0.04 * give)).contains(r.centerY) {
            return .adjust("Yüzünüzü ortalayın")
        }
        if r.pitch > 18 + 5 * give { return .adjust("Telefonu göz hizasına kaldırın") }
        if r.pitch < -15 - 5 * give { return .adjust("Telefonu biraz indirin") }
        if abs(r.roll) > (side ? 25 : 15) + 5 * give { return .adjust("Başınızı dik tutun") }
        if step == .front {
            return abs(r.yaw) > 8 + 3 * give ? .adjust("Kameraya düz bakın") : .good
        }
        let yaw = r.yaw - frontYaw
        var turned = abs(yaw)                           // how far towards the side this view asks for
        if step == .otherSide, let firstSide {
            turned = -yaw * firstSide
            if turned < -8 { return .adjust("Öbür yana çevirin") }
        }
        // On the gate, or settled anywhere a photo can be used from.
        let low = settled ? usableTurn.lowerBound : targetTurn - gateTurn - 3 * give
        let high = settled ? usableTurn.upperBound : targetTurn + gateTurn + 3 * give
        if turned < low { return .adjust("Biraz daha çevirin") }
        if turned > high { return .adjust("Biraz geri dönün") }
        return .good
    }
}
