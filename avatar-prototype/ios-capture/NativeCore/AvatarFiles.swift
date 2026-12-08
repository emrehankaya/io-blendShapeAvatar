// Writes a fitted, textured head as the files the renderer draws (filament_renderer/).
// Swift twin of core/src/avatar.cpp (itself a port of the per-person part of avatarproto/export_scn.py and of
// texture.iris_color and texture.eye_picture); core/include/avatar_core_avatar.h describes the interface.
//
// What differs from person to person is written to `outDir`: positions.f32, normals.f32,
// M_Face.rgba (the skin texture) and avatar.job (the avatar's lines of a render job: where
// its files are, the mesh size, the look-at point and one line per part with its colour).
// What is the same for everyone (texture coordinates, triangles, blendshape deltas, ambient
// occlusion, the list of parts) is read from `staticDir`, exported once per template by
// tools/export_core.py.
import Foundation

/// The person's eye colour (0..255), from the iris ring in the most frontal photo. Twin of avc_iris_color.
public func irisColor(views: [TextureView]) -> [Float] {
    AvatarWriter.irisColor(views)
}

/// The person's own eyes, added to an avatar that writeAvatar has written to outDir (port of
/// avatarproto/texture.py eye_picture): the iris as a round picture and the colour of the white of the eye,
/// both read from the most frontal photo, and how large the iris is. Writes outDir/iris.rgba and the lines
/// "iris iris.rgba <side> <radius in metres>" and "sclera r g b" (0..1) at the end of outDir/avatar.job; the
/// renderer paints an iris from the iris part's colour when the iris line is missing (too little of the eyes
/// showed in the photo). `points` is the fitted head. Returns whether the photo gave a picture.
/// Twin of avc_add_eyes.
public func addEyes(template: HeadTemplate, points: [Float], views: [TextureView], outDir: String) throws -> Bool {
    try AvatarWriter.addEyes(template, points, views, outDir)
}

/// textureRGB: size x size x 3, as bakeTexture returns it (empty: no texture). skinTone and irisRGB: 0..255.
/// Twin of avc_write_avatar.
public func writeAvatar(template: HeadTemplate, points: [Float], textureRGB: [UInt8], textureSize: Int, skinTone: [Float], irisRGB: [Float],
                        staticDir: String, outDir: String) throws {
    try AvatarWriter.write(template, points, textureRGB, textureSize, skinTone, irisRGB, staticDir, outDir)
}

private enum AvatarWriter {
    // std::min and std::max, which keep their first argument when the two do not compare.
    @inline(__always) static func cmin<T: Comparable>(_ a: T, _ b: T) -> T { b < a ? b : a }
    @inline(__always) static func cmax<T: Comparable>(_ a: T, _ b: T) -> T { a < b ? b : a }

    /// int(x) as the C++ gives it on arm64: towards zero, 0 for NaN, the ends of the range beyond it
    /// (Swift's own conversion stops the program there).
    static func toInt(_ x: Double) -> Int {
        if x > -9.0e18 && x < 9.0e18 { return Int(x) }
        return x.isNaN ? 0 : (x < 0 ? Int.min : Int.max)
    }

    static func writeFile(_ path: String, _ data: UnsafeRawPointer?, _ bytes: Int) throws {
        guard let f = fopen(path, "wb") else { throw CoreError("cannot write " + path) }
        let done = bytes > 0 ? fwrite(data, 1, bytes, f) : 0
        fclose(f)
        if done != bytes { throw CoreError("short write: " + path) }
    }

    /// A number as a C++ stream writes it (six significant digits, "%g").
    static func text(_ value: Double) -> String { String(format: "%g", value) }

    static func percentile(_ values: [Double], _ q: Double) -> Double {          // numpy's default: linear between ranks
        let v = values.sorted()
        let pos = q / 100.0 * Double(v.count - 1)
        let lo = Int(pos.rounded(.down)), hi = min(lo + 1, v.count - 1)
        return v[lo] + (v[hi] - v[lo]) * (pos - Double(lo))
    }

    static func median(_ values: [Double]) -> Double {
        let v = values.sorted()
        let m = v.count / 2
        return v.count % 2 != 0 ? v[m] : 0.5 * (v[m - 1] + v[m])
    }

