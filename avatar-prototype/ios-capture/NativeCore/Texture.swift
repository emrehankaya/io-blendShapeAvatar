// Bakes the photos into the template's skin texture.
// Swift twin of core/src/texture.cpp (itself a port of avatarproto/texture.py: bake_texture, remove_shading,
// without_eyeballs); core/include/avatar_core_texture.h describes every field and option.
//
// For every texel of the skin's UV map the 3D point on the fitted head is known. That point is
// projected into each photo; a photo contributes where the point is visible, faces the camera
// and shows facial skin. The photos' smooth lighting is divided out, their exposures are
// matched, and texels no photo sees well fall back to the person's average skin tone.
//
// The working arrays are plain memory, allocated where the C++ declares its vectors and freed where those go out of
// scope: the loops over texels and pixels then run without bounds checks, as they do there.
import Dispatch
import Foundation

/// One photo to take the skin from (avc_texture_view).
public struct TextureView {
    public var width = 0, height = 0                     // photo size, pixels
    public var fx = 0.0, fy = 0.0, cx = 0.0, cy = 0.0    // photo intrinsics
    public var R: [Double] = []                          // 9, row-major: x_camera = R * X + t (FitResult.rotations)
    public var t: [Double] = []                          // 3
    public var pixels: [UInt8] = []                      // height x width x channels, red green blue first
    public var channels = 3                              // 3 or 4
    public var landmarks: [Float] = []                   // landmarkCount x 2, photo pixels (used to paint over the eye openings); may be empty
    public var skinMask: [Float]? = nil                  // mh x mw, 0..1: how surely a pixel is facial skin
    public var mw = 0, mh = 0                            // the mask may be smaller than the photo; it is stretched over it
    public var hairMask: [Float]? = nil                  // hh x hw, 0..1: how surely a pixel is hair of the head (not a beard, not brows)
    public var hw = 0, hh = 0                            // Nothing is taken from a photo on that hair or close beside it.

    public init() {}
}

/// avc_texture_options; init() gives avc_default_texture_options.
public struct TextureOptions {
    public var size = 2048        // texture is size x size
    public var delight = true     // divide out the photos' smooth lighting
    public var reach = 0.024      // how far from a face landmark, in metres, a texel may still be taken from the photos
    public var belowChin = -1.0   // with a larger reach: how far under the chin the photos are still used; negative: no limit
    public var detailSigma = 0.0  // above 0: blend the photos in two bands, split by a blur of this many texels
    public var detailPower = 8.0  // the fine detail's weights are the blend weights to this power

    public init() {}
}

/// avc_texture.
public struct BakedTexture {
    public var size = 0
    public var rgb: [UInt8] = []                    // size x size x 3, row 0 = top of the texture image (v = 1)
    public var coverage: Float = 0                  // share of the skin's texels taken from the photos
    public var seconds = 0.0
    public var skinTone: [Float] = [0, 0, 0]        // the person's median skin colour, 0..255

    public init() {}
}

/// `points`: vertexCount x 3, the fitted head (FitResult.points). Twin of avc_bake_texture.
public func bakeTexture(template: HeadTemplate, points: [Float], views: [TextureView], options: TextureOptions = TextureOptions()) throws -> BakedTexture {
    try TextureBaker.bake(template, points, views, options)
}

private enum TextureBaker {
    // How far from the hair of the head nothing is taken from a photo, as a share of the face's height in the photo
    // (about 9 mm). With 0.07 and 0.09 the last thin strand on one forehead faded further, and the outer half of a
    // brow that lay under a fringe went with it.
    static let hairReach = 0.05

    static let LM = landmarkCount

    // std::min and std::max, which keep their first argument when the two do not compare.
    @inline(__always) static func cmin<T: Comparable>(_ a: T, _ b: T) -> T { b < a ? b : a }
    @inline(__always) static func cmax<T: Comparable>(_ a: T, _ b: T) -> T { a < b ? b : a }
    @inline(__always) static func clamp<T: Comparable>(_ x: T, _ lo: T, _ hi: T) -> T { cmin(cmax(x, lo), hi) }

    /// int(x) as the C++ gives it on arm64: towards zero, 0 for NaN, the ends of the range beyond it
    /// (Swift's own conversion stops the program there).
    @inline(__always) static func toInt(_ x: Double) -> Int {
        if x > -9.0e18 && x < 9.0e18 { return Int(x) }
        return x.isNaN ? 0 : (x < 0 ? Int.min : Int.max)
    }

    static func now() -> Double { Double(DispatchTime.now().uptimeNanoseconds) * 1e-9 }

    /// A std::vector of `count` values, all `value`. The caller frees it.
    @inline(__always) static func make<T>(_ count: Int, _ value: T) -> UnsafeMutablePointer<T> {
        let p = UnsafeMutablePointer<T>.allocate(capacity: max(count, 1))
        p.initialize(repeating: value, count: count)
        return p
    }

    /// A std::vector of plain values that grows by push_back.
    struct Grow<T> {
        var p: UnsafeMutablePointer<T>
        var count = 0, capacity = 16

        init() { p = UnsafeMutablePointer<T>.allocate(capacity: 16) }

        @inline(__always) mutating func append(_ value: T) {
            if count == capacity { grow() }
            (p + count).initialize(to: value)
            count += 1
        }

        @inline(never) mutating func grow() {
            let bigger = UnsafeMutablePointer<T>.allocate(capacity: 2 * capacity)
            bigger.moveInitialize(from: p, count: count)
            p.deallocate()
            p = bigger
            capacity *= 2
        }

        func free() { p.deallocate() }
    }

    /// One piece of a parallel loop, handed to its thread.
    final class Piece {
        let run: () -> Void
        init(_ run: @escaping () -> Void) { self.run = run }
    }

    /// Runs fn(begin, end) over [0, n) on all cores: one thread per piece, started and waited for here, as the
    /// C++ does with std::thread.
    static func parallelFor(_ n: Int, _ fn: (Int, Int) -> Void) {
        let workers = max(1, min(ProcessInfo.processInfo.activeProcessorCount, 8))
        if n < 64 || workers == 1 {
            fn(0, n)
            return
        }
        let chunk = (n + workers - 1) / workers
        withoutActuallyEscaping(fn) { fn in
            var pool: [pthread_t] = []
            var b = 0
            while b < n {
                let begin = b, end = min(n, b + chunk)
                let piece = Unmanaged.passRetained(Piece { fn(begin, end) })
                var thread: pthread_t? = nil
                let failed = pthread_create(&thread, nil, { raw in
                    Unmanaged<Piece>.fromOpaque(raw).takeRetainedValue().run()
                    return nil
                }, piece.toOpaque())
                if failed == 0, let thread = thread {
                    pool.append(thread)
                } else {
                    piece.takeRetainedValue().run()        // no thread to be had: this piece is done here
                }
                b += chunk
            }
            for thread in pool { pthread_join(thread, nil) }
        }
    }

    @inline(__always) static func mirror(_ at: Int, _ size: Int) -> Int {            // BORDER_REFLECT_101
        var i = at
        while i < 0 || i >= size { i = i < 0 ? -i : 2 * (size - 1) - i }
        return i
    }

