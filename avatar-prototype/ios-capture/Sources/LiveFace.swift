import ARKit
import SwiftUI

/// The person's own face, followed live by the front TrueDepth camera (ARKit face tracking):
/// the 52 blendshape values ARKit measures and how far the head is turned, sixty times a second.
/// The avatar's view feeds them to the shared controller's live layer, mirrored, so the avatar
/// does what the person does like a reflection.
///
/// ARKit runs the camera itself; nothing else may be using it meanwhile (the capture screen is
/// never on screen at the same time).
final class LiveFace: NSObject, ObservableObject, ARSessionDelegate {
    static var supported: Bool { ARFaceTrackingConfiguration.isSupported }

    /// How much further ARKit's own face mesh moves for a value of 1 than the avatar's shape of that name moves the
    /// avatar at weight 1 (largest movement of the skin, ARKit / avatar), where the two differ enough to see:
    /// the brows. Measured with `-arkitshapes` and tools/eval_live_shapes.py (ARKit 12.3 / 12.6 / 9.5 mm against
    /// the avatar's 6.3 / 8.6 / 6.5 mm). Without it the avatar's brows do about half of what the person's do.
    static let avatarGains: [String: Float] = ["browInnerUp": 1.95, "browOuterUp_L": 1.46, "browOuterUp_R": 1.46,
                                               "browDown_L": 1.46, "browDown_R": 1.46]

    /// Shapes that part the avatar's lips although the same value does not part the lips of ARKit's own face mesh
    /// (or parts them less): how much mouthClose undoes the difference, per unit of the value. With the mouth shut
    /// ARKit reports a little of each, and the avatar's lips stood 1 to 2.4 mm apart. Measured with `-arkitshapes`
    /// and tools/eval_live_shapes.py (lip_seal); it differs by a few hundredths from one avatar to the next.
    static let avatarLipSeal: [String: Float] = ["mouthFunnel": 0.11, "noseSneer_L": 0.08, "noseSneer_R": 0.08,
                                                 "mouthRollUpper": 0.17, "jawForward": 0.04]
    /// The most mouthClose that may add up to: about 1.5 mm of lips. It is for a mouth that is shut; a mouth that
    /// bares its teeth has much more of the same shapes and must not be shut by them.
    static let avatarLipSealMost: Float = 0.04

    let session = ARSession()
    @Published private(set) var tracking = false        // a face is being followed right now
    @Published private(set) var problem: String?

    // The latest measurement; read on the main thread by the view that draws the avatar.
    private(set) var names: [String] = []               // ARKit's own names, e.g. "jawOpen", "eyeBlink_L"
    private(set) var values: [Float] = []
    private(set) var yaw: Float = 0                     // degrees; positive when the person turns to their own left
    /// The head as the avatar turns it (yaw, pitch, roll in degrees, the renderer's terms: AvatarFilament setHeadYaw), as a
    /// reflection of the person's, seen from the phone; and the same at rest, from which the avatar's head counts.
    private(set) var head: [Float] = [0, 0, 0]
    private(set) var restHead: [Float] = [0, 0, 0]
    private var headSamples: [[Float]] = []             // while the resting face is measured
    private(set) var rate = 0.0                         // measurements a second
    private var rateCount = 0, rateSince = 0.0
    @Published private(set) var running = false         // the camera is on
    private(set) var stamp = 0                          // goes up with every measurement
    /// Each brow's height in the camera's picture. ARKit's own brow values do not tell the two brows apart.
    let brows = LiveBrows()

    // The face at rest. A tracker seldom gives 0 for a resting face (for one person: jaw 0.08, brows down 0.3),
    // and the avatar would rest with a parted mouth and a frown. So the first second and a half of every session,
    // and any the person asks for, is taken as their resting face; the avatar counts every value from there.
    /// True while the resting face is being measured (the person should look at the phone with a relaxed face).
    @Published private(set) var measuringRest = false
    /// The values at rest, in the order of `names`; empty until they have been measured.
    private(set) var rest: [Float] = []
    private(set) var restStamp = 0                      // goes up when `rest` changes
    private var restWanted = true
    private var restBegan = 0.0
    private var restSamples: [[Float]] = []

