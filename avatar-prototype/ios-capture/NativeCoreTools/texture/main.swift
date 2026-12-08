// Bakes a texture from a fixture written by tools/export_core.py texture.
// Swift twin of core/tools/texture_cli.cpp.
//
//   texture_cli <template.pack> <texture_input.pack> <output.pack>
import Foundation

private func complain(_ text: String) {
    FileHandle.standardError.write((text + "\n").data(using: .utf8)!)
}

/// std::map::at: the array of that name, or the error the C++ program reports when it is missing.
private func need(_ pack: Pack, _ name: String) throws -> PackArray {
    guard let array = pack[name] else { throw CoreError("map::at:  key not found") }
    return array
}

private func run() -> Int32 {
    let arguments = CommandLine.arguments
    if arguments.count < 4 {
        complain("usage: texture_cli <template.pack> <texture_input.pack> <output.pack>")
        return 2
    }
    let template: HeadTemplate
    do {
        template = try HeadTemplate(path: arguments[1])
    } catch {
        complain("template: \(error)")
        return 1
    }
    do {
        let input = try readPack(arguments[2])
        let count = Int(try need(input, "view_count").ints32[0])
        var views: [TextureView] = []
        for i in 0..<count {
            let p = "v\(i)_"
            let image = try need(input, p + "image")
            let K = try need(input, p + "K").floats
            var v = TextureView()
            v.R = try need(input, p + "R").floats.prefix(9).map { Double($0) }
            v.t = try need(input, p + "t").floats.prefix(3).map { Double($0) }
            v.height = image.shape[0]
            v.width = image.shape[1]
            v.channels = image.shape[2]
            v.pixels = image.bytes
            v.fx = Double(K[0]); v.fy = Double(K[1]); v.cx = Double(K[2]); v.cy = Double(K[3])
            v.landmarks = try need(input, p + "landmarks").floats
            let mask = try need(input, p + "skin_mask")
            v.skinMask = mask.floats
            v.mh = mask.shape[0]
            v.mw = mask.shape[1]
            if let hair = input[p + "hair_mask"] {
                v.hairMask = hair.floats
                v.hh = hair.shape[0]
                v.hw = hair.shape[1]
            }
            views.append(v)
        }
        var options = TextureOptions()
        if let a = input["texture_reach"] { options.reach = Double(a.floats[0]) }
        if let a = input["texture_below_chin"] { options.belowChin = Double(a.floats[0]) }
        if let a = input["texture_detail_sigma"] { options.detailSigma = Double(a.floats[0]) }
        if let a = input["texture_detail_power"] { options.detailPower = Double(a.floats[0]) }
        let points = try need(input, "points").floats
        let texture: BakedTexture
        do {
            texture = try bakeTexture(template: template, points: points, views: views, options: options)
        } catch {
            complain("bake: \(error)")
            return 1
        }
        var output = Pack()
        output["texture"] = PackArray.bytes([texture.size, texture.size, 3], texture.rgb)
        output["info"] = PackArray.floats([5], [texture.coverage, Float(texture.seconds), texture.skinTone[0], texture.skinTone[1], texture.skinTone[2]])
        try writePack(arguments[3], output)
        print(String(format: "texture %d px in %.2f s, coverage %.3f, skin tone %.0f %.0f %.0f", texture.size, texture.seconds, Double(texture.coverage),
                     Double(texture.skinTone[0]), Double(texture.skinTone[1]), Double(texture.skinTone[2])))
    } catch {
        complain("error: \(error)")
        return 1
    }
    return 0
}

exit(run())
