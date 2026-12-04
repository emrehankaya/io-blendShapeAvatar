// Plays a recorded blendshape take on an avatar in SceneKit and saves the frames.
// The take is JSON: {"blendshape_names": [...], "blendshape_scores": [[...], ...]}.
//
//   swift tools/scenekit_play.swift avatar.scn take.json frames_dir
import AppKit
import SceneKit

struct Take: Decodable { let blendshape_names: [String]; let blendshape_scores: [[Double]] }
let args = CommandLine.arguments
guard args.count >= 4 else { print("usage: scenekit_play.swift <avatar.scn> <take.json> <frames_dir>"); exit(1) }
let outDir = URL(fileURLWithPath: args[3])
try? FileManager.default.createDirectory(at: outDir, withIntermediateDirectories: true)
guard let scene = try? SCNScene(url: URL(fileURLWithPath: args[1]), options: nil),
      let take = try? JSONDecoder().decode(Take.self, from: Data(contentsOf: URL(fileURLWithPath: args[2]))) else { print("FAILED to load"); exit(1) }

var morphers: [(SCNNode, SCNMorpher)] = []
scene.rootNode.enumerateHierarchy { node, _ in
    node.removeAllAnimations()
    if let m = node.morpher { morphers.append((node, m)) }
}
guard let (meshNode, _) = morphers.first else { print("NO MORPHER FOUND"); exit(1) }
let c = meshNode.convertPosition(SCNVector3(0, 0.0055, 1.709), to: nil)
let fwd = meshNode.convertVector(SCNVector3(0, -1, 0), to: nil)
let up = meshNode.convertVector(SCNVector3(0, 0, 1), to: nil)
let unit = sqrt(fwd.x*fwd.x + fwd.y*fwd.y + fwd.z*fwd.z)
let cam = SCNNode(); cam.camera = SCNCamera()
cam.camera!.fieldOfView = 20; cam.camera!.zNear = 0.01 * Double(unit); cam.camera!.zFar = 10 * Double(unit)
cam.position = SCNVector3(c.x + 0.75*fwd.x, c.y + 0.75*fwd.y, c.z + 0.75*fwd.z)
cam.look(at: c, up: SCNVector3(up.x/unit, up.y/unit, up.z/unit), localFront: SCNVector3(0, 0, -1))
scene.rootNode.addChildNode(cam)
let renderer = SCNRenderer(device: MTLCreateSystemDefaultDevice(), options: nil)
// Scenes made by build_scn.swift bring their own head-shot camera.
renderer.scene = scene; renderer.pointOfView = scene.rootNode.childNode(withName: "avatarCamera", recursively: true) ?? cam
renderer.autoenablesDefaultLighting = true
scene.background.contents = NSColor(white: 0.35, alpha: 1)

var driven = Set<String>()
for (i, scores) in take.blendshape_scores.enumerated() {
    for (_, m) in morphers {
        let have = Set(m.targets.compactMap { $0.name })
        for (n, s) in zip(take.blendshape_names, scores) where have.contains(n) { m.setWeight(CGFloat(s), forTargetNamed: n); driven.insert(n) }
    }
    let img = renderer.snapshot(atTime: Double(i) / 30, with: CGSize(width: 480, height: 480), antialiasingMode: .multisampling4X)
    if let tiff = img.tiffRepresentation, let rep = NSBitmapImageRep(data: tiff), let png = rep.representation(using: .png, properties: [:]) {
        try? png.write(to: outDir.appendingPathComponent(String(format: "f%04d.png", i)))
    }
}
print("frames=\(take.blendshape_scores.count) channels_in_take=\(take.blendshape_names.count) channels_driven=\(driven.count)")
