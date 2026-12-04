import Foundation

/// Stand-in for the app's QALogger (which writes a log file into Documents): logs to stderr.
enum QALogger {
    static var verbose = false
    static func info(_ message: String) { if verbose { FileHandle.standardError.write((message + "\n").data(using: .utf8)!) } }
    static func error(_ message: String) { FileHandle.standardError.write(("ERROR: " + message + "\n").data(using: .utf8)!) }
}
