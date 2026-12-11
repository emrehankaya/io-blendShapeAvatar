import Foundation

/// Builds render jobs for the shared Filament renderer (filament_renderer/avatar_renderer.h), as the iPhone app's
/// AvatarScene does, from the app's own resources: the Mac's materials, the scenes and the shared drawing data.
enum AvatarScene {
    static let scenes: [(key: String, label: String)] = [("ofis", "Ofis"), ("ev", "Ev"), ("dis", "Dış mekân"), ("studyo", "Stüdyo")]

    /// Blendshape names in the order the avatar's morph targets are stored (the speech code and the controller use it).
    static let blendshapeNames: [String] = {
        guard let url = Bundle.main.url(forResource: "blendshapes", withExtension: "txt"),
              let text = try? String(contentsOf: url, encoding: .utf8) else { return [] }
        return text.split(whereSeparator: \.isNewline).map(String.init)
    }()

    struct Failure: LocalizedError {
        let errorDescription: String?
        init(_ text: String) { errorDescription = text }
    }

    /// The job for an avatar folder, lit by one of the scenes. The avatar's own lines carry the paths of the place it
    /// was written; they are pointed at the folder as it is now.
    static func jobText(avatarFolder: URL, scene: String, width: Int, height: Int, framing: Double = 1) throws -> String {
        guard let resources = Bundle.main.resourcePath,
              let sceneURL = Bundle.main.url(forResource: scene, withExtension: "scene") else {
            throw Failure("Sahne dosyası uygulama paketinde yok: \(scene)")
        }
        if resources.contains(" ") || avatarFolder.path.contains(" ") {
            throw Failure("Yolda boşluk var; çizici boşluklu yolları okuyamaz:\n\(avatarFolder.path)")
        }
        var sceneLines = try String(contentsOf: sceneURL, encoding: .utf8).replacingOccurrences(of: "{res}", with: resources)
            .split(whereSeparator: \.isNewline).map(String.init)
        var avatarLines: [String] = []
        for line in try String(contentsOf: avatarFolder.appendingPathComponent("avatar.job"), encoding: .utf8).split(whereSeparator: \.isNewline) {
            var fields = line.split(separator: " ").map(String.init)
            switch fields.first {
            case "dir": avatarLines.append("dir \(avatarFolder.path)")
            case "static": avatarLines.append("static \(resources)")
            case "lens": continue                                  // the view sets the camera
            case "part" where fields.count > 9 && fields[9] != "-":
                fields[9] = avatarFolder.appendingPathComponent((fields[9] as NSString).lastPathComponent).path
                avatarLines.append(fields.joined(separator: " "))
            default: avatarLines.append(String(line))
            }
        }
        // The scenes frame the face closely (the phone's view). The view can stand back to show the hair whole, and
        // a tall, narrow view steps back to keep the head's width.
        let aspect = Double(width) / Double(max(height, 1))
        if let k = sceneLines.firstIndex(where: { $0.hasPrefix("lens ") }) {
            let fields = sceneLines[k].split(separator: " ").compactMap { Double($0) }
            if fields.count == 3 {
                let back = framing * (aspect < 0.72 ? min(0.72 / aspect, 1.25) : 1)
                sceneLines[k] = String(format: "lens %.1f %.3f %.1f", fields[0], fields[1] * back, fields[2])
            }
        }
        return (["materials \(resources)", "size \(width) \(height)", "msaa 4"] + sceneLines + avatarLines).joined(separator: "\n") + "\n"
    }
}