    /// cv2.GaussianBlur(img, (0, 0), sigma) for float images: kernel of 8 sigma + 1 taps, mirrored borders.
    static func gaussianBlur(_ img: UnsafeMutablePointer<Float>, _ w: Int, _ h: Int, _ channels: Int, _ sigma: Double) {
        let n = Int((sigma * 8 + 1).rounded(.toNearestOrAwayFromZero)) | 1, r = n / 2
        let k = make(n, Float(0))
        defer { k.deallocate() }
        var sum = 0.0
        for i in 0..<n {
            k[i] = Float(exp(-Double((i - r) * (i - r)) / (2 * sigma * sigma)))
            sum += Double(k[i])
        }
        for i in 0..<n { k[i] = Float(Double(k[i]) / sum) }
        let kernel = UnsafePointer(k)
        let tmp = make(w * h * channels, Float(0))
        defer { tmp.deallocate() }
        parallelFor(h) { y0, y1 in
            let idx = make(w + 2 * r, Int32(0))
            defer { idx.deallocate() }
            for x in -r..<(w + r) { idx[x + r] = Int32(mirror(x, w) * channels) }
            for y in y0..<y1 {
                let row = UnsafePointer(img + y * w * channels)
                let out = tmp + y * w * channels
                for x in 0..<w {
                    for c in 0..<channels {
                        var s: Float = 0
                        for i in 0..<n { s += kernel[i] * row[Int(idx[x + i]) + c] }
                        out[x * channels + c] = s
                    }
                }
            }
        }
        parallelFor(h) { y0, y1 in
            let width = w * channels
            let acc = make(width, Float(0))
            defer { acc.deallocate() }
            for y in y0..<y1 {
                acc.update(repeating: 0, count: width)
                for i in 0..<n {
                    let row = UnsafePointer(tmp + mirror(y + i - r, h) * width)
                    let ki = kernel[i]
                    for j in 0..<width { acc[j] += ki * row[j] }
                }
                (img + y * width).update(from: acc, count: width)
            }
        }
    }

    /// Spreads valid pixels into invalid ones (normalised blur); valid pixels keep their value.
    static func fillInvalid(_ img: UnsafeMutablePointer<Float>, _ valid: UnsafePointer<UInt8>, _ size: Int, _ sigma: Double) {
        let px = size * size
        let num = make(px * 3, Float(0)), den = make(px, Float(0))
        defer { num.deallocate(); den.deallocate() }
        for i in 0..<px {
            let ok = valid[i] != 0
            den[i] = ok ? 1 : 0
            for c in 0..<3 { num[3 * i + c] = ok ? img[3 * i + c] : 0 }
        }
        gaussianBlur(num, size, size, 3, sigma)
        gaussianBlur(den, size, size, 1, sigma)
        for i in 0..<px where valid[i] == 0 {
            for c in 0..<3 { img[3 * i + c] = num[3 * i + c] / cmax(den[i], 1e-6) }
        }
    }

    /// std::nth_element: afterwards v[m] is what a sort would put there, nothing before it is larger and nothing
    /// after it smaller.
    static func nthElement(_ v: UnsafeMutablePointer<Double>, _ count: Int, _ m: Int) {
        var lo = 0, hi = count - 1
        while lo < hi {
            let mid = lo + (hi - lo) / 2
            if v[mid] < v[lo] { swap(&v[mid], &v[lo]) }
            if v[hi] < v[lo] { swap(&v[hi], &v[lo]) }
            if v[hi] < v[mid] { swap(&v[hi], &v[mid]) }
            let pivot = v[mid]
            var i = lo, j = hi
            while i <= j {
                while v[i] < pivot { i += 1 }
                while pivot < v[j] { j -= 1 }
                if i <= j {
                    let held = v[i]
                    v[i] = v[j]
                    v[j] = held
                    i += 1
                    j -= 1
                }
            }
            if m <= j { hi = j } else if m >= i { lo = i } else { return }
        }
    }

    /// The median; leaves the values in another order.
    static func medianOf(_ v: UnsafeMutablePointer<Double>, _ count: Int) -> Double {
        if count == 0 { return 0 }
        let m = count / 2
        nthElement(v, count, m)
        let hi = v[m]
        if count % 2 != 0 { return hi }
        var below = v[0]
        for i in 1..<m { below = cmax(below, v[i]) }
        return 0.5 * (hi + below)
    }

    /// Same sampling as texture._sample: pixel centres at +0.5, coordinates clamped to the image.
    @inline(__always) static func sampleRGB(_ img: UnsafePointer<UInt8>, _ w: Int, _ h: Int, _ u: Double, _ v: Double, _ out: UnsafeMutablePointer<Float>) {
        let x = cmin(cmax(u - 0.5, 0.0), Double(w) - 1.001), y = cmin(cmax(v - 0.5, 0.0), Double(h) - 1.001)
        let x0 = toInt(x), y0 = toInt(y)
        let fx = Float(x - Double(x0)), fy = Float(y - Double(y0))
        let p00 = img + (y0 * w + x0) * 3, p10 = p00 + w * 3
        for c in 0..<3 {
            let top = Float(p00[c]) * (1 - fx) + Float(p00[3 + c]) * fx, bottom = Float(p10[c]) * (1 - fx) + Float(p10[3 + c]) * fx
            out[c] = top * (1 - fy) + bottom * fy
        }
    }

    @inline(__always) static func sampleMask(_ img: UnsafePointer<Float>, _ w: Int, _ h: Int, _ u: Double, _ v: Double) -> Float {
        let x = cmin(cmax(u - 0.5, 0.0), Double(w) - 1.001), y = cmin(cmax(v - 0.5, 0.0), Double(h) - 1.001)
        let x0 = toInt(x), y0 = toInt(y)
        let fx = Float(x - Double(x0)), fy = Float(y - Double(y0))
        let p0 = img + y0 * w + x0, p1 = p0 + w
        return (p0[0] * (1 - fx) + p0[1] * fx) * (1 - fy) + (p1[0] * (1 - fx) + p1[1] * fx) * fy
    }

    /// How far a photo can be trusted beside the hair of the head: 0 on the hair and within rx, ry mask pixels of it,
    /// 1 away from it. `hair` is the segmentation model's hair class, which marks the hair of the head and neither a
    /// beard nor the brows. The facial-skin mask alone let hair into the skin: it is soft and a little wide where hair
    /// lies over the face, and a strand's small weight still wins where no photo has a larger one. (Drawing the skin
    /// mask itself in removed the hair, and the edge of every beard with it.) The greatest value in that box, then 1
    /// where that is at most 0.1 and 0 from 0.5. Same as texture.clear_of_hair. The caller frees the result.
    static func clearOfHair(_ hair: UnsafePointer<Float>, _ w: Int, _ h: Int, _ rx: Int, _ ry: Int) -> UnsafeMutablePointer<Float> {
        let rows = make(w * h, Float(0)), out = make(w * h, Float(0))
        defer { rows.deallocate() }
        parallelFor(h) { r0, r1 in
            for r in r0..<r1 {
                let line = hair + r * w
                for c in 0..<w {
                    var most = line[c]
                    var k = max(c - rx, 0)
                    let last = min(c + rx, w - 1)
                    while k <= last {
                        most = cmax(most, line[k])
                        k += 1
                    }
                    rows[r * w + c] = most
                }
            }
        }
        parallelFor(h) { r0, r1 in
            for r in r0..<r1 {
                for c in 0..<w {
                    var most = rows[r * w + c]
                    var k = max(r - ry, 0)
                    let last = min(r + ry, h - 1)
                    var above = rows + (k * w + c)
                    while k <= last {
                        most = cmax(most, above.pointee)
                        above += w
                        k += 1
                    }
                    let t = cmin(cmax((most - 0.1) / 0.4, 0.0), 1.0)
                    out[r * w + c] = 1 - t * t * (3 - 2 * t)
                }
            }
        }
        return out
    }

    // ---------------------------------------------------------------- eye openings

    // MediaPipe landmark rings around each eye opening.
    static let eyeRings: [[Int]] = [[263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466],
                                    [33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246]]

