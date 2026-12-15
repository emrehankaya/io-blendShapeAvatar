import AVFoundation
import AppKit
import SwiftUI

/// The person's face followed live by the Mac's camera. The phones use ARKit (iPhone) and MediaPipe (Android); a Mac
/// has no ARKit face tracking, so the Mac follows the Android app: MediaPipe's face landmarker and its 52 blendshape
/// values, run by tools/live_face_helper.py (the project's Python, the same model file). The picture is mirrored before
/// it is measured, as on Android, so the values go to the controller as they are (mirror off) and the avatar moves
/// like a reflection. One picture is with the helper at a time; the camera's others are dropped.
final class LiveCamera: NSObject, ObservableObject, AVCaptureVideoDataOutputSampleBufferDelegate {
    /// As the phones (LiveFace.avatarGains, LiveFace.kt): the avatar's brows move about half of what the person's do.
    /// The look down is the Mac's own (see the line); the phones do not have it yet.
    static let avatarGains: [String: Float] = ["browInnerUp": 1.95, "browOuterUp_L": 1.46, "browOuterUp_R": 1.46,
                                               "browDown_L": 1.46, "browDown_R": 1.46,
                                               // The avatar's eyeLookDown lowers its upper lid far (at 0.7 the eye is
                                               // all but shut) and MediaPipe gives 0.7 for a look at a screen below
                                               // the camera: half of it looks down as far and leaves the eye open.
                                               "eyeLookDown_L": 0.5, "eyeLookDown_R": 0.5,
                                               // MediaPipe raises the upper lip about twice as far as ARKit does when
                                               // the lips are bared (three iPhone recordings with both, 23 pictures
                                               // with mouthUpperUp over 0.15: ARKit ≈ 0.46 × MediaPipe), and the
                                               // avatar's shape lifts the lip 3.9 mm per unit where ARKit's mesh
                                               // lifts it 5.0: 0.46 × 5.0 / 3.9 ≈ 0.6. At MediaPipe's own value the
                                               // avatar's lip rose past the gum line and the gum between the upper
                                               // teeth showed (14 Dec 2026). The lips still part as far as the
                                               // person's (FaceController.setLiveLips), with the lower lip.
                                               "mouthUpperUp_L": 0.6, "mouthUpperUp_R": 0.6]
    static let avatarLipSeal: [String: Float] = ["mouthFunnel": 0.11, "noseSneer_L": 0.08, "noseSneer_R": 0.08,
                                                 "mouthRollUpper": 0.17, "jawForward": 0.04]
    static let avatarLipSealMost: Float = 0.04

