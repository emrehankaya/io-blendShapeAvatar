// From a prepared capture to a drawable avatar in one call: fit, texture, eye colour, avatar files.
// Swift twin of core/src/capture.cpp; core/include/avatar_core_capture.h describes the interface.
//
// The capture comes as one pack file (see avatarproto/pack.py for the container) that the
// phone app writes after it has made the photos upright and found the face in them:
//   view_count              int32 [1]
//   v{i}_size               int32 [2]        photo width, height
//   v{i}_K                  float32 [4]      fx, fy, cx, cy
//   v{i}_landmarks          float32 [478,2]  MediaPipe face landmarks, pixels
//   v{i}_image              uint8 [h,w,3|4]  the photo, red green blue first
//   v{i}_skin_mask          float32 [mh,mw]  optional: how surely a pixel is facial skin
//   v{i}_hair_mask          float32 [hh,hw]  optional: how surely a pixel is hair of the head (kept out of the skin texture)
//   v{i}_normals, v{i}_normal_mask, v{i}_normal_rect   optional: surface normals (see FitTypes.swift)
//   v{i}_depth, v{i}_depth_K                           optional: measured depth
//   texture_reach           float32 [1]      optional: TextureOptions.reach, metres (0.024 when absent)
//   texture_below_chin      float32 [1]      optional: TextureOptions.belowChin, metres (no limit when absent)
//   texture_detail_sigma    float32 [1]      optional: TextureOptions.detailSigma, texels (0, one band, when absent)
//   texture_detail_power    float32 [1]      optional: TextureOptions.detailPower (8 when absent)
// The same file can be copied to the Mac and run there (the capture program) to check a phone's result.
import Dispatch
import Foundation

/// avc_capture_report.
public struct CaptureReport {
    public var viewCount = 0
    public var withDepth = false, withNormals = false
    public var secondsRead = 0.0, secondsFit = 0.0, secondsRefine = 0.0, secondsTexture = 0.0, secondsWrite = 0.0
    public var coefficientRms = 0.0
    public var textureCoverage: Float = 0

    public init() {}
}

/// resultPackPath may be nil; otherwise the fit's inputs (without the images) and results are
/// written there in the layout tools/compare_device.py reads. Twin of avc_avatar_from_capture.
public func avatarFromCapture(templatePath: String, capturePackPath: String, staticDir: String, outDir: String, resultPackPath: String?) throws -> CaptureReport {
    try CaptureRun.run(templatePath, capturePackPath, staticDir, outDir, resultPackPath)
}

private enum CaptureRun {
    static func now() -> Double { Double(DispatchTime.now().uptimeNanoseconds) * 1e-9 }

    /// std::map::at: the array of that name, or the error the C++ gives when it is missing.
    static func need(_ pack: Pack, _ name: String) throws -> PackArray {
        guard let array = pack[name] else { throw CoreError("map::at:  key not found") }
        return array
    }

    static func run(_ templatePath: String, _ capturePackPath: String, _ staticDir: String, _ outDir: String, _ resultPackPath: String?) throws -> CaptureReport {
        let t0 = now()
        let tpl = try HeadTemplate(path: templatePath)
        let input = try readPack(capturePackPath)
        let count = Int(try need(input, "view_count").ints32[0])
        var views: [FitView] = []
        var anyDepth = false, anyNormals = false
        for i in 0..<count {
            let p = "v\(i)_"
            var v = FitView()
            let size = try need(input, p + "size").ints32
            v.width = Int(size[0])
            v.height = Int(size[1])
            let K = try need(input, p + "K").floats
            v.fx = Double(K[0]); v.fy = Double(K[1]); v.cx = Double(K[2]); v.cy = Double(K[3])
            v.landmarks = try need(input, p + "landmarks").floats
            v.normalScale = 1
            if let n = input[p + "normals"] {
                v.normals = n.floats
                v.nh = n.shape[0]
                v.nw = n.shape[1]
                if let mask = input[p + "normal_mask"] { v.normalMask = mask.floats }
                if let rect = input[p + "normal_rect"] {
                    let r = rect.floats
                    v.normalOriginX = Double(r[0]); v.normalOriginY = Double(r[1]); v.normalScale = Double(r[2])
                }
                anyNormals = true
            }
            if let d = input[p + "depth"] {
                let DK = try need(input, p + "depth_K").floats
                v.depth = d.floats
                v.dh = d.shape[0]
                v.dw = d.shape[1]
                v.dfx = Double(DK[0]); v.dfy = Double(DK[1]); v.dcx = Double(DK[2]); v.dcy = Double(DK[3])
                anyDepth = true
            }
            views.append(v)
        }
        let secondsRead = now() - t0

        let fit = try fitHead(template: tpl, views: views, options: FitOptions())
        if let path = resultPackPath { try? saveCapture(path: path, views: views, result: fit) }

        var photos: [TextureView] = []
        for i in 0..<count {
            let p = "v\(i)_"
            let img = try need(input, p + "image")
            var v = TextureView()
            v.width = views[i].width
            v.height = views[i].height
            if img.shape[0] != v.height || img.shape[1] != v.width { throw CoreError("a photo's size does not match its entry") }
            v.fx = views[i].fx; v.fy = views[i].fy; v.cx = views[i].cx; v.cy = views[i].cy
            v.R = Array(fit.rotations[(9 * i)..<(9 * i + 9)])
            v.t = Array(fit.translations[(3 * i)..<(3 * i + 3)])
            v.pixels = img.bytes
            v.channels = img.shape[2]
            v.landmarks = views[i].landmarks
            if let m = input[p + "skin_mask"] {
                v.skinMask = m.floats
                v.mh = m.shape[0]
                v.mw = m.shape[1]
            }
            if let hair = input[p + "hair_mask"] {
                v.hairMask = hair.floats
                v.hh = hair.shape[0]
                v.hw = hair.shape[1]
            }
            photos.append(v)
        }
        var textureOptions = TextureOptions()
        if let a = input["texture_reach"] { textureOptions.reach = Double(a.floats[0]) }
        if let a = input["texture_below_chin"] { textureOptions.belowChin = Double(a.floats[0]) }
        if let a = input["texture_detail_sigma"] { textureOptions.detailSigma = Double(a.floats[0]) }
        if let a = input["texture_detail_power"] { textureOptions.detailPower = Double(a.floats[0]) }
        let texture = try bakeTexture(template: tpl, points: fit.points, views: photos, options: textureOptions)

        let t1 = now()
        let iris = irisColor(views: photos)
        try writeAvatar(template: tpl, points: fit.points, textureRGB: texture.rgb, textureSize: texture.size, skinTone: texture.skinTone, irisRGB: iris,
                        staticDir: staticDir, outDir: outDir)
        _ = try addEyes(template: tpl, points: fit.points, views: photos, outDir: outDir)
        if let f = fopen(outDir + "/texture.rgb", "wb") {      // for comparing textures across devices
            fwrite(texture.rgb, 1, texture.size * texture.size * 3, f)
            fclose(f)
        }
        var report = CaptureReport()
        var sum = 0.0
        for c in fit.coefficients { sum += c * c }
        let modes = fit.coefficients.count
        report.viewCount = count
        report.withDepth = anyDepth
        report.withNormals = anyNormals
        report.secondsRead = secondsRead
        report.secondsFit = fit.secondsFit
        report.secondsRefine = fit.secondsRefine
        report.secondsTexture = texture.seconds
        report.secondsWrite = now() - t1
        report.coefficientRms = (sum / Double(modes > 0 ? modes : 1)).squareRoot()
        report.textureCoverage = texture.coverage
        return report
    }
}
