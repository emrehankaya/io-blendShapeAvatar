// The head fit: identity coefficients and camera poses from the photos' landmarks, predicted normals and
// measured depth, then the free surface step. Swift twin of core/src/avatar_core.cpp (everything in it but
// avc_template_load, whose twin is in HeadTemplate.swift), itself a port of avatarproto/fit.py
// (fit_identity and refine_surface_with_depth). Kept close to the C++ so the two can be compared line by line.
import Foundation

// ---------------------------------------------------------------- storage

// The C++ works on std::vector<double> through bare pointers. A Swift array checks every index and may copy
// itself when written to, so the working arrays here are plain memory of a fixed capacity instead.
fileprivate final class Vec {
    let p: UnsafeMutablePointer<Double>
    let capacity: Int
    private(set) var count: Int

    /// `n` zeros, as `std::vector<double> x(n)`.
    init(_ n: Int) {
        capacity = n
        count = n
        p = UnsafeMutablePointer<Double>.allocate(capacity: Swift.max(n, 1))
        p.initialize(repeating: 0, count: Swift.max(n, 1))
    }

    /// An empty array that can grow to `capacity` values.
    init(capacity: Int) {
        self.capacity = capacity
        count = 0
        p = UnsafeMutablePointer<Double>.allocate(capacity: Swift.max(capacity, 1))
        p.initialize(repeating: 0, count: Swift.max(capacity, 1))
    }

    deinit { p.deallocate() }

    func assign(_ n: Int, _ value: Double) {
        precondition(n <= capacity)
        p.initialize(repeating: value, count: n)
        count = n
    }

    func assign(from source: UnsafePointer<Double>, _ n: Int) {
        precondition(n <= capacity)
        p.initialize(from: source, count: n)
        count = n
    }

    func clear() { count = 0 }

    @inline(__always) func append(_ a: Double) {
        precondition(count + 1 <= capacity)
        p[count] = a
        count += 1
    }

    @inline(__always) func append(_ a: Double, _ b: Double) {
        precondition(count + 2 <= capacity)
        p[count] = a; p[count + 1] = b
        count += 2
    }

    @inline(__always) func append(_ a: Double, _ b: Double, _ c: Double) {
        precondition(count + 3 <= capacity)
        p[count] = a; p[count + 1] = b; p[count + 2] = c
        count += 3
    }

    var array: [Double] { Array(UnsafeBufferPointer(start: p, count: count)) }
}

/// Pointers into several arrays of one type at once, for as long as `body` runs.
fileprivate func withBuffers<T, R>(_ arrays: [[T]], _ got: [UnsafeBufferPointer<T>] = [],
                                   _ body: ([UnsafeBufferPointer<T>]) throws -> R) rethrows -> R {
    if got.count == arrays.count { return try body(got) }
    return try arrays[got.count].withUnsafeBufferPointer { try withBuffers(arrays, got + [$0], body) }
}

/// The start of an array that the code only reads where it has values; never nil, also when it is empty.
fileprivate func base<T>(_ buffer: UnsafeBufferPointer<T>) -> UnsafePointer<T> {
    buffer.baseAddress ?? UnsafePointer(bitPattern: MemoryLayout<T>.alignment)!
}

// std::max and std::min as the C++ library defines them (they differ from Swift's when a value is NaN).
@inline(__always) fileprivate func stdMax(_ a: Double, _ b: Double) -> Double { a < b ? b : a }
@inline(__always) fileprivate func stdMin(_ a: Double, _ b: Double) -> Double { b < a ? b : a }

// int(x) as the C++ gives it on arm64: towards zero, held to the range of a 32-bit int, 0 for NaN
// (Swift's Int(x) stops the program for those).
@inline(__always) fileprivate func cInt(_ x: Double) -> Int {
    if x.isNaN { return 0 }
    if x >= 2147483647.0 { return 2147483647 }
    if x <= -2147483648.0 { return -2147483648 }
    return Int(x)
}

// ---------------------------------------------------------------- small linear algebra

@inline(__always) fileprivate func matVec(_ R: UnsafePointer<Double>, _ x: UnsafePointer<Double>, _ y: UnsafeMutablePointer<Double>) {
    y[0] = R[0] * x[0] + R[1] * x[1] + R[2] * x[2]
    y[1] = R[3] * x[0] + R[4] * x[1] + R[5] * x[2]
    y[2] = R[6] * x[0] + R[7] * x[1] + R[8] * x[2]
}

fileprivate func matMul(_ A: UnsafePointer<Double>, _ B: UnsafePointer<Double>, _ C: UnsafeMutablePointer<Double>) {
    withUnsafeTemporaryAllocation(of: Double.self, capacity: 9) { out in
        for i in 0..<3 {
            for j in 0..<3 { out[i * 3 + j] = A[i * 3] * B[j] + A[i * 3 + 1] * B[3 + j] + A[i * 3 + 2] * B[6 + j] }
        }
        for i in 0..<9 { C[i] = out[i] }
    }
}

fileprivate func rodrigues(_ w: UnsafePointer<Double>, _ R: UnsafeMutablePointer<Double>) {
    let th = (w[0] * w[0] + w[1] * w[1] + w[2] * w[2]).squareRoot()
    let a = th < 1e-12 ? 1.0 : sin(th) / th
    let b = th < 1e-12 ? 0.5 : (1.0 - cos(th)) / (th * th)
    let x = w[0], y = w[1], z = w[2]
    R[0] = 1 - b * (y * y + z * z); R[1] = -a * z + b * x * y;      R[2] = a * y + b * x * z
    R[3] = a * z + b * x * y;       R[4] = 1 - b * (x * x + z * z); R[5] = -a * x + b * y * z
    R[6] = -a * y + b * x * z;      R[7] = a * x + b * y * z;       R[8] = 1 - b * (x * x + y * y)
}

// Solves the symmetric positive definite system A x = b in place (A is n x n, row-major).
fileprivate func choleskySolve(_ A: UnsafeMutablePointer<Double>, _ b: UnsafeMutablePointer<Double>, _ n: Int) -> Bool {
    for j in 0..<n {
        var d = A[j * n + j]
        for k in 0..<j { d -= A[j * n + k] * A[j * n + k] }
        if d <= 0 { return false }
        d = d.squareRoot()
        A[j * n + j] = d
        for i in (j + 1)..<n {
            var s = A[i * n + j]
            for k in 0..<j { s -= A[i * n + k] * A[j * n + k] }
            A[i * n + j] = s / d
        }
    }
    for i in 0..<n {
        var s = b[i]
        for k in 0..<i { s -= A[i * n + k] * b[k] }
        b[i] = s / A[i * n + i]
    }
    for i in stride(from: n - 1, through: 0, by: -1) {
        var s = b[i]
        for k in (i + 1)..<n { s -= A[k * n + i] * b[k] }
        b[i] = s / A[i * n + i]
    }
    return true
}

// lhs (upper triangle) += w * j j^T, rhs += w * j * r, for one row j of length n.
@inline(__always) fileprivate func addRow(_ lhs: UnsafeMutablePointer<Double>, _ rhs: UnsafeMutablePointer<Double>,
                                          _ j: UnsafePointer<Double>, _ w: Double, _ r: Double, _ n: Int) {
    for m in 0..<n {
        let wm = w * j[m]
        if wm == 0 { continue }
        rhs[m] += wm * r
        let row = lhs + m * n
        for k in m..<n { row[k] += wm * j[k] }
    }
}