    /// MediaPipe's eyeBlink rises as the eye looks down (the upper lid follows the eye): in the frames of a video
    /// filmed with the phone in hand, eyeLookDown 0.75 came with eyeBlink 0.5, 0.1 with 0.1. The avatar's eyeLookDown
    /// shape lowers its upper lid itself, and the two together shut the avatar's eyes while the person only looked
    /// at the screen below the camera: sleepy, heavy lids. So the lid is given the blink less a part of the look down,
    /// eye by eye. But MediaPipe also reads an eye that is shut as one looking down: in the user's video IMG_1183
    /// (3405 frames, 14 Dec 2026) the shut eyes gave eyeBlink 0.43 to 0.70 with eyeLookDown 0.34 to 0.80. Half of
    /// the look down (as until 14 Dec) left those lids at 0.17 to 0.40, the avatar's eyes half open; a quarter keeps
    /// what separates a shut eye from one looking down (lidGains).
    static let blinkPerLookDown: Float = 0.25
    /// A smile pushes the lower lids up and MediaPipe reads that as a blink: in three iPhone recordings with ARKit
    /// beside it (14 Dec 2026), eyes ARKit saw open (eyeBlink under 0.35) in a smile (mouthSmile over 0.5) gave
    /// MediaPipe's lid (after blinkPerLookDown) 0.12 to 0.31, enough with lidGains to shut the avatar's eye, the one
    /// MediaPipe read higher first. So a part of that side's smile comes off the lid too: with 0.3 those eyes give 0
    /// to 0.08, while shut eyes (smile 0) and calm open ones are as before.
    static let blinkPerSmile: Float = 0.3
    /// MediaPipe never reports a shut eye as 1, so the lids get a gain (as on Android, LiveFace.lidGains): such that a
    /// lid value of lidShut (after blinkPerLookDown) shuts the avatar's eye, whatever the eye's resting value. In
    /// IMG_1183 a quarter of the shut frames were under 0.32 (left eye) and 0.33 (right); with 0.33 half of the shut
    /// frames shut the avatar's eye fully and nine in ten at least 0.73 of the way, while in frames where the person
    /// looks down with the eyes open (eyeLookDown over 0.5) the lids close 0 to 0.22 of the way in the middle (the
    /// avatar's own eyeLookDown lowers them a little more). The core stops a lid at shut. Empty until the resting face
    /// is known: the rest would count.
    static let lidShut: Float = 0.33
    static func lidGains(names: [String], rest: [Float]) -> [String: Float] {
        guard !rest.isEmpty else { return [:] }
        var gains: [String: Float] = [:]
        for name in ["eyeBlinkLeft", "eyeBlinkRight"] {
            guard let i = names.firstIndex(of: name), i < rest.count else { continue }
            let resting = min(max(rest[i], 0), 0.6)            // the core takes a rest above 0.6 as 0.6
            gains[name] = min((1 - resting) / max(lidShut - resting, 0.12), 4.5)
        }
        return gains
    }
    static func lidsApartFromGaze(names: [String], values: [Float]) -> [Float] {
        var out = values
        for side in ["Left", "Right"] {
            guard let blink = names.firstIndex(of: "eyeBlink" + side), let down = names.firstIndex(of: "eyeLookDown" + side) else { continue }
            let smile = names.firstIndex(of: "mouthSmile" + side).map { values[$0] } ?? 0
            out[blink] = max(values[blink] - blinkPerLookDown * values[down] - blinkPerSmile * smile, 0)
        }
        return out
    }

    /// MediaPipe opens the jaw a little when the lips are bared over shut teeth: in the user's screen recording
    /// (14 Dec 2026) every picture with the lips more than 0.12 of the eyes' distance apart showed the teeth edge to
    /// edge, with mouthUpperUp 0.78 to 0.89 and jawOpen 0.08 to 0.21, and the avatar's teeth stood apart with the
    /// mouth's red inside between them. So while the upper lip is raised that much the jaw loses up to
    /// jawPerBaredLip (all of it from an upper lip of 0.8, none below 0.4): those jaws are then shut, while a mouth
    /// opened wide (jawOpen 0.4 to 0.9 in the ARKit recordings) still opens, and what the picture shows of the lips'
    /// opening is made up by FaceController.setLiveLips. In the three ARKit recordings this changed neither how far
    /// apart the avatar's lips were nor its jaw (mean errors 2.2 mm and 4.0 mm, as without it).
    /// Only while the teeth are together, though: in the recording of 15 Dec 2026 a half open mouth had the same upper
    /// lip (0.69 to 0.77) and the same small jawOpen (0.03 to 0.11) with the teeth 5 to 9 mm apart, and the avatar
    /// clenched its teeth where the person's were open. The picture's colours tell the two apart (teethApart): from
    /// teeth jawKeptFrom apart nothing is taken off the jaw. Without a word from the picture, as before.
    static let jawPerBaredLip: Float = 0.25
    static let jawKeptFrom: Float = 0.036               // of the eyes' distance, about 3 mm
    static func jawApartFromBaredTeeth(names: [String], values: [Float], teethApart: Float?) -> [Float] {
        guard let jaw = names.firstIndex(of: "jawOpen"), let upL = names.firstIndex(of: "mouthUpperUpLeft"),
              let upR = names.firstIndex(of: "mouthUpperUpRight") else { return values }
        var out = values
        let t = min(max(((values[upL] + values[upR]) / 2 - 0.4) / 0.4, 0), 1)
        let together = 1 - min(max((teethApart ?? 0) / jawKeptFrom, 0), 1)
        out[jaw] = max(values[jaw] - jawPerBaredLip * together * t * t * (3 - 2 * t), 0)
        return out
    }

