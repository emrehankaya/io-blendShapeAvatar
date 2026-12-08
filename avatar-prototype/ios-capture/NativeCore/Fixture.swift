// Runs the fitting core on a recorded capture ("fixture", written by tools/export_core.py), and writes a
// capture in the fixture's layout. Swift twin of core/src/fixture.cpp (core/include/avatar_core_fixture.h).
// Used by the test program on the Mac and by the speed test inside the phone app, so both measure exactly
// the same work.
import Foundation

public struct FixtureTiming {
    public var secondsLoadTemplate = 0.0 // reading the template pack and preparing it
    public var secondsFit = 0.0          // identity fit (best of `repeatCount` runs)
    public var secondsRefine = 0.0       // free surface step (0 without depth)
    public var vertexCount = 0, viewCount = 0
    public var coefficientRMS = 0.0      // size of the fitted identity coefficients, as a sanity value

    public init() {}
}

// An array the pack must hold, with the message the C++ gives when it does not (std::map::at).
fileprivate func at(_ pack: Pack, _ name: String) throws -> PackArray {
    guard let array = pack[name] else { throw CoreError("map::at:  key not found") }
    return array
}

/// useDepth false = photos only (the Android path), true = with the depth maps (iPhone TrueDepth).
/// outputPath may be nil; otherwise the fitted arrays are written there as a pack. Twin of avc_run_fixture.
public func runFixture(templatePath: String, fixturePath: String, useDepth: Bool, repeatCount: Int, outputPath: String?) throws -> FixtureTiming {
    let start = DispatchTime.now()
    let tpl = try HeadTemplate(path: templatePath)
    let loadSeconds = Double(DispatchTime.now().uptimeNanoseconds - start.uptimeNanoseconds) / 1e9
    let input = try readPack(fixturePath)
    let count = Int(try at(input, "view_count").ints32.first ?? 0)
    var views: [FitView] = []
    for i in 0..<max(count, 0) {
        let p = "v\(i)_"
        var v = FitView()
        let size = try at(input, p + "size").ints
        v.width = size[0]
        v.height = size[1]
        let K = try at(input, p + "K").floats
        v.fx = Double(K[0]); v.fy = Double(K[1]); v.cx = Double(K[2]); v.cy = Double(K[3])
        v.landmarks = try at(input, p + "landmarks").floats
        v.normalScale = 1
        if let normals = input[p + "normals"] {              // absent when the capture had no normal model
            v.normals = normals.floats
            v.nh = normals.shape[0]
            v.nw = normals.shape[1]
            if let mask = input[p + "normal_mask"] { v.normalMask = mask.floats }
        }
        if let rect = input[p + "normal_rect"]?.floats {     // the normal map may cover only the face
            v.normalOriginX = Double(rect[0])
            v.normalOriginY = Double(rect[1])
            v.normalScale = Double(rect[2])
        }
        if useDepth, let d = input[p + "depth"] {
            let DK = try at(input, p + "depth_K").floats
            v.depth = d.floats
            v.dh = d.shape[0]
            v.dw = d.shape[1]
            v.dfx = Double(DK[0]); v.dfy = Double(DK[1]); v.dcx = Double(DK[2]); v.dcy = Double(DK[3])
        }
        views.append(v)
    }
    let opt = FitOptions()
    var res = FitResult()
    var bestFit = 1e9, bestRefine = 1e9
    for _ in 0..<max(repeatCount, 1) {
        res = try fitHead(template: tpl, views: views, options: opt)
        bestFit = min(bestFit, res.secondsFit)
        bestRefine = min(bestRefine, res.secondsRefine)
    }
    var sum = 0.0
    let modeCount = res.coefficients.count
    for m in 0..<modeCount { sum += res.coefficients[m] * res.coefficients[m] }
    var timing = FixtureTiming()
    timing.secondsLoadTemplate = loadSeconds
    timing.secondsFit = bestFit
    timing.secondsRefine = bestRefine
    timing.vertexCount = res.vertexCount
    timing.viewCount = count
    timing.coefficientRMS = (sum / Double(max(modeCount, 1))).squareRoot()
    if let outputPath = outputPath {
        var out = Pack()
        out["coefficients"] = PackArray.floats([modeCount], res.coefficients.map { Float($0) })
        out["points_basis"] = PackArray.floats([res.vertexCount, 3], res.pointsBasis)
        out["points"] = PackArray.floats([res.vertexCount, 3], res.points)
        out["R"] = PackArray.floats([count, 3, 3], res.rotations.map { Float($0) })
        out["t"] = PackArray.floats([count, 3], res.translations.map { Float($0) })
        out["seconds"] = PackArray.floats([2], [Float(bestFit), Float(bestRefine)])
        try writePack(outputPath, out)
    }
    return timing
}

