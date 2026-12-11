// Builds a textured 3D model from a folder of pictures with Apple's Object Capture
// (RealityKit's PhotogrammetrySession), and writes where each picture's camera stood.
//
//   swiftc -O tools/object_capture.swift -o out/bin/object_capture
//   out/bin/object_capture <pictures folder> <out folder> [--detail medium] [--masking on|off]
//                          [--sensitivity normal|high] [--unordered] [--masks <folder>]
//
// --masks: a folder with one grey picture per input picture, of the same name with .png: white where the thing
// to be modelled is, black elsewhere. Without it Object Capture finds the thing itself (--masking on) and, round
// hair, takes pieces of the background into the model.
//
// Out folder: model/ (OBJ + MTL + textures), poses.json (camera of every picture the session placed),
// report.json (settings, seconds, pictures used and left out).
import CoreGraphics
import CoreVideo
import Foundation
import ImageIO
import RealityKit

var arguments = Array(CommandLine.arguments.dropFirst())
func option(_ name: String, _ fallback: String) -> String {
    guard let at = arguments.firstIndex(of: name), at + 1 < arguments.count else { return fallback }
    let value = arguments[at + 1]
    arguments.removeSubrange(at...(at + 1))
    return value
}
func flag(_ name: String) -> Bool {
    guard let at = arguments.firstIndex(of: name) else { return false }
    arguments.remove(at: at)
    return true
}

let detailName = option("--detail", "medium")
let masking = option("--masking", "on") == "on"
let sensitivity = option("--sensitivity", "normal")
let unordered = flag("--unordered")
let masksPath = option("--masks", "")
guard arguments.count == 2 else {
    FileHandle.standardError.write("usage: object_capture <pictures folder> <out folder> [options]\n".data(using: .utf8)!)
    exit(2)
}
let input = URL(fileURLWithPath: arguments[0], isDirectory: true)
let out = URL(fileURLWithPath: arguments[1], isDirectory: true)
let modelFolder = out.appendingPathComponent("model", isDirectory: true)
try? FileManager.default.removeItem(at: modelFolder)
try FileManager.default.createDirectory(at: modelFolder, withIntermediateDirectories: true)

let details: [String: PhotogrammetrySession.Request.Detail] = [
    "preview": .preview, "reduced": .reduced, "medium": .medium, "full": .full, "raw": .raw,
]
guard let detail = details[detailName] else {
    FileHandle.standardError.write("unknown detail \(detailName)\n".data(using: .utf8)!)
    exit(2)
}
guard PhotogrammetrySession.isSupported else {
    FileHandle.standardError.write("Object Capture is not supported on this Mac\n".data(using: .utf8)!)
    exit(1)
}

var configuration = PhotogrammetrySession.Configuration()
configuration.isObjectMaskingEnabled = masking
configuration.featureSensitivity = sensitivity == "high" ? .high : .normal
configuration.sampleOrdering = unordered ? .unordered : .sequential

let started = Date()

/// A picture file as a pixel buffer: colour (BGRA) or one grey channel.
func pixels(_ url: URL, grey: Bool) -> CVPixelBuffer? {
    guard let source = CGImageSourceCreateWithURL(url as CFURL, nil),
          let image = CGImageSourceCreateImageAtIndex(source, 0, nil) else { return nil }
    var buffer: CVPixelBuffer?
    let format = grey ? kCVPixelFormatType_OneComponent8 : kCVPixelFormatType_32BGRA
    let attributes = [kCVPixelBufferIOSurfacePropertiesKey: [:]] as CFDictionary
    guard CVPixelBufferCreate(nil, image.width, image.height, format, attributes, &buffer) == kCVReturnSuccess, let buffer else { return nil }
    CVPixelBufferLockBaseAddress(buffer, [])
    defer { CVPixelBufferUnlockBaseAddress(buffer, []) }
    let space = grey ? CGColorSpaceCreateDeviceGray() : CGColorSpace(name: CGColorSpace.sRGB)!
    let info = grey ? CGImageAlphaInfo.none.rawValue : CGImageAlphaInfo.noneSkipFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue
    guard let context = CGContext(data: CVPixelBufferGetBaseAddress(buffer), width: image.width, height: image.height, bitsPerComponent: 8,
                                  bytesPerRow: CVPixelBufferGetBytesPerRow(buffer), space: space, bitmapInfo: info) else { return nil }
    context.draw(image, in: CGRect(x: 0, y: 0, width: image.width, height: image.height))
    return buffer
}

