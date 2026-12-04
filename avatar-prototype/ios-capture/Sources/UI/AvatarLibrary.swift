import Foundation
import SwiftUI

/// One capture session in the app's Documents folder, with or without a finished avatar.
/// The avatar lives inside its session's folder and stays there until the session is deleted,
/// so every avatar that was ever made can be shown again.
struct CaptureEntry: Identifiable, Equatable {
    let folder: URL                 // capture_YYYYMMDD_HHMMSS
    let date: Date
    let photos: [URL]               // in shot order
    let hasDepth: Bool
    let avatarFolder: URL?          // nil until the avatar has been made
    let thumbnail: URL?             // the avatar's own small picture, once it has been drawn

    var id: String { folder.lastPathComponent }
    var frontPhoto: URL? { photos.first }
    /// What stands for this entry in a list: the avatar's picture, or the front photo until there is one.
    var picture: URL? { thumbnail ?? frontPhoto }

    var summary: String {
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

    private static let selectionKey = "selectedAvatar"

    init() {
        selectedID = UserDefaults.standard.string(forKey: Self.selectionKey)
        reload()
        preparing = entries.contains { $0.avatarFolder != nil && $0.thumbnail == nil }
    }

    /// Every finished avatar, newest first.
    var avatars: [CaptureEntry] { entries.filter { $0.avatarFolder != nil } }
    /// Captures whose avatar was never made (or failed).
    var unfinished: [CaptureEntry] { entries.filter { $0.avatarFolder == nil } }

    /// The avatar on the home screen: the chosen one, otherwise the newest.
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
            guard name.hasPrefix("capture_") else { return nil }
            guard let found = try? manager.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil) else { return nil }
            if found.isEmpty {                      // a capture that was opened and never shot (older versions left these)
                try? manager.removeItem(at: folder)
                return nil
            }
            let files = found.sorted { $0.lastPathComponent < $1.lastPathComponent }
            let photos = files.filter { $0.pathExtension.lowercased() == "jpg" }
            guard !photos.isEmpty else { return nil }
            let avatar = folder.appendingPathComponent("avatar")
            let hasAvatar = manager.fileExists(atPath: avatar.appendingPathComponent("avatar.job").path)
            let thumb = avatar.appendingPathComponent("thumb.png")
            let date = stamp.date(from: String(name.dropFirst("capture_".count)))
                ?? ((try? folder.resourceValues(forKeys: [.creationDateKey]).creationDate) ?? nil) ?? Date.distantPast
            return CaptureEntry(folder: folder, date: date, photos: photos, hasDepth: files.contains { $0.pathExtension == "depth" },
                                avatarFolder: hasAvatar ? avatar : nil,
                                thumbnail: hasAvatar && manager.fileExists(atPath: thumb.path) ? thumb : nil)
        }
        .sorted { $0.date > $1.date }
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
