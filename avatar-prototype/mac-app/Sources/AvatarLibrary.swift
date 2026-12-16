import AppKit
import Foundation

/// One avatar in the library: a folder written by tools/mac_make_avatar.py.
struct AvatarItem: Identifiable, Hashable {
    let id: String                      // the folder's name
    let folder: URL
    var name: String
    var created: Date?
    var video: String?
    var holdMM: Double?                 // how far the hair's edge leaves the skin under any expression (tools/hair_from_capture.py)
    var avatarFolder: URL { folder.appendingPathComponent("avatar") }
    var thumbnail: URL { folder.appendingPathComponent("thumbnail.png") }
    var hairUSDZ: URL { folder.appendingPathComponent("hair.usdz") }
    var talkVideo: URL { folder.appendingPathComponent("avatar_talk.mp4") }
    var ready: Bool { FileManager.default.fileExists(atPath: avatarFolder.appendingPathComponent("avatar.job").path) }
}

final class AvatarLibrary: ObservableObject {
    @Published private(set) var items: [AvatarItem] = []
    @Published var selection: AvatarItem.ID?

    private struct Info: Decodable {
        struct Hold: Decodable { let tied_worst_mm: Double? }
        let name: String?; let created: String?; let video: String?; let hold: Hold?
    }

    func reload() {
        let fm = FileManager.default
        let folders = (try? fm.contentsOfDirectory(at: Paths.library, includingPropertiesForKeys: nil)) ?? []
        let parser = ISO8601DateFormatter()
        parser.formatOptions = [.withFullDate, .withTime, .withColonSeparatorInTime, .withDashSeparatorInDate]
        parser.timeZone = .current              // the making tool writes this Mac's own time, without a zone
        items = folders.filter { $0.hasDirectoryPath }.compactMap { folder in
            let info = (try? Data(contentsOf: folder.appendingPathComponent("info.json"))).flatMap { try? JSONDecoder().decode(Info.self, from: $0) }
            var item = AvatarItem(id: folder.lastPathComponent, folder: folder, name: info?.name ?? folder.lastPathComponent,
                                  created: info?.created.flatMap { parser.date(from: $0) }, video: info?.video, holdMM: info?.hold?.tied_worst_mm)
            if item.name.isEmpty { item.name = folder.lastPathComponent }
            return item.ready ? item : nil
        }.sorted { ($0.created ?? .distantPast) > ($1.created ?? .distantPast) }
        if selection == nil || !items.contains(where: { $0.id == selection }) { selection = items.first?.id }
    }

    func item(_ id: AvatarItem.ID?) -> AvatarItem? { items.first { $0.id == id } }

    /// A new folder for an avatar to be made, named after the video.
    func newFolder(for video: URL) -> URL {
        let base = video.deletingPathExtension().lastPathComponent.replacingOccurrences(of: " ", with: "_")
        let stamp = DateFormatter()
        stamp.dateFormat = "yyyyMMdd_HHmmss"
        return Paths.library.appendingPathComponent("\(base)_\(stamp.string(from: Date()))")
    }

    /// The name the app shows (info.json). The folder keeps its own name: the avatar's files and the selection go by it.
    /// Returns why it could not be changed, or nil.
    @discardableResult
    func rename(_ item: AvatarItem, to wanted: String) -> String? {
        let name = wanted.split(whereSeparator: \.isWhitespace).joined(separator: " ")
        guard !name.isEmpty, name != item.name else { return nil }
        let file = item.folder.appendingPathComponent("info.json")
        do {
            var info: [String: Any] = [:]                   // all that is in the file besides the name stays
            if FileManager.default.fileExists(atPath: file.path) {
                guard let read = try JSONSerialization.jsonObject(with: Data(contentsOf: file)) as? [String: Any] else { return "Avatarın bilgi dosyası okunamadı." }
                info = read
            }
            info["name"] = name
            try JSONSerialization.data(withJSONObject: info, options: [.prettyPrinted, .sortedKeys, .withoutEscapingSlashes]).write(to: file, options: .atomic)
        } catch { return error.localizedDescription }
        reload()
        return nil
    }

    func moveToTrash(_ item: AvatarItem) {
        try? FileManager.default.trashItem(at: item.folder, resultingItemURL: nil)
        if selection == item.id { selection = nil }
        reload()
    }
}