// Sparse symmetric matrix in CSR form with a conjugate-gradient solver.
fileprivate struct Sparse {
    var n = 0
    var start: [Int] = [], col: [Int] = []
    var val: [Double] = []

    @inline(__always) static func multiply(_ n: Int, _ start: UnsafePointer<Int>, _ col: UnsafePointer<Int>, _ val: UnsafePointer<Double>,
                                           _ x: UnsafePointer<Double>, _ y: UnsafeMutablePointer<Double>) {
        for i in 0..<n {
            var s = 0.0
            for k in start[i]..<start[i + 1] { s += val[k] * x[col[k]] }
            y[i] = s
        }
    }

    // Solves (this + diag(extra)) x = b.
    func solve(_ extra: UnsafePointer<Double>, _ b: UnsafePointer<Double>, _ xOut: Vec) {
        let n = self.n
        xOut.assign(n, 0.0)
        let rVec = Vec(n), pVec = Vec(n), ApVec = Vec(n)
        rVec.assign(from: b, n)
        pVec.assign(from: b, n)
        let x = xOut.p, r = rVec.p, p = pVec.p, Ap = ApVec.p
        var rr = 0.0, bb = 0.0
        for i in 0..<n { rr += r[i] * r[i]; bb += b[i] * b[i] }
        if bb == 0 { return }
        start.withUnsafeBufferPointer { startBuffer in
            col.withUnsafeBufferPointer { colBuffer in
                val.withUnsafeBufferPointer { valBuffer in
                    let start = base(startBuffer), col = base(colBuffer), val = base(valBuffer)
                    var it = 0
                    while it < 4 * n && rr > 1e-22 * bb {
                        Sparse.multiply(n, start, col, val, p, Ap)
                        var pAp = 0.0
                        for i in 0..<n { Ap[i] += extra[i] * p[i]; pAp += p[i] * Ap[i] }
                        let alpha = rr / pAp
                        var next = 0.0
                        for i in 0..<n { x[i] += alpha * p[i]; r[i] -= alpha * Ap[i]; next += r[i] * r[i] }
                        let beta = next / rr
                        for i in 0..<n { p[i] = r[i] + beta * p[i] }
                        rr = next
                        it += 1
                    }
                }
            }
        }
    }
}

// ---------------------------------------------------------------- mesh helpers

// Same sampling as fit._bilinear: pixel centres at +0.5, coordinates clamped to the image.
@inline(__always) fileprivate func bilinear(_ img: UnsafePointer<Float>, _ w: Int, _ h: Int, _ channels: Int,
                                            _ u: Double, _ v: Double, _ out: UnsafeMutablePointer<Double>) {
    let x = stdMin(stdMax(u - 0.5, 0.0), Double(w) - 1.001), y = stdMin(stdMax(v - 0.5, 0.0), Double(h) - 1.001)
    let x0 = cInt(x), y0 = cInt(y)
    let fx = x - Double(x0), fy = y - Double(y0)
    let p00 = img + (y0 * w + x0) * channels, p01 = p00 + channels
    let p10 = p00 + w * channels, p11 = p10 + channels
    for c in 0..<channels {
        out[c] = (Double(p00[c]) * (1 - fx) + Double(p01[c]) * fx) * (1 - fy) + (Double(p10[c]) * (1 - fx) + Double(p11[c]) * fx) * fy
    }
}

// LocalNormals (HeadTemplate.swift) through pointers: the same computation as its `compute`, which takes and
// returns Swift arrays and so cannot be given the working memory here.
fileprivate struct NormalsPointers {
    let tris: UnsafeBufferPointer<Int> // (t,3) vertex ids
    let slot: UnsafeBufferPointer<Int> // (t,3) index into the subset, or -1
    let count: Int

    func compute(_ pts: UnsafePointer<Double>, _ outVec: Vec) {
        outVec.assign(count * 3, 0.0)
        let out = outVec.p
        var t = 0
        while t < tris.count {
            let a = pts + 3 * tris[t], b = pts + 3 * tris[t + 1], c = pts + 3 * tris[t + 2]
            let u0 = b[0] - a[0], u1 = b[1] - a[1], u2 = b[2] - a[2], v0 = c[0] - a[0], v1 = c[1] - a[1], v2 = c[2] - a[2]
            let fn0 = u1 * v2 - u2 * v1, fn1 = u2 * v0 - u0 * v2, fn2 = u0 * v1 - u1 * v0
            for k in 0..<3 {
                let s = slot[t + k]
                if s < 0 { continue }
                out[3 * s] += fn0; out[3 * s + 1] += fn1; out[3 * s + 2] += fn2
            }
            t += 3
        }
        for s in 0..<count {
            let n = out + 3 * s
            let len = stdMax((n[0] * n[0] + n[1] * n[1] + n[2] * n[2]).squareRoot(), 1e-12)
            n[0] /= len; n[1] /= len; n[2] /= len
        }
    }
}

// The head template (avc_template) with its arrays as the C++ reads them: bare pointers.
fileprivate struct TemplatePointers {
    let N: Int, K: Int, S: Int
    let validCount: Int
    let allTris: [Int]                      // the same triangles as `tris`, as the array LocalNormals.build takes
    let P: UnsafePointer<Double>            // (N,3)
    let tris: UnsafeBufferPointer<Int>      // (T,3)
    let basis: UnsafePointer<Float>         // (K,N,3)
    let skin: UnsafeBufferPointer<Int>
    let btri: UnsafePointer<Int>            // (LM)
    let bary: UnsafePointer<Double>         // (LM,3)
    let valid: UnsafePointer<Bool>          // (LM)
    let measurable: UnsafePointer<Bool>     // (N)
    let trust: UnsafePointer<Float>         // (N)
    let P0: UnsafePointer<Double>, N0: UnsafePointer<Double> // (LM,3)
    let Lb: UnsafePointer<Double>           // (LM,3,K)
    let samples: UnsafeBufferPointer<Int>
    let sampleNormals: NormalsPointers
    let sampleRing: UnsafeBufferPointer<Int>
    let Bs: UnsafePointer<Double>           // (S,3,K)
    let eyeVertices: [UnsafeBufferPointer<Int>]

    /// pts: (N,3). Fills `out` with the (LM,3) positions of the landmarks on that surface.
    func landmarkPositions(_ pts: UnsafePointer<Double>, _ outVec: Vec) {
        let LM = landmarkCount
        outVec.assign(LM * 3, 0.0)
        let out = outVec.p
        for l in 0..<LM {
            for k in 0..<3 {
                let p = pts + 3 * tris[3 * btri[l] + k]
                for d in 0..<3 { out[3 * l + d] += bary[3 * l + k] * p[d] }
            }
        }
    }
}