// The first `count` values of an array that must hold at least that many (the C++ copies `count` values
// from a bare pointer and cannot tell when there are fewer).
fileprivate func values(_ array: [Float], _ count: Int, _ what: String) throws -> [Float] {
    if array.count < count { throw CoreError("a photo's \(what) has \(array.count) values where \(count) are needed") }
    return array.count == count ? array : Array(array[0..<count])
}

/// Writes what went into a fit and what came out as one pack file, in the fixture's layout
/// (v0_landmarks, v0_depth, ... plus points, coefficients, R, t), so a run on the phone can be
/// replayed and checked on the Mac (tools/compare_device.py). `result` may be nil. Twin of avc_save_capture.
public func saveCapture(path: String, views: [FitView], result: FitResult?) throws {
    var out = Pack()
    out["view_count"] = PackArray.ints([1], [Int32(views.count)])
    for (i, v) in views.enumerated() {
        let p = "v\(i)_"
        out[p + "size"] = PackArray.ints([2], [Int32(v.width), Int32(v.height)])
        out[p + "K"] = PackArray.floats([4], [Float(v.fx), Float(v.fy), Float(v.cx), Float(v.cy)])
        out[p + "landmarks"] = PackArray.floats([landmarkCount, 2], try values(v.landmarks, landmarkCount * 2, "landmarks"))
        if let normals = v.normals, !normals.isEmpty {
            out[p + "normals"] = PackArray.floats([v.nh, v.nw, 3], try values(normals, v.nh * v.nw * 3, "normal map"))
            out[p + "normal_rect"] = PackArray.floats([3], [Float(v.normalOriginX), Float(v.normalOriginY), Float(v.normalScale)])
            if let mask = v.normalMask, !mask.isEmpty {
                out[p + "normal_mask"] = PackArray.floats([v.nh, v.nw], try values(mask, v.nh * v.nw, "normal mask"))
            }
        }
        if let depth = v.depth, !depth.isEmpty {
            out[p + "depth"] = PackArray.floats([v.dh, v.dw], try values(depth, v.dh * v.dw, "depth map"))
            out[p + "depth_K"] = PackArray.floats([4], [Float(v.dfx), Float(v.dfy), Float(v.dcx), Float(v.dcy)])
        }
    }
    if let result = result, !result.points.isEmpty {
        let viewCount = result.rotations.count / 9
        out["coefficients"] = PackArray.floats([result.coefficients.count], result.coefficients.map { Float($0) })
        out["points_basis"] = PackArray.floats([result.vertexCount, 3], try values(result.pointsBasis, result.vertexCount * 3, "fitted head"))
        out["points"] = PackArray.floats([result.vertexCount, 3], try values(result.points, result.vertexCount * 3, "fitted head"))
        out["R"] = PackArray.floats([viewCount, 3, 3], result.rotations[0..<(viewCount * 9)].map { Float($0) })
        out["t"] = PackArray.floats([viewCount, 3], try values(result.translations.map { Float($0) }, viewCount * 3, "fitted cameras"))
    }
    try writePack(path, out)
}