var names: [Int: String] = [:]
let session: PhotogrammetrySession
if masksPath.isEmpty {
    session = try PhotogrammetrySession(input: input, configuration: configuration)
} else {
    let masks = URL(fileURLWithPath: masksPath, isDirectory: true)
    let files = try FileManager.default.contentsOfDirectory(at: input, includingPropertiesForKeys: nil)
        .filter { ["jpg", "jpeg", "png", "heic"].contains($0.pathExtension.lowercased()) }
        .sorted { $0.lastPathComponent < $1.lastPathComponent }
    for (id, url) in files.enumerated() { names[id] = url.lastPathComponent }
    let samples = files.enumerated().lazy.compactMap { (id, url) -> PhotogrammetrySample? in
        guard let image = pixels(url, grey: false) else { return nil }
        var sample = PhotogrammetrySample(id: id, image: image)
        let mask = masks.appendingPathComponent(url.deletingPathExtension().lastPathComponent + ".png")
        sample.objectMask = pixels(mask, grey: true)
        return sample
    }
    session = try PhotogrammetrySession(input: samples, configuration: configuration)
}
try session.process(requests: [
    .poses,
    .modelFile(url: modelFolder, detail: detail),
])

var report: [String: Any] = [
    "detail": detailName, "masking": masking, "sensitivity": sensitivity,
    "ordering": unordered ? "unordered" : "sequential", "own_masks": !masksPath.isEmpty,
]
var invalid: [[String: Any]] = []
var skipped: [Int] = []
var failed = false
var lastShown = -1

for try await output in session.outputs {
    switch output {
    case .requestProgress(let request, let fraction):
        if case .modelFile = request {
            let percent = Int(fraction * 100)
            if percent / 10 != lastShown / 10 { print("model \(percent)%"); lastShown = percent }
        }
    case .requestComplete(let request, let result):
        switch result {
        case .poses(let poses):
            var list: [[String: Any]] = []
            for (sample, pose) in poses.posesBySample.sorted(by: { $0.key < $1.key }) {
                let m = pose.transform.matrix
                list.append([
                    "sample": sample,
                    "file": poses.urlsBySample[sample]?.lastPathComponent ?? names[sample] ?? "",
                    "translation": [pose.translation.x, pose.translation.y, pose.translation.z],
                    "rotation": [pose.rotation.imag.x, pose.rotation.imag.y, pose.rotation.imag.z, pose.rotation.real],
                    // row-major 4x4, camera to model
                    "matrix": (0..<4).map { row in (0..<4).map { column in m[column][row] } },
                ])
            }
            let data = try JSONSerialization.data(withJSONObject: ["poses": list], options: [.prettyPrinted, .sortedKeys])
            try data.write(to: out.appendingPathComponent("poses.json"))
            report["pictures_placed"] = list.count
            print("poses: \(list.count) pictures placed")
        case .modelFile(let url):
            print("model written to \(url.path)")
        default:
            break
        }
        _ = request
    case .requestError(let request, let error):
        print("request failed: \(request): \(error)")
        failed = true
    case .invalidSample(let id, let reason):
        invalid.append(["sample": id, "reason": reason])
    case .skippedSample(let id):
        skipped.append(id)
    case .automaticDownsampling:
        report["downsampled"] = true
    case .stitchingIncomplete:
        report["stitching_incomplete"] = true
        print("warning: not every picture could be joined into one model")
    case .processingComplete:
        print("done")
    case .processingCancelled:
        failed = true
    default:
        break
    }
    if case .processingComplete = output { break }
    if case .processingCancelled = output { break }
}

report["seconds"] = Date().timeIntervalSince(started)
report["invalid"] = invalid
report["skipped"] = skipped
report["failed"] = failed
let data = try JSONSerialization.data(withJSONObject: report, options: [.prettyPrinted, .sortedKeys])
try data.write(to: out.appendingPathComponent("report.json"))
print(String(format: "%.0f s", Date().timeIntervalSince(started)))
exit(failed ? 1 : 0)
