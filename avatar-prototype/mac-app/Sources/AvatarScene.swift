import Foundation

/// Builds render jobs for the shared Filament renderer (filament_renderer/avatar_renderer.h), as the iPhone app's
/// AvatarScene does, from the app's own resources: the Mac's materials, the scenes and the shared drawing data.
enum AvatarScene {
    /// Scenes with a photograph behind the avatar.
    static let scenes: [(key: String, label: String)] = [("ofis", "Ofis"), ("ev", "Ev"), ("dis", "Dış mekân"), ("studyo", "Stüdyo")]
    /// Real places he stands and walks in (tools/make_places.py), those whose files are in the app.
    static let places: [(key: String, label: String)] = [("loft", "Loft"), ("kafe", "Kafe"), ("sokak", "Gece sokağı"), ("iskele", "İskele"), ("galeri", "Galeri")]
        .filter { Bundle.main.url(forResource: $0.0, withExtension: "place") != nil }

    static func label(_ scene: String) -> String { (scenes + places).first { $0.key == scene }?.label ?? scene }
    static func isPlace(_ scene: String) -> Bool { places.contains { $0.key == scene } }

    /// The camera for a distance of the slider: how far from the face, metres (the scene's `lens`), and how far for the
    /// views of the body (the renderer's `shot`). The scenes frame the face closely (the phone's view); a tall, narrow
    /// view steps back to keep the head's width. The slider's middle (1.25) is the body's own place, with some air for
    /// raised arms and a jump.
    static func distances(sceneMetres: Double, framing: Double, width: Int, height: Int, body: BodyView) -> (metres: Double, times: Double) {
        let aspect = Double(width) / Double(max(height, 1))
        return (sceneMetres * framing * (aspect < 0.72 ? min(0.72 / aspect, 1.25) : 1), framing / 1.25 * (body == .whole ? 1.12 : 1))
    }

    /// The camera's distance from the face in a scene's file.
    static func sceneMetres(_ scene: String) -> Double {
        guard let url = Bundle.main.url(forResource: scene, withExtension: "scene"), let text = try? String(contentsOf: url, encoding: .utf8),
              let line = text.split(whereSeparator: \.isNewline).first(where: { $0.hasPrefix("lens ") }) else { return 1.05 }
        return line.split(separator: " ").compactMap { Double($0) }.dropFirst().first ?? 1.05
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

    /// The job for an avatar folder, lit by one of the scenes. The avatar's own lines carry the paths of the place it
    /// was written; they are pointed at the folder as it is now.
    static func jobText(avatarFolder: URL, scene: String, width: Int, height: Int, framing: Double = 1, body: BodyView = .off) throws -> String {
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
        let camera = distances(sceneMetres: sceneMetres(scene), framing: framing, width: width, height: height, body: body)
        if let k = sceneLines.firstIndex(where: { $0.hasPrefix("lens ") }) {
            let fields = sceneLines[k].split(separator: " ").compactMap { Double($0) }
            if fields.count == 3 { sceneLines[k] = String(format: "lens %.1f %.3f %.1f", fields[0], camera.metres, fields[2]) }
        }
        if body != .off {                       // the default body under the head
            sceneLines.append("body \(resources)")
            sceneLines.append(String(format: "shot %@ %.3f", body.rawValue, camera.times))
        }
        return (["materials \(resources)", "size \(width) \(height)", "msaa 4"] + sceneLines + avatarLines).joined(separator: "\n") + "\n"
    }
}