fileprivate func withTemplatePointers<R>(_ tpl: HeadTemplate, _ body: (TemplatePointers) throws -> R) throws -> R {
    let LM = landmarkCount
    let S = tpl.samples.count
    // What the fit reads without asking for the size must be there in full (the C++ would read past the end).
    let complete = tpl.N > 0 && tpl.P.count == tpl.N * 3 && !tpl.tris.isEmpty && tpl.tris.count % 3 == 0
        && tpl.basis.count == tpl.K * tpl.N * 3 && tpl.btri.count == LM && tpl.bary.count == LM * 3 && tpl.valid.count == LM
        && tpl.measurable.count == tpl.N && tpl.trust.count == tpl.N && tpl.P0.count == LM * 3 && tpl.N0.count == LM * 3
        && tpl.Lb.count == LM * 3 * tpl.K && tpl.Bs.count == S * 3 * tpl.K && tpl.sampleNormals.count == S
        && tpl.sampleNormals.slot.count == tpl.sampleNormals.tris.count
    if !complete { throw CoreError("the head template is not loaded") }
    return try withBuffers([tpl.P, tpl.bary, tpl.P0, tpl.N0, tpl.Lb, tpl.Bs]) { doubles in
        try withBuffers([tpl.tris, tpl.skin, tpl.btri, tpl.samples, tpl.sampleNormals.tris, tpl.sampleNormals.slot, tpl.sampleRing]
                        + tpl.eyeVertices) { ints in
            try withBuffers([tpl.valid, tpl.measurable]) { flags in
                try withBuffers([tpl.basis, tpl.trust]) { floats in
                    try body(TemplatePointers(
                        N: tpl.N, K: tpl.K, S: S, validCount: tpl.validCount, allTris: tpl.tris,
                        P: base(doubles[0]), tris: ints[0], basis: base(floats[0]), skin: ints[1], btri: base(ints[2]),
                        bary: base(doubles[1]), valid: base(flags[0]), measurable: base(flags[1]), trust: base(floats[1]),
                        P0: base(doubles[2]), N0: base(doubles[3]), Lb: base(doubles[4]), samples: ints[3],
                        sampleNormals: NormalsPointers(tris: ints[4], slot: ints[5], count: S), sampleRing: ints[6],
                        Bs: base(doubles[5]), eyeVertices: Array(ints[7...])))
                }
            }
        }
    }
}

// One photograph (avc_view) with its arrays as the C++ has them: bare pointers, nil for what is absent.
fileprivate struct ViewPointers {
    let fx: Double, fy: Double, cx: Double, cy: Double
    let landmarks: UnsafePointer<Float>
    let normals: UnsafePointer<Float>?
    let normalMask: UnsafePointer<Float>?
    let nw: Int, nh: Int
    let nOriginX: Double, nOriginY: Double, nScale: Double
    let depth: UnsafePointer<Float>?
    let dw: Int, dh: Int
    let dfx: Double, dfy: Double, dcx: Double, dcy: Double
}

fileprivate final class ViewState {
    let v: ViewPointers
    let R: UnsafeMutablePointer<Double> // 3 x 3, row-major
    let t: UnsafeMutablePointer<Double> // 3
    var hasPose = false
    let w: Vec                          // (LM) how well each landmark is seen

    init(_ v: ViewPointers) {
        self.v = v
        R = UnsafeMutablePointer<Double>.allocate(capacity: 9)
        t = UnsafeMutablePointer<Double>.allocate(capacity: 3)
        R.initialize(repeating: 0, count: 9)
        R[0] = 1; R[4] = 1; R[8] = 1
        t.initialize(repeating: 0, count: 3)
        w = Vec(capacity: landmarkCount)
    }

    deinit {
        R.deallocate()
        t.deallocate()
    }
}

// ---------------------------------------------------------------- camera pose from landmarks

fileprivate func reprojectionCost(_ X: UnsafePointer<Double>, _ uv: UnsafePointer<Double>, _ n: Int, _ v: ViewPointers,
                                  _ R: UnsafePointer<Double>, _ t: UnsafePointer<Double>) -> Double {
    var cost = 0.0
    for i in 0..<n {
        let x = X + 3 * i
        var c0 = R[0] * x[0] + R[1] * x[1] + R[2] * x[2]
        var c1 = R[3] * x[0] + R[4] * x[1] + R[5] * x[2]
        var c2 = R[6] * x[0] + R[7] * x[1] + R[8] * x[2]
        c0 += t[0]; c1 += t[1]; c2 += t[2]
        if c2 <= 1e-6 { return Double.greatestFiniteMagnitude }
        let du = v.fx * c0 / c2 + v.cx - uv[2 * i], dv = v.fy * c1 / c2 + v.cy - uv[2 * i + 1]
        cost += du * du + dv * dv
    }
    return cost
}

// d(camera point)/d(rotation, translation) = [-[P]x, I], as 3 rows of 6.
@inline(__always) fileprivate func motion(_ p: UnsafePointer<Double>, _ M: UnsafeMutablePointer<Double>) {
    M[0] = 0;     M[1] = p[2];  M[2] = -p[1]; M[3] = 1;  M[4] = 0;  M[5] = 0
    M[6] = -p[2]; M[7] = 0;     M[8] = p[0];  M[9] = 0;  M[10] = 1; M[11] = 0
    M[12] = p[1]; M[13] = -p[0]; M[14] = 0;   M[15] = 0; M[16] = 0; M[17] = 1
}

// Levenberg-Marquardt on the pixel reprojection error (what cv2.solvePnP's iterative mode minimises).
fileprivate func refinePnP(_ X: UnsafePointer<Double>, _ uv: UnsafePointer<Double>, _ n: Int, _ v: ViewPointers,
                           _ R: UnsafeMutablePointer<Double>, _ t: UnsafeMutablePointer<Double>, _ iterations: Int) -> Double {
    var cost = reprojectionCost(X, uv, n, v, R, t), lambda = 1e-3
    let scratch = UnsafeMutablePointer<Double>.allocate(capacity: 138)
    defer { scratch.deallocate() }
    let lhs = scratch, rhs = scratch + 36, A = scratch + 42, step = scratch + 78, dR = scratch + 84, Rn = scratch + 93
    let tn = scratch + 102, c = scratch + 105, M = scratch + 108, Ju = scratch + 126, Jv = scratch + 132
    for _ in 0..<iterations {
        for i in 0..<36 { lhs[i] = 0.0 }
        for i in 0..<6 { rhs[i] = 0.0 }
        for i in 0..<n {
            matVec(R, X + 3 * i, c)
            c[0] += t[0]; c[1] += t[1]; c[2] += t[2]
            let iz = 1.0 / c[2]
            let ru = uv[2 * i] - (v.fx * c[0] * iz + v.cx), rv = uv[2 * i + 1] - (v.fy * c[1] * iz + v.cy)
            motion(c, M)
            for k in 0..<6 {
                Ju[k] = v.fx * (M[k] - c[0] * iz * M[12 + k]) * iz
                Jv[k] = v.fy * (M[6 + k] - c[1] * iz * M[12 + k]) * iz
            }
            addRow(lhs, rhs, Ju, 1.0, ru, 6)
            addRow(lhs, rhs, Jv, 1.0, rv, 6)
        }
        for a in 0..<6 {
            for b in 0..<a { lhs[a * 6 + b] = lhs[b * 6 + a] }
        }
        var improved = false
        for _ in 0..<8 {
            if improved { break }
            for i in 0..<36 { A[i] = lhs[i] }
            for i in 0..<6 { step[i] = rhs[i] }
            for a in 0..<6 { A[a * 6 + a] *= 1.0 + lambda }
            if !choleskySolve(A, step, 6) { lambda *= 10; continue }
            rodrigues(step, dR)
            matMul(dR, R, Rn)
            matVec(dR, t, tn)
            tn[0] += step[3]; tn[1] += step[4]; tn[2] += step[5]
            let next = reprojectionCost(X, uv, n, v, Rn, tn)
            if next < cost {
                improved = true
                let gain = cost - next
                for i in 0..<9 { R[i] = Rn[i] }
                for i in 0..<3 { t[i] = tn[i] }
                cost = next
                lambda = stdMax(lambda / 3, 1e-9)
                if gain < 1e-10 * (cost + 1e-12) { return cost }
            } else {
                lambda *= 5
            }
        }
        if !improved { break }
    }
    return cost
}

