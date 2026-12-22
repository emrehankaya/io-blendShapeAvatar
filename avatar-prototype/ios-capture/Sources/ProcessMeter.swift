import Darwin
import Foundation

/// What the app costs right now, from the system's own figures for its process, for the performance card
/// (PerformanceModel): memory is the physical footprint, the number the system limits the app by; the processor is the
/// share of one core used since the last reading. Nothing is measured inside the avatar's own code.
final class ProcessMeter {
    private var last: (cpu: Double, at: TimeInterval)?

    /// (An app on the iPhone sees only itself; the arguments are the Mac app's.)
    func usage(of root: pid_t, tree: Bool) -> ProcessUsage? {
        guard root == getpid() else { return nil }
        var used = rusage()
        guard getrusage(RUSAGE_SELF, &used) == 0 else { return nil }
        let seconds = { (t: timeval) in Double(t.tv_sec) + Double(t.tv_usec) / 1e6 }
        let cpu = seconds(used.ru_utime) + seconds(used.ru_stime), now = ProcessInfo.processInfo.systemUptime
        var usage = ProcessUsage(memory: UInt64(PerformanceTest.memoryMB() * 1_048_576), cpu: 0, processes: 1)
        if let last, now > last.at { usage.cpu = (cpu - last.cpu) / (now - last.at) * 100 }
        last = (cpu, now)
        return usage
    }
}