    /// How far a photo can be trusted next to something that hides the surface behind it (texture.occlusion_falloff):
    /// 1 where no pixel within `radius` has a surface at least `step` metres nearer, falling to 0 where half the
    /// surroundings do. zbuf: nearest surface per pixel, a very large number where there is none. The caller frees
    /// the result.
    static func occlusionFalloff(_ zbuf: UnsafePointer<Float>, _ w: Int, _ h: Int, _ radius: Int, _ step: Float = 0.008) -> UnsafeMutablePointer<Float> {
        // Nearest surface within the square around each pixel: rows, then columns.
        let rows = make(w * h, Float(0)), nearest = make(w * h, Float(0))
        defer { rows.deallocate(); nearest.deallocate() }
        parallelFor(h) { r0, r1 in
            for r in r0..<r1 {
                let line = zbuf + r * w
                for c in 0..<w {
                    var best = line[c]
                    var x = max(c - radius, 0)
                    let last = min(c + radius, w - 1)
                    while x <= last {
                        best = cmin(best, line[x])
                        x += 1
                    }
                    rows[r * w + c] = best
                }
            }
        }
        parallelFor(h) { r0, r1 in
            for r in r0..<r1 {
                for c in 0..<w {
                    var best = rows[r * w + c]
                    var y = max(r - radius, 0)
                    let last = min(r + radius, h - 1)
                    var above = rows + (y * w + c)
                    while y <= last {
                        best = cmin(best, above.pointee)
                        above += w
                        y += 1
                    }
                    nearest[r * w + c] = best
                }
            }
        }
        // Marked pixels, summed so that the count in any rectangle is four look-ups.
        let total = make((w + 1) * (h + 1), UInt32(0))
        defer { total.deallocate() }
        for r in 0..<h {
            var run: UInt32 = 0
            for c in 0..<w {
                run &+= (zbuf[r * w + c] - nearest[r * w + c]) > step ? 1 : 0
                total[(r + 1) * (w + 1) + c + 1] = total[r * (w + 1) + c + 1] &+ run
            }
        }
        let out = make(w * h, Float(0))
        for r in 0..<h {
            let y0 = max(r - radius, 0), y1 = min(r + radius + 1, h)
            for c in 0..<w {
                let x0 = max(c - radius, 0), x1 = min(c + radius + 1, w)
                let marked = Double(total[y1 * (w + 1) + x1]) - Double(total[y0 * (w + 1) + x1]) - Double(total[y1 * (w + 1) + x0]) + Double(total[y0 * (w + 1) + x0])
                let share = marked / (Double(y1 - y0) * Double(x1 - x0))
                out[r * w + c] = Float(cmin(cmax(1.0 - 2.0 * share, 0.0), 1.0))
            }
        }
        return out
    }

    /// The two eye openings, grown a little (more vertically: lids move that way). The caller frees the result.
    static func eyeOpeningMask(_ lm: [Float], _ w: Int, _ h: Int) -> UnsafeMutablePointer<UInt8> {
        let mask = make(w * h, UInt8(0))
        for ring in eyeRings {
            var cx = 0.0, cy = 0.0
            for i in ring {
                cx += Double(lm[2 * i]) / 16.0
                cy += Double(lm[2 * i + 1]) / 16.0
            }
            var pts: [(Int, Int)] = []
            for i in ring { pts.append((toInt(cx + (Double(lm[2 * i]) - cx) * 1.15), toInt(cy + (Double(lm[2 * i + 1]) - cy) * 1.6))) }
            pts.sort { $0 < $1 }
            var seen = 0                                        // std::unique
            for i in 0..<pts.count where i == 0 || pts[i] != pts[seen - 1] {
                pts[seen] = pts[i]
                seen += 1
            }
            pts.removeLast(pts.count - seen)
            if pts.count < 3 { continue }
            func cross(_ o: (Int, Int), _ a: (Int, Int), _ b: (Int, Int)) -> Int {
                (a.0 &- o.0) &* (b.1 &- o.1) &- (a.1 &- o.1) &* (b.0 &- o.0)
            }
            var hull = [(Int, Int)](repeating: (0, 0), count: 2 * pts.count)       // Andrew's monotone chain
            var k = 0
            for i in 0..<pts.count {
                while k >= 2 && cross(hull[k - 2], hull[k - 1], pts[i]) <= 0 { k -= 1 }
                hull[k] = pts[i]
                k += 1
            }
            let t = k + 1
            var i = pts.count - 1
            while i > 0 {
                while k >= t && cross(hull[k - 2], hull[k - 1], pts[i - 1]) <= 0 { k -= 1 }
                hull[k] = pts[i - 1]
                k += 1
                i -= 1
            }
            hull.removeLast(hull.count - (k - 1))
            var x0 = hull[0].0, x1 = x0, y0 = hull[0].1, y1 = y0
            for p in hull {
                x0 = min(x0, p.0); x1 = max(x1, p.0)
                y0 = min(y0, p.1); y1 = max(y1, p.1)
            }
            x0 = max(x0, 0); y0 = max(y0, 0)
            x1 = min(x1, w - 1); y1 = min(y1, h - 1)
            var y = y0
            while y <= y1 {
                var x = x0
                while x <= x1 {
                    var pos = true, neg = true               // inside = on the same side of every edge
                    for e in 0..<hull.count {
                        let a = hull[e], b = hull[(e + 1) % hull.count]
                        let c = (b.0 &- a.0) &* (y &- a.1) &- (b.1 &- a.1) &* (x &- a.0)
                        pos = pos && c >= 0
                        neg = neg && c <= 0
                    }
                    if pos || neg { mask[y * w + x] = 1 }
                    x += 1
                }
                y += 1
            }
        }
        return mask
    }

    /// Paints the hole pixels of an RGB image from the pixels around it: grows inward one ring at a
    /// time, then smooths the filled area (texture.fill_from_surroundings).
    static func fillFromSurroundings(_ image: UnsafeMutablePointer<UInt8>, _ w: Int, _ h: Int, _ hole: UnsafePointer<UInt8>, _ smoothPasses: Int = 12) {
        var ymin = h, ymax = -1, xmin = w, xmax = -1
        for y in 0..<h {
            let line = hole + y * w
            for x in 0..<w where line[x] != 0 {
                ymin = min(ymin, y); ymax = max(ymax, y)
                xmin = min(xmin, x); xmax = max(xmax, x)
            }
        }
        if ymax < 0 { return }
        let y0 = max(ymin - 2, 0), y1 = min(ymax + 3, h), x0 = max(xmin - 2, 0), x1 = min(xmax + 3, w)
        let cw = x1 - x0, ch = y1 - y0, cells = cw * ch
        var img = make(cells * 3, Float(0)), next = make(cells * 3, Float(0))
        let todo = make(cells, UInt8(0)), known = make(cells, UInt8(0)), ring = make(cells, UInt8(0))
        defer { img.deallocate(); next.deallocate(); todo.deallocate(); known.deallocate(); ring.deallocate() }
        for y in 0..<ch {
            for x in 0..<cw {
                let i = y * cw + x, src = (y + y0) * w + (x + x0)
                for c in 0..<3 { img[3 * i + c] = Float(image[3 * src + c]) }
                todo[i] = hole[src]
                known[i] = hole[src] != 0 ? 0 : 1
            }
        }
        var progress = true
        while progress {
            progress = false
            ring.update(repeating: 0, count: cells)
            next.update(from: img, count: cells * 3)
            for y in 0..<ch {
                for x in 0..<cw {
                    let i = y * cw + x
                    if known[i] != 0 { continue }
                    var t0: Float = 0, t1: Float = 0, t2: Float = 0, count: Float = 0
                    for dy in -1...1 {
                        for dx in -1...1 {
                            let yy = y + dy, xx = x + dx
                            if (dy == 0 && dx == 0) || yy < 0 || yy >= ch || xx < 0 || xx >= cw { continue }
                            let j = yy &* cw &+ xx
                            if known[j] == 0 { continue }
                            count += 1
                            let from = img + 3 &* j
                            t0 += from[0]; t1 += from[1]; t2 += from[2]
                        }
                    }
                    if count > 0 {
                        next[3 * i] = t0 / count; next[3 * i + 1] = t1 / count; next[3 * i + 2] = t2 / count
                        ring[i] = 1
                        progress = true
                    }
                }
            }
            swap(&img, &next)
            for i in 0..<cells { known[i] |= ring[i] }
        }
        for _ in 0..<smoothPasses {
            next.update(from: img, count: cells * 3)
            for y in 0..<ch {
                for x in 0..<cw {
                    let i = y * cw + x
                    if todo[i] == 0 { continue }
                    var t0: Float = 0, t1: Float = 0, t2: Float = 0, count: Float = 0
                    for dy in -1...1 {
                        for dx in -1...1 {
                            let yy = y + dy, xx = x + dx
                            if yy < 0 || yy >= ch || xx < 0 || xx >= cw { continue }
                            let from = img + 3 &* (yy &* cw &+ xx)
                            count += 1
                            t0 += from[0]; t1 += from[1]; t2 += from[2]
                        }
                    }
                    next[3 * i] = t0 / count; next[3 * i + 1] = t1 / count; next[3 * i + 2] = t2 / count
                }
            }
            swap(&img, &next)
        }
        for y in 0..<ch {
            for x in 0..<cw {
                let i = y * cw + x
                if todo[i] == 0 { continue }
                for c in 0..<3 {
                    let value = cmin(cmax(img[3 * i + c].rounded(.toNearestOrEven), 0.0), 255.0)
                    image[3 * ((y + y0) * w + (x + x0)) + c] = value == value ? UInt8(value) : 0
                }
            }
        }
    }