    // The lids' outline in MediaPipe's landmarks, one ring per eye (texture.EYE_OUTLINES).
    static let eyeOutlines: [[Int]] = [[33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246],
                                       [362, 382, 381, 380, 374, 373, 390, 249, 263, 466, 388, 387, 386, 385, 384, 398]]
    static let irisReach = 1.3          // the iris picture reaches this many iris radii from its centre
    static let irisRings = 26, irisSide = 128
    static let irisCentres = [468, 473], irisRingPoints = [[469, 470, 471, 472], [474, 475, 476, 477]]

    /// Inside the closed outline (16 x,y pairs) and at least `margin` away from it (texture._inside_outline).
    static func insideOutline(_ x: Double, _ y: Double, _ outline: [Double], _ margin: Double) -> Bool {
        var inside = false
        var near = 1e300
        for i in 0..<16 {
            let ax = outline[2 * i], ay = outline[2 * i + 1], bx = outline[2 * ((i + 1) % 16)], by = outline[2 * ((i + 1) % 16) + 1]
            if (ay > y) != (by > y) && x < ax + (y - ay) * (bx - ax) / (by == ay ? 1e-12 : by - ay) { inside = !inside }
            var along = ((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / cmax((bx - ax) * (bx - ax) + (by - ay) * (by - ay), 1e-12)
            along = cmin(cmax(along, 0.0), 1.0)
            near = cmin(near, hypot(x - ax - along * (bx - ax), y - ay - along * (by - ay)))
        }
        return inside && near >= margin
    }

    static func smoothstep(_ a: Double, _ b: Double, _ x: Double) -> Double {
        let t = cmin(cmax((x - a) / (b - a), 0.0), 1.0)
        return t * t * (3 - 2 * t)
    }

    struct Eyes {
        var picture = false
        var rgba: [UInt8] = []                          // irisSide x irisSide x 4
        var sclera = [196.0, 186.0, 178.0]              // texture.SCLERA_FALLBACK
        var radius = 0.0                                // of the iris, as a share of the distance between the two iris centres
    }

    /// The most frontal photo: the head's forward axis (-Y) points straight at the camera.
    static func mostFrontal(_ views: [TextureView]) -> Int {
        var best = 0
        var bestYaw = 1e9
        for k in 0..<views.count {
            let R = views[k].R
            let yaw = abs(atan2(-R[1], R[7]))           // forward = R * (0,-1,0); yaw = atan2(fx, -fz)
            if yaw < bestYaw {
                bestYaw = yaw
                best = k
            }
        }
        return best
    }

    /// Whether the photo and its landmarks are there (the C++ asks whether the pointers are set).
    static func readable(_ v: TextureView) -> Bool {
        v.landmarks.count >= landmarkCount * 2 && !v.pixels.isEmpty && v.pixels.count >= v.width * v.height * v.channels
    }

    /// texture.eye_picture and texture.paint_iris.
    static func readEyes(_ views: [TextureView]) -> Eyes {
        var out = Eyes()
        if views.isEmpty { return out }
        let v = views[mostFrontal(views)]
        if !readable(v) { return out }
        let landmarks = v.landmarks, pixels = v.pixels, channels = v.channels
        func P(_ i: Int, _ d: Int) -> Double { Double(landmarks[2 * i + d]) }
        let across = cmax(hypot(P(473, 0) - P(468, 0), P(473, 1) - P(468, 1)), 1e-9)
        var ringPx = [[[Double]]](repeating: [[], [], []], count: irisRings)
        var white: [[Double]] = [[], [], []]
        var skinLum: [Double] = []
        var radiusSum = 0.0
        for e in 0..<2 {
            let cx = P(irisCentres[e], 0), cy = P(irisCentres[e], 1)
            var radius = 0.0
            for i in irisRingPoints[e] { radius += hypot(P(i, 0) - cx, P(i, 1) - cy) / 4.0 }
            radius = cmax(radius, 1.0)
            radiusSum += radius
            var outline = [Double](repeating: 0, count: 32)     // the lids' outline whose middle is nearest this iris
            var nearest = 1e300
            for ring in eyeOutlines {
                var mx = 0.0, my = 0.0
                for i in ring {
                    mx += P(i, 0) / 16.0
                    my += P(i, 1) / 16.0
                }
                let d = hypot(mx - cx, my - cy)
                if d < nearest {
                    nearest = d
                    for i in 0..<16 {
                        outline[2 * i] = P(ring[i], 0)
                        outline[2 * i + 1] = P(ring[i], 1)
                    }
                }
            }
            let reach = toInt((2.4 * radius).rounded(.up))
            let x0 = max(toInt(cx) - reach, 0), x1 = min(toInt(cx) + reach, v.width - 1)
            let y0 = max(toInt(cy) - reach, 0), y1 = min(toInt(cy) + reach, v.height - 1)
            if x1 < x0 || y1 < y0 { continue }
            let w = x1 - x0 + 1, h = y1 - y0 + 1
            var seen = [Bool](repeating: false, count: w * h)
            var rho = [Double](repeating: 0, count: w * h), lum = [Double](repeating: 0, count: w * h)
            var irisLum: [Double] = []
            for y in y0...y1 {
                for x in x0...x1 {
                    let i = (y - y0) * w + (x - x0)
                    let p = (y * v.width + x) * channels
                    let xd = Double(x), yd = Double(y)
                    rho[i] = hypot(xd - cx, yd - cy) / radius
                    lum[i] = (Double(pixels[p]) + Double(pixels[p + 1]) + Double(pixels[p + 2])) / 3.0
                    seen[i] = insideOutline(xd, yd, outline, 0.07 * radius) && abs(yd - cy) < 0.4 * radius
                    if !insideOutline(xd, yd, outline, 0.0) && abs(yd - cy) > 0.9 * radius { skinLum.append(lum[i]) }
                    if seen[i] && rho[i] < 0.9 { irisLum.append(lum[i]) }
                }
            }
            if irisLum.count < 12 { continue }
            // Reflections of the screen and the room: far brighter than the iris they sit on.
            let glint = 1.8 * median(irisLum) + 12.0
            for y in y0...y1 {
                for x in x0...x1 {
                    let i = (y - y0) * w + (x - x0)
                    if !seen[i] { continue }
                    let p = (y * v.width + x) * channels
                    for k in 0..<irisRings {
                        let lo = Double(k) * irisReach / Double(irisRings), hi = Double(k + 1) * irisReach / Double(irisRings)
                        if rho[i] >= lo && rho[i] < hi && !(lum[i] > glint && rho[i] < 1.0) {
                            for c in 0..<3 { ringPx[k][c].append(Double(pixels[p + c])) }
                        }
                    }
                    if rho[i] >= 1.15 && rho[i] < 2.3 {
                        for c in 0..<3 { white[c].append(Double(pixels[p + c])) }
                    }
                }
            }
        }
        out.radius = radiusSum / 2.0 / across
        var profile = [[Double]](repeating: [0, 0, 0], count: irisRings)
        var have: [Int] = []
        for k in 0..<irisRings where ringPx[k][0].count >= 6 {
            for c in 0..<3 { profile[k][c] = median(ringPx[k][c]) }
            have.append(k)
        }
        if have.count < irisRings / 2 { return out }                  // too little of the eyes shows in the photo
        for k in 0..<irisRings {                                      // a ring nothing was read from takes its nearest neighbour's colour
            if ringPx[k][0].count >= 6 { continue }
            var from = have[0]
            for j in have where abs(j - k) < abs(from - k) { from = j }
            for c in 0..<3 { profile[k][c] = profile[from][c] }
        }
        var smooth = [[Double]](repeating: [0, 0, 0], count: irisRings)
        for k in 0..<irisRings {
            for c in 0..<3 {
                smooth[k][c] = k == 0 || k == irisRings - 1 ? profile[k][c] : 0.25 * profile[k - 1][c] + 0.5 * profile[k][c] + 0.25 * profile[k + 1][c]
            }
        }
        if white[0].count >= 30 && skinLum.count >= 30 {
            // The brighter part of what lies beside the iris (not lashes, not the lids' shadow), and the least coloured of that (not skin).
            var lum = [Double](repeating: 0, count: white[0].count)
            for i in 0..<lum.count { lum[i] = (white[0][i] + white[1][i] + white[2][i]) / 3.0 }
            let floor = percentile(lum, 60)
            var bright: [[Double]] = [[], [], []], chroma: [Double] = []
            for i in 0..<lum.count {
                if lum[i] < floor { continue }
                let hi = cmax(cmax(white[0][i], white[1][i]), white[2][i]), lo = cmin(cmin(white[0][i], white[1][i]), white[2][i])
                chroma.append((hi - lo) / cmax(hi, 1.0))
                for c in 0..<3 { bright[c].append(white[c][i]) }
            }
            let ceiling = percentile(chroma, 40)
            var keep: [[Double]] = [[], [], []]
            for i in 0..<chroma.count where chroma[i] <= ceiling {
                for c in 0..<3 { keep[c].append(bright[c][i]) }
            }
            var s = [0.0, 0.0, 0.0], mean = 0.0
            for c in 0..<3 {
                s[c] = median(keep[c])
                mean += s[c] / 3.0
            }
            for c in 0..<3 { s[c] = 0.5 * s[c] + 0.5 * mean }           // half of its colour is the light's and the lids'
            let around = median(skinLum)
            let level = cmin(cmax(mean, 1.2 * around), 1.6 * around)
            for c in 0..<3 { out.sclera[c] = cmin(cmax(s[c] * level / cmax(mean, 1.0), 0.0), 255.0) }
        }
        // The round picture: the rings' colours, faint fibres, a pupil that is always dark, the white beyond the edge.
        out.rgba = [UInt8](repeating: 255, count: irisSide * irisSide * 4)
        for r in 0..<irisSide {
            for c in 0..<irisSide {
                let x = ((Double(c) + 0.5) / Double(irisSide) * 2 - 1) * irisReach, y = ((Double(r) + 0.5) / Double(irisSide) * 2 - 1) * irisReach
                let rho = hypot(x, y), phi = atan2(y, x)
                let at = cmin(cmax(rho / irisReach * Double(irisRings) - 0.5, 0.0), Double(irisRings) - 1.0)
                let lo = min(toInt(at), irisRings - 2)
                let f = at - Double(lo)
                let fibres = 1 + (0.06 * sin(19 * phi + 4 * rho) + 0.04 * sin(43 * phi - 7 * rho)) * smoothstep(0.3, 0.45, rho) * (1 - smoothstep(0.85, 1.0, rho))
                let pupil = 1 - smoothstep(0.24, 0.36, rho), beyond = smoothstep(1.1, 1.25, rho)
                for k in 0..<3 {
                    var col = (smooth[lo][k] * (1 - f) + smooth[lo + 1][k] * f) * fibres * (1 - 0.8 * pupil)
                    col = col * (1 - beyond) + out.sclera[k] * beyond
                    let value = cmin(cmax(col.rounded(.toNearestOrEven), 0.0), 255.0)
                    out.rgba[(r * irisSide + c) * 4 + k] = value == value ? UInt8(value) : 0
                }
            }
        }
        out.picture = true
        return out
    }

    static func addEyes(_ tpl: HeadTemplate, _ points: [Float], _ views: [TextureView], _ out: String) throws -> Bool {
        if points.isEmpty { throw CoreError("nothing to write") }
        if tpl.eyeVertices[0].isEmpty || tpl.eyeVertices[1].isEmpty { throw CoreError("the template pack has no drawing data (re-export it)") }
        let eyes = readEyes(views)
        // The photo gives the iris' size next to the distance between the eyes; the fitted head gives that distance in metres.
        var centre = [[0.0, 0.0, 0.0], [0.0, 0.0, 0.0]]
        for e in 0..<2 {
            let group = tpl.eyeVertices[e]
            for v in group {
                for d in 0..<3 { centre[e][d] += Double(points[3 * v + d]) / Double(group.count) }
            }
        }
        let apart = ((centre[0][0] - centre[1][0]) * (centre[0][0] - centre[1][0]) + (centre[0][1] - centre[1][1]) * (centre[0][1] - centre[1][1]) +
                     (centre[0][2] - centre[1][2]) * (centre[0][2] - centre[1][2])).squareRoot()
        var lines = ""
        if eyes.picture {
            try eyes.rgba.withUnsafeBytes { try writeFile(out + "/iris.rgba", $0.baseAddress, $0.count) }
            lines += "iris iris.rgba \(irisSide) " + text(eyes.radius * apart) + "\n"
        }
        lines += "sclera " + text(eyes.sclera[0] / 255.0) + " " + text(eyes.sclera[1] / 255.0) + " " + text(eyes.sclera[2] / 255.0) + "\n"
        let bytes = Array(lines.utf8)
        guard let f = fopen(out + "/avatar.job", "ab") else { throw CoreError("no avatar.job in " + out + " (write the avatar first)") }
        let done = fwrite(bytes, 1, bytes.count, f)
        fclose(f)
        if done != bytes.count { throw CoreError("short write: " + out + "/avatar.job") }
        return eyes.picture
    }

    static func irisColor(_ views: [TextureView]) -> [Float] {
        var rgb: [Float] = [90.0, 65.0, 45.0]        // a plain brown when the photo gives too little
        if views.isEmpty { return rgb }
        let v = views[mostFrontal(views)]
        if !readable(v) { return rgb }
        let landmarks = v.landmarks, pixels = v.pixels
        var px: [[Double]] = [[], [], []]
        for e in 0..<2 {
            let cx = Double(landmarks[2 * irisCentres[e]]), cy = Double(landmarks[2 * irisCentres[e] + 1])
            var radius = 0.0
            for i in irisRingPoints[e] { radius += hypot(Double(landmarks[2 * i]) - cx, Double(landmarks[2 * i + 1]) - cy) / 4.0 }
            let r = toInt(radius.rounded(.up)), x0 = toInt(cx), y0 = toInt(cy)
            var y = max(y0 - r, 0)
            while y <= min(y0 + r, v.height - 1) {
                var x = max(x0 - r, 0)
                while x <= min(x0 + r, v.width - 1) {
                    let d = hypot(Double(x) - cx, Double(y) - cy) / cmax(radius, 1.0)
                    if d > 0.45 && d < 0.85 {
                        let p = (y * v.width + x) * v.channels
                        for c in 0..<3 { px[c].append(Double(pixels[p + c])) }
                    }
                    x += 1
                }
                y += 1
            }
        }
        if px[0].count < 20 { return rgb }
        var lum = [Double](repeating: 0, count: px[0].count)
        for i in 0..<lum.count { lum[i] = (px[0][i] + px[1][i] + px[2][i]) / 3.0 }
        let lo = percentile(lum, 20), hi = percentile(lum, 85)       // drop lashes and highlights
        var keep: [[Double]] = [[], [], []]
        for i in 0..<lum.count where lum[i] > lo && lum[i] < hi {
            for c in 0..<3 { keep[c].append(px[c][i]) }
        }
        if keep[0].isEmpty { return rgb }
        for c in 0..<3 { rgb[c] = Float(median(keep[c])) }
        return rgb
    }

    /// The lines of a text file, as std::getline gives them; nil when the file cannot be read.
    static func lines(of path: String) -> [Substring]? {
        guard let data = FileManager.default.contents(atPath: path) else { return nil }
        var parts = String(decoding: data, as: UTF8.self).split(separator: "\n", omittingEmptySubsequences: false)
        if parts.last == "" { parts.removeLast() }
        return parts
    }

    static func write(_ tpl: HeadTemplate, _ points: [Float], _ textureRGB: [UInt8], _ textureSize: Int, _ skinTone: [Float], _ irisRGB: [Float],
                      _ shared: String, _ out: String) throws {
        if points.isEmpty { throw CoreError("nothing to write") }
        if tpl.renderSrcV.isEmpty || tpl.eyeVertices[0].isEmpty { throw CoreError("the template pack has no drawing data (re-export it)") }
        let N = tpl.N
        let tris = tpl.tris, renderSrcV = tpl.renderSrcV
        let hasTexture = !textureRGB.isEmpty

        // Smooth vertex normals of the fitted head.
        var vn = [Double](repeating: 0, count: N * 3)
        var t = 0
        while t < tris.count {
            let a = 3 * tris[t], b = 3 * tris[t + 1], c = 3 * tris[t + 2]
            let u0 = Double(points[b]) - Double(points[a]), u1 = Double(points[b + 1]) - Double(points[a + 1]), u2 = Double(points[b + 2]) - Double(points[a + 2])
            let v0 = Double(points[c]) - Double(points[a]), v1 = Double(points[c + 1]) - Double(points[a + 1]), v2 = Double(points[c + 2]) - Double(points[a + 2])
            let f0 = u1 * v2 - u2 * v1, f1 = u2 * v0 - u0 * v2, f2 = u0 * v1 - u1 * v0
            for k in 0..<3 {
                let at = 3 * tris[t + k]
                vn[at] += f0; vn[at + 1] += f1; vn[at + 2] += f2
            }
            t += 3
        }
        // Template axes (X right, Y back, Z up) -> renderer axes (X right, Y up, Z towards the viewer).
        let M = renderSrcV.count
        var pos = [Float](repeating: 0, count: M * 3), nrm = [Float](repeating: 0, count: M * 3)
        for i in 0..<M {
            let v = renderSrcV[i]
            let n0 = vn[3 * v], n1 = vn[3 * v + 1], n2 = vn[3 * v + 2]
            let len = cmax((n0 * n0 + n1 * n1 + n2 * n2).squareRoot(), 1e-12)
            pos[3 * i] = points[3 * v]; pos[3 * i + 1] = points[3 * v + 2]; pos[3 * i + 2] = -points[3 * v + 1]
            nrm[3 * i] = Float(n0 / len); nrm[3 * i + 1] = Float(n2 / len); nrm[3 * i + 2] = Float(-n1 / len)
        }
        try pos.withUnsafeBytes { try writeFile(out + "/positions.f32", $0.baseAddress, $0.count) }
        try nrm.withUnsafeBytes { try writeFile(out + "/normals.f32", $0.baseAddress, $0.count) }

        if hasTexture && textureSize > 0 {
            let px = textureSize * textureSize
            if textureRGB.count < px * 3 { throw CoreError("the texture is smaller than its size says") }
            let rgba = [UInt8](unsafeUninitializedCapacity: px * 4) { buffer, count in
                textureRGB.withUnsafeBufferPointer { rgb in
                    for i in 0..<px {
                        buffer[4 * i] = rgb[3 * i]; buffer[4 * i + 1] = rgb[3 * i + 1]; buffer[4 * i + 2] = rgb[3 * i + 2]
                        buffer[4 * i + 3] = 255
                    }
                }
                count = px * 4
            }
            try rgba.withUnsafeBytes { try writeFile(out + "/M_Face.rgba", $0.baseAddress, $0.count) }
        }

        // Where the camera looks: between the eyes, a little below them (scene.head_center).
        var lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9], eyes = [0.0, 0.0, 0.0]
        for v in tpl.skin {
            for d in 0..<3 {
                lo[d] = cmin(lo[d], Double(points[3 * v + d]))
                hi[d] = cmax(hi[d], Double(points[3 * v + d]))
            }
        }
        for group in tpl.eyeVertices {
            var c = [0.0, 0.0, 0.0]
            for v in group {
                for d in 0..<3 { c[d] += Double(points[3 * v + d]) / Double(group.count) }
            }
            for d in 0..<3 { eyes[d] += c[d] / 2.0 }
        }
        let centre = [eyes[0], (lo[1] + hi[1]) / 2, eyes[2] - 0.03]

        guard let mesh = lines(of: shared + "/mesh.txt"), let parts = lines(of: shared + "/parts.txt") else {
            throw CoreError("drawing data not found in " + shared)
        }
        var job = "dir " + out + "\n" + "static " + shared + "\n" + "mesh " + (mesh.first ?? "") + "\n"
        // The renderer's camera line lowers the look-at point by 12 mm (filament_scene.render).
        job += "target " + text(centre[0]) + " " + text(centre[2] - 0.012) + " " + text(-centre[1]) + "\n"
        for line in parts {
            // name material offset count red green blue roughness kind; a line that does not read so is passed over
            let fields = line.split(whereSeparator: { $0 == " " || $0 == "\t" || $0 == "\r" || $0 == "\u{0B}" || $0 == "\u{0C}" })
            if fields.count < 9 { continue }
            guard let offset = UInt(fields[2]), let count = UInt(fields[3]), let red = Float(fields[4]), let green = Float(fields[5]),
                  let blue = Float(fields[6]), let roughness = Float(fields[7]) else { continue }
            let name = fields[0], material = fields[1], kind = fields[8]
            var color = [red, green, blue]
            var texture = "-"
            var tw = 0, th = 0
            if kind == "texture" && hasTexture {
                texture = out + "/M_Face.rgba"
                tw = textureSize
                th = textureSize
            } else if kind == "tone" || kind == "texture" {
                for c in 0..<3 { color[c] = skinTone[c] / 255.0 }
            } else if kind == "iris" {
                for c in 0..<3 { color[c] = irisRGB[c] / 255.0 }
            }
            job += "part \(name) \(material) \(offset) \(count) " + text(Double(color[0])) + " " + text(Double(color[1])) + " " + text(Double(color[2])) + " "
                + text(Double(roughness)) + " \(texture) \(tw) \(th)\n"
        }
        let bytes = Array(job.utf8)
        try bytes.withUnsafeBytes { try writeFile(out + "/avatar.job", $0.baseAddress, $0.count) }
    }
}