    /// The resting face is what the avatar counts every value from, so it must be one: in the recording of 15 Dec 2026 the
    /// person was smiling with the teeth bared as the camera came on, that became the rest, and every later smile came out
    /// smaller by as much (the lips 6 to 8 mm less apart): the avatar would hardly show its teeth. These are the most a
    /// value may be in a picture that counts as rest, with the lips no more than calmLips apart (of the eyes' distance,
    /// about 3 mm). In that person's three recordings the calm face's
    /// mouthSmile was under 0.3 and its lips under 2 mm apart.
    static let calmMost: [String: Float] = ["mouthSmileLeft": 0.35, "mouthSmileRight": 0.35, "mouthUpperUpLeft": 0.25, "mouthUpperUpRight": 0.25,
                                            "mouthLowerDownLeft": 0.25, "mouthLowerDownRight": 0.25, "jawOpen": 0.12]
    static let calmLips: Float = 0.036

    private struct RestSample { let values: [Float], head: [Float], brows: [Float]?, lips: Float?, calm: Bool }
    private static func middle(_ rows: [[Float]]) -> [Float] {
        guard let first = rows.first else { return [] }
        return first.indices.map { k in rows.map { $0[k] }.sorted()[rows.count / 2] }
    }
    static func isCalm(names: [String], values: [Float], lips: Float?) -> Bool {
        if let lips, lips > calmLips { return false }
        for (name, most) in calmMost { if let k = names.firstIndex(of: name), values[k] > most { return false } }
        return true
    }

    enum State: Equatable { case off, starting, running, failed(String) }
    @Published private(set) var state = State.off
    @Published private(set) var tracking = false
    @Published private(set) var measuringRest = false
    /// Whether the resting face the avatar counts from was measured on a calm face. Until then a second's worth of calm face,
    /// whenever it comes, takes its place.
    @Published private(set) var restIsCalm = false
    @Published private(set) var rate = 0.0              // measurements a second

    // The latest measurement, read on the main thread by the view that draws.
    private(set) var names: [String] = []
    private(set) var values: [Float] = []
    private(set) var yaw: Float = 0
    /// The head's pose in the picture (yaw, pitch, roll in degrees, the renderer's terms; tools/live_face_helper.py),
    /// and the same at rest: the avatar turns its head by the difference (the camera need not be straight in front).
    private(set) var head: [Float] = [0, 0, 0]
    private(set) var restHead: [Float] = [0, 0, 0]
    /// Each brow's height above its own eye in the picture (avc_brow_heights: the person's left outer, left inner,
    /// right outer, right inner half), smoothed a little, and the same on the resting face. MediaPipe's own brow values
    /// do not rise alike on both sides: one person raising both brows got the avatar's right brow up far less than
    /// its left. The picture's heights say which brow is up and how far, as on the phones.
    private(set) var brows: [Float]?
    private(set) var restBrows: [Float]?
    /// How far each half of each brow is above where it rests; nil while the picture says nothing.
    var browRise: [Float]? {
        guard let brows, let restBrows else { return nil }
        return zip(brows, restBrows).map { $0 - $1 }
    }
    /// How far the lips are apart in the middle of the mouth in the picture (avc_mouth_measure's opening, a fraction of
    /// the eyes' distance), smoothed a little, and the same on the resting face. MediaPipe reads lips bared over shut
    /// teeth as the upper lip raised, and hardly the lower lip lowered; the opening says how far apart they really are
    /// (FaceController.setLiveLips).
    private(set) var lipGap: Float?
    private(set) var restLipGap: Float?
    /// How far the lips are apart above their resting opening; nil while the picture says nothing.
    var lipOpening: Float? {
        guard let lipGap, let restLipGap else { return nil }
        return lipGap - restLipGap
    }
    /// The teeth in the picture (avc_mouth_teeth, fractions of the eyes' distance): how far the two rows are apart and how
    /// much of the upper one shows, smoothed a little; nil while the picture says nothing (FaceController.setLiveTeeth).
    private(set) var teeth: (apart: Float, upper: Float)?
    private(set) var stamp = 0
    private(set) var rest: [Float] = []
    private(set) var restStamp = 0

