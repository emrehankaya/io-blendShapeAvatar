import Foundation
import SwiftUI

/// One capture session in the app's Documents folder, with or without a finished avatar.
/// The avatar lives inside its session's folder and stays there until the session is deleted,
/// so every avatar that was ever made can be shown again.
/// An avatar the Mac app made from a video can be put here too: its folder, named mac_..., with the avatar/ folder and
/// info.json (tools/mac_make_avatar.py). It has no photographs of its own, so it cannot be made again on the phone.
struct CaptureEntry: Identifiable, Equatable {
    static func == (a: CaptureEntry, b: CaptureEntry) -> Bool {
        a.folder == b.folder && a.name == b.name && a.photos == b.photos && a.avatarFolder == b.avatarFolder && a.thumbnail == b.thumbnail
    }


    let folder: URL                 // capture_YYYYMMDD_HHMMSS, or mac_...
    var name: String? = nil         // the name it was given (info.json)
    let date: Date
    let photos: [URL]               // in shot order
    let hasDepth: Bool
    let avatarFolder: URL?          // nil until the avatar has been made
    let thumbnail: URL?             // the avatar's own small picture, once it has been drawn
    var film: FilmInfo? = nil       // the video it is made from (since 21 December 2026; photographed before)
    var ready = false               // it came with the app (AvatarLibrary.bringReady)

    var id: String { folder.lastPathComponent }
    var frontPhoto: URL? { photos.first }
    /// What stands for this entry in a list: the avatar's picture, or the front photo until there is one.
    var picture: URL? { thumbnail ?? frontPhoto ?? (film == nil ? nil : FilmInfo.folder(folder).appendingPathComponent("poster.jpg")) }

    var fromMac: Bool { folder.lastPathComponent.hasPrefix("mac_") }
    /// What the entry is called: its name, or the day it was made.
    var title: String { name ?? Format.day(date) }

    var summary: String {
        if ready { return "Uygulamayla gelen avatar" }
        if fromMac { return "Mac'te videodan · " + Format.day(date) }
        if let film { return (name == nil ? "" : Format.day(date) + " · ") + (film.source == "camera" ? "telefonda çekilen videodan · " : "galerideki videodan · ") + Format.clock(film.seconds) }
        return (name == nil ? "" : Format.day(date) + " · ") +
        "\(photos.count) fotoğraf" + (hasDepth ? " · derinlikli" : "")
    }
}

/// The capture sessions on this phone, newest first, and which avatar the home screen shows.
@MainActor
final class AvatarLibrary: ObservableObject {
    @Published private(set) var entries: [CaptureEntry] = []
    /// The avatar the person chose; remembered between launches.
    @Published var selectedID: String? {
        didSet { UserDefaults.standard.set(selectedID, forKey: Self.selectionKey) }
    }
    /// True while small pictures are being drawn for avatars that have none yet. Nothing else
    /// should draw an avatar meanwhile (one drawing engine at a time).
    @Published private(set) var preparing = false

    private static let selectionKey = "selectedAvatar", orderKey = "avatarOrder"
    /// The avatars in the order the person put them in (their ids); empty until something was moved.
    private var order = UserDefaults.standard.stringArray(forKey: orderKey) ?? [] {
        didSet { UserDefaults.standard.set(order, forKey: Self.orderKey) }
    }

    init() {
        selectedID = UserDefaults.standard.string(forKey: Self.selectionKey)
        order += Self.bringReady().filter { !order.contains($0) }
        UserDefaults.standard.set(order, forKey: Self.orderKey)         // (in an init a property's didSet does not run)
        reload()
        preparing = entries.contains { $0.avatarFolder != nil && $0.thumbnail == nil }
    }

    /// Every finished avatar, in the person's own order; those made since come first. Newest first until something was moved.
    var avatars: [CaptureEntry] {
        let finished = entries.filter { $0.avatarFolder != nil }
        let place = Dictionary(order.enumerated().map { ($1, $0) }, uniquingKeysWith: { first, _ in first })
        return finished.filter { place[$0.id] == nil } + finished.filter { place[$0.id] != nil }.sorted { place[$0.id]! < place[$1.id]! }
    }
    /// Captures whose avatar was never made (or failed).
    var unfinished: [CaptureEntry] { entries.filter { $0.avatarFolder == nil } }

    /// The avatar on the home screen: the chosen one, otherwise the first of the list.
    var current: CaptureEntry? {
        avatars.first { $0.id == selectedID } ?? avatars.first
    }