/// Makes an avatar from a video with the project's tools, step by step (tools/mac_make_avatar.py).
final class MakeAvatarJob: ObservableObject, Identifiable {
    struct Step: Identifiable { let id: Int; let label: String; var began: Date?; var ended: Date? }
    /// A tool of a step, from when it starts (TASK) to when it ends (TOOK, with the seconds the making tool measured).
    struct Tool: Identifiable { let id: Int; var time: MakingTimings.Tool; let began: Date }
    let id = UUID()
    let video: URL
    let folder: URL
    let name: String
    @Published private(set) var steps: [Step] = ["Kareler seçiliyor", "3B model kuruluyor (Object Capture)", "Yüz ve kafa oturtuluyor",
                                                 "Saç işleniyor", "Son dokunuşlar"].enumerated().map { Step(id: $0.offset + 1, label: $0.element) }
    @Published private(set) var current = 0
    @Published private(set) var tools: [Tool] = []
    @Published private(set) var log: [String] = []
    @Published private(set) var finished: URL?
    @Published private(set) var failure: String?
    @Published private(set) var started = Date()
    private var ended: Date?
    private var process: ToolProcess?

    init(video: URL, folder: URL, name: String) {
        self.video = video
        self.folder = folder
        self.name = name
    }

    /// Seconds since the start; after the end, what the whole took.
    func elapsed(at now: Date) -> Double { started.distance(to: ended ?? now) }

    /// The times so far, as they are kept with the avatar once it is done.
    var timings: MakingTimings {
        let now = Date()
        return MakingTimings(started: nil, video: video.path, done: finished != nil, seconds: elapsed(at: now),
                             steps: steps.filter { $0.began != nil }.map { step in .init(step: step.id, what: step.label, seconds: step.began!.distance(to: step.ended ?? ended ?? now)) },
                             tasks: tools.map(\.time))
    }

    var running: Bool { process != nil && finished == nil && failure == nil }
    /// The making tool's process while it runs (for the performance card); its children are the steps' tools.
    var pid: pid_t? { running ? process?.pid : nil }

    func start() {
        if let problem = Paths.problem { failure = problem; return }
        started = Date()
        let process = ToolProcess(Paths.python, ["-u", Paths.tool("mac_make_avatar.py").path, "make", video.path, folder.path, "--name", name],
                                  line: { [weak self] in self?.heard($0) },
                                  ended: { [weak self] status in
                                      guard let self, self.finished == nil else { return }
                                      if self.failure == nil { self.failure = status == 15 ? "Durduruldu." : "Araç durdu (çıkış \(status))." }
                                      self.stopClock()
                                      self.process = nil
                                  })
        self.process = process
        do { try process.start() } catch { failure = error.localizedDescription; self.process = nil }
    }

    func cancel() {
        process?.stop()
        failure = "Durduruldu."
        stopClock()
        process = nil
    }

    private func stopClock() { if ended == nil { ended = Date() } }

    private func note(_ line: String) {
        log.append("[" + Format.clock(elapsed(at: Date())) + "] " + line)
        if log.count > 400 { log.removeFirst(log.count - 400) }
    }

    func heard(_ line: String) {
        let words = line.split(separator: " ", maxSplits: 3).map(String.init)
        switch words.first {
        case "STEP":                                        // the step's first tool starts
            if let n = Int(words[safe: 1] ?? ""), let k = steps.firstIndex(where: { $0.id == n }) {
                steps[k].began = Date()
                current = max(current, n)
            }
        case "TASK":                                        // several tools run at the same time, of more than one step
            if let number = Int(words[safe: 1] ?? ""), let step = Int(words[safe: 2] ?? "") {
                let parts = (words[safe: 3] ?? "").split(separator: "|", maxSplits: 1).map(String.init)
                tools.append(Tool(id: number, time: .init(step: step, tool: parts.first ?? "", what: parts[safe: 1] ?? parts.first ?? "",
                                                          began: elapsed(at: Date()), seconds: nil, ok: true), began: Date()))
                if let k = steps.firstIndex(where: { $0.id == step }) { steps[k].ended = nil }
            }
        case "TOOK":
            if let k = tools.firstIndex(where: { $0.id == Int(words[safe: 1] ?? "") }) {
                tools[k].time.seconds = Double(words[safe: 2] ?? "") ?? tools[k].began.distance(to: Date())
                tools[k].time.ok = words[safe: 3] != "failed"
            }
        case "OVER":                                        // the step has nothing more to run
            if let k = steps.firstIndex(where: { $0.id == Int(words[safe: 1] ?? "") }) { steps[k].ended = Date() }
        case "LOG":
            note(String(line.dropFirst(4)))
        case "DONE":
            for k in steps.indices where steps[k].ended == nil { steps[k].ended = Date() }
            finished = folder
            stopClock()
            process = nil
        case "FAIL":
            failure = String(line.dropFirst(5))
        default:
            if !line.isEmpty { note(line) }
        }
    }
}

extension Array {
    subscript(safe index: Int) -> Element? { indices.contains(index) ? self[index] : nil }
}
