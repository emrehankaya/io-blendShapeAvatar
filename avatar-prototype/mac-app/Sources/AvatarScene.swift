import Foundation

/// Builds render jobs for the shared Filament renderer (filament_renderer/avatar_renderer.h), as the iPhone app's
/// AvatarScene does, from the app's own resources: the Mac's materials, the scenes and the shared drawing data.
enum AvatarScene {
    static let scenes: [(key: String, label: String)] = [("ofis", "Ofis"), ("ev", "Ev"), ("dis", "Dış mekân"), ("studyo", "Stüdyo")]

    /// How an avatar is drawn: as the person looks, or as the game hero (Hero). Kept with the avatar, in its style.txt.
    static let styles: [(key: String, label: String)] = [("gercekci", "Gerçekçi"), (Hero.style, "Kahraman")]

    static func style(of avatarFolder: URL) -> String {
        let text = (try? String(contentsOf: avatarFolder.appendingPathComponent("style.txt"), encoding: .utf8)) ?? ""
        let word = text.split(whereSeparator: \.isWhitespace).first.map(String.init) ?? ""
        // The hero only where he has been made.
        return word == Hero.style && Hero.isReady(avatarFolder) ? word : "gercekci"
    }

    static func setStyle(_ style: String, of avatarFolder: URL) {
        try? (style + "\n").write(to: avatarFolder.appendingPathComponent("style.txt"), atomically: true, encoding: .utf8)
    }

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

    /// The scenes for a style: the hero has a studio of his own besides the others.
    static func scenes(for style: String) -> [(key: String, label: String)] { style == Hero.style ? [(Hero.scene, "Vitrin")] + scenes : scenes }

    /// The hero's job: where he was baked, and the scene's own lines; in the rooms two soft rim lights besides.
    static func heroJob(avatarFolder: URL, scene: String, width: Int, height: Int, framing: Double) throws -> String {
        guard let resources = Bundle.main.resourcePath, let url = Bundle.main.url(forResource: scene, withExtension: "scene") else { throw Failure("Sahne dosyası uygulama paketinde yok: \(scene)") }
        if resources.contains(" ") || avatarFolder.path.contains(" ") { throw Failure("Yolda boşluk var; çizici boşluklu yolları okuyamaz:\n\(avatarFolder.path)") }
        let back = framing * (Double(width) / Double(max(height, 1)) < 0.9 ? min(0.9 / (Double(width) / Double(max(height, 1))), 1.4) : 1)
        var lines = try String(contentsOf: url, encoding: .utf8).replacingOccurrences(of: "{res}", with: resources).split(whereSeparator: \.isNewline).map { line -> String in
            let f = line.split(separator: " ").compactMap { Double($0) }
            return line.hasPrefix("lens ") && f.count == 3 ? String(format: "lens %.1f %.3f %.1f", f[0], f[1] * back, f[2]) : String(line)
        }
        if !lines.contains(where: { $0.hasPrefix("spot ") }) { lines += ["spot -0.62 0.50 -0.95 0.62 -0.36 0.90 0.80 0.88 1.0 14000", "spot 0.80 0.35 -0.80 -0.80 -0.22 0.78 1.0 0.88 0.74 16000"] }
        return (["hero \(Hero.folder(of: avatarFolder).path)", "materials \(resources)"] + lines).joined(separator: "\n") + "\n"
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