    // A rest measured while the face was not at rest (brows up at the moment the screen opened, the head turned away)
    // takes that much of every later movement away: in one recording the brows' rest came out as 0.4 and the avatar's
    // brows did a third of what they should for the whole session. So the rest is put right without being asked:
    // whenever the face has been still and turned to the phone for a second and is calmer than the rest by a clear
    // margin (the sum of its values, gaze and lids left out, is 0.25 lower), that second becomes the rest.
    private var recent: [[Float]] = []                  // the last second of values
    private var recentYaw: [Float] = []
    private var calmIndices: [Int] = []                 // the values that count for "calm": all but the gaze and the lids
    private var restCalm: Float = 0

    private func tookRest(_ values: [Float], why: String) {
        rest = values
        restStamp &+= 1
        restCalm = calmIndices.reduce(0) { $0 + values[$1] }
        let shown = ["jawOpen", "mouthClose", "browDown_L", "browInnerUp", "browOuterUp_L", "eyeWide_L", "mouthLowerDown_L", "mouthUpperUp_L"]
        print("LIVE rest \(why): " + shown.compactMap { name in names.firstIndex(of: name).map { String(format: "%@ %.2f", name, rest[$0]) } }.joined(separator: ", "))
    }

    private func middle(of samples: [[Float]]) -> [Float] {
        (0..<(samples.first?.count ?? 0)).map { k in
            let column = samples.map { $0[k] }.sorted()
            return column[column.count / 2]
        }
    }

    /// Measures the resting face anew over the next second and a half.
    func measureRest() {
        restWanted = true
        restSamples = []
        brows.reset()
        if tracking { measuringRest = true }
    }
    private var lastLog = 0.0

    // Recording: what the tracker measures, what the avatar is given and, a few times a second, the
    // tracker's own mesh of the person's face and the camera's picture (small), kept until the recording
    // is stopped and then written to Documents/Kayitlar. For finding out why the avatar does not do what the face does.
    @Published private(set) var recording = false
    /// The folder and length of the last recording that was saved.
    @Published private(set) var lastRecording: (folder: URL, seconds: Double, frames: Int)?
    private var take: Take?

    private final class Take {
        let began = CACurrentMediaTime()
        var names: [String] = []
        var raw: [Float] = []           // per measurement: seconds, yaw, then one value per name
        var avatar: [Float] = []        // per picture drawn: seconds, then the avatar's weights
        var avatarWidth = 0
        var mesh: [Float] = []          // per kept mesh: seconds, then x, y, z of every vertex (metres, in the face's own axes)
        var meshWidth = 0
        var measurements = 0
        var brows: [Float] = []         // per picture measured: seconds, the brows' four heights (LiveBrows.Heights), their four resting heights (0 until known)
        var browStamp = -1
        var pictures: [(seconds: Float, jpeg: Data)] = []      // the camera's picture, small, about five times a second
    }
    private let pictureContext = CIContext()

    /// Seconds recorded so far.
    var recordedSeconds: Double { take.map { CACurrentMediaTime() - $0.began } ?? 0 }

    func startRecording() {
        guard !recording else { return }
        take = Take()
        recording = true
    }

    /// The avatar's weights for the picture being drawn (from the view that draws it), while recording.
    func noteAvatar(_ weights: [Float]) {
        guard let take else { return }
        take.avatarWidth = weights.count
        take.avatar.append(Float(CACurrentMediaTime() - take.began))
        take.avatar.append(contentsOf: weights)
    }

