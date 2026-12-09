import AVFoundation
import Combine
import SwiftUI
import UIKit

/// One saved shot: what the Mac pipeline needs to use the photo together with its depth map.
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

/// Front TrueDepth camera: preview, and photo capture with an unfiltered depth map.
final class CameraModel: NSObject, ObservableObject, AVCapturePhotoCaptureDelegate {
    @Published var status = "Kamera hazırlanıyor…"
    @Published var depthAvailable = false
    @Published var shots: [String] = []
    @Published var sessionFolder: URL?
    @Published var isCapturing = false
    @Published var ready = false                // the camera is set up and shots can be taken
    @Published var problem: String?             // why there is no camera (no permission, no TrueDepth camera)
    @Published var captureError: String?        // why the last shot was not saved

    /// Live advice on framing and head angle, from the same session's video frames.
    let guide = FaceGuide()
    private var guideLink: AnyCancellable?

    override init() {
        super.init()
        // A view that watches the camera is redrawn when the guide has something new, too.
        guideLink = guide.objectWillChange.sink { [weak self] _ in self?.objectWillChange.send() }
    }

    /// How many photos are taken at each pose, one after the other; the one that scores highest is kept
    /// (PhotoMeter: sharpness, eyes open, mouth shut). The person holds still until the last has been taken.
    static let burstCount = 3
    /// `-keepburst` at launch: the photos that were not kept stay in the session's "adaylar" folder, for
    /// looking at how the candidates of a pose differ.
    private static let keepsBurst = CommandLine.arguments.contains("-keepburst")
    @Published var burstTaken = 0               // how many photos of the present pose have arrived

    /// One photo of a pose, held in memory until the pose's best is chosen.
    private struct Candidate {
        let jpeg: Data
        var depth: Data?
        var depthWidth = 0, depthHeight = 0
        var intrinsics: [Float] = [0, 0, 0, 0]
        var referenceWidth: Float = 0, referenceHeight: Float = 0
        var accuracy = "none"
        var filtered = false
        let photoWidth: Int, photoHeight: Int
        let orientation: Int
    }

    let session = AVCaptureSession()
    private let output = AVCapturePhotoOutput()
    private let queue = DispatchQueue(label: "camera.session")
    private var pendingLabel = ""
    private var candidates: [Candidate] = []    // of the present pose; touched on `queue` only
    private var burstBegan = 0.0
    private lazy var meter = PhotoMeter()
    private var captureFolder: URL?         // copy of sessionFolder for the capture queue
    private var configured = false

    func start() {
        AVCaptureDevice.requestAccess(for: .video) { granted in
            guard granted else {
                self.publish {
                    self.status = "Kamera izni verilmedi. Ayarlar'dan izin verin."
                    self.problem = "Kamera izni verilmedi"
                }
                return
            }
            self.queue.async {
                if !self.configured { self.configure() }
                if self.configured && !self.session.isRunning { self.session.startRunning() }
            }
        }
    }

    func stop() {
        queue.async { if self.session.isRunning { self.session.stopRunning() } }
    }

    func newSession() {
        let name = "capture_" + Self.stamp()
        // Only the name for now: the folder is made when the first photo is about to be taken, so a
        // capture that is opened and left again leaves nothing behind.
        sessionFolder = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent(name)
        shots = []
        captureError = nil
    }

    /// Removes the current session's folder with whatever was shot in it (the person gave up on this capture).
    func discardSession() {
        if let folder = sessionFolder { try? FileManager.default.removeItem(at: folder) }
        sessionFolder = nil
        shots = []
    }

