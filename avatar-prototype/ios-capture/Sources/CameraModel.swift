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

    let session = AVCaptureSession()
    private let output = AVCapturePhotoOutput()
    private let queue = DispatchQueue(label: "camera.session")
    private var pendingLabel = ""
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

    func capture(label: String) {
        guard configured, !isCapturing else { return }
        if sessionFolder == nil { newSession() }
        isCapturing = true
        captureError = nil
        let folder = sessionFolder
        if let folder { try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true) }
        queue.async {
            self.captureFolder = folder
            self.pendingLabel = label
            let settings = AVCapturePhotoSettings(format: [AVVideoCodecKey: AVVideoCodecType.jpeg])
            settings.isDepthDataDeliveryEnabled = self.output.isDepthDataDeliveryEnabled
            settings.isDepthDataFiltered = false        // raw measurements: holes stay holes
            settings.embedsDepthDataInPhoto = false
            settings.photoQualityPrioritization = .quality
            self.output.capturePhoto(with: settings, delegate: self)
        }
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
        defer { publish { self.isCapturing = false } }
        guard error == nil, let jpeg = photo.fileDataRepresentation(), let folder = captureFolder else {
            publish {
                self.status = "Çekim başarısız: \(error?.localizedDescription ?? "veri yok")"
                self.captureError = "Fotoğraf çekilemedi, yeniden deneyin"
            }
            return
        }
        // Number shots by what is already on disk: this runs off the main thread, where `shots` must not be read.
        let saved = (try? FileManager.default.contentsOfDirectory(atPath: folder.path))?.filter { $0.hasSuffix(".jpg") }.count ?? 0
        let index = saved + 1
        let base = String(format: "%02d_%@", index, pendingLabel)
        var depthName: String? = nil
        var width = 0, height = 0
        var intrinsics: [Float] = [0, 0, 0, 0]
        var refW: Float = 0, refH: Float = 0
        var accuracy = "none"
        var filtered = false

        if let raw = photo.depthData {
            let depth = raw.converting(toDepthDataType: kCVPixelFormatType_DepthFloat32)
            let map = depth.depthDataMap
            CVPixelBufferLockBaseAddress(map, .readOnly)
            width = CVPixelBufferGetWidth(map)
            height = CVPixelBufferGetHeight(map)
            let rowBytes = CVPixelBufferGetBytesPerRow(map)
            if let baseAddress = CVPixelBufferGetBaseAddress(map) {
                var data = Data(capacity: width * height * 4)
                for y in 0..<height {       // rows may be padded; copy only the pixels
                    data.append(Data(bytes: baseAddress.advanced(by: y * rowBytes), count: width * 4))
                }
                depthName = base + ".depth"
                try? data.write(to: folder.appendingPathComponent(depthName!))
            }
            CVPixelBufferUnlockBaseAddress(map, .readOnly)
            accuracy = depth.depthDataAccuracy == .absolute ? "absolute" : "relative"
            filtered = depth.isDepthDataFiltered
            if let calibration = depth.cameraCalibrationData {
                let k = calibration.intrinsicMatrix               // column-major
                intrinsics = [k.columns.0.x, k.columns.1.y, k.columns.2.x, k.columns.2.y]
                refW = Float(calibration.intrinsicMatrixReferenceDimensions.width)
                refH = Float(calibration.intrinsicMatrixReferenceDimensions.height)
            }
        }

        let dims = photo.resolvedSettings.photoDimensions
        let orientation = (photo.metadata[kCGImagePropertyOrientation as String] as? NSNumber)?.intValue ?? 1
        let info = ShotInfo(label: pendingLabel, image: base + ".jpg", depth: depthName, depthWidth: width, depthHeight: height,
                            intrinsics: intrinsics, referenceWidth: refW, referenceHeight: refH,
                            photoWidth: Int(dims.width), photoHeight: Int(dims.height), depthAccuracy: accuracy,
                            depthFiltered: filtered, exifOrientation: orientation, device: Self.deviceModel(),
                            timestamp: ISO8601DateFormatter().string(from: Date()))
        do {
            try jpeg.write(to: folder.appendingPathComponent(info.image))
            let encoder = JSONEncoder()
            encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
            try encoder.encode(info).write(to: folder.appendingPathComponent(base + ".json"))
            let note = depthName == nil ? "derinlik yok" : "\(width)×\(height) derinlik, \(accuracy == "absolute" ? "mutlak" : "göreli")"
            publish {
                self.shots.append(base)
                self.status = "Kaydedildi: \(base) (\(note))"
            }
        } catch {
            publish {
                self.status = "Kaydedilemedi: \(error.localizedDescription)"
                self.captureError = "Fotoğraf kaydedilemedi, yeniden deneyin"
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
