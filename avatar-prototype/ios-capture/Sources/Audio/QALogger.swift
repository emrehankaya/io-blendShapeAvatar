import Foundation
import OSLog

/// Stand-in for the main app's QALogger (which keeps a log file for UI automation): the copied
/// audio code calls it, here it only writes to the system log.
enum QALogger {
    private static let log = Logger(subsystem: Bundle.main.bundleIdentifier ?? "TrueDepthCapture", category: "Audio")
    static func info(_ message: String) { log.info("\(message, privacy: .public)") }
    static func error(_ message: String) { log.error("\(message, privacy: .public)") }
}