    let session = AVCaptureSession()
    private let queue = DispatchQueue(label: "live.camera")
    private var helper: Process?
    /// The MediaPipe helper's process while it runs (for the performance card).
    var helperPID: pid_t? { helper?.isRunning == true ? helper?.processIdentifier : nil }
    private var toHelper: FileHandle?
    private var fromHelper = Data()
    private var busy = false                            // a picture is with the helper (touched on `queue`)
    private var asked = Data()                          // that picture: 8 bytes of size, then RGB (touched on `queue`)
    private var restSamples: [RestSample] = []
    private var calmRun: [RestSample] = []              // the calm pictures since the last that was not
    private var counted = 0
    private var countedSince = CACurrentMediaTime()
    private static let width = 640, height = 360

    func start() {
        guard state == .off || { if case .failed = state { return true } else { return false } }() else { return }
        state = .starting
        AVCaptureDevice.requestAccess(for: .video) { [weak self] granted in
            DispatchQueue.main.async {
                guard let self else { return }
                guard granted else { self.state = .failed("Kamera izni verilmedi (Sistem Ayarları › Gizlilik › Kamera)."); return }
                do { try self.startHelper(); try self.startCamera(); self.restIsCalm = false; self.measureRest() } catch {
                    self.stop()
                    self.state = .failed(error.localizedDescription)
                }
            }
        }
    }

    func stop() {
        session.stopRunning()
        session.beginConfiguration()
        session.inputs.forEach { session.removeInput($0) }
        session.outputs.forEach { session.removeOutput($0) }
        session.commitConfiguration()
        helper?.terminate()
        helper = nil
        toHelper = nil
        queue.async { self.busy = false }
        tracking = false
        state = .off
    }

    /// The next second and a half is taken as the person's face at rest: the avatar counts every value from there.
    /// Where most of it is not calm (a smile, an open mouth), an earlier calm rest stays; without one it is used as far as
    /// calmMost allows until the face is calm for a second.
    func measureRest() {
        restSamples = []
        calmRun = []
        measuringRest = true
    }

    private func setRest(_ samples: [RestSample], head: Bool) {
        var values = LiveCamera.middle(samples.map(\.values))
        for (name, most) in LiveCamera.calmMost { if let k = names.firstIndex(of: name) { values[k] = min(values[k], most) } }
        rest = values
        if head { restHead = LiveCamera.middle(samples.map(\.head)) }
        let brows = samples.compactMap(\.brows), lips = samples.compactMap(\.lips).sorted()
        restBrows = brows.count >= 10 ? LiveCamera.middle(brows) : nil
        restLipGap = lips.count >= 10 ? min(lips[lips.count / 2], LiveCamera.calmLips) : nil
        restStamp &+= 1
    }

    private func startHelper() throws {
        if let problem = Paths.problem { throw AvatarScene.Failure(problem) }
        let process = Process()
        process.executableURL = Paths.python
        process.arguments = ["-u", Paths.tool("live_face_helper.py").path]
        process.currentDirectoryURL = Paths.root
        let input = Pipe(), output = Pipe()
        process.standardInput = input
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        output.fileHandleForReading.readabilityHandler = { [weak self] handle in
            let data = handle.availableData
            guard let self, !data.isEmpty else { return }
            self.fromHelper.append(data)
            while let newline = self.fromHelper.firstIndex(of: 0x0A) {
                let line = self.fromHelper[self.fromHelper.startIndex..<newline]
                self.fromHelper.removeSubrange(self.fromHelper.startIndex...newline)
                self.heard(Data(line))
            }
        }
        process.terminationHandler = { [weak self] _ in
            DispatchQueue.main.async {
                guard let self, self.state != .off else { return }
                self.state = .failed("Yüz takip yardımcısı durdu (tools/live_face_helper.py).")
            }
        }
        try process.run()
        helper = process
        toHelper = input.fileHandleForWriting
    }

