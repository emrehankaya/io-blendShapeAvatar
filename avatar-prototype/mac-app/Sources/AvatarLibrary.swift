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

    func moveToTrash(_ item: AvatarItem) {
        try? FileManager.default.trashItem(at: item.folder, resultingItemURL: nil)
        if selection == item.id { selection = nil }
        reload()
    }
}

/// Makes an avatar from a video with the project's tools, step by step (tools/mac_make_avatar.py).
final class MakeAvatarJob: ObservableObject, Identifiable {
    struct Step: Identifiable { let id: Int; let label: String; var began: Date?; var ended: Date? }
    let id = UUID()
    let video: URL
    let folder: URL
    let name: String
    @Published private(set) var steps: [Step] = ["Kareler seçiliyor", "3B model kuruluyor (Object Capture)", "Yüz ve kafa oturtuluyor",
                                                 "Saç işleniyor", "Son dokunuşlar"].enumerated().map { Step(id: $0.offset + 1, label: $0.element) }
    @Published private(set) var current = 0
    @Published private(set) var log: [String] = []
    @Published private(set) var finished: URL?
    @Published private(set) var failure: String?
    @Published private(set) var started = Date()
    private var process: ToolProcess?

    init(video: URL, folder: URL, name: String) {
        self.video = video
        self.folder = folder
        self.name = name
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
                                      self.process = nil
                                  })
        self.process = process
        do { try process.start() } catch { failure = error.localizedDescription; self.process = nil }
    }

    func cancel() {
        process?.stop()
        failure = "Durduruldu."
        process = nil
    }

    private func heard(_ line: String) {
        let words = line.split(separator: " ", maxSplits: 3).map(String.init)
        switch words.first {
        case "STEP":
            if let n = Int(words[safe: 1] ?? "") {
                for k in steps.indices where steps[k].id < n && steps[k].ended == nil { steps[k].ended = Date() }
                if let k = steps.firstIndex(where: { $0.id == n }) { steps[k].began = Date() }
                current = n
            }
        case "LOG":
            log.append(String(line.dropFirst(4)))
            if log.count > 400 { log.removeFirst(log.count - 400) }
        case "DONE":
            for k in steps.indices where steps[k].ended == nil { steps[k].ended = Date() }
            finished = folder
            process = nil
        case "FAIL":
            failure = String(line.dropFirst(5))
        default:
            if !line.isEmpty { log.append(line) }
        }
    }
}

extension Array {
    subscript(safe index: Int) -> Element? { indices.contains(index) ? self[index] : nil }
}
