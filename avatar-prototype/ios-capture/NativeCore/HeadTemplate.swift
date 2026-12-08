// The head template every fit starts from, and what is derived from it once.
// Swift twin of core/src/internal.h (avc_template) and avc_template_load in core/src/avatar_core.cpp.
import Foundation

public let landmarkCount = 478 // MediaPipe Face Landmarker points, in its order (AVC_LANDMARKS)

/// Vertex normals for a subset of the vertices, from the triangles that touch them.
public struct LocalNormals {
    public var tris: [Int] = [] // (t,3) vertex ids
    public var slot: [Int] = [] // (t,3) index into the subset, or -1
    public var count = 0

    public init() {}

    public mutating func build(allTris: [Int], verts: [Int], pointCount: Int) {
        var lookup = [Int](repeating: -1, count: pointCount)
        for (i, v) in verts.enumerated() { lookup[v] = i }
        count = verts.count
        tris.removeAll()
        slot.removeAll()
        var t = 0
        while t < allTris.count {
            let s0 = lookup[allTris[t]], s1 = lookup[allTris[t + 1]], s2 = lookup[allTris[t + 2]]
            if !(s0 < 0 && s1 < 0 && s2 < 0) {
                tris.append(contentsOf: [allTris[t], allTris[t + 1], allTris[t + 2]])
                slot.append(contentsOf: [s0, s1, s2])
            }
            t += 3
        }
    }

    /// pts: (N,3). Returns (count,3) unit normals.
    public func compute(_ pts: [Double]) -> [Double] {
        var out = [Double](repeating: 0, count: count * 3)
        var t = 0
        while t < tris.count {
            let a = 3 * tris[t], b = 3 * tris[t + 1], c = 3 * tris[t + 2]
            let u0 = pts[b] - pts[a], u1 = pts[b + 1] - pts[a + 1], u2 = pts[b + 2] - pts[a + 2]
            let v0 = pts[c] - pts[a], v1 = pts[c + 1] - pts[a + 1], v2 = pts[c + 2] - pts[a + 2]
            let f0 = u1 * v2 - u2 * v1, f1 = u2 * v0 - u0 * v2, f2 = u0 * v1 - u1 * v0
            for k in 0..<3 {
                let s = slot[t + k]
                if s < 0 { continue }
                out[3 * s] += f0; out[3 * s + 1] += f1; out[3 * s + 2] += f2
            }
            t += 3
        }
        for s in 0..<count {
            let len = max((out[3 * s] * out[3 * s] + out[3 * s + 1] * out[3 * s + 1] + out[3 * s + 2] * out[3 * s + 2]).squareRoot(), 1e-12)
            out[3 * s] /= len; out[3 * s + 1] /= len; out[3 * s + 2] /= len
        }
        return out
    }
}

public final class HeadTemplate {
    public let LM = landmarkCount
    public var N = 0, K = 0
    public var P: [Double] = []      // (N,3)
    public var tris: [Int] = []      // (T,3)
    public var basis: [Float] = []   // (K,N,3)
    public var skin: [Int] = []
    public var btri: [Int] = []      // (LM)
    public var bary: [Double] = []   // (LM,3)
    public var valid: [Bool] = []    // (LM)
    public var validCount = 0
    public var measurable: [Bool] = [] // (N)
    public var trust: [Float] = []     // (N)

    // For texture baking (absent in packs written before it existed).
    public var uv: [Float] = []        // (U,2)
    public var triCorners: [Int] = []  // (T,3) index into uv
    public var skinTris: [Int] = []    // triangles of the skin
    public var drawTris: [Int] = []    // triangles that are drawn (hide what is behind them)
    public var skinTone: [Float] = [204.0, 158.0, 133.0]

    // For writing a drawable avatar.
    public var renderSrcV: [Int] = []  // template vertex of every drawn vertex
    public var eyeVertices: [[Int]] = [[], []]

    // Derived once.
    public var P0: [Double] = [], N0: [Double] = [] // landmark positions and normals on the average face, (LM,3)
    public var Lb: [Double] = []      // (LM,3,K): how each landmark moves per identity coefficient
    public var samples: [Int] = []    // skin vertices the normal and depth terms are evaluated on
    public var sampleNormals = LocalNormals()
    public var sampleRing: [Int] = [] // every vertex of the triangles around the samples
    public var Bs: [Double] = []      // (S,3,K): the basis at the samples

    public init() {}