// Pose of the template (Z up, facing -Y) in the camera (x right, y down, z forward).
// X: (n,3) landmark positions, uv: (n,2) where the photo shows them.
fileprivate func solvePose(_ X: Vec, _ uv: Vec, _ vs: ViewState) {
    let v = vs.v
    let n = uv.count / 2
    if vs.hasPose {
        _ = refinePnP(X.p, uv.p, n, v, vs.R, vs.t, 30)
        return
    }
    // No estimate yet: start from the head facing the camera and from a quarter turn to
    // either side, and keep the best.
    var best = Double.greatestFiniteMagnitude
    let camVec = Vec(n * 3)
    let cam = camVec.p, Xp = X.p, uvp = uv.p
    let scratch = UnsafeMutablePointer<Double>.allocate(capacity: 35)
    defer { scratch.deallocate() }
    let start = scratch, turn = scratch + 9, R = scratch + 18, t = scratch + 27, mean3 = scratch + 30, mean2 = scratch + 33
    for yaw in [0.0, 35.0, -35.0] {
        let a = yaw * Double.pi / 180.0, c = cos(a), s = sin(a)
        start[0] = 1; start[1] = 0; start[2] = 0; start[3] = 0; start[4] = 0; start[5] = -1; start[6] = 0; start[7] = 1; start[8] = 0
        turn[0] = c; turn[1] = -s; turn[2] = 0; turn[3] = s; turn[4] = c; turn[5] = 0; turn[6] = 0; turn[7] = 0; turn[8] = 1
        matMul(start, turn, R)
        mean3[0] = 0; mean3[1] = 0; mean3[2] = 0
        mean2[0] = 0; mean2[1] = 0
        for i in 0..<n {
            matVec(R, Xp + 3 * i, cam + 3 * i)
            for d in 0..<3 { mean3[d] += cam[3 * i + d] / Double(n) }
            mean2[0] += uvp[2 * i] / Double(n)
            mean2[1] += uvp[2 * i + 1] / Double(n)
        }
        var spread3 = 0.0, spread2 = 0.0
        for i in 0..<n {
            let dx = cam[3 * i] - mean3[0], dy = cam[3 * i + 1] - mean3[1]
            let du = uvp[2 * i] - mean2[0], dv = uvp[2 * i + 1] - mean2[1]
            spread3 += dx * dx + dy * dy
            spread2 += du * du + dv * dv
        }
        let z = v.fx * (spread3 / stdMax(spread2, 1e-12)).squareRoot()
        t[0] = (mean2[0] - v.cx) / v.fx * z - mean3[0]
        t[1] = (mean2[1] - v.cy) / v.fy * z - mean3[1]
        t[2] = z - mean3[2]
        let cost = refinePnP(Xp, uvp, n, v, R, t, 50)
        if cost < best {
            best = cost
            for i in 0..<9 { vs.R[i] = R[i] }
            for i in 0..<3 { vs.t[i] = t[i] }
        }
    }
    vs.hasPose = true
}

// ---------------------------------------------------------------- depth

// Point-to-plane distance (mm) between model points and what the sensor measured along the
// same pixel rays. pc, nc: (n,3) points and normals in camera axes. The view must have a depth map.
fileprivate func depthResiduals(_ v: ViewPointers, _ pc: UnsafePointer<Double>, _ nc: UnsafePointer<Double>, _ n: Int,
                                _ absolute: Bool, _ rVec: Vec, _ wVec: Vec) {
    rVec.assign(n, 0.0)
    wVec.assign(n, 0.0)
    let r = rVec.p, w = wVec.p
    guard let depthMap = v.depth else { return }
    let dVec = Vec(n), gap = Vec(capacity: n)
    let d = dVec.p
    let ok = UnsafeMutablePointer<Bool>.allocate(capacity: Swift.max(n, 1))
    defer { ok.deallocate() }
    for i in 0..<n {
        let p = pc + 3 * i
        let z = p[2]
        let u = p[0] / z * v.dfx + v.dcx, vv = p[1] / z * v.dfy + v.dcy
        let inside = u >= 0 && u < Double(v.dw - 1) && vv >= 0 && vv < Double(v.dh - 1)
        let ui = Swift.min(Swift.max(cInt((u - 0.5).rounded(.toNearestOrEven)), 0), v.dw - 1)
        let vi = Swift.min(Swift.max(cInt((vv - 0.5).rounded(.toNearestOrEven)), 0), v.dh - 1)
        let depth = Double(depthMap[vi * v.dw + ui])
        let len = (p[0] * p[0] + p[1] * p[1] + p[2] * p[2]).squareRoot()
        let look = -(nc[3 * i] * p[0] + nc[3 * i + 1] * p[1] + nc[3 * i + 2] * p[2]) / len
        d[i] = depth
        ok[i] = inside && depth.isFinite && depth > 0.05 && look > 0.3
        if ok[i] { gap.append(depth - z) }
    }
    var bias = 0.0
    if !absolute && gap.count > 50 {
        // Only the relief is used: a constant offset is as likely head size or camera distance as shape.
        var measured = UnsafeMutableBufferPointer(start: gap.p, count: gap.count)
        measured.sort()
        let m = gap.count / 2
        bias = gap.count % 2 != 0 ? gap.p[m] : 0.5 * (gap.p[m - 1] + gap.p[m])
    }
    for i in 0..<n {
        if !ok[i] { continue }
        let p = pc + 3 * i
        let scale = (d[i] - bias) / p[2] - 1.0
        r[i] = (nc[3 * i] * p[0] + nc[3 * i + 1] * p[1] + nc[3 * i + 2] * p[2]) * scale * 1000.0
        if abs(r[i]) < 20.0 { w[i] = 1.0 / (1.0 + (r[i] / 4.0) * (r[i] / 4.0)) }
    }
}

// Small rigid correction of one camera so the model agrees with landmarks AND measured depth.
// X: (LM,3) landmark positions; pts, nrm: (n,3) surface samples in template axes.
fileprivate func refinePose(_ vs: ViewState, _ X: UnsafePointer<Double>, _ pts: UnsafePointer<Double>, _ nrm: UnsafePointer<Double>,
                            _ n: Int, _ absolute: Bool, _ depthShare: Double, _ steps: Int) {
    let LM = landmarkCount
    let v = vs.v
    let f = v.fx
    let R = vs.R, t = vs.t, vw = vs.w.p
    var wsum = 0.0
    for l in 0..<vs.w.count { wsum += vw[l] }
    let pcVec = Vec(n * 3), ncVec = Vec(n * 3), rVec = Vec(capacity: n), wdVec = Vec(capacity: n)
    let pc = pcVec.p, nc = ncVec.p
    let scratch = UnsafeMutablePointer<Double>.allocate(capacity: 93)
    defer { scratch.deallocate() }
    let lhs = scratch, rhs = scratch + 36, c = scratch + 42, M = scratch + 45, Ju = scratch + 63, Jv = scratch + 69
    let Jd = scratch + 75, dR = scratch + 81, tn = scratch + 90
    for _ in 0..<steps {
        for i in 0..<36 { lhs[i] = 0.0 }
        for i in 0..<6 { rhs[i] = 0.0 }
        for a in 0..<6 { lhs[a * 6 + a] = 1e-3 }
        for l in 0..<LM {
            if vw[l] == 0 { continue }
            matVec(R, X + 3 * l, c)
            c[0] += t[0]; c[1] += t[1]; c[2] += t[2]
            let z = c[2]
            let resU = (Double(v.landmarks[2 * l]) - (c[0] / z * f + v.cx)) * (z / f) * 1000.0
            let resV = (Double(v.landmarks[2 * l + 1]) - (c[1] / z * f + v.cy)) * (z / f) * 1000.0
            motion(c, M)
            for k in 0..<6 {
                Ju[k] = (M[k] - c[0] / z * M[12 + k]) * 1000.0
                Jv[k] = (M[6 + k] - c[1] / z * M[12 + k]) * 1000.0
            }
            addRow(lhs, rhs, Ju, vw[l], resU, 6)
            addRow(lhs, rhs, Jv, vw[l], resV, 6)
        }
        for i in 0..<n {
            matVec(R, pts + 3 * i, pc + 3 * i)
            pc[3 * i] += t[0]; pc[3 * i + 1] += t[1]; pc[3 * i + 2] += t[2]
            matVec(R, nrm + 3 * i, nc + 3 * i)
        }
        depthResiduals(v, pc, nc, n, absolute, rVec, wdVec)
        let r = rVec.p, wd = wdVec.p
        let share = depthShare * (wsum * 2.0 / stdMax(Double(n), 1.0))
        for i in 0..<n {
            if wd[i] == 0 { continue }
            motion(pc + 3 * i, M)
            for k in 0..<6 { Jd[k] = (nc[3 * i] * M[k] + nc[3 * i + 1] * M[6 + k] + nc[3 * i + 2] * M[12 + k]) * 1000.0 }
            addRow(lhs, rhs, Jd, share * wd[i], r[i], 6)
        }
        for a in 0..<6 {
            for b in 0..<a { lhs[a * 6 + b] = lhs[b * 6 + a] }
        }
        if !choleskySolve(lhs, rhs, 6) { return }
        rodrigues(rhs, dR)
        matMul(dR, R, R)
        matVec(dR, t, tn)
        t[0] = tn[0] + rhs[3]; t[1] = tn[1] + rhs[4]; t[2] = tn[2] + rhs[5]
    }
}

