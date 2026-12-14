import Foundation

/// Where things are. The app runs the project's own tools (the video pipeline, the live face helper), so it needs the
/// project: its folder is written into Info.plist when the app is built (AvatarPrototypeRoot), and can be changed with
/// the AVATAR_PROTOTYPE_ROOT environment variable.
enum Paths {
    static let root: URL = {
        if let given = ProcessInfo.processInfo.environment["AVATAR_PROTOTYPE_ROOT"] { return URL(fileURLWithPath: given) }
        let built = Bundle.main.object(forInfoDictionaryKey: "AvatarPrototypeRoot") as? String ?? ""
        return URL(fileURLWithPath: built).standardizedFileURL
    }()

    static var python: URL { root.appendingPathComponent(".venv/bin/python") }
    static func tool(_ name: String) -> URL { root.appendingPathComponent("tools").appendingPathComponent(name) }

    /// The avatars: one folder each. Inside the project's out/ (pictures of people never go into the repository), and
    /// on a path without spaces: the renderer's job reads its paths as words.
    static var library: URL {
        let url = root.appendingPathComponent("out/mac_app/avatars")
        try? FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        return url
    }

    /// Whether the project's tools can be run from here; why not otherwise.
    static var problem: String? {
        if !FileManager.default.fileExists(atPath: tool("mac_make_avatar.py").path) { return "Proje klasörü bulunamadı: \(root.path)" }
        if !FileManager.default.isExecutableFile(atPath: python.path) { return "Python ortamı yok: \(python.path) (README: uv venv)" }
        return nil
    }
}

/// Runs a command and hands each line it prints to `line` (on the main thread). Used for the tools.
final class ToolProcess {
    private let process = Process()
    private var buffer = Data()

    init(_ executable: URL, _ arguments: [String], line: @escaping (String) -> Void, ended: @escaping (Int32) -> Void) {
        process.executableURL = executable
        process.arguments = arguments
        process.currentDirectoryURL = Paths.root
        var environment = ProcessInfo.processInfo.environment
        environment["PYTHONUNBUFFERED"] = "1"
        process.environment = environment
        let pipe = Pipe()
        process.standardOutput = pipe
        process.standardError = pipe
        pipe.fileHandleForReading.readabilityHandler = { [weak self] handle in
            let data = handle.availableData
            guard let self, !data.isEmpty else { return }
            self.buffer.append(data)
            while let newline = self.buffer.firstIndex(of: 0x0A) {
                let text = String(decoding: self.buffer[self.buffer.startIndex..<newline], as: UTF8.self)
                self.buffer.removeSubrange(self.buffer.startIndex...newline)
                DispatchQueue.main.async { line(text) }
            }
        }
        process.terminationHandler = { finished in
            pipe.fileHandleForReading.readabilityHandler = nil
            DispatchQueue.main.async { ended(finished.terminationStatus) }
        }
    }

    func start() throws { try process.run() }

    /// The tool's process while it runs (for the performance card), else nil.
    var pid: pid_t? { process.isRunning ? process.processIdentifier : nil }

    /// Stops the tool and everything it started (the pipeline runs other tools in turn).
    func stop() {
        guard process.isRunning else { return }
        let killer = Process()
        killer.executableURL = URL(fileURLWithPath: "/usr/bin/pkill")
        killer.arguments = ["-TERM", "-P", String(process.processIdentifier)]
        try? killer.run()
        killer.waitUntilExit()
        process.terminate()
    }
}
