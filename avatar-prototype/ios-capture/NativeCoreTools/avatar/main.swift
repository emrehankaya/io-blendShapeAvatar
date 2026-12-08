// Bakes the texture for a fixture and writes the drawable avatar, as the phone does.
// Swift twin of core/tools/avatar_cli.cpp.
//
//   avatar_cli <template.pack> <texture_input.pack> <static render dir> <out dir>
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
    if arguments.count < 5 {
        complain("usage: avatar_cli <template.pack> <texture_input.pack> <static render dir> <out dir>")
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
            v.height = image.shape[0]; v.width = image.shape[1]; v.channels = image.shape[2]
            v.pixels = image.bytes
            v.fx = Double(K[0]); v.fy = Double(K[1]); v.cx = Double(K[2]); v.cy = Double(K[3])
            v.landmarks = try need(input, p + "landmarks").floats
            let mask = try need(input, p + "skin_mask")
            v.skinMask = mask.floats; v.mh = mask.shape[0]; v.mw = mask.shape[1]
            if let hair = input[p + "hair_mask"] {
                v.hairMask = hair.floats; v.hh = hair.shape[0]; v.hw = hair.shape[1]
            }
            views.append(v)
        }
        let points = try need(input, "points").floats
        let texture = try bakeTexture(template: template, points: points, views: views, options: TextureOptions())
        let iris = irisColor(views: views)
        try writeAvatar(template: template, points: points, textureRGB: texture.rgb, textureSize: texture.size, skinTone: texture.skinTone, irisRGB: iris,
                        staticDir: arguments[3], outDir: arguments[4])
        let picture = try addEyes(template: template, points: points, views: views, outDir: arguments[4])
        print("eyes: " + (picture ? "the iris was read from the photo" : "too little of the eyes shows in the photo"))
        print("wrote \(arguments[4]): " + String(format: "skin tone %.0f %.0f %.0f, iris %.0f %.0f %.0f", Double(texture.skinTone[0]), Double(texture.skinTone[1]),
                                               Double(texture.skinTone[2]), Double(iris[0]), Double(iris[1]), Double(iris[2])))
    } catch {
        complain("error: \(error)")
        return 1
    }
    return 0
}

exit(run())
