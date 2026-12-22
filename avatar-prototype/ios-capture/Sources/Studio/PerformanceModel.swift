import Foundation

/// What a process (and, if asked, everything it started) costs the Mac right now, read from the system the way
/// Activity Monitor reads it (proc_pid_rusage): memory is the physical footprint, Activity Monitor's "Memory" column
/// (on Apple silicon the GPU's buffers and textures count in it too); the processor is the share of one core used
/// since the last reading. Nothing is measured inside the avatar's own code: the numbers are the system's.
struct ProcessUsage: Equatable {
    var memory: UInt64 = 0          // bytes
    var cpu: Double = 0             // percent of one core
    var processes = 0
}

/// The numbers the performance card shows, once a second.
final class PerformanceModel: ObservableObject {
    struct Row: Identifiable, Equatable {
        let id: String
        let usage: ProcessUsage
    }
    @Published private(set) var app = ProcessUsage()
    @Published private(set) var frames = FrameStats()
    @Published private(set) var others: [Row] = []      // the helper and the tools running now, by what they do
    @Published private(set) var appHistory: [Double] = []   // MB, the last minute
    @Published private(set) var fpsHistory: [Double] = []
    private let meter = ProcessMeter()
    private var timer: Timer?
    /// What runs beside the app, asked for anew each second: what it does, its process, whether to count its children.
    var sources: () -> [(String, pid_t, Bool)] = { [] }
    var frameSource: () -> FrameStats = { FrameStats() }

    func start() {
        guard timer == nil else { return }
        tick()
        timer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in self?.tick() }
    }

    func stop() {
        timer?.invalidate()
        timer = nil
    }

    private func tick() {
        if let own = meter.usage(of: getpid(), tree: false) { app = own }
        frames = frameSource()
        others = sources().compactMap { name, pid, tree in meter.usage(of: pid, tree: tree).map { Row(id: name, usage: $0) } }
        appHistory = Array((appHistory + [Double(app.memory) / 1_048_576]).suffix(60))
        fpsHistory = Array((fpsHistory + [frames.fps]).suffix(60))
    }

    static func megabytes(_ bytes: UInt64) -> String {
        let mb = Double(bytes) / 1_048_576
        return mb >= 1024 ? String(format: "%.2f GB", mb / 1024) : String(format: "%.0f MB", mb)
    }
}
