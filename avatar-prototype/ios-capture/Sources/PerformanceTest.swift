import SwiftUI
import UIKit

/// The work plan's performance check: the speaking avatar on screen for three minutes, counting
/// the frames actually drawn each second and watching memory and the phone's thermal state.
///
///   xcrun devicectl device process launch --console --device <id> com.emrehan.TrueDepthCapture -- -perf <session> [seconds]
///
/// The phone must be unlocked. The clip plays muted in a loop; the result is printed and written
/// to Documents/perf_<session>.json, then the app quits.
enum PerformanceTest {
    static var request: (session: String, seconds: Int)? = {
        let args = CommandLine.arguments
        guard let i = args.firstIndex(of: "-perf"), i + 1 < args.count else { return nil }
        return (args[i + 1], i + 2 < args.count ? Int(args[i + 2]) ?? 180 : 180)
    }()

    static func memoryMB() -> Double {
        var info = task_vm_info_data_t()
        var count = mach_msg_type_number_t(MemoryLayout<task_vm_info_data_t>.size / MemoryLayout<integer_t>.size)
        let ok = withUnsafeMutablePointer(to: &info) {
            $0.withMemoryRebound(to: integer_t.self, capacity: Int(count)) { task_info(mach_task_self_, task_flavor_t(TASK_VM_INFO), $0, &count) }
        }
        return ok == KERN_SUCCESS ? Double(info.phys_footprint) / 1_048_576 : 0
    }

    static func thermalName(_ state: ProcessInfo.ThermalState) -> String {
        switch state {
        case .nominal: return "nominal"
        case .fair: return "fair"
        case .serious: return "serious"
        case .critical: return "critical"
        @unknown default: return "unknown"
        }
    }
}

@MainActor
final class PerformanceRun: ObservableObject {
    @Published var playback: SpeechPlayback?
    let inputs = FaceInputs()
    @Published var status = "Hazırlanıyor…"

    private var perSecond: [Int] = []          // frames drawn in each elapsed second
    private var skipped = 0                    // screen refreshes on which no frame was drawn
    private var worstGap = 0.0                 // longest time between two drawn frames, seconds
    private var lastDrawn: CFTimeInterval?
    private var began: CFTimeInterval?
    private var thermal: [String] = []
    private var memory: [Double] = []
    private var finished = false
    let session: String
    let seconds: Int

    init(session: String, seconds: Int) {
        self.session = session
        self.seconds = seconds
    }

    func start() {
        UIApplication.shared.isIdleTimerDisabled = true
        Task {
            // Always the same clip, whatever the list begins with, so that one measurement can be held against another.
            let clips = SpeechDriver.bundledClips()
            guard let clip = clips.first(where: { $0.name == "03_Chirp3-HD-Sulafat" }) ?? clips.first else { return fail("pakette ses yok") }
            do {
                let take = try await SpeechDriver.prepare(wav: clip.wav, closures: clip.closures)
                let fresh = try SpeechPlayback(take: take, wav: clip.wav, loop: true, volume: 0)
                playback = fresh
                fresh.play()
                status = "Ölçülüyor: \(seconds) sn"
            } catch {
                fail(error.localizedDescription)
            }
        }
    }

    private func fail(_ text: String) {
        print("PERF error: \(text)")
        exit(1)
    }

    /// Every screen refresh, from the avatar view.
    func frame(drawn: Bool, time: CFTimeInterval) {
        guard playback != nil, !finished else { return }
        guard let began else {
            self.began = time
            lastDrawn = drawn ? time : nil
            return
        }
        let second = Int(time - began)
        if second >= seconds { return finish() }
        while perSecond.count <= second {              // a new second begins: note the phone's state
            perSecond.append(0)
            thermal.append(PerformanceTest.thermalName(ProcessInfo.processInfo.thermalState))
            memory.append(PerformanceTest.memoryMB())
            if perSecond.count % 30 == 0 {
                let recent = perSecond.dropLast().suffix(30)
                print(String(format: "PERF %3d s: last 30 s mean %.1f fps, min %d fps; thermal %@; memory %.0f MB", perSecond.count,
                             Double(recent.reduce(0, +)) / Double(max(recent.count, 1)), recent.min() ?? 0, thermal.last ?? "", memory.last ?? 0))
            }
        }
        if drawn {
            perSecond[second] += 1
            if let lastDrawn { worstGap = max(worstGap, time - lastDrawn) }
            lastDrawn = time
        } else {
            skipped += 1
        }
    }