    /// Reads a template pack (assets/core/template_ict.pack) and prepares it, as avc_template_load does.
    public convenience init(path: String) throws {
        self.init()
        let pack = try readPack(path)
        func get(_ name: String) throws -> PackArray {
            guard let a = pack[name] else { throw CoreError("template pack lacks '\(name)'") }
            return a
        }
        let points = try get("points"), basisArray = try get("basis")
        N = points.shape[0]
        K = basisArray.shape[0]
        P = points.floats.map { Double($0) }
        tris = try get("tris").ints
        basis = basisArray.floats
        skin = try get("skin").ints
        let bt = try get("binding_tri")
        if bt.count != LM { throw CoreError("template pack has the wrong number of landmarks") }
        btri = bt.ints
        bary = Array(try get("binding_bary").floats.prefix(LM * 3)).map { Double($0) }
        valid = Array(try get("binding_valid").bytes.prefix(LM)).map { $0 != 0 }
        validCount = valid.filter { $0 }.count
        measurable = try get("measurable").bytes.map { $0 != 0 }
        trust = try get("depth_trust").floats
        if let a = pack["uv"] { uv = a.floats }
        if let a = pack["tri_corners"] { triCorners = a.ints }
        if let a = pack["skin_tris"] { skinTris = a.ints }
        if let a = pack["draw_tris"] { drawTris = a.ints }
        if let a = pack["render_src_v"] { renderSrcV = a.ints }
        if let a = pack["eye_vertices_0"] { eyeVertices[0] = a.ints }
        if let a = pack["eye_vertices_1"] { eyeVertices[1] = a.ints }
        if let a = pack["skin_tone"] { skinTone = Array(a.floats.prefix(3)) }
        prepare(normalSamples: 1500)
    }

    /// pts: (N,3). Returns the (LM,3) positions of the landmarks on that surface.
    public func landmarkPositions(_ pts: [Double]) -> [Double] {
        var out = [Double](repeating: 0, count: LM * 3)
        for l in 0..<LM {
            for k in 0..<3 {
                let p = 3 * tris[3 * btri[l] + k]
                let w = bary[3 * l + k]
                for d in 0..<3 { out[3 * l + d] += w * pts[p + d] }
            }
        }
        return out
    }

    public func prepare(normalSamples: Int) {
        P0 = landmarkPositions(P)
        // Landmark normals: barycentric blend of the template's vertex normals.
        var vn = [Double](repeating: 0, count: N * 3)
        var t = 0
        while t < tris.count {
            let a = 3 * tris[t], b = 3 * tris[t + 1], c = 3 * tris[t + 2]
            let u0 = P[b] - P[a], u1 = P[b + 1] - P[a + 1], u2 = P[b + 2] - P[a + 2]
            let v0 = P[c] - P[a], v1 = P[c + 1] - P[a + 1], v2 = P[c + 2] - P[a + 2]
            let fn = [u1 * v2 - u2 * v1, u2 * v0 - u0 * v2, u0 * v1 - u1 * v0]
            for k in 0..<3 {
                for d in 0..<3 { vn[3 * tris[t + k] + d] += fn[d] }
            }
            t += 3
        }
        for i in 0..<N {
            let len = max((vn[3 * i] * vn[3 * i] + vn[3 * i + 1] * vn[3 * i + 1] + vn[3 * i + 2] * vn[3 * i + 2]).squareRoot(), 1e-12)
            vn[3 * i] /= len; vn[3 * i + 1] /= len; vn[3 * i + 2] /= len
        }
        N0 = [Double](repeating: 0, count: LM * 3)
        for l in 0..<LM {
            for k in 0..<3 {
                for d in 0..<3 { N0[3 * l + d] += bary[3 * l + k] * vn[3 * tris[3 * btri[l] + k] + d] }
            }
            let len = max((N0[3 * l] * N0[3 * l] + N0[3 * l + 1] * N0[3 * l + 1] + N0[3 * l + 2] * N0[3 * l + 2]).squareRoot(), 1e-12)
            N0[3 * l] /= len; N0[3 * l + 1] /= len; N0[3 * l + 2] /= len
        }
        Lb = [Double](repeating: 0, count: LM * 3 * K)
        for m in 0..<K {
            let B = m * N * 3
            for l in 0..<LM {
                for k in 0..<3 {
                    let b = B + 3 * tris[3 * btri[l] + k]
                    let w = bary[3 * l + k]
                    for d in 0..<3 { Lb[(l * 3 + d) * K + m] += w * Double(basis[b + d]) }
                }
            }
        }
        // Skin near the landmarks that a camera can measure, thinned to about normalSamples vertices.
        var near: [Int] = []
        for v in skin {
            if !measurable[v] { continue }
            var best = Double.greatestFiniteMagnitude
            for l in 0..<LM {
                if !valid[l] { continue }
                let dx = P[3 * v] - P0[3 * l], dy = P[3 * v + 1] - P0[3 * l + 1], dz = P[3 * v + 2] - P0[3 * l + 2]
                best = min(best, dx * dx + dy * dy + dz * dz)
            }
            if best < 0.02 * 0.02 { near.append(v) }
        }
        let step = max(near.count / normalSamples, 1)
        samples = stride(from: 0, to: near.count, by: step).map { near[$0] }
        sampleNormals.build(allTris: tris, verts: samples, pointCount: N)
        var used = [Bool](repeating: false, count: N)
        for v in sampleNormals.tris { used[v] = true }
        sampleRing = (0..<N).filter { used[$0] }
        let S = samples.count
        Bs = [Double](repeating: 0, count: S * 3 * K)
        for m in 0..<K {
            for s in 0..<S {
                for d in 0..<3 { Bs[(s * 3 + d) * K + m] = Double(basis[(m * N + samples[s]) * 3 + d]) }
            }
        }
    }
}
