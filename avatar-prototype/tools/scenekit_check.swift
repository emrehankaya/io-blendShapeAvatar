// Loads an avatar .scn with SceneKit (the engine the iOS app uses), lists its
// morph targets and renders it with a few blendshape poses.
//
//   swift tools/scenekit_check.swift avatar.scn out_dir
import AppKit
import SceneKit

let args = CommandLine.arguments
guard args.count >= 3 else { print("usage: scenekit_check.swift <avatar.scn> <out_dir>"); exit(1) }
let outDir = URL(fileURLWithPath: args[2])
try? FileManager.default.createDirectory(at: outDir, withIntermediateDirectories: true)
guard let scene = try? SCNScene(url: URL(fileURLWithPath: args[1]), options: nil) else { print("FAILED to load"); exit(1) }

var morphers: [(SCNNode, SCNMorpher)] = []
scene.rootNode.enumerateHierarchy { node, _ in
    node.removeAllAnimations()          // the template carries a rest-pose clip that would override the weights
    if let m = node.morpher { morphers.append((node, m)) }
}
guard let (meshNode, morpher) = morphers.first else { print("NO MORPHER FOUND"); exit(1) }
let names = morpher.targets.compactMap { $0.name }
let verts = meshNode.geometry?.sources(for: .vertex).first?.vectorCount ?? 0
print("node=\(meshNode.name ?? "?") vertices=\(verts) morphTargets=\(names.count) materials=\(meshNode.geometry?.materials.count ?? 0)")
print("targets: \(names.joined(separator: ","))")

// Frame the face: the template's head centre, forward (-Y) and up (+Z) in mesh space.
let c = meshNode.convertPosition(SCNVector3(0, 0.0055, 1.709), to: nil)
let fwd = meshNode.convertVector(SCNVector3(0, -1, 0), to: nil)
let up = meshNode.convertVector(SCNVector3(0, 0, 1), to: nil)
func norm(_ v: SCNVector3) -> SCNVector3 { let l = sqrt(v.x*v.x + v.y*v.y + v.z*v.z); return SCNVector3(v.x/l, v.y/l, v.z/l) }
let unit = sqrt(fwd.x*fwd.x + fwd.y*fwd.y + fwd.z*fwd.z)          // scene units per metre
let f = norm(fwd), u = norm(up)

let renderer = SCNRenderer(device: MTLCreateSystemDefaultDevice(), options: nil)
renderer.scene = scene
renderer.autoenablesDefaultLighting = true
scene.background.contents = NSColor(white: 0.35, alpha: 1)

let pivot = scene.rootNode.childNode(withName: "cameraPivot", recursively: true)      // scenes made by build_scn.swift
let rigCamera = scene.rootNode.childNode(withName: "avatarCamera", recursively: true)

func shoot(_ file: String, yaw: CGFloat, weights: [String: CGFloat]) {
    for (_, m) in morphers {
        for n in m.targets.compactMap({ $0.name }) { m.setWeight(weights[n] ?? 0, forTargetNamed: n) }
    }
    if let pivot = pivot, let rigCamera = rigCamera {
        pivot.eulerAngles = SCNVector3(0, yaw, 0)
        renderer.pointOfView = rigCamera
        let img = renderer.snapshot(atTime: 0, with: CGSize(width: 600, height: 600), antialiasingMode: .multisampling4X)
        if let tiff = img.tiffRepresentation, let rep = NSBitmapImageRep(data: tiff), let png = rep.representation(using: .png, properties: [:]) {
            try? png.write(to: outDir.appendingPathComponent(file))
        }
        return
    }
    let cam = SCNNode(); cam.camera = SCNCamera()
    cam.camera!.fieldOfView = 20; cam.camera!.zNear = 0.01 * Double(unit); cam.camera!.zFar = 10 * Double(unit)
    let right = SCNVector3(f.y*u.z - f.z*u.y, f.z*u.x - f.x*u.z, f.x*u.y - f.y*u.x)
    let d = 0.75 * unit, ca = cos(yaw), sa = sin(yaw)
    cam.position = SCNVector3(c.x + d*(f.x*ca + right.x*sa), c.y + d*(f.y*ca + right.y*sa), c.z + d*(f.z*ca + right.z*sa))
    cam.look(at: c, up: u, localFront: SCNVector3(0, 0, -1))
    scene.rootNode.addChildNode(cam)
    renderer.pointOfView = cam
    let img = renderer.snapshot(atTime: 0, with: CGSize(width: 600, height: 600), antialiasingMode: .multisampling4X)
    if let tiff = img.tiffRepresentation, let rep = NSBitmapImageRep(data: tiff), let png = rep.representation(using: .png, properties: [:]) {
        try? png.write(to: outDir.appendingPathComponent(file))
    }
    cam.removeFromParentNode()
}

let poses: [(String, CGFloat, [String: CGFloat])] = [
    ("00_neutral", 0, [:]),
    ("01_neutral_side", 0.6, [:]),
    ("02_jawOpen", 0, ["jawOpen": 1]),
    ("03_eyeBlink", 0, ["eyeBlinkLeft": 1, "eyeBlinkRight": 1]),
    ("04_smile", 0, ["mouthSmileLeft": 1, "mouthSmileRight": 1]),
    ("05_pucker", 0, ["mouthPucker": 1]),
    ("06_browInnerUp_jaw", 0, ["browInnerUp": 1, "jawOpen": 0.5, "mouthFunnel": 0.6]),
    ("07_speech_side", 0.6, ["jawOpen": 0.6, "mouthSmileLeft": 0.5, "mouthSmileRight": 0.5]),
]
for (name, yaw, w) in poses { shoot(name + ".png", yaw: yaw, weights: w) }
print("wrote \(poses.count) images to \(outDir.path)")