    static var documents: URL { FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0] }

    func reload() {
        let manager = FileManager.default
        let folders = (try? manager.contentsOfDirectory(at: Self.documents, includingPropertiesForKeys: nil)) ?? []
        let stamp = DateFormatter()
        stamp.dateFormat = "yyyyMMdd_HHmmss"
        entries = folders.compactMap { folder -> CaptureEntry? in
            let name = folder.lastPathComponent
            if name.hasPrefix("mac_") { return Self.fromMac(folder) }
            guard name.hasPrefix("capture_") else { return nil }
            guard let found = try? manager.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil) else { return nil }
            if found.isEmpty {                      // a capture that was opened and never shot (older versions left these)
                try? manager.removeItem(at: folder)
                return nil
            }
            let files = found.sorted { $0.lastPathComponent < $1.lastPathComponent }
            let photos = files.filter { $0.pathExtension.lowercased() == "jpg" }
            let film = FilmInfo.load(folder)
            let info = Self.info(folder), ready = info["ready"] as? Bool ?? false
            guard !photos.isEmpty || film != nil || ready else { return nil }
            let avatar = folder.appendingPathComponent("avatar")
            let hasAvatar = manager.fileExists(atPath: avatar.appendingPathComponent("avatar.job").path)
            let thumb = avatar.appendingPathComponent("thumb.png")
            let date = stamp.date(from: String(name.dropFirst("capture_".count)))
                ?? ((try? folder.resourceValues(forKeys: [.creationDateKey]).creationDate) ?? nil) ?? Date.distantPast
            return CaptureEntry(folder: folder, name: info["name"] as? String, date: date, photos: photos, hasDepth: files.contains { $0.pathExtension == "depth" },
                                avatarFolder: hasAvatar ? avatar : nil,
                                thumbnail: hasAvatar && manager.fileExists(atPath: thumb.path) ? thumb : nil, film: film, ready: ready)
        }
        .sorted { $0.date > $1.date }
    }

    private static func info(_ folder: URL) -> [String: Any] {
        (try? Data(contentsOf: folder.appendingPathComponent("info.json"))).flatMap { try? JSONSerialization.jsonObject(with: $0) as? [String: Any] } ?? [:]
    }

    private static func fromMac(_ folder: URL) -> CaptureEntry? {
        let manager = FileManager.default
        let avatar = folder.appendingPathComponent("avatar"), thumb = avatar.appendingPathComponent("thumb.png")
        guard manager.fileExists(atPath: avatar.appendingPathComponent("avatar.job").path) else { return nil }
        let info = info(folder)
        let parser = DateFormatter()                 // the Mac's making tool writes its own time, without a zone
        parser.locale = Locale(identifier: "en_US_POSIX")
        parser.dateFormat = "yyyy-MM-dd'T'HH:mm:ss"
        let made = (info["created"] as? String).flatMap { parser.date(from: String($0.prefix(19))) }
        return CaptureEntry(folder: folder, name: info["name"] as? String ?? String(folder.lastPathComponent.dropFirst(4)),
                            date: made ?? .distantPast, photos: [], hasDepth: false, avatarFolder: avatar,
                            thumbnail: manager.fileExists(atPath: thumb.path) ? thumb : nil, ready: info["ready"] as? Bool ?? false)
    }

    /// Lays the avatars that came with the app (ReadyAvatars in its bundle, tools/ready_avatars.py) among the person's own, in the order
    /// they have there. Each one once: deleted, it does not come back. Returns those that are new here.
    /// The files are not written twice: iOS shares a copy's blocks with the original until one of the two changes.
    private static func bringReady() -> [String] {
        let manager = FileManager.default, key = "readyAvatarsBrought"
        guard let from = Bundle.main.url(forResource: "ReadyAvatars", withExtension: nil),
              let data = try? Data(contentsOf: from.appendingPathComponent("list.json")),
              let ids = try? JSONDecoder().decode([String].self, from: data) else { return [] }
        var brought = UserDefaults.standard.stringArray(forKey: key) ?? []
        let half = manager.temporaryDirectory.appendingPathComponent("ready")
        var new: [String] = []
        for id in ids where !brought.contains(id) {
            var home = documents.appendingPathComponent(id)
            if !manager.fileExists(atPath: home.path) {              // (on the phone they were taken from they are there already)
                do {
                    try? manager.removeItem(at: half)                // whole or not at all, should the app be closed meanwhile
                    try manager.copyItem(at: from.appendingPathComponent(id), to: half)
                    try manager.moveItem(at: half, to: home)
                } catch {
                    print("READY \(id): \(error.localizedDescription)")
                    continue                                         // tried again at the next start
                }
                var kept = URLResourceValues()
                kept.isExcludedFromBackup = true                     // the app brings them again
                try? home.setResourceValues(kept)
                new.append(id)
            }
            brought.append(id)
        }
        UserDefaults.standard.set(brought, forKey: key)
        return new
    }

    /// The name the app shows (info.json in the entry's folder; the folder keeps its own). An empty name takes it away.
    /// Returns why it could not be changed, or nil.
    func rename(_ entry: CaptureEntry, to wanted: String) -> String? {
        let name = wanted.split(whereSeparator: \.isWhitespace).joined(separator: " ")
        var info = Self.info(entry.folder)                       // all that is in the file besides the name stays
        info["name"] = name.isEmpty ? nil : name
        do {
            try JSONSerialization.data(withJSONObject: info, options: [.prettyPrinted, .sortedKeys, .withoutEscapingSlashes])
                .write(to: entry.folder.appendingPathComponent("info.json"), options: .atomic)
        } catch { return error.localizedDescription }
        reload()
        return nil
    }

    /// Moves avatars to another place in the list (what a List's onMove gives).
    func move(from: IndexSet, to: Int) {
        var ids = avatars.map(\.id)
        ids.move(fromOffsets: from, toOffset: to)
        objectWillChange.send()
        order = ids
    }

    /// Draws the small picture of every avatar that has none (avatars made before the list existed).
    func prepareThumbnails() async {
        let missing = entries.compactMap { $0.thumbnail == nil ? $0.avatarFolder : nil }
        guard !missing.isEmpty else {
            preparing = false
            return
        }
        preparing = true
        await Task.detached(priority: .userInitiated) {
            for avatar in missing { try? AvatarScene.writeThumbnail(avatarFolder: avatar) }
        }.value
        reload()
        preparing = false
    }

    /// Removes a capture with its photos and its avatar. There is no way back.
    func delete(_ entry: CaptureEntry) {
        try? FileManager.default.removeItem(at: entry.folder)
        if selectedID == entry.id { selectedID = nil }
        reload()
    }
}