// ---------------------------------------------------------------- the identity fit

// out = the average face + the identity basis weighted by a. out: (N,3).
fileprivate func addBasis(_ tpl: TemplatePointers, _ a: UnsafePointer<Double>, _ outVec: Vec) {
    let size = tpl.N * 3
    outVec.assign(from: tpl.P, size)
    let out = outVec.p
    for m in 0..<tpl.K {
        if a[m] == 0 { continue }
        let B = tpl.basis + m * size
        let am = a[m]
        for i in 0..<size { out[i] += am * Double(B[i]) }
    }
}

fileprivate func fitIdentity(_ tpl: TemplatePointers, _ views: [ViewState], _ opt: FitOptions, _ aVec: Vec, _ points: Vec) {
    let LM = landmarkCount
    let K = tpl.K, S = tpl.S
    var useNormals = false, useDepth = false
    for vs in views {
        useNormals = useNormals || (opt.normalWeight > 0 && vs.v.normals != nil)
        useDepth = useDepth || (opt.depthWeight > 0 && vs.v.depth != nil)
        vs.w.assign(LM, 0.0)
        for l in 0..<LM { vs.w.p[l] = tpl.valid[l] ? 1.0 : 0.0 }
    }
    // A normal error of 10 degrees weighs about as much as 1 mm of landmark error; one
    // millimetre of depth error as much as one millimetre of landmark error.
    let perSample = opt.normalWeight * (1.0 / 0.17) * (1.0 / 0.17) * (Double(tpl.validCount) * 2.0 / Double(S))
    let perDepth = opt.depthWeight * (Double(tpl.validCount) * 2.0 / Double(S))

    aVec.assign(K, 0.0)
    let XVec = Vec(LM * 3), fullVec = Vec(capacity: tpl.N * 3), nModelVec = Vec(capacity: S * 3), workVec = Vec(capacity: tpl.N * 3)
    let nStepVec = Vec(capacity: S * 3), dnVec = Vec(S * 3 * K)
    let rowVec = Vec(K), row2Vec = Vec(K), selX = Vec(capacity: LM * 3), selUV = Vec(capacity: LM * 2)
    let spVec = Vec(S * 3), pcVec = Vec(S * 3), ncVec = Vec(S * 3), rVec = Vec(capacity: S), wdVec = Vec(capacity: S)
    let lhsVec = Vec(K * K), rhsVec = Vec(K)
    let a = aVec.p, X = XVec.p, full = fullVec.p, nModel = nModelVec.p, work = workVec.p, nStep = nStepVec.p, dn = dnVec.p
    let row = rowVec.p, row2 = row2Vec.p, sp = spVec.p, pc = pcVec.p, nc = ncVec.p, lhs = lhsVec.p, rhs = rhsVec.p
    let scratch = UnsafeMutablePointer<Double>.allocate(capacity: 15)
    defer { scratch.deallocate() }
    let c = scratch, n3 = scratch + 3, obs = scratch + 6, res = scratch + 9, g = scratch + 12
    for _ in 0..<opt.iterations {
        for l in 0..<LM {
            for d in 0..<3 {
                var x = tpl.P0[3 * l + d]
                let Lr = tpl.Lb + (l * 3 + d) * K
                for m in 0..<K { x += a[m] * Lr[m] }
                X[3 * l + d] = x
            }
        }
        lhsVec.assign(K * K, 0.0)
        rhsVec.assign(K, 0.0)
        for m in 0..<K {
            lhs[m * K + m] = opt.priorWeight
            rhs[m] = -opt.priorWeight * a[m]
        }
        if useNormals || useDepth {
            addBasis(tpl, a, fullVec)
            tpl.sampleNormals.compute(full, nModelVec)
            for s in 0..<S {
                for d in 0..<3 { sp[3 * s + d] = full[3 * tpl.samples[s] + d] }
            }
        }
        if useNormals {
            // How each sample's normal turns per unit of each identity coefficient (finite differences).
            let eps = 0.5
            workVec.assign(from: full, tpl.N * 3)
            for m in 0..<K {
                let B = tpl.basis + m * tpl.N * 3
                for v in tpl.sampleRing {
                    for d in 0..<3 { work[3 * v + d] = full[3 * v + d] + eps * Double(B[3 * v + d]) }
                }
                tpl.sampleNormals.compute(work, nStepVec)
                for i in 0..<(S * 3) { dn[i * K + m] = (nStep[i] - nModel[i]) / eps }
                for v in tpl.sampleRing {
                    for d in 0..<3 { work[3 * v + d] = full[3 * v + d] }
                }
            }
        }
        for vs in views {
            let v = vs.v
            let vw = vs.w.p
            selX.clear()
            selUV.clear()
            for l in 0..<LM {
                if vw[l] <= 0.25 { continue }
                selX.append(X[3 * l], X[3 * l + 1], X[3 * l + 2])
                selUV.append(Double(v.landmarks[2 * l]), Double(v.landmarks[2 * l + 1]))
            }
            solvePose(selX, selUV, vs)
            // Landmarks count by how squarely this camera sees them.
            for l in 0..<LM {
                matVec(vs.R, X + 3 * l, c)
                c[0] += vs.t[0]; c[1] += vs.t[1]; c[2] += vs.t[2]
                matVec(vs.R, tpl.N0 + 3 * l, n3)
                let len = (c[0] * c[0] + c[1] * c[1] + c[2] * c[2]).squareRoot()
                let facing = stdMin(stdMax(-(n3[0] * c[0] + n3[1] * c[1] + n3[2] * c[2]) / len, 0.0), 1.0)
                vw[l] = tpl.valid[l] ? facing * facing : 0.0
            }
            let depthHere = useDepth && v.depth != nil
            if depthHere { refinePose(vs, X, sp, nModel, S, false, stdMin(opt.depthWeight, 0.5), 3) }

            let f = v.fx
            let R = UnsafePointer(vs.R)
            for l in 0..<LM {
                if vw[l] == 0 { continue }
                matVec(R, X + 3 * l, c)
                c[0] += vs.t[0]; c[1] += vs.t[1]; c[2] += vs.t[2]
                let z = c[2]
                // Residual and Jacobian in millimetres at the landmark's depth (pixel error * z / f).
                let resU = (Double(v.landmarks[2 * l]) - (c[0] / z * f + v.cx)) * (z / f) * 1000.0
                let resV = (Double(v.landmarks[2 * l + 1]) - (c[1] / z * f + v.cy)) * (z / f) * 1000.0
                let L0 = tpl.Lb + (l * 3) * K, L1 = L0 + K, L2 = L1 + K
                for m in 0..<K {
                    let d0 = R[0] * L0[m] + R[1] * L1[m] + R[2] * L2[m]
                    let d1 = R[3] * L0[m] + R[4] * L1[m] + R[5] * L2[m]
                    let d2 = R[6] * L0[m] + R[7] * L1[m] + R[8] * L2[m]
                    row[m] = (d0 - d2 * c[0] / z) * 1000.0
                    row2[m] = (d1 - d2 * c[1] / z) * 1000.0
                }
                addRow(lhs, rhs, row, vw[l], resU, K)
                addRow(lhs, rhs, row2, vw[l], resV, K)
            }
            if useNormals || depthHere {
                for s in 0..<S {
                    matVec(R, sp + 3 * s, pc + 3 * s)
                    pc[3 * s] += vs.t[0]; pc[3 * s + 1] += vs.t[1]; pc[3 * s + 2] += vs.t[2]
                    matVec(R, nModel + 3 * s, nc + 3 * s)
                }
            }
            if useNormals, let normals = v.normals {
                for s in 0..<S {
                    let p = pc + 3 * s, n = nc + 3 * s
                    let len = (p[0] * p[0] + p[1] * p[1] + p[2] * p[2]).squareRoot()
                    let look = -(n[0] * p[0] + n[1] * p[1] + n[2] * p[2]) / len
                    let u = (p[0] / p[2] * f + v.cx - v.nOriginX) * v.nScale
                    let w_ = (p[1] / p[2] * f + v.cy - v.nOriginY) * v.nScale
                    let inside = u > 1 && u < Double(v.nw - 2) && w_ > 1 && w_ < Double(v.nh - 2)
                    if !inside || look <= 0.35 { continue }
                    var trust = 1.0
                    bilinear(normals, v.nw, v.nh, 3, u, w_, obs)
                    let on = stdMax((obs[0] * obs[0] + obs[1] * obs[1] + obs[2] * obs[2]).squareRoot(), 1e-9)
                    if let mask = v.normalMask { bilinear(mask, v.nw, v.nh, 1, u, w_, &trust) }
                    res[0] = obs[0] / on - n[0]; res[1] = obs[1] / on - n[1]; res[2] = obs[2] / on - n[2]
                    let err = (res[0] * res[0] + res[1] * res[1] + res[2] * res[2]).squareRoot()
                    let wn = stdMin(stdMax(look, 0.0), 1.0) * trust / (1.0 + (err / 0.5) * (err / 0.5))
                    if wn <= 0 { continue }
                    let D0 = UnsafePointer(dn) + (s * 3) * K, D1 = D0 + K, D2 = D1 + K
                    for k in 0..<3 {
                        for m in 0..<K { row[m] = R[3 * k] * D0[m] + R[3 * k + 1] * D1[m] + R[3 * k + 2] * D2[m] }
                        addRow(lhs, rhs, row, perSample * wn, res[k], K)
                    }
                }
            }
            if depthHere {
                depthResiduals(v, pc, nc, S, false, rVec, wdVec)
                let r = rVec.p, wd = wdVec.p
                for s in 0..<S {
                    if wd[s] == 0 { continue }
                    // How the point-to-plane distance changes with each identity coefficient.
                    g[0] = nc[3 * s] * R[0] + nc[3 * s + 1] * R[3] + nc[3 * s + 2] * R[6]
                    g[1] = nc[3 * s] * R[1] + nc[3 * s + 1] * R[4] + nc[3 * s + 2] * R[7]
                    g[2] = nc[3 * s] * R[2] + nc[3 * s + 1] * R[5] + nc[3 * s + 2] * R[8]
                    let B0 = tpl.Bs + (s * 3) * K, B1 = B0 + K, B2 = B1 + K
                    for m in 0..<K { row[m] = (g[0] * B0[m] + g[1] * B1[m] + g[2] * B2[m]) * 1000.0 }
                    addRow(lhs, rhs, row, perDepth * wd[s], r[s], K)
                }
            }
        }
        for m in 0..<K {
            for k in 0..<m { lhs[m * K + k] = lhs[k * K + m] }
        }
        if !choleskySolve(lhs, rhs, K) { break }
        for m in 0..<K { a[m] += rhs[m] }
    }
    addBasis(tpl, a, points)
}

