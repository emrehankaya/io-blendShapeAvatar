import Darwin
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

final class ProcessMeter {
    /// proc_pid_rusage gives processor time in mach ticks (on Apple silicon not nanoseconds).
    private static let nanosPerTick: Double = {
        var base = mach_timebase_info_data_t()
        mach_timebase_info(&base)
        return Double(base.numer) / Double(base.denom)
    }()
    private var last: [pid_t: (cpu: UInt64, at: TimeInterval)] = [:]

    /// The process and, with `tree`, every process under it.
    func usage(of root: pid_t, tree: Bool) -> ProcessUsage? {
        let pids = tree ? [root] + Self.descendants(of: root) : [root]
        var usage = ProcessUsage()
        let now = ProcessInfo.processInfo.systemUptime
        var seen = false
        for pid in pids {
            guard let info = Self.rusage(pid) else { continue }
            seen = true
            usage.memory += info.ri_phys_footprint
            usage.processes += 1
            let cpu = info.ri_user_time + info.ri_system_time
            if let before = last[pid], now > before.at, cpu >= before.cpu {
                usage.cpu += Double(cpu - before.cpu) * Self.nanosPerTick / 1e9 / (now - before.at) * 100
            }
            last[pid] = (cpu, now)
        }
        return seen ? usage : nil
    }

    private static func rusage(_ pid: pid_t) -> rusage_info_v4? {
        var info = rusage_info_v4()
        let status = withUnsafeMutablePointer(to: &info) { pointer in
            pointer.withMemoryRebound(to: rusage_info_t?.self, capacity: 1) { proc_pid_rusage(pid, RUSAGE_INFO_V4, $0) }
        }
        return status == 0 ? info : nil
    }

    private static func descendants(of pid: pid_t) -> [pid_t] {
        var found: [pid_t] = []
        var queue = [pid]
        while let parent = queue.popLast(), found.count < 256 {
            var children = [pid_t](repeating: 0, count: 128)
            let count = Int(proc_listchildpids(parent, &children, Int32(children.count * MemoryLayout<pid_t>.size)))
            guard count > 0 else { continue }
            let kids = children.prefix(min(count, children.count)).filter { $0 > 0 }
            found += kids
            queue += kids
        }
        return found
    }
}

/// How the avatar is being drawn, over the last second (AvatarNSView counts it as it draws).
struct FrameStats: Equatable {
    var fps: Double = 0
    var stepMS: Double = 0          // the processor's time per frame: controller, weights, renderer's draw call
    var gpuMS: Double = 0           // from asking for a frame to the GPU having finished it (avatar::Renderer::lateness)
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
