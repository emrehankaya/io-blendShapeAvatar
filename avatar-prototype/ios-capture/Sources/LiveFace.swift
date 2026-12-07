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

    let session = ARSession()
    @Published private(set) var tracking = false        // a face is being followed right now
    @Published private(set) var problem: String?

    // The latest measurement; read on the main thread by the view that draws the avatar.
    private(set) var names: [String] = []               // ARKit's own names, e.g. "jawOpen", "eyeBlink_L"
    private(set) var values: [Float] = []
    private(set) var yaw: Float = 0                     // degrees; positive when the person turns to their own left
    private(set) var stamp = 0                          // goes up with every measurement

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

    /// Measures the resting face anew over the next second and a half.
    func measureRest() {
        restWanted = true
        restSamples = []
        if tracking { measuringRest = true }
    }
    private var lastLog = 0.0

    // Recording: what the tracker measures, what the avatar is given and, a few times a second, the
    // tracker's own mesh of the person's face, kept until the recording is stopped and then written to
    // Documents/Kayitlar. For finding out why the avatar does not do what the face does.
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
    }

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
            ]
            try JSONSerialization.data(withJSONObject: meta, options: [.prettyPrinted]).write(to: folder.appendingPathComponent("meta.json"))
            for (name, values) in [("raw.f32", take.raw), ("avatar.f32", take.avatar), ("mesh.f32", take.mesh)] {
                try values.withUnsafeBufferPointer { Data(buffer: $0) }.write(to: folder.appendingPathComponent(name))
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
        measureRest()
        session.delegate = self
        let configuration = ARFaceTrackingConfiguration()
        configuration.isLightEstimationEnabled = false
        session.run(configuration, options: [.resetTracking, .removeExistingAnchors])
    }

    func stop() {
        stopRecording()
        session.pause()
        tracking = false
        measuringRest = false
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
        stamp &+= 1
        if !tracking { tracking = true }
        if restWanted {
            // Let the tracker settle for 0.6 s (its first values drift), then take the middle value of each shape over 0.9 s.
            if restSamples.isEmpty && !measuringRest { measuringRest = true }
            if restSamples.isEmpty { restBegan = CACurrentMediaTime(); restSamples.append(values) }
            let waited = CACurrentMediaTime() - restBegan
            if waited > 0.6 { restSamples.append(values) }
            if waited > 1.5, restSamples.count > 5 {
                let kept = Array(restSamples.dropFirst())
                rest = (0..<values.count).map { k in
                    let column = kept.map { $0[k] }.sorted()
                    return column[column.count / 2]
                }
                restStamp &+= 1
                restWanted = false
                restSamples = []
                measuringRest = false
                let shown = ["jawOpen", "mouthClose", "browDown_L", "browDown_R", "browInnerUp", "eyeSquint_L", "mouthLowerDown_L", "mouthUpperUp_L"]
                print("LIVE rest measured: " + shown.compactMap { name in names.firstIndex(of: name).map { String(format: "%@ %.2f", name, rest[$0]) } }.joined(separator: ", "))
            }
        }
        if let take {
            if take.names.isEmpty { take.names = names }
            take.raw.append(Float(CACurrentMediaTime() - take.began))
            take.raw.append(yaw)
            take.raw.append(contentsOf: values)
            if take.measurements % 6 == 0 {             // the mesh about ten times a second
                let vertices = face.geometry.vertices
                take.meshWidth = vertices.count * 3
                take.mesh.append(Float(CACurrentMediaTime() - take.began))
                for v in vertices { take.mesh.append(contentsOf: [v.x, v.y, v.z]) }
            }
            take.measurements += 1
            if CACurrentMediaTime() - take.began > 60 { stopRecording() }       // a recording is a minute at most
        }

        let now = CACurrentMediaTime()
        if now - lastLog >= 1 {         // once a second, for checking from a Mac (devicectl --console)
            lastLog = now
            print(String(format: "LIVE jawOpen %.2f eyeBlink_L %.2f eyeBlink_R %.2f mouthSmile_L %.2f yaw %.0f",
                         byName["jawOpen"] ?? 0, byName["eyeBlink_L"] ?? 0, byName["eyeBlink_R"] ?? 0, byName["mouthSmile_L"] ?? 0, yaw))
        }
    }

    func session(_ session: ARSession, didFailWithError error: Error) {
        tracking = false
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
