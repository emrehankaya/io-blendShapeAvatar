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

    let session = ARSession()
    @Published private(set) var tracking = false        // a face is being followed right now
    @Published private(set) var problem: String?

    // The latest measurement; read on the main thread by the view that draws the avatar.
    private(set) var names: [String] = []               // ARKit's own names, e.g. "jawOpen", "eyeBlink_L"
    private(set) var values: [Float] = []
    private(set) var yaw: Float = 0                     // degrees; positive when the person turns to their own left
    private(set) var stamp = 0                          // goes up with every measurement
    private var lastLog = 0.0

    func start() {
        guard Self.supported else {
            problem = "Bu cihaz yüz izlemeyi desteklemiyor"
            return
        }
        problem = nil
        session.delegate = self
        let configuration = ARFaceTrackingConfiguration()
        configuration.isLightEstimationEnabled = false
        session.run(configuration, options: [.resetTracking, .removeExistingAnchors])
    }

    func stop() {
        session.pause()
        tracking = false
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