    // ---------------------------------------------------------------- lighting removal

    @inline(__always) static func shBasis(_ n: UnsafePointer<Float>, _ Y: UnsafeMutablePointer<Double>) {
        let x = Double(n[0]), y = Double(n[1]), z = Double(n[2])
        Y[0] = 1; Y[1] = x; Y[2] = y; Y[3] = z; Y[4] = x * y; Y[5] = y * z; Y[6] = 3 * z * z - 1; Y[7] = x * z; Y[8] = x * x - y * y
    }

    /// Gaussian elimination with partial pivoting; A is 9 x 9, the answer is left in b.
    static func solve9(_ A: UnsafeMutablePointer<Double>, _ b: UnsafeMutablePointer<Double>) -> Bool {
        for i in 0..<9 {
            var p = i
            for r in (i + 1)..<9 where abs(A[r * 9 + i]) > abs(A[p * 9 + i]) { p = r }
            if abs(A[p * 9 + i]) < 1e-14 { return false }
            if p != i {
                for c in 0..<9 { swap(&A[i * 9 + c], &A[p * 9 + c]) }
                swap(&b[i], &b[p])
            }
            for r in (i + 1)..<9 {
                let f = A[r * 9 + i] / A[i * 9 + i]
                for c in i..<9 { A[r * 9 + c] -= f * A[i * 9 + c] }
                b[r] -= f * b[i]
            }
        }
        for i in stride(from: 8, through: 0, by: -1) {
            for c in (i + 1)..<9 { b[i] -= A[i * 9 + c] * b[c] }
            b[i] /= A[i * 9 + i]
        }
        return true
    }

    /// Takes the smooth lighting out of one photo's skin samples: brightness is fitted as a
    /// second-order spherical-harmonic function of the surface normal and divided out.
    static func removeShading(_ color: UnsafeMutablePointer<Float>, _ normals: UnsafePointer<Float>, _ weight: UnsafePointer<Float>, _ n: Int, _ strength: Double = 0.75) {
        var sel = Grow<Int>()
        defer { sel.free() }
        for i in 0..<n where weight[i] > 0.15 { sel.append(i) }
        let m = sel.count
        if m < 2000 { return }
        let chosen = UnsafePointer(sel.p)
        let lum = make(m, 0.0), w = make(m, 0.0), resid = make(m, 0.0)
        defer { lum.deallocate(); w.deallocate(); resid.deallocate() }
        for k in 0..<m {
            let i = chosen[k]
            lum[k] = (Double(color[3 * i]) + Double(color[3 * i + 1]) + Double(color[3 * i + 2])) / 3.0
            w[k] = Double(weight[i])
        }
        let coeff = make(9, 0.0), A = make(81, 0.0), b = make(9, 0.0), Y = make(9, 0.0)
        defer { coeff.deallocate(); A.deallocate(); b.deallocate(); Y.deallocate() }
        for _ in 0..<4 {
            A.update(repeating: 0, count: 81)
            b.update(repeating: 0, count: 9)
            for k in 0..<m {
                shBasis(normals + 3 * chosen[k], Y)
                for r in 0..<9 {
                    b[r] += w[k] * Y[r] * lum[k]
                    for c in 0..<9 { A[r * 9 + c] += w[k] * Y[r] * Y[c] }
                }
            }
            if !solve9(A, b) { return }
            coeff.update(from: b, count: 9)
            for k in 0..<m {
                shBasis(normals + 3 * chosen[k], Y)
                var fit = 0.0
                for r in 0..<9 { fit += Y[r] * coeff[r] }
                resid[k] = lum[k] - fit
            }
            let mag = make(m, 0.0)
            defer { mag.deallocate() }
            for k in 0..<m { mag[k] = abs(resid[k]) }
            let scale = 1.4826 * medianOf(mag, m) + 1e-6
            for k in 0..<m { w[k] = Double(weight[chosen[k]]) / (1.0 + (resid[k] / (2.0 * scale)) * (resid[k] / (2.0 * scale))) }
        }
        let shade = make(n, 0.0), typical = make(m, 0.0)
        defer { shade.deallocate(); typical.deallocate() }
        for i in 0..<n {
            var s = 0.0
            shBasis(normals + 3 * i, Y)
            for r in 0..<9 { s += Y[r] * coeff[r] }
            shade[i] = s
        }
        for k in 0..<m { typical[k] = shade[chosen[k]] }
        let middle = medianOf(typical, m)
        for i in 0..<n {
            // Partial and bounded: surfaces that are dark because they are tucked away (under the
            // nose, under the lip) are not just badly lit, and brightening them fully makes them glow.
            let s = cmin(cmax(1.0 + strength * (shade[i] / middle - 1.0), 0.72), 1.45)
            for c in 0..<3 { color[3 * i + c] = Float(Double(color[3 * i + c]) / s) }
        }
    }

    @inline(__always) static func cellKey(_ x: Double, _ y: Double, _ z: Double, _ cell: Double) -> Int64 {
        let ix = Int64(toInt((x / cell).rounded(.down))), iy = Int64(toInt((y / cell).rounded(.down))), iz = Int64(toInt((z / cell).rounded(.down)))
        return (ix &* 73856093) ^ (iy &* 19349663) ^ (iz &* 83492791)
    }

    /// The landmarks by the cell of space they lie in: the C++'s std::unordered_map<long long, vector<int>>.
    /// A Dictionary of arrays took twice the C++'s time over the 27 look-ups per texel (its hashing, and the counting
    /// of references to every list it hands out), so the cells are kept in a table of their own here: a key's slot
    /// says where that cell's landmarks start in `items` and how many there are (0: no such cell).
    struct CellGrid {
        static let slots = 2048                // a power of two, more than four times the landmarks
        let keys = make(slots, Int64(0))
        let first = make(slots, Int32(0)), counts = make(slots, Int32(0))
        let items = make(landmarkCount, Int32(0))

        /// The slot of a key, or the empty slot it would go to.
        @inline(__always) func slot(_ key: Int64) -> Int {
            var s = Int(truncatingIfNeeded: (UInt64(bitPattern: key) &* 0x9E37_79B9_7F4A_7C15) >> 53)
            while counts[s] != 0 && keys[s] != key { s = (s + 1) & (CellGrid.slots - 1) }
            return s
        }