// Re-estimates every camera from the landmarks against the fitted mesh (as the reference does
// after each stage; these are the cameras the texture is later projected with).
fileprivate func finalCameras(_ tpl: TemplatePointers, _ views: [ViewState], _ points: Vec) {
    let LM = landmarkCount
    let X = Vec(capacity: LM * 3), selX = Vec(capacity: LM * 3), selUV = Vec(capacity: LM * 2)
    tpl.landmarkPositions(points.p, X)
    for vs in views {
        selX.clear()
        selUV.clear()
        for l in 0..<LM {
            if vs.w.p[l] <= 0.25 { continue }
            selX.append(X.p[3 * l], X.p[3 * l + 1], X.p[3 * l + 2])
            selUV.append(Double(vs.v.landmarks[2 * l]), Double(vs.v.landmarks[2 * l + 1]))
        }
        solvePose(selX, selUV, vs)
    }
}

// Takes the sideways turn out of each fitted eyeball (fit.straighten_eyes): the identity basis turns the
// eyeballs along with the face, mostly each towards the nose, and the head looks cross-eyed. Each eyeball's
// change from the template is split into a turn and a stretch; the stretch and the place are kept, and of
// the turn only the part that looks up or down. The template looks along -y, with +z up.
// The 3 x 3 matrices are row-major arrays of 9.
fileprivate func straightenEyes(_ tpl: TemplatePointers, _ points: UnsafeMutablePointer<Double>) {
    for verts in tpl.eyeVertices {
        if verts.count < 4 { continue }
        var rc = [0.0, 0.0, 0.0], fc = [0.0, 0.0, 0.0]
        for v in verts {
            for d in 0..<3 {
                rc[d] += tpl.P[3 * v + d] / Double(verts.count)
                fc[d] += points[3 * v + d] / Double(verts.count)
            }
        }
        // change = (sum b a^T) (sum a a^T)^-1, with a the template's and b the fitted offsets from the centres.
        var aa = [Double](repeating: 0, count: 9), ba = [Double](repeating: 0, count: 9)
        var a = [0.0, 0.0, 0.0], b = [0.0, 0.0, 0.0]
        for v in verts {
            for d in 0..<3 {
                a[d] = tpl.P[3 * v + d] - rc[d]
                b[d] = points[3 * v + d] - fc[d]
            }
            for i in 0..<3 {
                for j in 0..<3 {
                    aa[i * 3 + j] += a[i] * a[j]
                    ba[i * 3 + j] += b[i] * a[j]
                }
            }
        }
        let det = aa[0] * (aa[4] * aa[8] - aa[5] * aa[7]) - aa[1] * (aa[3] * aa[8] - aa[5] * aa[6])
            + aa[2] * (aa[3] * aa[7] - aa[4] * aa[6])
        if abs(det) < 1e-30 { continue }
        var inv = [Double](repeating: 0, count: 9)
        for i in 0..<3 {
            for j in 0..<3 {
                let i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3
                inv[j * 3 + i] = (aa[i1 * 3 + j1] * aa[i2 * 3 + j2] - aa[i1 * 3 + j2] * aa[i2 * 3 + j1]) / det
            }
        }
        var change = [Double](repeating: 0, count: 9)
        for i in 0..<3 {
            for j in 0..<3 {
                for k in 0..<3 { change[i * 3 + j] += ba[i * 3 + k] * inv[k * 3 + j] }
            }
        }
        // stretch = sqrt(change^T change), from the eigenvectors of that symmetric matrix (Jacobi rotations).
        var m = [Double](repeating: 0, count: 9), e: [Double] = [1, 0, 0, 0, 1, 0, 0, 0, 1]
        for i in 0..<3 {
            for j in 0..<3 {
                for k in 0..<3 { m[i * 3 + j] += change[k * 3 + i] * change[k * 3 + j] }
            }
        }
        for _ in 0..<30 {
            for p in 0..<2 {
                for q in (p + 1)..<3 {
                    if abs(m[p * 3 + q]) < 1e-300 { continue }
                    let theta = 0.5 * atan2(2 * m[p * 3 + q], m[q * 3 + q] - m[p * 3 + p]), c = cos(theta), s = sin(theta)
                    for k in 0..<3 {       // columns p and q of m and of e
                        let mp = m[k * 3 + p], mq = m[k * 3 + q], ep = e[k * 3 + p], eq = e[k * 3 + q]
                        m[k * 3 + p] = c * mp - s * mq; m[k * 3 + q] = s * mp + c * mq
                        e[k * 3 + p] = c * ep - s * eq; e[k * 3 + q] = s * ep + c * eq
                    }
                    for k in 0..<3 {       // rows p and q of m
                        let mp = m[p * 3 + k], mq = m[q * 3 + k]
                        m[p * 3 + k] = c * mp - s * mq; m[q * 3 + k] = s * mp + c * mq
                    }
                }
            }
        }
        var stretch = [Double](repeating: 0, count: 9), unstretch = [Double](repeating: 0, count: 9)
        for i in 0..<3 {
            for j in 0..<3 {
                for k in 0..<3 {
                    let root = stdMax(m[k * 3 + k], 1e-30).squareRoot()
                    stretch[i * 3 + j] += e[i * 3 + k] * root * e[j * 3 + k]
                    unstretch[i * 3 + j] += e[i * 3 + k] / root * e[j * 3 + k]
                }
            }
        }
        // turn = change stretch^-1; where it sends "straight ahead" says how far the eye looks up or down.
        var gaze = [0.0, 0.0, 0.0]
        for i in 0..<3 {
            for k in 0..<3 { gaze[i] += change[i * 3 + k] * -unstretch[k * 3 + 1] }
        }
        let pitch = atan2(gaze[2], hypot(gaze[0], gaze[1])), c = cos(pitch), s = sin(pitch)
        let kept: [Double] = [1, 0, 0, 0, c, s, 0, -s, c]      // about x: -y towards +z
        var place = [Double](repeating: 0, count: 9)
        for i in 0..<3 {
            for j in 0..<3 {
                for k in 0..<3 { place[i * 3 + j] += kept[i * 3 + k] * stretch[k * 3 + j] }
            }
        }
        for v in verts {
            for d in 0..<3 { a[d] = tpl.P[3 * v + d] - rc[d] }
            for d in 0..<3 { points[3 * v + d] = fc[d] + place[d * 3] * a[0] + place[d * 3 + 1] * a[1] + place[d * 3 + 2] * a[2] }
        }
    }
}

