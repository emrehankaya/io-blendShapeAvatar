import Foundation

/// A scene's light as the lighting panel sets it (avatar::Lighting in the shared renderer): the key light's place,
/// strength, colour and shadows, and the room's light. Each scene starts from its own file's light; what is set by
/// hand is kept per scene (UserDefaults) until "Sahnenin ışığı" brings the file's light back.
struct SceneLight: Codable, Equatable {
    var azimuth: Double = 0          // degrees round the head: 0 in front, +90 at the picture's right
    var elevation: Double = 30       // degrees above level
    var lux: Double = 30000
    var kelvin: Double = 6500        // the key light's colour as a temperature
    var shadows = true
    var softness: Double = 1         // how soft the shadows' edges are (PCSS penumbra scale)
    var room: Double = 30000         // the room's light (the HDRI), which also sets the backdrop's brightness

    /// The 9 numbers of AvatarFilament's setLighting.
    var values: [Float] {
        let c = SceneLight.rgb(kelvin: kelvin)
        return [Float(azimuth), Float(elevation), Float(lux), Float(c.0), Float(c.1), Float(c.2), shadows ? 1 : 0, Float(softness), Float(room)]
    }

    init() {}

    /// From the renderer's numbers (as the scene file set them); the colour becomes the nearest temperature.
    init(values v: [Float]) {
        azimuth = Double(v[0]); elevation = Double(v[1]); lux = Double(v[2])
        kelvin = SceneLight.kelvin(near: (Double(v[3]), Double(v[4]), Double(v[5])))
        shadows = v[6] > 0.5; softness = Double(v[7]); room = Double(v[8])
    }

    /// The light as lines of a scene file (assets/core/scenes): the key light's `light` line, the room's light
    /// and the shadows' softness, to be written into a scene or a preset (avatarproto/filament_scene.py).
    var sceneLines: String {
        let a = azimuth * .pi / 180, e = elevation * .pi / 180
        let dir = (-sin(a) * cos(e), -sin(e), -cos(a) * cos(e))
        let c = SceneLight.rgb(kelvin: kelvin)
        return String(format: "light %.3f %.3f %.3f %.2f %.2f %.2f %.0f %d\nibl … %.0f   (oda ışığı)\nshadow_softness %.2f",
                      dir.0, dir.1, dir.2, c.0, c.1, c.2, lux, shadows ? 1 : 0, room, softness)
    }

    /// A scene file's text with this light in place of its own: the first `light` line, the `ibl` and `skybox`
    /// intensities and the `look` line's shadow softness (its sixth number).
    func applied(to sceneText: String) -> String {
        let a = azimuth * .pi / 180, e = elevation * .pi / 180
        let c = SceneLight.rgb(kelvin: kelvin)
        var lightDone = false
        return sceneText.split(separator: "\n", omittingEmptySubsequences: false).map { line -> String in
            var f = line.split(separator: " ").map(String.init)
            switch f.first {
            case "light" where !lightDone && f.count >= 9:
                lightDone = true
                return String(format: "light %.4f %.4f %.4f %.3f %.3f %.3f %.0f %d", -sin(a) * cos(e), -sin(e), -cos(a) * cos(e),
                              c.0, c.1, c.2, lux, shadows ? 1 : 0)
            case "ibl" where f.count >= 3: f[2] = String(format: "%.0f", room); return f.joined(separator: " ")
            case "skybox" where f.count >= 3: f[2] = String(format: "%.0f", room); return f.joined(separator: " ")
            case "look" where f.count >= 7: f[6] = String(format: "%.2f", softness); return f.joined(separator: " ")
            default: return String(line)
            }
        }.joined(separator: "\n")
    }

    // MARK: kept per scene

    static func saved(scene: String) -> SceneLight? {
        guard let data = UserDefaults.standard.data(forKey: "lighting." + scene) else { return nil }
        return try? JSONDecoder().decode(SceneLight.self, from: data)
    }

    static func save(_ light: SceneLight?, scene: String) {
        if let light, let data = try? JSONEncoder().encode(light) {
            UserDefaults.standard.set(data, forKey: "lighting." + scene)
        } else {
            UserDefaults.standard.removeObject(forKey: "lighting." + scene)
        }
    }

    // MARK: colour temperature

    /// The colour of a black body at `kelvin`, sRGB, scaled so that its largest channel is 1 (Tanner Helland's fit
    /// to the CIE tables; good to a few percent from 1000 to 40000 K).
    static func rgb(kelvin: Double) -> (Double, Double, Double) {
        let t = kelvin / 100
        var r: Double, g: Double, b: Double
        if t <= 66 {
            r = 255
            g = 99.4708025861 * log(t) - 161.1195681661
            b = t <= 19 ? 0 : 138.5177312231 * log(t - 10) - 305.0447927307
        } else {
            r = 329.698727446 * pow(t - 60, -0.1332047592)
            g = 288.1221695283 * pow(t - 60, -0.0755148492)
            b = 255
        }
        let c = [r, g, b].map { min(max($0, 0), 255) / 255 }
        let top = max(c.max() ?? 1, 1e-3)
        return (c[0] / top, c[1] / top, c[2] / top)
    }

    /// The temperature whose colour is nearest to an sRGB colour (both scaled to a largest channel of 1).
    static func kelvin(near c: (Double, Double, Double)) -> Double {
        let top = max(c.0, c.1, c.2, 1e-3)
        let want = (c.0 / top, c.1 / top, c.2 / top)
        var best = 6500.0, bestError = Double.infinity
        for k in stride(from: 1500.0, through: 12000.0, by: 50.0) {
            let have = rgb(kelvin: k)
            let error = pow(have.0 - want.0, 2) + pow(have.1 - want.1, 2) + pow(have.2 - want.2, 2)
            if error < bestError { bestError = error; best = k }
        }
        return best
    }
}
