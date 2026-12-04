// Builds a SceneKit scene from an avatar stored as plain arrays (see avatarproto/export_scn.py).
// The same steps, done in memory, are how an app would load an avatar generated on the device.
//
//   swift tools/build_scn.swift <avatar_data folder> <out.scn>
import AppKit
import SceneKit

struct Part: Decodable { let name: String; let indexOffset: Int; let indexCount: Int; let texture: String?; let color: [Double]; let roughness: Double }
struct Meta: Decodable { let vertexCount: Int; let parts: [Part]; let blendshapes: [String]; let faceCenter: [Double]; let cameraDistance: Double }

let args = CommandLine.arguments
guard args.count >= 3 else { print("usage: build_scn.swift <avatar_data> <out.scn>"); exit(1) }
let dir = URL(fileURLWithPath: args[1])
func load(_ name: String) -> Data {
    guard let d = try? Data(contentsOf: dir.appendingPathComponent(name)) else { print("missing \(name)"); exit(1) }
    return d
}
guard let meta = try? JSONDecoder().decode(Meta.self, from: load("avatar.json")) else { print("bad avatar.json"); exit(1) }
let n = meta.vertexCount
let positions = load("positions.f32"), normals = load("normals.f32"), uvs = load("uvs.f32"), indices = load("indices.u32"), deltas = load("deltas.f32")
guard positions.count == n * 12, normals.count == n * 12, uvs.count == n * 8, deltas.count == meta.blendshapes.count * n * 12 else { print("array sizes do not match avatar.json"); exit(1) }

func source(_ data: Data, _ semantic: SCNGeometrySource.Semantic, _ comps: Int) -> SCNGeometrySource {
    SCNGeometrySource(data: data, semantic: semantic, vectorCount: n, usesFloatComponents: true, componentsPerVector: comps,
                      bytesPerComponent: 4, dataOffset: 0, dataStride: comps * 4)
}
let normalSource = source(normals, .normal, 3)
var elements: [SCNGeometryElement] = []
var materials: [SCNMaterial] = []
for part in meta.parts {
    let range = (part.indexOffset * 4)..<((part.indexOffset + part.indexCount) * 4)
    elements.append(SCNGeometryElement(data: indices.subdata(in: range), primitiveType: .triangles,
                                       primitiveCount: part.indexCount / 3, bytesPerIndex: 4))
    let m = SCNMaterial()
    m.name = part.name
    m.lightingModel = .physicallyBased
    if let tex = part.texture, let image = NSImage(contentsOf: dir.appendingPathComponent(tex)) {
        m.diffuse.contents = image
    } else {
        m.diffuse.contents = NSColor(srgbRed: part.color[0], green: part.color[1], blue: part.color[2], alpha: 1)
    }
    m.roughness.contents = part.roughness
    m.metalness.contents = 0.0
    m.isDoubleSided = true
    materials.append(m)
}
let geometry = SCNGeometry(sources: [source(positions, .vertex, 3), normalSource, source(uvs, .texcoord, 2)], elements: elements)
geometry.materials = materials

// One morph target per blendshape: base positions plus that shape's deltas.
let morpher = SCNMorpher()
morpher.calculationMode = .normalized
let base = positions.withUnsafeBytes { Array($0.bindMemory(to: Float32.self)) }
var targets: [SCNGeometry] = []
deltas.withUnsafeBytes { raw in
    let d = raw.bindMemory(to: Float32.self)
    for (b, name) in meta.blendshapes.enumerated() {
        var moved = [Float32](repeating: 0, count: n * 3)
        let start = b * n * 3
        for i in 0..<(n * 3) { moved[i] = base[i] + d[start + i] }
        let data = moved.withUnsafeBufferPointer { Data(buffer: $0) }
        let target = SCNGeometry(sources: [source(data, .vertex, 3), normalSource], elements: elements)
        target.name = name
        targets.append(target)
    }
}
morpher.targets = targets

let scene = SCNScene()
let node = SCNNode(geometry: geometry)
node.name = "avatar"
node.morpher = morpher
scene.rootNode.addChildNode(node)

// A ready-made head shot: rotate "cameraPivot" about Y to orbit the face.
let pivot = SCNNode()
pivot.name = "cameraPivot"
pivot.position = SCNVector3(meta.faceCenter[0], meta.faceCenter[1], meta.faceCenter[2])
let camera = SCNNode()
camera.name = "avatarCamera"
camera.camera = SCNCamera()
camera.camera!.fieldOfView = 20
camera.camera!.zNear = 0.01
camera.camera!.zFar = 10
camera.position = SCNVector3(0, 0, meta.cameraDistance)
pivot.addChildNode(camera)
scene.rootNode.addChildNode(pivot)

let ok = scene.write(to: URL(fileURLWithPath: args[2]), options: nil, delegate: nil, progressHandler: nil)
print(ok ? "wrote \(args[2]): \(n) vertices, \(meta.parts.count) parts, \(targets.count) morph targets" : "FAILED to write")
exit(ok ? 0 : 1)