// ---------------------------------------------------------------- free surface step

// Moves the fitted skin along its normals towards the measured depth, smoothly.
fileprivate func refineSurface(_ tpl: TemplatePointers, _ views: [ViewState], _ smoothness: Double, _ points: Vec) {
    let LM = landmarkCount
    let radius = 0.03, maxShiftMM = 6.0
    let rounds = 2
    let lmVec = Vec(capacity: LM * 3)
    tpl.landmarkPositions(points.p, lmVec)
    let lm = lmVec.p, pp = points.p
    var region: [Int] = []
    for v in tpl.skin {
        var best = Double.greatestFiniteMagnitude
        for l in 0..<LM {
            if !tpl.valid[l] { continue }
            let dx = pp[3 * v] - lm[3 * l], dy = pp[3 * v + 1] - lm[3 * l + 1], dz = pp[3 * v + 2] - lm[3 * l + 2]
            best = stdMin(best, dx * dx + dy * dy + dz * dz)
        }
        if best < radius * radius { region.append(v) }
    }
    let n = region.count
    if n == 0 { return }
    var slot = [Int](repeating: -1, count: tpl.N)
    for i in 0..<n { slot[region[i]] = i }
    // Mesh edges inside the region and to its border (the border is held at zero shift). An edge is its two
    // vertices, the smaller first, in one number, so that sorting the numbers sorts the pairs as the C++ does.
    var edges: [UInt64] = []
    var t = 0
    while t < tpl.tris.count {
        let v = (tpl.tris[t], tpl.tris[t + 1], tpl.tris[t + 2])
        if !(slot[v.0] < 0 && slot[v.1] < 0 && slot[v.2] < 0) {
            edges.append(UInt64(min(v.0, v.1)) << 32 | UInt64(max(v.0, v.1)))
            edges.append(UInt64(min(v.1, v.2)) << 32 | UInt64(max(v.1, v.2)))
            edges.append(UInt64(min(v.2, v.0)) << 32 | UInt64(max(v.2, v.0)))
        }
        t += 3
    }
    edges.sort()
    var unique = 0
    for i in 0..<edges.count where i == 0 || edges[i] != edges[i - 1] {
        edges[unique] = edges[i]
        unique += 1
    }
    edges.removeSubrange(unique...)
    var rows = [[(Int, Double)]](repeating: [], count: n)
    var degree = [Double](repeating: 0.0, count: n)
    for e in edges {
        let a = slot[Int(e >> 32)], b = slot[Int(e & 0xffff_ffff)]
        if a >= 0 { degree[a] += 1 }
        if b >= 0 { degree[b] += 1 }
        if a >= 0 && b >= 0 {
            rows[a].append((b, -1.0))
            rows[b].append((a, -1.0))
        }
    }
    func build(_ scale: Double, _ keep: [Bool]?) -> Sparse {
        // scale * laplacian, optionally restricted to the vertices with keep true.
        var m = Sparse()
        var index = [Int](repeating: -1, count: n)
        var count = 0
        for i in 0..<n where keep == nil || keep![i] {
            index[i] = count
            count += 1
        }
        m.n = count
        m.start.append(0)
        for i in 0..<n {
            if index[i] < 0 { continue }
            m.col.append(index[i])
            m.val.append(scale * degree[i])
            for (j, value) in rows[i] where index[j] >= 0 {
                m.col.append(index[j])
                m.val.append(scale * value)
            }
            m.start.append(m.col.count)
        }
        return m
    }
    let smooth = build(smoothness, nil)

    var local = LocalNormals()
    local.build(allTris: tpl.allTris, verts: region, pointCount: tpl.N)
    var can = [Bool](repeating: false, count: n), hidden = [Bool](repeating: false, count: n)
    var trust = [Double](repeating: 0.0, count: n)
    var hiddenCount = 0
    for i in 0..<n {
        can[i] = tpl.measurable[region[i]]
        hidden[i] = !can[i]
        hiddenCount += hidden[i] ? 1 : 0
        trust[i] = Double(tpl.trust[region[i]])
    }
    let inner = build(1.0, hidden)

    let normalsVec = Vec(capacity: n * 3), X = Vec(capacity: LM * 3), ptsVec = Vec(n * 3)
    let mp = Vec(capacity: n * 3), mn = Vec(capacity: n * 3), pcVec = Vec(n * 3), ncVec = Vec(n * 3)
    let rVec = Vec(capacity: n), wVec = Vec(capacity: n)
    let numVec = Vec(n), denVec = Vec(n), extraVec = Vec(n), rhsVec = Vec(n), shiftVec = Vec(capacity: n), moveVec = Vec(n * 3)
    let pts = ptsVec.p, pc = pcVec.p, nc = ncVec.p, num = numVec.p, den = denVec.p, extra = extraVec.p, rhs = rhsVec.p, move = moveVec.p
    withBuffers([local.tris, local.slot]) { buffers in
        let localNormals = NormalsPointers(tris: buffers[0], slot: buffers[1], count: local.count)
        for _ in 0..<rounds {
            localNormals.compute(pp, normalsVec)
            let normals = normalsVec.p
            numVec.assign(n, 0.0)
            denVec.assign(n, 0.0)
            for vs in views {
                if vs.v.depth == nil { continue }
                tpl.landmarkPositions(pp, X)
                mp.clear()
                mn.clear()
                for i in 0..<n {
                    for d in 0..<3 { pts[3 * i + d] = pp[3 * region[i] + d] }
                    if !can[i] { continue }
                    mp.append(pts[3 * i], pts[3 * i + 1], pts[3 * i + 2])
                    mn.append(normals[3 * i], normals[3 * i + 1], normals[3 * i + 2])
                }
                refinePose(vs, X.p, mp.p, mn.p, mp.count / 3, false, 0.5, 3)
                for i in 0..<n {
                    matVec(vs.R, pts + 3 * i, pc + 3 * i)
                    pc[3 * i] += vs.t[0]; pc[3 * i + 1] += vs.t[1]; pc[3 * i + 2] += vs.t[2]
                    matVec(vs.R, normals + 3 * i, nc + 3 * i)
                }
                depthResiduals(vs.v, pc, nc, n, false, rVec, wVec)
                let r = rVec.p, w = wVec.p
                for i in 0..<n {
                    let wi = w[i] * trust[i]
                    num[i] += wi * r[i]
                    den[i] += wi
                }
            }
            for i in 0..<n {
                let target = den[i] > 0.05 ? num[i] / stdMax(den[i], 1e-9) : 0.0
                extra[i] = den[i] + 1e-3
                rhs[i] = den[i] * target
            }
            smooth.solve(extra, rhs, shiftVec)
            let shift = shiftVec.p
            for i in 0..<n {
                let s = stdMin(stdMax(shift[i], -maxShiftMM), maxShiftMM) / 1000.0
                for d in 0..<3 { move[3 * i + d] = normals[3 * i + d] * s }
            }
            if hiddenCount > 0 {
                // Hidden skin (inside the nostrils, behind the lips) follows its surroundings as a
                // whole instead of sliding along its own normal.
                var index = [Int](repeating: -1, count: n)
                var count = 0
                for i in 0..<n where hidden[i] {
                    index[i] = count
                    count += 1
                }
                let eps = Vec(count), b = Vec(count), x = Vec(capacity: count)
                eps.assign(count, 1e-6)
                for d in 0..<3 {
                    for i in 0..<n {
                        if !hidden[i] { continue }
                        var s = 0.0
                        for (j, value) in rows[i] where !hidden[j] { s += value * move[3 * j + d] }
                        b.p[index[i]] = -s
                    }
                    inner.solve(eps.p, b.p, x)
                    for i in 0..<n where hidden[i] { move[3 * i + d] = x.p[index[i]] }
                }
            }
            for i in 0..<n {
                for d in 0..<3 { pp[3 * region[i] + d] += move[3 * i + d] }
            }
        }
    }
}