    /// Ends the recording and writes it: meta.json (names and sizes) and three files of 32-bit floats.
    @discardableResult
    func stopRecording() -> URL? {
        guard let take else { return nil }
        self.take = nil
        recording = false
        guard take.measurements > 0 else {
            print("LIVE recording: nothing was measured, nothing saved")
            return nil
        }
        let stamp = DateFormatter()
        stamp.dateFormat = "yyyyMMdd_HHmmss"
        let folder = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Kayitlar").appendingPathComponent("canli_" + stamp.string(from: Date()))
        do {
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            let seconds = Double(take.raw[(take.measurements - 1) * (take.names.count + 2)])
            let meta: [String: Any] = [
                "tracker": "ARKit", "names": take.names, "rest": rest.map(Double.init), "avatar_names": AvatarScene.blendshapeNames, "seconds": seconds,
                "raw": ["file": "raw.f32", "rows": take.measurements, "columns": take.names.count + 2, "layout": "seconds, yaw, then one value per name"],
                "avatar": ["file": "avatar.f32", "rows": take.avatarWidth > 0 ? take.avatar.count / (take.avatarWidth + 1) : 0,
                           "columns": take.avatarWidth + 1, "layout": "seconds, then one weight per avatar name (mirrored)"],
                "mesh": ["file": "mesh.f32", "rows": take.meshWidth > 0 ? take.mesh.count / (take.meshWidth + 1) : 0,
                         "columns": take.meshWidth + 1, "layout": "seconds, then x y z of every vertex of the tracker's face mesh, metres"],
                "brows": ["file": "brows.f32", "rows": take.brows.count / 9, "columns": 9,
                          "layout": "seconds, then the heights in the camera's picture of the person's left brow (outer half, inner half) and right brow (outer, inner), of the distance between the eyes, then the same four at rest (0 until known)"],
                "pictures": ["folder": "pictures", "seconds": take.pictures.map { Double($0.seconds) },
                             "layout": "p_0000.jpg ...: the camera's picture as the sensor gives it (lying on its side), 480 px wide"],
            ]
            try JSONSerialization.data(withJSONObject: meta, options: [.prettyPrinted]).write(to: folder.appendingPathComponent("meta.json"))
            for (name, values) in [("raw.f32", take.raw), ("avatar.f32", take.avatar), ("mesh.f32", take.mesh), ("brows.f32", take.brows)] {
                try values.withUnsafeBufferPointer { Data(buffer: $0) }.write(to: folder.appendingPathComponent(name))
            }
            if !take.pictures.isEmpty {
                let pictures = folder.appendingPathComponent("pictures")
                try FileManager.default.createDirectory(at: pictures, withIntermediateDirectories: true)
                for (i, picture) in take.pictures.enumerated() {
                    try picture.jpeg.write(to: pictures.appendingPathComponent(String(format: "p_%04d.jpg", i)))
                }
            }
            lastRecording = (folder, seconds, take.measurements)
            print(String(format: "LIVE recorded %d measurements over %.1f s to Documents/Kayitlar/%@", take.measurements, seconds, folder.lastPathComponent))
            return folder
        } catch {
            print("LIVE recording could not be saved: \(error.localizedDescription)")
            return nil
        }
    }

    func start() {
        guard Self.supported else {
            problem = "Bu cihaz yüz izlemeyi desteklemiyor"
            return
        }
        problem = nil
        running = true
        measureRest()
        session.delegate = self
        let configuration = ARFaceTrackingConfiguration()
        configuration.isLightEstimationEnabled = false
        session.run(configuration, options: [.resetTracking, .removeExistingAnchors])
    }

    func stop() {
        stopRecording()
        session.pause()
        brows.reset()
        running = false
        tracking = false
        measuringRest = false
    }