    private func startCamera() throws {
        guard let device = AVCaptureDevice.default(for: .video) else { throw AvatarScene.Failure("Bu Mac'te kamera bulunamadı.") }
        let input = try AVCaptureDeviceInput(device: device)
        let output = AVCaptureVideoDataOutput()
        output.videoSettings = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA,
                                kCVPixelBufferWidthKey as String: LiveCamera.width, kCVPixelBufferHeightKey as String: LiveCamera.height]
        output.alwaysDiscardsLateVideoFrames = true
        output.setSampleBufferDelegate(self, queue: queue)
        session.beginConfiguration()
        session.sessionPreset = .high
        guard session.canAddInput(input), session.canAddOutput(output) else { throw AvatarScene.Failure("Kamera açılamadı.") }
        session.addInput(input)
        session.addOutput(output)
        session.commitConfiguration()
        queue.async { self.session.startRunning() }
        state = .running
    }

    /// Every picture of the camera: mirrored, as RGB, to the helper, unless it is still busy with the one before.
    func captureOutput(_ output: AVCaptureOutput, didOutput sampleBuffer: CMSampleBuffer, from connection: AVCaptureConnection) {
        guard !busy, let toHelper, let pixels = CMSampleBufferGetImageBuffer(sampleBuffer) else { return }
        CVPixelBufferLockBaseAddress(pixels, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(pixels, .readOnly) }
        let w = CVPixelBufferGetWidth(pixels), h = CVPixelBufferGetHeight(pixels), rowBytes = CVPixelBufferGetBytesPerRow(pixels)
        guard let base = CVPixelBufferGetBaseAddress(pixels)?.assumingMemoryBound(to: UInt8.self) else { return }
        var message = Data(count: 8 + w * h * 3)
        message.withUnsafeMutableBytes { raw in
            let out = raw.bindMemory(to: UInt8.self).baseAddress!
            var size = (UInt32(w).littleEndian, UInt32(h).littleEndian)
            withUnsafeBytes(of: &size) { out.update(from: $0.bindMemory(to: UInt8.self).baseAddress!, count: 8) }
            for y in 0..<h {
                let row = base + y * rowBytes
                var o = out + 8 + y * w * 3
                for x in stride(from: w - 1, through: 0, by: -1) {       // mirrored: the picture is a reflection
                    let p = row + x * 4
                    o[0] = p[2]; o[1] = p[1]; o[2] = p[0]
                    o += 3
                }
            }
        }
        busy = true
        asked = message
        do { try toHelper.write(contentsOf: message) } catch { busy = false }
    }

    private struct Answer: Decodable { let ok: Bool?; let ready: Bool?; let names: [String]?; let values: [Float]?; let yaw: Float?; let head: [Float]?; let points: [Float]? }

    private func heard(_ line: Data) {
        guard let answer = try? JSONDecoder().decode(Answer.self, from: line) else { return }
        if answer.ready == true { return }
        queue.async {
            // The answer's points are in the picture still held here: the next one is sent only after this.
            let teeth = LiveCamera.teeth(message: self.asked, points: answer.points)
            self.busy = false
            DispatchQueue.main.async { self.take(answer, teeth: teeth) }
        }
    }

    /// The teeth in a picture as it went to the helper, with the points that came back for it.
    private static func teeth(message: Data, points: [Float]?) -> (apart: Float, upper: Float)? {
        guard let points, points.count == 478 * 3, message.count > 8 else { return nil }
        return message.withUnsafeBytes { raw -> (apart: Float, upper: Float)? in
            let w = Int(UInt32(littleEndian: raw.loadUnaligned(fromByteOffset: 0, as: UInt32.self)))
            let h = Int(UInt32(littleEndian: raw.loadUnaligned(fromByteOffset: 4, as: UInt32.self)))
            guard raw.count == 8 + w * h * 3, let base = raw.baseAddress?.advanced(by: 8).assumingMemoryBound(to: UInt8.self) else { return nil }
            var measure: [Float] = [0, 0]
            return avc_mouth_teeth(base, Int32(w), Int32(h), Int32(w * 3), points, &measure) == 0 ? (measure[0], measure[1]) : nil
        }
    }

    private func take(_ answer: Answer, teeth seen: (apart: Float, upper: Float)?) {
        counted += 1
        let now = CACurrentMediaTime()
        if now - countedSince > 1 { rate = Double(counted) / (now - countedSince); counted = 0; countedSince = now }
        guard answer.ok == true, let names = answer.names, let values = answer.values, names.count == values.count else {
            if tracking { tracking = false }
            brows = nil
            lipGap = nil
            teeth = nil
            return
        }
        var measured: [Float] = [0, 0, 0, 0]
        if let points = answer.points, points.count == 478 * 3, avc_brow_heights(points, &measured) == 0 {
            brows = brows.map { old in zip(old, measured).map { $0 + 0.6 * ($1 - $0) } } ?? measured
        } else {
            brows = nil
        }
        var mouth: [Float] = [0, 0]
        if let points = answer.points, points.count == 478 * 3, avc_mouth_measure(points, &mouth) == 0 {
            lipGap = lipGap.map { $0 + 0.6 * (mouth[1] - $0) } ?? mouth[1]
        } else {
            lipGap = nil
        }
        teeth = seen.map { now in
            teeth.map { ($0.apart + 0.6 * (now.apart - $0.apart), $0.upper + 0.6 * (now.upper - $0.upper)) } ?? now
        }
        self.names = names
        self.values = LiveCamera.jawApartFromBaredTeeth(names: names, values: LiveCamera.lidsApartFromGaze(names: names, values: values),
                                                        teethApart: teeth?.apart)
        yaw = answer.yaw ?? 0
        if let h = answer.head, h.count == 3 { head = h }
        stamp &+= 1
        if !tracking { tracking = true }
        let sample = RestSample(values: self.values, head: head, brows: brows, lips: lipGap,
                                calm: LiveCamera.isCalm(names: names, values: self.values, lips: lipGap))
        if measuringRest {
            restSamples.append(sample)
            if restSamples.count >= 40 {                 // about a second and a half: the middle of each value
                let calm = restSamples.filter(\.calm)
                if calm.count >= 25 {
                    setRest(calm, head: true)
                    restIsCalm = true
                } else if !restIsCalm {
                    setRest(restSamples, head: true)
                }
                measuringRest = false
            }
        } else if !restIsCalm {
            calmRun = sample.calm ? calmRun + [sample] : []
            if calmRun.count >= 25 {                     // the head stays where it was taken to rest: it would jump
                setRest(calmRun, head: false)
                restIsCalm = true
                calmRun = []
            }
        }
    }
}

/// The camera's picture, mirrored, small.
struct CameraPreview: NSViewRepresentable {
    let session: AVCaptureSession

    func makeNSView(context: Context) -> NSView {
        let view = NSView()
        view.wantsLayer = true
        let preview = AVCaptureVideoPreviewLayer(session: session)
        preview.videoGravity = .resizeAspectFill
        preview.connection?.automaticallyAdjustsVideoMirroring = false
        preview.connection?.isVideoMirrored = true
        preview.frame = view.bounds
        preview.autoresizingMask = [.layerWidthSizable, .layerHeightSizable]
        view.layer = CALayer()
        view.layer?.addSublayer(preview)
        return view
    }

    func updateNSView(_ view: NSView, context: Context) {
        if let preview = view.layer?.sublayers?.first as? AVCaptureVideoPreviewLayer, preview.connection?.isVideoMirrored == false {
            preview.connection?.automaticallyAdjustsVideoMirroring = false
            preview.connection?.isVideoMirrored = true
        }
    }
}