    /// Takes the photos of one pose (burstCount of them) and keeps the best as the session's next shot.
    func capture(label: String) {
        guard configured, !isCapturing else { return }
        if sessionFolder == nil { newSession() }
        isCapturing = true
        burstTaken = 0
        captureError = nil
        let folder = sessionFolder
        if let folder { try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true) }
        queue.async {
            self.captureFolder = folder
            self.pendingLabel = label
            self.candidates = []
            self.burstBegan = CFAbsoluteTimeGetCurrent()
            self.expose()
        }
    }

    /// One exposure. Called on `queue`.
    private func expose() {
        let settings = AVCapturePhotoSettings(format: [AVVideoCodecKey: AVVideoCodecType.jpeg])
        settings.isDepthDataDeliveryEnabled = output.isDepthDataDeliveryEnabled
        settings.isDepthDataFiltered = false        // raw measurements: holes stay holes
        settings.embedsDepthDataInPhoto = false
        settings.photoQualityPrioritization = .quality
        output.capturePhoto(with: settings, delegate: self)
    }

    /// Every file of the current session, for the share sheet.
    func sessionFiles() -> [URL] {
        guard let folder = sessionFolder,
              let files = try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil) else { return [] }
        return files.sorted { $0.lastPathComponent < $1.lastPathComponent }
    }

    // MARK: - Setup

    private func configure() {
        session.beginConfiguration()
        session.sessionPreset = .photo
        guard let device = AVCaptureDevice.default(.builtInTrueDepthCamera, for: .video, position: .front),
              let input = try? AVCaptureDeviceInput(device: device), session.canAddInput(input), session.canAddOutput(output) else {
            session.commitConfiguration()
            publish {
                self.status = "Bu cihazda TrueDepth kamera bulunamadı."
                self.problem = "Bu cihazda TrueDepth kamera yok"
            }
            return
        }
        session.addInput(input)
        session.addOutput(output)
        output.maxPhotoQualityPrioritization = .quality
        output.isDepthDataDeliveryEnabled = output.isDepthDataDeliverySupported
        if let connection = output.connection(with: .video), connection.isVideoMirroringSupported {
            connection.automaticallyAdjustsVideoMirroring = false
            connection.isVideoMirrored = false          // keep photo and depth in the same, unmirrored frame
        }
        _ = guide.attach(to: session)                   // without it the capture still works, only unguided
        session.commitConfiguration()
        configured = true
        let depth = output.isDepthDataDeliveryEnabled
        publish {
            self.ready = true
            self.depthAvailable = depth
            self.status = depth ? "Hazır" : "Derinlik verisi bu yapılandırmada kullanılamıyor; yalnızca fotoğraf kaydedilecek."
        }
    }

    // MARK: - Capture result

    func photoOutput(_ output: AVCapturePhotoOutput, didFinishProcessingPhoto photo: AVCapturePhoto, error: Error?) {
        // What the photo holds is taken out here; the pose's list is kept on `queue`.
        var candidate: Candidate?
        if error == nil, let jpeg = photo.fileDataRepresentation() {
            let dims = photo.resolvedSettings.photoDimensions
            let orientation = (photo.metadata[kCGImagePropertyOrientation as String] as? NSNumber)?.intValue ?? 1
            var made = Candidate(jpeg: jpeg, photoWidth: Int(dims.width), photoHeight: Int(dims.height), orientation: orientation)
            if let raw = photo.depthData {
                let depth = raw.converting(toDepthDataType: kCVPixelFormatType_DepthFloat32)
                let map = depth.depthDataMap
                CVPixelBufferLockBaseAddress(map, .readOnly)
                let width = CVPixelBufferGetWidth(map), height = CVPixelBufferGetHeight(map)
                let rowBytes = CVPixelBufferGetBytesPerRow(map)
                if let baseAddress = CVPixelBufferGetBaseAddress(map) {
                    var data = Data(capacity: width * height * 4)
                    for y in 0..<height {       // rows may be padded; copy only the pixels
                        data.append(Data(bytes: baseAddress.advanced(by: y * rowBytes), count: width * 4))
                    }
                    made.depth = data
                    made.depthWidth = width
                    made.depthHeight = height
                }
                CVPixelBufferUnlockBaseAddress(map, .readOnly)
                made.accuracy = depth.depthDataAccuracy == .absolute ? "absolute" : "relative"
                made.filtered = depth.isDepthDataFiltered
                if let calibration = depth.cameraCalibrationData {
                    let k = calibration.intrinsicMatrix               // column-major
                    made.intrinsics = [k.columns.0.x, k.columns.1.y, k.columns.2.x, k.columns.2.y]
                    made.referenceWidth = Float(calibration.intrinsicMatrixReferenceDimensions.width)
                    made.referenceHeight = Float(calibration.intrinsicMatrixReferenceDimensions.height)
                }
            }
            candidate = made
        }
        let problem = error?.localizedDescription ?? "veri yok"
        queue.async {
            if let candidate { self.candidates.append(candidate) }
            let count = self.candidates.count
            self.publish { self.burstTaken = count }
            if candidate != nil, count < Self.burstCount {
                self.expose()                                   // the next photo of this pose
            } else if count > 0 {
                self.keepBest()                                 // all taken, or one failed after others had arrived
            } else {
                self.publish {
                    self.status = "Çekim başarısız: \(problem)"
                    self.captureError = "Fotoğraf çekilemedi, yeniden deneyin"
                    self.isCapturing = false
                }
            }
        }
    }

    /// Measures the pose's photos, saves the best as the session's next shot and notes all of them in quality.json.
    /// Called on `queue`; the measuring itself is done off it.
    private func keepBest() {
        let taken = candidates
        candidates = []
        let seconds = CFAbsoluteTimeGetCurrent() - burstBegan
        guard let folder = captureFolder else { return publish { self.isCapturing = false } }
        let label = pendingLabel
        DispatchQueue.global(qos: .userInitiated).async {
            let began = CFAbsoluteTimeGetCurrent()
            let measures = taken.map { self.meter?.measure(jpeg: $0.jpeg, exifOrientation: $0.orientation) }
            let kept = PhotoMeter.best(measures)
            let chosen = taken[kept]
            // Number shots by what is already on disk: this runs off the main thread, where `shots` must not be read.
            let saved = (try? FileManager.default.contentsOfDirectory(atPath: folder.path))?.filter { $0.hasSuffix(".jpg") }.count ?? 0
            let base = String(format: "%02d_%@", saved + 1, label)
            let depthName = chosen.depth == nil ? nil : base + ".depth"
            let info = ShotInfo(label: label, image: base + ".jpg", depth: depthName, depthWidth: chosen.depthWidth, depthHeight: chosen.depthHeight,
                                intrinsics: chosen.intrinsics, referenceWidth: chosen.referenceWidth, referenceHeight: chosen.referenceHeight,
                                photoWidth: chosen.photoWidth, photoHeight: chosen.photoHeight, depthAccuracy: chosen.accuracy,
                                depthFiltered: chosen.filtered, exifOrientation: chosen.orientation, device: Self.deviceModel(),
                                timestamp: ISO8601DateFormatter().string(from: Date()))
            do {
                if let depthName, let depth = chosen.depth { try depth.write(to: folder.appendingPathComponent(depthName)) }
                try chosen.jpeg.write(to: folder.appendingPathComponent(info.image))
                let encoder = JSONEncoder()
                encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
                try encoder.encode(info).write(to: folder.appendingPathComponent(base + ".json"))
                PhotoMeter.record(BurstRecord(shot: base, kept: kept, candidates: measures, seconds: seconds), in: folder)
                if Self.keepsBurst {
                    let others = folder.appendingPathComponent("adaylar")
                    try? FileManager.default.createDirectory(at: others, withIntermediateDirectories: true)
                    for (i, candidate) in taken.enumerated() where i != kept {
                        try? candidate.jpeg.write(to: others.appendingPathComponent("\(base)_\(i).jpg"))
                    }
                }
                let scores = measures.map { $0.map { String(format: "%.2f", $0.score) } ?? "no face" }.joined(separator: ", ")
                print(String(format: "BURST %@: %d photos in %.2f s, scores %@, kept number %d (chosen in %.2f s)", base, taken.count, seconds,
                             scores, kept, CFAbsoluteTimeGetCurrent() - began))
                let note = depthName == nil ? "derinlik yok" : "\(chosen.depthWidth)×\(chosen.depthHeight) derinlik, \(chosen.accuracy == "absolute" ? "mutlak" : "göreli")"
                self.publish {
                    self.shots.append(base)
                    self.status = "Kaydedildi: \(base) (\(note))"
                    self.isCapturing = false
                }
            } catch {
                self.publish {
                    self.status = "Kaydedilemedi: \(error.localizedDescription)"
                    self.captureError = "Fotoğraf kaydedilemedi, yeniden deneyin"
                    self.isCapturing = false
                }
            }
        }
    }

    // MARK: - Helpers

    private func publish(_ change: @escaping () -> Void) {
        DispatchQueue.main.async(execute: change)
    }

    private static func stamp() -> String {
        let f = DateFormatter()
        f.dateFormat = "yyyyMMdd_HHmmss"
        return f.string(from: Date())
    }

    private static func deviceModel() -> String {
        var info = utsname()
        uname(&info)
        return withUnsafePointer(to: &info.machine) {
            $0.withMemoryRebound(to: CChar.self, capacity: 1) { String(cString: $0) }
        }
    }
}