        /// keyOf(l): the cell of landmark l, or nil for a landmark that is left out.
        init(_ keyOf: (Int) -> Int64?) {
            for l in 0..<landmarkCount {
                guard let key = keyOf(l) else { continue }
                let s = slot(key)
                keys[s] = key
                counts[s] += 1
            }
            var total: Int32 = 0
            for s in 0..<CellGrid.slots {
                first[s] = total
                total += counts[s]
            }
            let filled = make(CellGrid.slots, Int32(0))
            defer { filled.deallocate() }
            for l in 0..<landmarkCount {               // in the order of the landmarks, as push_back leaves them
                guard let key = keyOf(l) else { continue }
                let s = slot(key)
                items[Int(first[s] + filled[s])] = Int32(l)
                filled[s] += 1
            }
        }

        func free() {
            keys.deallocate()
            first.deallocate()
            counts.deallocate()
            items.deallocate()
        }
    }

    /// Calls body with the array's memory, or with nil when there is no array.
    static func withMemory<R>(of array: [Float]?, _ body: (UnsafePointer<Float>?) -> R) -> R {
        guard let array = array, !array.isEmpty else { return body(nil) }
        return array.withUnsafeBufferPointer { body($0.baseAddress) }
    }

    // ---------------------------------------------------------------- the baking