    private func finish() {
        finished = true
        let fps = perSecond.map(Double.init)
        let sorted = fps.sorted()
        let mean = fps.reduce(0, +) / Double(max(fps.count, 1))
        let low = sorted.isEmpty ? 0 : sorted[Int(Double(sorted.count - 1) * 0.01)]
        var device = utsname()
        uname(&device)
        let machine = withUnsafePointer(to: &device.machine) { $0.withMemoryRebound(to: CChar.self, capacity: 1) { String(cString: $0) } }
        let bounds = UIScreen.main.nativeBounds
        print(String(format: "PERF RESULT %@, %d s on screen (%.0fx%.0f), %d Hz display: mean %.1f fps, min %.0f fps, 1%% low %.0f fps, seconds under 30 fps: %d, refreshes without a frame: %d, longest gap %.0f ms",
                     machine, fps.count, bounds.width, bounds.height, UIScreen.main.maximumFramesPerSecond, mean, sorted.first ?? 0, low,
                     fps.filter { $0 < 30 }.count, skipped, worstGap * 1000))
        print("PERF RESULT thermal: start \(thermal.first ?? "?"), end \(thermal.last ?? "?"), worst \(["nominal", "fair", "serious", "critical"].last { thermal.contains($0) } ?? "?"); "
              + String(format: "memory start %.0f MB, end %.0f MB, peak %.0f MB", memory.first ?? 0, memory.last ?? 0, memory.max() ?? 0))
        let out: [String: Any] = ["device": machine, "seconds": fps.count, "fps_per_second": perSecond, "thermal_per_second": thermal,
                                  "memory_mb_per_second": memory, "skipped_refreshes": skipped, "longest_gap_ms": worstGap * 1000]
        let url = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("perf_\(session).json")
        try? JSONSerialization.data(withJSONObject: out).write(to: url)
        exit(0)
    }
}

/// Full-screen avatar for the measurement.
struct PerformanceScreen: View {
    @StateObject private var run: PerformanceRun
    private let avatarFolder: URL

    init(session: String, seconds: Int) {
        _run = StateObject(wrappedValue: PerformanceRun(session: session, seconds: seconds))
        avatarFolder = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            .appendingPathComponent(session).appendingPathComponent("avatar")
    }

    var body: some View {
        ZStack(alignment: .top) {
            MeasuredAvatarView(avatarFolder: avatarFolder, inputs: run.inputs, speech: run.playback) { drawn, time in run.frame(drawn: drawn, time: time) }
                .ignoresSafeArea()
            Text(run.status)
                .font(.footnote)
                .padding(8)
                .background(.black.opacity(0.5), in: Capsule())
                .foregroundStyle(.white)
                .padding(.top, 8)
        }
        .onAppear { run.start() }
    }
}

private struct MeasuredAvatarView: UIViewRepresentable {
    let avatarFolder: URL
    let inputs: FaceInputs
    let speech: SpeechPlayback?
    let onFrame: (Bool, CFTimeInterval) -> Void

    func makeUIView(context: Context) -> AvatarMetalView { AvatarMetalView() }

    func updateUIView(_ view: AvatarMetalView, context: Context) {
        inputs.speech = speech
        view.inputs = inputs
        view.onFrame = onFrame
        view.show(avatarFolder: avatarFolder, scene: "ev")
    }
}