    /// The head's turn in the portrait picture, mirrored. In the picture x goes right, y up and z towards the phone, and so do
    /// the face's own axes when it looks straight at it (ARKit: x to the face's left, y up, z out of the face); the turn is
    /// taken apart as the renderer puts it together, Ry(yaw) Rx(pitch) Rz(roll). A reflection turns and tilts the other way.
    private static func reflectedHead(face: simd_float4x4, view: simd_float4x4) -> [Float] {
        let turned = view * face
        let across = simd_normalize(simd_make_float3(turned.columns.0)), forward = simd_normalize(simd_make_float3(turned.columns.2))
        guard across.x.isFinite, forward.x.isFinite else { return [0, 0, 0] }
        let yaw = atan2(forward.x, forward.z), pitch = asin(max(-1, min(1, -forward.y)))
        // Undo yaw and pitch; what is left of `across` is the roll.
        let x = cos(yaw) * across.x - sin(yaw) * across.z, z = sin(yaw) * across.x + cos(yaw) * across.z
        let roll = atan2(cos(pitch) * across.y + sin(pitch) * z, x)
        let degrees = 180 / Float.pi
        return [-yaw * degrees, pitch * degrees, -roll * degrees]
    }

    func session(_ session: ARSession, didUpdate frame: ARFrame) {
        guard let face = frame.anchors.compactMap({ $0 as? ARFaceAnchor }).first, face.isTracked else {
            if tracking { tracking = false }
            let now = CACurrentMediaTime()
            if now - lastLog >= 1 {
                lastLog = now
                print("LIVE no face")
            }
            return
        }
        if names.isEmpty {
            names = face.blendShapes.keys.map(\.rawValue).sorted()
            calmIndices = names.indices.filter { !names[$0].hasPrefix("eyeLook") && !names[$0].hasPrefix("eyeBlink") && !names[$0].hasPrefix("eyeSquint") }
        }
        let byName = Dictionary(uniqueKeysWithValues: face.blendShapes.map { ($0.key.rawValue, $0.value.floatValue) })
        values = names.map { byName[$0] ?? 0 }

        // How far the head is turned about the vertical, measured in the room (so it does not matter how
        // the phone is held): the angle, seen from above, between the line from the face to the phone and
        // the way the face points. Counter-clockwise from above = the person's own left.
        let up = simd_float3(0, 1, 0)
        let forward = simd_make_float3(face.transform.columns.2)
        let toPhone = simd_make_float3(frame.camera.transform.columns.3) - simd_make_float3(face.transform.columns.3)
        func flat(_ v: simd_float3) -> simd_float3 { simd_normalize(v - simd_dot(v, up) * up) }
        let f = flat(forward), d = flat(toPhone)
        if f.x.isFinite && d.x.isFinite {
            yaw = atan2(simd_dot(simd_cross(d, f), up), simd_dot(d, f)) * 180 / .pi
        }
        head = Self.reflectedHead(face: face.transform, view: frame.camera.viewMatrix(for: .portrait))
        stamp &+= 1
        rateCount += 1
        let second = CACurrentMediaTime()
        if second - rateSince >= 1 {
            rate = second - rateSince < 3 ? Double(rateCount) / (second - rateSince) : 0
            rateCount = 0
            rateSince = second
        }
        if !tracking { tracking = true }
        if stamp % 2 == 0 { brows.offer(frame.capturedImage, frontal: abs(yaw) <= 12) }      // thirty times a second is plenty for the brows
        if restWanted {
            // Let the tracker settle for 0.6 s (its first values drift), then take the middle value of each shape over
            // 0.9 s, counting only the moments the face is turned to the phone (a turned head changes the tracker's values;
            // after four seconds whatever there is has to do).
            if restSamples.isEmpty && !measuringRest { measuringRest = true }
            if restSamples.isEmpty { restBegan = CACurrentMediaTime(); restSamples.append(values); headSamples = [] }
            let waited = CACurrentMediaTime() - restBegan
            if waited > 0.6, abs(yaw) <= 12 || waited > 3 { restSamples.append(values); headSamples.append(head) }
            if (waited > 1.5 && restSamples.count > 30) || (waited > 4 && restSamples.count > 5) {
                tookRest(middle(of: Array(restSamples.dropFirst())), why: "measured")
                if !headSamples.isEmpty { restHead = middle(of: headSamples) }
                restWanted = false
                restSamples = []
                recent = []
                recentYaw = []
                measuringRest = false
            }
        } else if !rest.isEmpty {
            recent.append(values)
            recentYaw.append(yaw)
            if recent.count > 60 { recent.removeFirst(); recentYaw.removeFirst() }
            if recent.count == 60, stamp % 15 == 0, recentYaw.allSatisfy({ abs($0) <= 10 }) {
                let still = calmIndices.allSatisfy { k in
                    var low = Float.infinity, high = -Float.infinity
                    for row in recent { low = min(low, row[k]); high = max(high, row[k]) }
                    return high - low <= 0.08
                }
                if still {
                    let calm = middle(of: recent)
                    if calmIndices.reduce(0, { $0 + calm[$1] }) < restCalm - 0.25 { tookRest(calm, why: "put right by a calmer face") }
                }
            }
        }
        if let take {
            if take.names.isEmpty { take.names = names }
            take.raw.append(Float(CACurrentMediaTime() - take.began))
            take.raw.append(yaw)
            take.raw.append(contentsOf: values)
            if brows.stamp != take.browStamp, let heights = brows.heights {
                take.browStamp = brows.stamp
                take.brows.append(Float(CACurrentMediaTime() - take.began))
                take.brows.append(contentsOf: heights)
                take.brows.append(contentsOf: brows.rest ?? [0, 0, 0, 0])
            }
            if take.measurements % 6 == 0 {             // the mesh about ten times a second
                let vertices = face.geometry.vertices
                take.meshWidth = vertices.count * 3
                take.mesh.append(Float(CACurrentMediaTime() - take.began))
                for v in vertices { take.mesh.append(contentsOf: [v.x, v.y, v.z]) }
            }
            if take.measurements % 12 == 0 {            // the camera's picture about five times a second, to see what the face really did
                let image = CIImage(cvPixelBuffer: frame.capturedImage)
                let scale = 480 / image.extent.width
                if let jpeg = pictureContext.jpegRepresentation(of: image.transformed(by: CGAffineTransform(scaleX: scale, y: scale)),
                                                                colorSpace: CGColorSpaceCreateDeviceRGB(),
                                                                options: [kCGImageDestinationLossyCompressionQuality as CIImageRepresentationOption: 0.8]) {
                    take.pictures.append((Float(CACurrentMediaTime() - take.began), jpeg))
                }
            }
            take.measurements += 1
            if CACurrentMediaTime() - take.began > 60 { stopRecording() }       // a recording is a minute at most
        }

        let now = CACurrentMediaTime()
        if now - lastLog >= 1 {         // once a second, for checking from a Mac (devicectl --console)
            lastLog = now
            let rise = brows.rise
            print(String(format: "LIVE jawOpen %.2f eyeBlink_L %.2f eyeBlink_R %.2f mouthSmile_L %.2f yaw %.0f, avatar's head %.0f %.0f %.0f, brows in the picture (L outer, inner, R outer, inner) %@",
                         byName["jawOpen"] ?? 0, byName["eyeBlink_L"] ?? 0, byName["eyeBlink_R"] ?? 0, byName["mouthSmile_L"] ?? 0, yaw, head[0], head[1], head[2],
                         rise.map { $0.map { String(format: "%+.3f", $0) }.joined(separator: " ") } ?? "-"))
        }
    }

    func session(_ session: ARSession, didFailWithError error: Error) {
        tracking = false
        running = false
        problem = (error as? ARError)?.code == .cameraUnauthorized ? "Kamera izni verilmedi" : "Yüz izleme başlatılamadı"
        print("LIVE error: \(error.localizedDescription)")
    }
}

/// The camera's own picture, small, so the person sees what the tracker sees.
struct LivePreview: UIViewRepresentable {
    let session: ARSession

    func makeUIView(context: Context) -> ARSCNView {
        let view = ARSCNView()
        view.session = session
        view.scene = SCNScene()
        view.automaticallyUpdatesLighting = false
        view.rendersCameraGrain = false
        view.preferredFramesPerSecond = 30
        view.isUserInteractionEnabled = false
        return view
    }

    func updateUIView(_ view: ARSCNView, context: Context) {}
}