fileprivate func secondsSince(_ start: DispatchTime) -> Double {
    Double(DispatchTime.now().uptimeNanoseconds - start.uptimeNanoseconds) / 1e9
}

// ---------------------------------------------------------------- the interface

/// Fits the head template to a person's photos (and depth maps, when the views carry them). Twin of avc_fit.
public func fitHead(template: HeadTemplate, views: [FitView], options: FitOptions) throws -> FitResult {
    let LM = landmarkCount
    if views.count < 2 { throw CoreError("at least two photos from different angles are needed") }
    for view in views {
        if view.landmarks.count < LM * 2 { throw CoreError("a photo has no landmarks") }
        // The C++ is handed bare pointers and trusts the sizes that come with them; an array can be asked.
        if let normals = view.normals, !normals.isEmpty, normals.count < view.nw * view.nh * 3 {
            throw CoreError("a photo's normal map is smaller than its stated size")
        }
        if let normals = view.normals, !normals.isEmpty, let mask = view.normalMask, !mask.isEmpty, mask.count < view.nw * view.nh {
            throw CoreError("a photo's normal mask is smaller than its stated size")
        }
        if let depth = view.depth, !depth.isEmpty, depth.count < view.dw * view.dh {
            throw CoreError("a photo's depth map is smaller than its stated size")
        }
    }
    let opt = options
    return try withTemplatePointers(template) { tpl in
        withBuffers(views.flatMap { [$0.landmarks, $0.normals ?? [], $0.normalMask ?? [], $0.depth ?? []] }) { arrays in
            var states: [ViewState] = []
            var anyDepth = false
            for (i, view) in views.enumerated() {
                func pointer(_ buffer: UnsafeBufferPointer<Float>) -> UnsafePointer<Float>? { buffer.count == 0 ? nil : buffer.baseAddress }
                let v = ViewPointers(
                    fx: view.fx, fy: view.fy, cx: view.cx, cy: view.cy, landmarks: base(arrays[4 * i]),
                    normals: pointer(arrays[4 * i + 1]), normalMask: pointer(arrays[4 * i + 2]), nw: view.nw, nh: view.nh,
                    nOriginX: view.normalOriginX, nOriginY: view.normalOriginY, nScale: view.normalScale,
                    depth: pointer(arrays[4 * i + 3]), dw: view.dw, dh: view.dh, dfx: view.dfx, dfy: view.dfy, dcx: view.dcx, dcy: view.dcy)
                states.append(ViewState(v))
                anyDepth = anyDepth || (v.depth != nil && opt.depthWeight > 0)
            }
            let a = Vec(capacity: tpl.K), points = Vec(capacity: tpl.N * 3)
            let t0 = DispatchTime.now()
            fitIdentity(tpl, states, opt, a, points)
            straightenEyes(tpl, points.p)
            finalCameras(tpl, states, points)
            let fitSeconds = secondsSince(t0)
            let basisPoints = points.array
            let t1 = DispatchTime.now()
            if anyDepth && opt.refineSurface {
                refineSurface(tpl, states, opt.smoothness, points)
                finalCameras(tpl, states, points)
            }
            let refineSeconds = secondsSince(t1)

            var out = FitResult()
            out.vertexCount = tpl.N
            out.points = [Float](unsafeUninitializedCapacity: points.count) { buffer, initialized in
                for i in 0..<points.count { buffer[i] = Float(points.p[i]) }
                initialized = points.count
            }
            out.pointsBasis = basisPoints.map { Float($0) }
            out.coefficients = a.array
            out.rotations.reserveCapacity(9 * states.count)
            out.translations.reserveCapacity(3 * states.count)
            for vs in states {
                out.rotations.append(contentsOf: UnsafeBufferPointer(start: vs.R, count: 9))
                out.translations.append(contentsOf: UnsafeBufferPointer(start: vs.t, count: 3))
            }
            out.secondsFit = fitSeconds
            out.secondsRefine = refineSeconds
            return out
        }
    }
}