    static func bake(_ tpl: HeadTemplate, _ points: [Float], _ views: [TextureView], _ opt: TextureOptions) throws -> BakedTexture {
        let viewCount = views.count
        if points.isEmpty || viewCount < 1 { throw CoreError("nothing to bake a texture from") }
        if tpl.uv.isEmpty || tpl.skinTris.isEmpty || tpl.drawTris.isEmpty {
            throw CoreError("the template pack has no texture layout (re-export it)")
        }
        // The C interface takes pointers and trusts their sizes; arrays can be asked.
        if points.count < tpl.N * 3 { throw CoreError("the fitted head has fewer points than the template") }
        for v in views {
            let photo = v.width * v.height
            if v.R.count < 9 || v.t.count < 3 || v.channels < 3 || v.pixels.count < photo * v.channels || (!v.landmarks.isEmpty && v.landmarks.count < LM * 2)
                || (v.skinMask.map { $0.count < v.mw * v.mh || $0.isEmpty } ?? false) || (v.hairMask.map { $0.count < v.hw * v.hh || $0.isEmpty } ?? false) {
                throw CoreError("a photo's arrays are smaller than its sizes say")
            }
        }
        let started = now()
        let S = opt.size, N = tpl.N
        let faceRadius = opt.reach > 0 ? opt.reach : 0.024, sharpness = 3.0, near = 0.05
        let px = S * S
        let tris = tpl.tris, uv = tpl.uv, triCorners = tpl.triCorners, skinTris = tpl.skinTris, drawTris = tpl.drawTris, valid = tpl.valid

        // Vertex normals of the fitted head.
        var P = [Double](repeating: 0, count: N * 3), vn = [Double](repeating: 0, count: N * 3)
        for i in 0..<(N * 3) { P[i] = Double(points[i]) }
        var t = 0
        while t < tris.count {
            let a = 3 * tris[t], b = 3 * tris[t + 1], c = 3 * tris[t + 2]
            let u0 = P[b] - P[a], u1 = P[b + 1] - P[a + 1], u2 = P[b + 2] - P[a + 2]
            let v0 = P[c] - P[a], v1 = P[c + 1] - P[a + 1], v2 = P[c + 2] - P[a + 2]
            let f0 = u1 * v2 - u2 * v1, f1 = u2 * v0 - u0 * v2, f2 = u0 * v1 - u1 * v0
            for k in 0..<3 {
                let at = 3 * tris[t + k]
                vn[at] += f0; vn[at + 1] += f1; vn[at + 2] += f2
            }
            t += 3
        }
        for i in 0..<N {
            let len = cmax((vn[3 * i] * vn[3 * i] + vn[3 * i + 1] * vn[3 * i + 1] + vn[3 * i + 2] * vn[3 * i + 2]).squareRoot(), 1e-12)
            vn[3 * i] /= len; vn[3 * i + 1] /= len; vn[3 * i + 2] /= len
        }

        // 1. Which point of the head each texel of the skin shows.
        let texelOf = make(px, Int32(-1))      // texture pixel -> index into the lists below
        var texelPx = Grow<Int32>(), pos = Grow<Float>(), nrm = Grow<Float>()
        defer { texelOf.deallocate(); texelPx.free(); pos.free(); nrm.free() }
        for t in skinTris {
            let ua = 2 * triCorners[3 * t], ub = 2 * triCorners[3 * t + 1], uc = 2 * triCorners[3 * t + 2]
            let x0 = Double(uv[ua] * Float(S)), x1 = Double(uv[ub] * Float(S)), x2 = Double(uv[uc] * Float(S))
            let y0 = (1.0 - Double(uv[ua + 1])) * Double(S), y1 = (1.0 - Double(uv[ub + 1])) * Double(S), y2 = (1.0 - Double(uv[uc + 1])) * Double(S)
            let area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if abs(area) < 1e-12 { continue }
            let c0 = max(toInt((cmin(cmin(x0, x1), x2) - 0.5).rounded(.down)), 0), c1 = min(toInt((cmax(cmax(x0, x1), x2) - 0.5).rounded(.up)), S - 1)
            let r0 = max(toInt((cmin(cmin(y0, y1), y2) - 0.5).rounded(.down)), 0), r1 = min(toInt((cmax(cmax(y0, y1), y2) - 0.5).rounded(.up)), S - 1)
            let a = 3 * tris[3 * t], b = 3 * tris[3 * t + 1], c = 3 * tris[3 * t + 2]
            let pa0 = P[a], pa1 = P[a + 1], pa2 = P[a + 2], pb0 = P[b], pb1 = P[b + 1], pb2 = P[b + 2], pc0 = P[c], pc1 = P[c + 1], pc2 = P[c + 2]
            let na0 = vn[a], na1 = vn[a + 1], na2 = vn[a + 2], nb0 = vn[b], nb1 = vn[b + 1], nb2 = vn[b + 2], nc0 = vn[c], nc1 = vn[c + 1], nc2 = vn[c + 2]
            var r = r0
            while r <= r1 {
                var c = c0
                while c <= c1 {
                    let qx = Double(c) + 0.5, qy = Double(r) + 0.5
                    let b0 = ((x1 - qx) * (y2 - qy) - (x2 - qx) * (y1 - qy)) / area
                    let b1 = ((x2 - qx) * (y0 - qy) - (x0 - qx) * (y2 - qy)) / area
                    let b2 = 1.0 - b0 - b1
                    c += 1
                    if b0 < 0 || b1 < 0 || b2 < 0 { continue }
                    let p0 = b0 * pa0 + b1 * pb0 + b2 * pc0, p1 = b0 * pa1 + b1 * pb1 + b2 * pc1, p2 = b0 * pa2 + b1 * pb2 + b2 * pc2
                    let n0 = b0 * na0 + b1 * nb0 + b2 * nc0, n1 = b0 * na1 + b1 * nb1 + b2 * nc1, n2 = b0 * na2 + b1 * nb2 + b2 * nc2
                    let len = cmax((n0 * n0 + n1 * n1 + n2 * n2).squareRoot(), 1e-12)
                    let at = r * S + c - 1
                    var id = Int(texelOf[at])
                    if id < 0 {
                        id = texelPx.count
                        texelOf[at] = Int32(id)
                        texelPx.append(Int32(at))
                        for _ in 0..<3 {
                            pos.append(0)
                            nrm.append(0)
                        }
                    }
                    pos.p[3 * id] = Float(p0); pos.p[3 * id + 1] = Float(p1); pos.p[3 * id + 2] = Float(p2)
                    nrm.p[3 * id] = Float(n0 / len); nrm.p[3 * id + 1] = Float(n1 / len); nrm.p[3 * id + 2] = Float(n2 / len)
                }
                r += 1
            }
        }
        let M = texelPx.count
        if M == 0 { throw CoreError("the skin has no texels") }
        let texel = UnsafePointer(texelPx.p), position = UnsafePointer(pos.p)

        // 2. Only the face itself is taken from the photos: within faceRadius of a fitted
        //    landmark, fading out over the last centimetre.
        let lm = tpl.landmarkPositions(P)
        let cell = faceRadius + 0.012
        let grid = CellGrid { l in valid[l] ? cellKey(lm[3 * l], lm[3 * l + 1], lm[3 * l + 2], cell) : nil }
        defer { grid.free() }
        let region = make(M, Float(0))
        var activeList = Grow<Int32>()         // texels a photo may contribute to
        defer { region.deallocate(); activeList.free() }
        lm.withUnsafeBufferPointer { lm in
            for i in 0..<M {
                let p0 = Double(position[3 * i]), p1 = Double(position[3 * i + 1]), p2 = Double(position[3 * i + 2])
                var best = Double.greatestFiniteMagnitude
                for dx in -1...1 {
                    for dy in -1...1 {
                        for dz in -1...1 {
                            let found = grid.slot(cellKey(p0 + Double(dx) * cell, p1 + Double(dy) * cell, p2 + Double(dz) * cell, cell))
                            let list = grid.items + Int(grid.first[found])
                            for j in 0..<Int(grid.counts[found]) {
                                let l = Int(list[j])
                                let ex = p0 - lm[3 * l], ey = p1 - lm[3 * l + 1], ez = p2 - lm[3 * l + 2]
                                best = cmin(best, ex * ex + ey * ey + ez * ez)
                            }
                        }
                    }
                }
                var here = Float(cmin(cmax((faceRadius - best.squareRoot()) / 0.01, 0.0), 1.0))
                if opt.belowChin >= 0 {        // nothing from lower than a little under the chin (landmark 152; up is +Z)
                    here *= Float(cmin(cmax((p2 - (lm[3 * 152 + 2] - opt.belowChin)) / 0.01, 0.0), 1.0))
                }
                region[i] = here
                if here > 0 { activeList.append(Int32(i)) }
            }
        }
        let A = activeList.count
        let active = UnsafePointer(activeList.p)
        let anrm = make(A * 3, Float(0))
        defer { anrm.deallocate() }
        for a in 0..<A {
            for d in 0..<3 { anrm[3 * a + d] = nrm.p[3 * Int(active[a]) + d] }
        }

        // 3. What every photo shows at those texels, and how much to trust it.
        var colors: [UnsafeMutablePointer<Float>] = [], weights: [UnsafeMutablePointer<Float>] = []
        defer {
            for p in colors { p.deallocate() }
            for p in weights { p.deallocate() }
        }
        let hidden = make(A, Float(0))         // per texel: the weight the photos would have had there but for the hair
        defer { hidden.deallocate() }
        var frontal = [Double](repeating: 0, count: viewCount)
        for k in 0..<viewCount {
            let v = views[k]
            let w = v.width, h = v.height
            let hasLandmarks = !v.landmarks.isEmpty
            let image = make(w * h * 3, UInt8(0))
            defer { image.deallocate() }
            v.pixels.withUnsafeBufferPointer { pixels in
                let channels = v.channels
                for i in 0..<(w * h) {
                    for c in 0..<3 { image[3 * i + c] = pixels[i * channels + c] }
                }
            }
            // The avatar has its own eyeballs: paint the photo's eye openings over with skin.
            if hasLandmarks {
                let opening = eyeOpeningMask(v.landmarks, w, h)
                fillFromSurroundings(image, w, h, opening)
                opening.deallocate()
            }

            // What hides what from this camera: nearest surface along every pixel ray.
            let R = make(9, 0.0), tr = make(3, 0.0)
            defer { R.deallocate(); tr.deallocate() }
            for i in 0..<9 { R[i] = v.R[i] }
            for i in 0..<3 { tr[i] = v.t[i] }
            let fx = v.fx, fy = v.fy, cx = v.cx, cy = v.cy
            let zbuf = make(w * h, Float.greatestFiniteMagnitude)
            defer { zbuf.deallocate() }
            var cam = [Double](repeating: 0, count: N * 3)
            for i in 0..<N {
                for r in 0..<3 { cam[3 * i + r] = R[3 * r] * P[3 * i] + R[3 * r + 1] * P[3 * i + 1] + R[3 * r + 2] * P[3 * i + 2] + tr[r] }
            }
            for t in drawTris {
                let a = 3 * tris[3 * t], b = 3 * tris[3 * t + 1], c = 3 * tris[3 * t + 2]
                if cam[a + 2] <= near || cam[b + 2] <= near || cam[c + 2] <= near { continue }
                let x0 = fx * cam[a] / cam[a + 2] + cx, x1 = fx * cam[b] / cam[b + 2] + cx, x2 = fx * cam[c] / cam[c + 2] + cx
                let y0 = fy * cam[a + 1] / cam[a + 2] + cy, y1 = fy * cam[b + 1] / cam[b + 2] + cy, y2 = fy * cam[c + 1] / cam[c + 2] + cy
                let iz0 = 1.0 / cam[a + 2], iz1 = 1.0 / cam[b + 2], iz2 = 1.0 / cam[c + 2]
                let area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
                if abs(area) < 1e-12 { continue }
                let c0 = max(toInt((cmin(cmin(x0, x1), x2) - 0.5).rounded(.down)), 0), c1 = min(toInt((cmax(cmax(x0, x1), x2) - 0.5).rounded(.up)), w - 1)
                let r0 = max(toInt((cmin(cmin(y0, y1), y2) - 0.5).rounded(.down)), 0), r1 = min(toInt((cmax(cmax(y0, y1), y2) - 0.5).rounded(.up)), h - 1)
                var r = r0
                while r <= r1 {
                    var c = c0
                    while c <= c1 {
                        let qx = Double(c) + 0.5, qy = Double(r) + 0.5
                        let b0 = ((x1 - qx) * (y2 - qy) - (x2 - qx) * (y1 - qy)) / area
                        let b1 = ((x2 - qx) * (y0 - qy) - (x0 - qx) * (y2 - qy)) / area
                        let b2 = 1.0 - b0 - b1
                        c += 1
                        if b0 < 0 || b1 < 0 || b2 < 0 { continue }
                        let z = Float(1.0 / (b0 * iz0 + b1 * iz1 + b2 * iz2))
                        if z < zbuf[r * w + c - 1] { zbuf[r * w + c - 1] = z }
                    }
                    r += 1
                }
            }
            // Beside the outline of something nearer the photo is trusted less (see occlusionFalloff):
            // over 1.5 % of the face's height in the photo, or of the photo's height when the face is not given.
            var extent = 0.4 * Double(h)
            if hasLandmarks {
                var lo = v.landmarks[1], hi = v.landmarks[1]
                for l in 1..<LM {
                    lo = cmin(lo, v.landmarks[2 * l + 1])
                    hi = cmax(hi, v.landmarks[2 * l + 1])
                }
                extent = Double(hi) - Double(lo)
            }
            let trust = UnsafePointer(occlusionFalloff(zbuf, w, h, max(2, toInt((0.015 * extent).rounded(.toNearestOrEven)))))
            defer { trust.deallocate() }
            // Nothing from the hair of the head or from within hairReach of it (see clearOfHair).
            let hw = v.hw, hh = v.hh, mw = v.mw, mh = v.mh
            let clear: UnsafePointer<Float>? = withMemory(of: v.hairMask) { hair in
                guard let hair = hair else { return nil }
                return UnsafePointer(clearOfHair(hair, hw, hh, max(1, toInt((hairReach * extent * Double(hw) / Double(w)).rounded(.toNearestOrEven))),
                                                 max(1, toInt((hairReach * extent * Double(hh) / Double(h)).rounded(.toNearestOrEven)))))
            }
            defer { clear?.deallocate() }
            let eye0 = -(R[0] * tr[0] + R[3] * tr[1] + R[6] * tr[2]), eye1 = -(R[1] * tr[0] + R[4] * tr[1] + R[7] * tr[2]), eye2 = -(R[2] * tr[0] + R[5] * tr[1] + R[8] * tr[2])

            // How squarely this camera faces the face as a whole (for choosing the colour reference below).
            var facingSum = 0.0
            for a in 0..<A {
                let p = position + 3 * Int(active[a]), n = anrm + 3 * a
                let d0 = eye0 - Double(p[0]), d1 = eye1 - Double(p[1]), d2 = eye2 - Double(p[2])
                facingSum += Double(region[Int(active[a])]) * (Double(n[0]) * d0 + Double(n[1]) * d1 + Double(n[2]) * d2) / (d0 * d0 + d1 * d1 + d2 * d2).squareRoot()
            }
            frontal[k] = facingSum

            let col = make(A * 3, Float(0)), wgt = make(A, Float(0))
            colors.append(col)
            weights.append(wgt)
            withMemory(of: v.skinMask) { skin in
                parallelFor(A) { a0, a1 in
                    for a in a0..<a1 {
                        let p = position + 3 * Int(active[a]), n = anrm + 3 * a
                        let p0 = Double(p[0]), p1 = Double(p[1]), p2 = Double(p[2])
                        let c0 = R[0] * p0 + R[1] * p1 + R[2] * p2 + tr[0], c1 = R[3] * p0 + R[4] * p1 + R[5] * p2 + tr[1], c2 = R[6] * p0 + R[7] * p1 + R[8] * p2 + tr[2]
                        let pu = fx * c0 / c2 + cx, pv = fy * c1 / c2 + cy
                        sampleRGB(image, w, h, pu, pv, col + 3 * a)
                        let inside = pu > 1 && pu < Double(w - 2) && pv > 1 && pv < Double(h - 2)
                        if !inside || c2 <= near { continue }
                        let sx = cmin(cmax(pu - 0.5, 0.0), Double(w) - 1.001), sy = cmin(cmax(pv - 0.5, 0.0), Double(h) - 1.001)
                        let pixel = Int(sy.rounded(.toNearestOrEven)) * w + Int(sx.rounded(.toNearestOrEven))
                        let seen = zbuf[pixel]
                        if !(c2 < Double(seen) + 0.004) { continue }
                        let d0 = eye0 - p0, d1 = eye1 - p1, d2 = eye2 - p2
                        let len = (d0 * d0 + d1 * d1 + d2 * d2).squareRoot()
                        let facing = cmin(cmax((Double(n[0]) * d0 + Double(n[1]) * d1 + Double(n[2]) * d2) / len, 0.0), 1.0)
                        var weight = pow(facing, sharpness) * Double(region[Int(active[a])]) * Double(trust[pixel])
                        if let clear = clear {
                            let free = sampleMask(clear, hw, hh, pu * Double(hw) / Double(w), pv * Double(hh) / Double(h))
                            hidden[a] += Float(weight * Double(1 - free))
                            weight *= Double(free)
                        }
                        if let skin = skin { weight *= Double(sampleMask(skin, mw, mh, pu * Double(mw) / Double(w), pv * Double(mh) / Double(h))) }
                        wgt[a] = Float(weight)
                    }
                }
            }
            if opt.delight { removeShading(col, anrm, wgt, A) }
        }

        // 4. Match every photo's exposure and colour to the front photo's where they overlap. The front
        // photo sees both sides of the face under the same light; a side photo taken as the reference
        // would pass the colour of whatever lit that one side on to the whole face.
        var ref = 0
        for k in 1..<viewCount where frontal[k] > frontal[ref] { ref = k }
        for k in 0..<viewCount {
            if k == ref { continue }
            let mineColor = colors[k], theirColor = colors[ref], mineWeight = weights[k], theirWeight = weights[ref]
            var mine = (0.0, 0.0, 0.0), theirs = (0.0, 0.0, 0.0)
            var both = 0
            for a in 0..<A where mineWeight[a] > 0.15 && theirWeight[a] > 0.15 {
                both += 1
                mine.0 += Double(mineColor[3 * a]); mine.1 += Double(mineColor[3 * a + 1]); mine.2 += Double(mineColor[3 * a + 2])
                theirs.0 += Double(theirColor[3 * a]); theirs.1 += Double(theirColor[3 * a + 1]); theirs.2 += Double(theirColor[3 * a + 2])
            }
            if both <= 500 { continue }
            let mineSum = [mine.0, mine.1, mine.2], theirSum = [theirs.0, theirs.1, theirs.2]
            for c in 0..<3 {
                let gain = cmin(cmax((theirSum[c] / Double(both)) / cmax(mineSum[c] / Double(both), 1.0), 0.6), 1.6)
                for a in 0..<A { mineColor[3 * a + c] = Float(Double(mineColor[3 * a + c]) * gain) }
            }
        }

        // 5. Blend the photos, then the result with the person's skin tone where no photo reaches.
        let photo = make(px * 3, Float(0)), cover = make(px, Float(0))
        let isTexel = make(px, UInt8(0))
        defer { photo.deallocate(); cover.deallocate(); isTexel.deallocate() }
        for i in 0..<M { isTexel[Int(texel[i])] = 1 }
        for a in 0..<A {
            var wsum = 0.0, c0 = 0.0, c1 = 0.0, c2 = 0.0
            for k in 0..<viewCount {
                let weight = Double(weights[k][a]), color = colors[k] + 3 * a
                wsum += weight
                c0 += Double(color[0]) * weight; c1 += Double(color[1]) * weight; c2 += Double(color[2]) * weight
            }
            let at = Int(texel[Int(active[a])])
            let most = cmax(wsum, 1e-6)
            photo[3 * at] = Float(c0 / most); photo[3 * at + 1] = Float(c1 / most); photo[3 * at + 2] = Float(c2 / most)
            cover[at] = Float(cmin(cmax(wsum / 0.25, 0.0), 1.0))
        }
        if opt.detailSigma > 0 && viewCount > 1 {
            // In two bands. Each photo is split, in the texture, into what a blur leaves of it and the detail above
            // that. The blurred parts are blended with the weights as above: colour and light pass smoothly from one
            // photo to the next. The detail comes with the weights to a high power, so nearly all from the photo that
            // sees the texel best: hairs and pores are one photo's, not several laid over each other a little apart.
            let wsum = make(A, 0.0), ssum = make(A, 0.0)
            defer { wsum.deallocate(); ssum.deallocate() }
            for a in 0..<A {
                for k in 0..<viewCount {
                    wsum[a] += Double(weights[k][a])
                    ssum[a] += pow(Double(weights[k][a]), opt.detailPower)
                }
            }
            let low = make(px * 3, Float(0)), seen = make(px, Float(0))
            let blend = make(A * 3, 0.0)
            defer { low.deallocate(); seen.deallocate(); blend.deallocate() }
            for k in 0..<viewCount {
                let color = colors[k], weight = weights[k]
                low.update(repeating: 0, count: px * 3)
                seen.update(repeating: 0, count: px)
                for a in 0..<A {
                    if !(weight[a] > 0) { continue }
                    let at = Int(texel[Int(active[a])])
                    seen[at] = 1.0
                    for c in 0..<3 { low[3 * at + c] = color[3 * a + c] }
                }
                gaussianBlur(low, S, S, 3, opt.detailSigma)
                gaussianBlur(seen, S, S, 1, opt.detailSigma)
                for a in 0..<A {
                    let at = Int(texel[Int(active[a])])
                    let share = cmax(Double(seen[at]), 1e-4)
                    let coarse = Double(weight[a]) / cmax(wsum[a], 1e-6)
                    let fine = pow(Double(weight[a]), opt.detailPower) / cmax(ssum[a], 1e-30)
                    for c in 0..<3 {
                        let smooth = Double(low[3 * at + c]) / share
                        blend[3 * a + c] += smooth * coarse + (Double(color[3 * a + c]) - smooth) * fine
                    }
                }
            }
            for a in 0..<A {
                let at = Int(texel[Int(active[a])])
                for c in 0..<3 { photo[3 * at + c] = Float(blend[3 * a + c]) }
            }
        }
        // Median, not mean: a beard or brows must not darken the tone used outside the face.
        var tone = [Double(tpl.skinTone[0]), Double(tpl.skinTone[1]), Double(tpl.skinTone[2])]
        var good = 0
        for i in 0..<px where cover[i] > 0.8 { good += 1 }
        if good > 1000 {
            var channel = Grow<Double>()
            defer { channel.free() }
            for c in 0..<3 {
                channel.count = 0
                for i in 0..<px where cover[i] > 0.8 { channel.append(Double(photo[3 * i + c])) }
                tone[c] = medianOf(channel.p, channel.count)
            }
        }
        let tone0 = Float(tone[0]), tone1 = Float(tone[1]), tone2 = Float(tone[2])
        // Where hair hid the face, the skin takes the colour of the covered skin nearest to it instead of the
        // person's tone: a forehead or a temple is lit differently from the median of the face, and a patch of
        // the tone in the place of a strand would show as much as the strand did. `beyond` is what is added to
        // the tone: the covered skin's mean colour around a place less the tone, full where hair hid the face
        // and gone about 1.5 cm from there (so the jaw, the neck and the ears are as they were: the tone).
        // Worked out on a texture an eighth of the size.
        let beyond = make(px * 3, Float(0)), byHair = make(px, Float(0))     // byHair: 1 where hair hid the face, 0 away from there
        defer { beyond.deallocate(); byHair.deallocate() }
        let F = 8, s = S / F
        var hairGiven = false
        for v in views { hairGiven = hairGiven || v.hairMask != nil }
        if S % F == 0 && good > 1000 && hairGiven {
            let under = make(s * s, Float(0))       // how much of each small texel hair hid
            defer { under.deallocate() }
            for a in 0..<A {
                let at = Int(texel[Int(active[a])])
                under[(at / S / F) * s + at % S / F] += cmin(cmax(hidden[a] / 0.25, 0.0), 1.0) / Float(F * F)
            }
            gaussianBlur(under, s, s, 1, 8.0)
            let sum = make(s * s * 3, Float(0)), share = make(s * s, Float(0))
            defer { sum.deallocate(); share.deallocate() }
            for r in 0..<S {
                for c in 0..<S {
                    let i = r * S + c, j = (r / F) * s + c / F
                    if cover[i] <= 0.8 { continue }
                    share[j] += 1.0 / Float(F * F)
                    for ch in 0..<3 { sum[3 * j + ch] += photo[3 * i + ch] / Float(F * F) }
                }
            }
            gaussianBlur(sum, s, s, 3, 20.0)
            gaussianBlur(share, s, s, 1, 20.0)
            for j in 0..<(s * s) {
                var m = cmin(cmax(share[j] / 0.5, 0.0), 1.0)
                let g = cmin(cmax(under[j] / 0.25, 0.0), 1.0)
                under[j] = g * g * (3 - 2 * g)
                m = m * m * (3 - 2 * m) * under[j]
                sum[3 * j] = m * (sum[3 * j] / cmax(share[j], 1e-4) - tone0)
                sum[3 * j + 1] = m * (sum[3 * j + 1] / cmax(share[j], 1e-4) - tone1)
                sum[3 * j + 2] = m * (sum[3 * j + 2] / cmax(share[j], 1e-4) - tone2)
            }
            parallelFor(S) { r0, r1 in           // back to full size, as cv2.resize(INTER_LINEAR) does
                for r in r0..<r1 {
                    let y = cmin(cmax((Double(r) + 0.5) / Double(F) - 0.5, 0.0), Double(s - 1))
                    let ya = Int(y), yb = min(ya + 1, s - 1)
                    let fy = Float(y - Double(ya))
                    for c in 0..<S {
                        let x = cmin(cmax((Double(c) + 0.5) / Double(F) - 0.5, 0.0), Double(s - 1))
                        let xa = Int(x), xb = min(xa + 1, s - 1)
                        let fx = Float(x - Double(xa))
                        for ch in 0..<3 {
                            beyond[3 * (r * S + c) + ch] =
                                (sum[3 * (ya * s + xa) + ch] * (1 - fx) + sum[3 * (ya * s + xb) + ch] * fx) * (1 - fy) +
                                (sum[3 * (yb * s + xa) + ch] * (1 - fx) + sum[3 * (yb * s + xb) + ch] * fx) * fy
                        }
                        byHair[r * S + c] =
                            (under[ya * s + xa] * (1 - fx) + under[ya * s + xb] * fx) * (1 - fy) +
                            (under[yb * s + xa] * (1 - fx) + under[yb * s + xb] * fx) * fy
                    }
                }
            }
        }
        let has = make(px, UInt8(0))
        defer { has.deallocate() }
        for i in 0..<px { has[i] = cover[i] > 0.05 ? 1 : 0 }
        fillInvalid(photo, has, S, 6.0)
        let alpha = make(px, Float(0))
        defer { alpha.deallocate() }
        for i in 0..<px { alpha[i] = cmin(cmax((cover[i] - 0.1) / 0.6, 0.0), 1.0) }
        gaussianBlur(alpha, S, S, 1, 28.0)                     // wide, soft edge
        for i in 0..<px {
            let covered = cmin(cmax(cover[i] / 0.05, 0.0), 1.0)
            var a = cmin(alpha[i], covered)
            // Where hair hid the face the soft edge lies inside what the photos cover: the blurred cover is one
            // half at the border and the photo fades in from there, so the skin right beside the hair, the least
            // sure of all, counts least. (Elsewhere the edge is as it was: half photo, half tone at the border.)
            let inner = cmin(cmax((alpha[i] - 0.5) / 0.45, 0.0), 1.0)
            a += (cmin(inner * inner * (3 - 2 * inner), covered) - a) * byHair[i]
            photo[3 * i] = a * photo[3 * i] + (1 - a) * (tone0 + beyond[3 * i])
            photo[3 * i + 1] = a * photo[3 * i + 1] + (1 - a) * (tone1 + beyond[3 * i + 1])
            photo[3 * i + 2] = a * photo[3 * i + 2] + (1 - a) * (tone2 + beyond[3 * i + 2])
        }
        fillInvalid(photo, isTexel, S, 3.0)                    // bleed over UV seams

        var out = BakedTexture()
        out.size = S
        out.rgb = [UInt8](unsafeUninitializedCapacity: px * 3) { buffer, count in
            for i in 0..<(px * 3) {
                let value = photo[i]
                buffer[i] = UInt8(value > 0 ? (value < 255 ? value : 255) : 0)      // min(max(value, 0), 255), and 0 for NaN
            }
            count = px * 3
        }
        var taken = 0
        for i in 0..<M where cover[Int(texel[i])] > 0.5 { taken += 1 }
        out.coverage = Float(Double(taken) / Double(M))
        out.skinTone = [tone0, tone1, tone2]
        out.seconds = now() - started
        return out
    }
}
