import Darwin
import Foundation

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
