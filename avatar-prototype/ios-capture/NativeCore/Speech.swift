// Speech clip -> blendshape weights per video frame, without Core ML or any other library.
// Swift twin of core/src/speech.cpp (the interface is described in core/include/avatar_core_speech.h):
// the same steps in the same order with the same number types, so the two can be compared number by number.
//
//   samples -> 16 kHz -> mel spectrogram (80 bands, 12.5 ms hop) -> a window of 16 mel frames per
//   video frame -> the lip-sync network -> the avatar's own blendshapes (by the model's config)
//   -> jaw gain from the rig, limit, smoothing, M/B/P closures
//
// Each part follows the code it stands in for:
//   mel spectrogram   the main app's MelSpectromConverter.swift (copied to ios-capture/Sources/Audio)
//   framing           AudioProcessor.chunkMelForFPS
//   the network       the Core ML model, step by step (tools/export_speech_model.py)
//   shaping           ios-capture/Sources/SpeechDriver.swift as it was before it called this code
import Dispatch
import Foundation

// ------------------------------------------------------------------------- the C++'s arithmetic

// std::max and std::min: which of two equal values comes back (the sign of a zero) is as in the C++.
@inline(__always) fileprivate func cppMax<T: Comparable>(_ a: T, _ b: T) -> T { a < b ? b : a }
@inline(__always) fileprivate func cppMin<T: Comparable>(_ a: T, _ b: T) -> T { b < a ? b : a }

/// int(x) as the C++ does it on arm64: toward zero; the nearest end of the range beyond it; 0 for not-a-number.
@inline(__always) fileprivate func cppInt(_ x: Double) -> Int {
    if x.isNaN { return 0 }
    if x >= 2147483647.0 { return 2147483647 }
    if x <= -2147483648.0 { return -2147483648 }
    return Int(x)
}

/// long(x), the same way.
@inline(__always) fileprivate func cppLong(_ x: Double) -> Int {
    if x.isNaN { return 0 }
    if x >= 9223372036854775807.0 { return Int.max }
    if x <= -9223372036854775808.0 { return Int.min }
    return Int(x)
}

fileprivate let speechPI = 3.14159265358979323846

fileprivate func speechSince(_ t: UInt64) -> Double {
    Double(DispatchTime.now().uptimeNanoseconds - t) / 1e9
}

// ------------------------------------------------------------------------------------ text files

/// The whole file as bytes (read_text).
fileprivate func speechReadText(_ path: String) throws -> [UInt8] {
    guard let f = fopen(path, "rb") else { throw CoreError("cannot open " + path) }
    defer { fclose(f) }
    var out: [UInt8] = []
    var piece = [UInt8](repeating: 0, count: 1 << 16)
    while true {
        let got = piece.withUnsafeMutableBytes { fread($0.baseAddress!, 1, $0.count, f) }
        if got <= 0 { break }
        out.append(contentsOf: piece[0..<got])
    }
    return out
}

/// The lines of a text, without the spaces and carriage returns at their ends; empty lines are left out.
fileprivate func speechLines(_ text: [UInt8]) -> [[UInt8]] {
    var out: [[UInt8]] = []
    var from = 0
    while from < text.count {
        var to = from
        while to < text.count && text[to] != 10 { to += 1 }
        var end = to
        while end > from && (text[end - 1] == 13 || text[end - 1] == 32) { end -= 1 }
        if end > from { out.append(Array(text[from..<end])) }
        from = to + 1
    }
    return out
}

fileprivate func speechString(_ bytes: [UInt8]) -> String { String(decoding: bytes, as: UTF8.self) }

/// Reads a line word by word and number by number, as the C++ does with a std::stringstream and >>:
/// once something could not be read, nothing more is; a number that is there but cannot be read becomes 0,
/// one that is not there at all leaves the value as it was.
fileprivate struct SpeechWords {
    let text: [UInt8]
    var at = 0
    var failed = false

    init(_ text: [UInt8]) { self.text = text }

    private static func isSpace(_ c: UInt8) -> Bool { c == 32 || (c >= 9 && c <= 13) }
    private static func upper(_ c: UInt8) -> UInt8 { c >= 97 && c <= 122 ? c - 32 : c }
    private static func lower(_ c: UInt8) -> UInt8 { c >= 65 && c <= 90 ? c + 32 : c }
    // What a number may be made of besides its decimal point: 0-9 a-f A-F x X + - p P.
    private static func ofNumber(_ c: UInt8) -> Bool {
        (c >= 48 && c <= 57) || (c >= 97 && c <= 102) || (c >= 65 && c <= 70) || c == 120 || c == 88 || c == 43 || c == 45 || c == 112 || c == 80
    }

    /// Past the white space; false at the end of the line.
    private mutating func begin() -> Bool {
        if failed { return false }
        while at < text.count && SpeechWords.isSpace(text[at]) { at += 1 }
        if at >= text.count {
            failed = true
            return false
        }
        return true
    }

    mutating func word() -> String? {
        guard begin() else { return nil }
        let from = at
        while at < text.count && !SpeechWords.isSpace(text[at]) { at += 1 }
        return String(decoding: text[from..<at], as: UTF8.self)
    }

    mutating func read(_ value: inout Double) -> Bool {
        guard begin() else { return false }
        // The characters that can belong to a number are gathered first, then all of them must make one.
        var digits: [CChar] = []
        var inUnits = true
        var exponent: UInt8 = 69        // 'E'; 'P' after an x
        while at < text.count {
            let c = text[at]
            if c == 46 {
                if !inUnits { break }
                inUnits = false
            } else {
                if !SpeechWords.ofNumber(c) { break }
                if c == 43 || c == 45 {
                    if !(digits.isEmpty || SpeechWords.upper(UInt8(bitPattern: digits[digits.count - 1])) == SpeechWords.upper(exponent)) { break }
                } else if c == 120 || c == 88 {
                    exponent = 80
                } else if SpeechWords.upper(c) == exponent {
                    exponent = SpeechWords.lower(exponent)
                    inUnits = false
                }
            }
            digits.append(CChar(bitPattern: c))
            at += 1
        }
        if digits.isEmpty {
            value = 0
            failed = true
            return false
        }
        let count = digits.count
        digits.append(0)
        var used = 0
        errno = 0
        let parsed = digits.withUnsafeBufferPointer { p -> Double in
            var end: UnsafeMutablePointer<CChar>? = nil
            let v = strtod(p.baseAddress!, &end)
            if let end = end { used = UnsafePointer(end) - p.baseAddress! }
            return v
        }
        if used != count {
            value = 0
            failed = true
            return false
        }
        value = parsed
        if errno == ERANGE {
            failed = true
            return false
        }
        return true
    }

    mutating func read(_ value: inout Int) -> Bool {
        guard begin() else { return false }
        var digits: [CChar] = []
        while at < text.count {
            let c = text[at]
            if !((digits.isEmpty && (c == 43 || c == 45)) || (c >= 48 && c <= 57)) { break }
            digits.append(CChar(bitPattern: c))
            at += 1
        }
        if digits.isEmpty {
            value = 0
            failed = true
            return false
        }
        let count = digits.count
        digits.append(0)
        var used = 0
        errno = 0
        let parsed = digits.withUnsafeBufferPointer { p -> Int in
            var end: UnsafeMutablePointer<CChar>? = nil
            let v = strtoll(p.baseAddress!, &end, 10)
            if let end = end { used = UnsafePointer(end) - p.baseAddress! }
            return Int(v)
        }
        if used != count {
            value = 0
            failed = true
            return false
        }
        if errno == ERANGE || parsed > 2147483647 || parsed < -2147483648 {       // an int holds 32 bits
            value = parsed > 0 ? 2147483647 : -2147483648
            failed = true
            return false
        }
        value = parsed
        return true
    }
}

// ---------------------------------------------------------------------------------- WAV file

/// A WAV's samples as one channel of floats (-1..1) at the file's own rate, for playing it.
/// PCM 8/16/24/32 bit or 32 bit float; several channels are averaged.
public func readWav(_ path: String) throws -> (samples: [Float], sampleRate: Double) {
    let bytes = try speechReadText(path)
    let n = bytes.count
    return try bytes.withUnsafeBufferPointer { d -> (samples: [Float], sampleRate: Double) in
        func u16(_ at: Int) -> UInt32 { UInt32(d[at]) | UInt32(d[at + 1]) << 8 }
        func u32(_ at: Int) -> UInt32 { u16(at) | u16(at + 2) << 16 }
        func tag(_ at: Int, _ name: StaticString) -> Bool {
            name.withUTF8Buffer { t in d[at] == t[0] && d[at + 1] == t[1] && d[at + 2] == t[2] && d[at + 3] == t[3] }
        }
        if n < 12 || !tag(0, "RIFF") || !tag(8, "WAVE") { throw CoreError("not a WAV file: " + path) }
        var format: UInt32 = 0, channels: UInt32 = 0, rate: UInt32 = 0, bits: UInt32 = 0
        var dataAt = 0, dataSize = 0
        var at = 12
        while at + 8 <= n {
            let size = Int(u32(at + 4)), body = at + 8
            if tag(at, "fmt ") && body + 16 <= n {
                format = u16(body)
                channels = u16(body + 2)
                rate = u32(body + 4)
                bits = u16(body + 14)
                if format == 0xFFFE && size >= 26 && body + 26 <= n { format = u16(body + 24) }       // "extensible": the real format follows
            } else if tag(at, "data") {
                dataAt = body
                dataSize = cppMin(size, n - body)
                break
            }
            at = body + size + (size & 1)
        }
        let isFloat = format == 3 && bits == 32
        let isPCM = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)
        if dataAt == 0 || channels == 0 || rate == 0 || !(isFloat || isPCM) { throw CoreError("unsupported WAV (need PCM or 32-bit float): " + path) }
        let width = Int(bits) / 8, frames = dataSize / (width * Int(channels))
        let channelCount = Int(channels)
        var samples = [Float](repeating: 0, count: frames)
        samples.withUnsafeMutableBufferPointer { out in
            for f in 0..<frames {
                var sum = 0.0
                for c in 0..<channelCount {
                    let p = dataAt + (f * channelCount + c) * width
                    if isFloat {
                        let v = Float(bitPattern: UInt32(d[p]) | UInt32(d[p + 1]) << 8 | UInt32(d[p + 2]) << 16 | UInt32(d[p + 3]) << 24)
                        sum += Double(v)
                    } else if bits == 8 {
                        sum += (Double(d[p]) - 128) / 128
                    } else if bits == 16 {
                        sum += Double(Int16(bitPattern: UInt16(d[p]) | UInt16(d[p + 1]) << 8)) / 32768
                    } else if bits == 24 {
                        let v = Int32(bitPattern: UInt32(d[p]) << 8 | UInt32(d[p + 1]) << 16 | UInt32(d[p + 2]) << 24) >> 8
                        sum += Double(v) / 8388608
                    } else {
                        sum += Double(Int32(bitPattern: UInt32(d[p]) | UInt32(d[p + 1]) << 8 | UInt32(d[p + 2]) << 16 | UInt32(d[p + 3]) << 24)) / 2147483648.0
                    }
                }
                out[f] = Float(sum / Double(channels))
            }
        }
        return (samples, Double(rate))
    }
}

// To 16 kHz with a windowed sinc (16 zero crossings each side). The iPhone app leaves this to the
// system's converter, so clips that are not 16 kHz already will not match it sample for sample.
fileprivate func speechTo16k(_ x: UnsafeBufferPointer<Float>, _ rate: Double) -> [Double] {
    let n = x.count
    let target = 16000.0
    if abs(rate - target) < 1e-6 {
        return [Double](unsafeUninitializedCapacity: n) { out, initialized in
            for i in 0..<n { out[i] = Double(x[i]) }
            initialized = n
        }
    }
    let ratio = target / rate, cutoff = cppMin(1.0, ratio), half = 16 / cutoff
    let count = cppMax(cppLong((Double(n) * ratio).rounded(.down)), 0)
    return [Double](unsafeUninitializedCapacity: count) { out, initialized in
        for i in 0..<count {
            let at = Double(i) / ratio
            var sum = 0.0
            let first = cppLong((at - half).rounded(.up)), last = cppLong((at + half).rounded(.down))
            var j = cppMax(0, first)
            let end = cppMin(n - 1, last)
            while j <= end {
                let t = Double(j) - at, s = cutoff * t
                let sinc = abs(s) < 1e-12 ? 1.0 : sin(speechPI * s) / (speechPI * s)
                sum += Double(x[j]) * cutoff * sinc * (0.5 + 0.5 * cos(speechPI * t / half))
                j += 1
            }
            out[i] = sum
        }
        initialized = count
    }
}

// --------------------------------------------------------------------------- mel spectrogram

fileprivate struct SpeechMelConfig {
    var sampleRate = 16000.0
    var nFFT = 800, hop = 200, mels = 80
    var fMin = 55.0, fMax = 7600.0, preemphasis = 0.97
    var minLevelDB = -100.0, refLevelDB = 20.0, maxAbs = 7.5
}

// A plain discrete Fourier transform for any length whose factors are small (800 = 2^5 * 5^2).
// Complex numbers are kept as pairs of doubles: the real part, then the imaginary one.
fileprivate final class SpeechFourier {
    let n: Int
    private let factors: UnsafeMutablePointer<Int>
    private let turn: UnsafeMutablePointer<Double>      // turn[j] = e^(-2 pi i j / n)
    private let part: UnsafeMutablePointer<Double>      // one column's values while they are being combined

    init(_ size: Int) {
        n = size
        turn = UnsafeMutablePointer<Double>.allocate(capacity: 2 * cppMax(size, 1))
        for j in 0..<n {
            let angle = -2 * speechPI * Double(j) / Double(n)
            turn[2 * j] = cos(angle)
            turn[2 * j + 1] = sin(angle)
        }
        var found: [Int] = []
        var rest = n, p = 2
        while rest > 1 {
            while rest % p == 0 {
                found.append(p)
                rest /= p
            }
            p += 1
        }
        factors = UnsafeMutablePointer<Int>.allocate(capacity: cppMax(found.count, 1))
        for (i, f) in found.enumerated() { factors[i] = f }
        part = UnsafeMutablePointer<Double>.allocate(capacity: 2 * cppMax(found.max() ?? 1, 16))
    }

    deinit {
        factors.deallocate()
        turn.deallocate()
        part.deallocate()
    }

    func run(_ input: UnsafePointer<Double>, _ out: UnsafeMutablePointer<Double>) { work(input, out, n, 1, 0) }

    private func work(_ input: UnsafePointer<Double>, _ out: UnsafeMutablePointer<Double>, _ size: Int, _ stride: Int, _ level: Int) {
        let p = factors[level]
        if p < 2 || size < p { return }     // cannot be: every factor is 2 or more and divides the size
        let m = size / p
        if m == 1 {
            for q in 0..<p {
                out[2 * q] = input[2 * q * stride]
                out[2 * q + 1] = input[2 * q * stride + 1]
            }
        } else {
            for q in 0..<p { work(input + 2 * q * stride, out + 2 * q * m, m, stride * p, level + 1) }
        }
        let step = n / size         // e^(-2 pi i x / size) = turn[x * step]
        let t = part, turn = self.turn
        // The numbers of the places below stay under 2 n, so they are worked out without the checks for overflow.
        for k in 0..<m {
            for q in 0..<p {
                t[2 &* q] = out[2 &* (q &* m &+ k)]
                t[2 &* q &+ 1] = out[2 &* (q &* m &+ k) &+ 1]
            }
            for r in 0..<p {
                let index = k &+ r &* m
                var sumRe = t[0], sumIm = t[1]
                var q = 1
                while q < p {
                    let w = 2 &* ((q &* index) % size &* step)
                    let a = t[2 &* q], b = t[2 &* q &+ 1], c = turn[w], d = turn[w &+ 1]
                    sumRe += a * c - b * d
                    sumIm += a * d + b * c
                    q &+= 1
                }
                out[2 &* index] = sumRe
                out[2 &* index &+ 1] = sumIm
            }
        }
    }
}

// Slaney-style mel filter bank, in single precision like the app's Swift code.
fileprivate func speechMelBasis(_ c: SpeechMelConfig) -> [Double] {
    let fSp: Float = 200.0 / 3.0, minLogHz: Float = 1000.0
    let minLogMel: Float = minLogHz / fSp, logStep: Float = Float(log(6.4)) / 27.0
    func hzToMel(_ f: Float) -> Float { f >= minLogHz ? minLogMel + log(f / minLogHz) / logStep : f / fSp }
    func melToHz(_ m: Float) -> Float { m >= minLogMel ? minLogHz * exp(logStep * (m - minLogMel)) : fSp * m }
    let points = c.mels + 2, bins = c.nFFT / 2 + 1
    let lo = hzToMel(Float(c.fMin)), hi = hzToMel(Float(c.fMax))
    var edge = [Float](repeating: 0, count: points)
    for i in 0..<points { edge[i] = melToHz(lo + (Float(i) * (hi - lo) / Float(points - 1))) }
    var basis = [Double](repeating: 0, count: c.mels * bins)
    for i in 0..<c.mels {
        let below = edge[i + 1] - edge[i], above = edge[i + 2] - edge[i + 1]
        let scale = 2.0 / (edge[i + 2] - edge[i])
        for j in 0..<bins {
            let freq = Float(j) * Float(c.sampleRate) / Float(c.nFFT)
            let weight = cppMax(0.0, cppMin((freq - edge[i]) / below, (edge[i + 2] - freq) / above))
            basis[i * bins + j] = Double(weight * scale)
        }
    }
    return basis
}

// One mel frame at a time: the same sums in the same order whether a whole clip is processed or a
// stream, piece by piece, so the two give the same numbers.
fileprivate final class SpeechMelMaker {
    let c: SpeechMelConfig
    let bins: Int
    private let window, basis, magnitude: UnsafeMutablePointer<Double>
    private let fourier: SpeechFourier
    private let input, output: UnsafeMutablePointer<Double>         // complex: real and imaginary part by turns
    private let floorLevel: Double

    init(_ config: SpeechMelConfig) {
        c = config
        bins = config.nFFT / 2 + 1
        window = UnsafeMutablePointer<Double>.allocate(capacity: config.nFFT)
        let values = speechMelBasis(config)
        basis = UnsafeMutablePointer<Double>.allocate(capacity: values.count)
        for (i, v) in values.enumerated() { basis[i] = v }
        magnitude = UnsafeMutablePointer<Double>.allocate(capacity: bins)
        fourier = SpeechFourier(config.nFFT)
        input = UnsafeMutablePointer<Double>.allocate(capacity: 2 * config.nFFT)
        output = UnsafeMutablePointer<Double>.allocate(capacity: 2 * config.nFFT)
        floorLevel = exp(config.minLevelDB / 20.0 * log(10.0))
        for i in 0..<config.nFFT {       // Hann, single precision as in the app
            window[i] = Double(0.5 as Float * (1.0 as Float - cos(Float(2 * speechPI * Double(i) / Double(config.nFFT)))))
        }
    }

    deinit {
        window.deallocate()
        basis.deallocate()
        magnitude.deallocate()
        input.deallocate()
        output.deallocate()
    }

    // at: nFFT pre-emphasised samples (silence where the clip has none). mel: c.mels values in -maxAbs..maxAbs.
    func frame(_ at: UnsafePointer<Double>, _ mel: UnsafeMutablePointer<Double>) {
        let n = c.nFFT, bins = self.bins, mels = c.mels
        let window = self.window, basis = self.basis, magnitude = self.magnitude, input = self.input, output = self.output
        for i in 0..<n {
            input[2 * i] = at[i] * window[i]
            input[2 * i + 1] = 0
        }
        fourier.run(input, output)
        for j in 0..<bins { magnitude[j] = hypot(output[2 * j], output[2 * j + 1]) }
        let minLevel = c.minLevelDB, maxAbs = c.maxAbs
        for i in 0..<mels {
            var sum = 0.0
            let row = basis + i * bins
            for j in 0..<bins {
                let w = row[j]
                if w == 0 { continue }
                sum += w * magnitude[j]
            }
            // Decibels, then to -maxAbs..maxAbs.
            let db = 20.0 * log10(cppMax(floorLevel, sum)) - c.refLevelDB
            let scaled = (db - minLevel) * (-1.0 / minLevel) * (2.0 * maxAbs) - maxAbs
            mel[i] = cppMin(cppMax(scaled, -maxAbs), maxAbs)
        }
    }
}

// mel[band * frames + frame], values in -7.5..7.5.
fileprivate func speechMelSpectrogram(_ audio: [Double], _ c: SpeechMelConfig) -> (mel: [Double], frames: Int) {
    let n = c.nFFT, count = audio.count
    let frames = 1 + count / c.hop
    // Pre-emphasis, then half a window of silence on both sides.
    var padded = [Double](repeating: 0.0, count: count + n)
    padded.withUnsafeMutableBufferPointer { p in
        audio.withUnsafeBufferPointer { a in
            for i in 0..<count { p[n / 2 + i] = a[i] - (i != 0 ? c.preemphasis * a[i - 1] : 0.0) }
        }
    }
    let maker = SpeechMelMaker(c)
    var mel = [Double](repeating: 0, count: c.mels * frames)
    let one = UnsafeMutablePointer<Double>.allocate(capacity: c.mels)
    defer { one.deallocate() }
    padded.withUnsafeBufferPointer { p in
        mel.withUnsafeMutableBufferPointer { m in
            for f in 0..<frames {
                maker.frame(p.baseAddress! + f * c.hop, one)
                for i in 0..<c.mels { m[i * frames + f] = one[i] }
            }
        }
    }
    return (mel, frames)
}

// ------------------------------------------------------------------------------- the network

/// A step's numbers, held where the inner loops can read them without any checks.
fileprivate final class SpeechFloats {
    let p: UnsafeMutablePointer<Float>
    let count: Int

    init(_ values: [Float]) {
        count = values.count
        p = UnsafeMutablePointer<Float>.allocate(capacity: cppMax(values.count, 1))
        for (i, v) in values.enumerated() { p[i] = v }
    }

    deinit { p.deallocate() }
}

fileprivate struct SpeechStep {
    enum Kind { case conv, relu, sigmoid, flatten, scale, shift, linear }
    var kind = Kind.relu
    var strideH = 1, strideW = 1, out = 0, inputs = 0, kh = 0, kw = 0
    var same = false
    var w = SpeechFloats([]), b = SpeechFloats([])
}

// Sum of products in eight separate running sums: fast, and the same order on every machine.
@inline(__always) fileprivate func speechDot(_ a: UnsafePointer<Float>, _ b: UnsafePointer<Float>, _ n: Int) -> Float {
    var s0: Float = 0, s1: Float = 0, s2: Float = 0, s3: Float = 0, s4: Float = 0, s5: Float = 0, s6: Float = 0, s7: Float = 0
    var k = 0
    while k + 8 <= n {
        s0 += a[k] * b[k]
        s1 += a[k + 1] * b[k + 1]
        s2 += a[k + 2] * b[k + 2]
        s3 += a[k + 3] * b[k + 3]
        s4 += a[k + 4] * b[k + 4]
        s5 += a[k + 5] * b[k + 5]
        s6 += a[k + 6] * b[k + 6]
        s7 += a[k + 7] * b[k + 7]
        k += 8
    }
    var tail: Float = 0
    while k < n {
        tail += a[k] * b[k]
        k += 1
    }
    return ((s0 + s4) + (s1 + s5)) + ((s2 + s6) + (s3 + s7)) + tail
}

/// What one run of the network works in: two tensors ([c][h][w]) that take turns, the columns of a
/// convolution, the window going in and the values coming out. One per thread.
fileprivate final class SpeechScratch {
    var a: UnsafeMutablePointer<Float>, b: UnsafeMutablePointer<Float>, cols: UnsafeMutablePointer<Float>
    var aRoom = 80 * 16, bRoom = 80 * 16, colsRoom = 80 * 16
    let input: UnsafeMutablePointer<Float>      // [80][16]
    let raw: UnsafeMutablePointer<Float>        // [width]

    init(width: Int) {
        a = UnsafeMutablePointer<Float>.allocate(capacity: aRoom)
        b = UnsafeMutablePointer<Float>.allocate(capacity: bRoom)
        cols = UnsafeMutablePointer<Float>.allocate(capacity: colsRoom)
        input = UnsafeMutablePointer<Float>.allocate(capacity: 80 * 16)
        raw = UnsafeMutablePointer<Float>.allocate(capacity: cppMax(width, 1))
    }

    deinit {
        a.deallocate()
        b.deallocate()
        cols.deallocate()
        input.deallocate()
        raw.deallocate()
    }

    /// Room for `count` values in b; what was there is not kept.
    func needB(_ count: Int) {
        if count <= bRoom { return }
        b.deallocate()
        b = UnsafeMutablePointer<Float>.allocate(capacity: count)
        bRoom = count
    }

    func needCols(_ count: Int) {
        if count <= colsRoom { return }
        cols.deallocate()
        cols = UnsafeMutablePointer<Float>.allocate(capacity: count)
        colsRoom = count
    }

    func swap() {
        Swift.swap(&a, &b)
        Swift.swap(&aRoom, &bRoom)
    }
}

/// The lip-sync network, as written by tools/export_speech_model.py from the Core ML file.
public final class SpeechModel {
    fileprivate var steps: [SpeechStep] = []
    fileprivate var names: [String] = []
    /// Values per frame.
    public private(set) var width = 0

    public init(packPath: String) throws {
        let pack = try readPack(packPath)
        func at(_ name: String) throws -> PackArray {
            guard let a = pack[name] else { throw CoreError("map::at:  key not found") }      // what the C++'s std::map says
            return a
        }
        func text(_ a: PackArray) -> [UInt8] { Array(a.data.prefix(a.count)) }
        names = speechLines(text(try at("names"))).map(speechString)
        let program = speechLines(text(try at("program")))
        var channels = 1, height = 80, width = 16       // the shape going into each step, to catch a pack that does not fit
        var flat = false
        for (i, programLine) in program.enumerated() {
            var line = SpeechWords(programLine)
            let kind = line.word() ?? ""
            var s = SpeechStep()
            let id = "s\(i)"
            let unfit = CoreError("speech model: step " + id + " does not fit")
            func weights(_ name: String) throws -> SpeechFloats {
                let a = try at(name)
                if a.data.count < 4 * a.count { throw unfit }
                return SpeechFloats(a.floats)
            }
            if kind == "conv" {
                _ = line.read(&s.strideH)
                _ = line.read(&s.strideW)
                let padding = line.word() ?? ""
                let w = try at(id + "_w")
                if flat || w.shape.count != 4 || w.shape[1] != channels || s.strideH < 1 || s.strideW < 1 { throw unfit }
                s.kind = .conv
                s.same = padding == "same"
                s.out = w.shape[0]; s.inputs = w.shape[1]; s.kh = w.shape[2]; s.kw = w.shape[3]
                s.w = try weights(id + "_w")
                s.b = try weights(id + "_b")
                if s.b.count != s.out { throw unfit }
                height = s.same ? (height + s.strideH - 1) / s.strideH : (height - s.kh) / s.strideH + 1
                width = s.same ? (width + s.strideW - 1) / s.strideW : (width - s.kw) / s.strideW + 1
                if height < 1 || width < 1 { throw CoreError("speech model: step " + id + " leaves nothing") }
                channels = s.out
            } else if kind == "linear" {
                let w = try at(id + "_w")
                if !flat || w.shape.count != 2 || w.shape[1] != channels { throw unfit }
                s.kind = .linear
                s.out = w.shape[0]; s.inputs = w.shape[1]
                s.w = try weights(id + "_w")
                s.b = try weights(id + "_b")
                if s.b.count != s.out { throw unfit }
                channels = s.out
            } else if kind == "scale" || kind == "shift" {
                s.kind = kind == "scale" ? .scale : .shift
                s.w = try weights(id + "_w")
                if s.w.count != 1 && s.w.count != channels { throw unfit }
            } else if kind == "flatten" {
                s.kind = .flatten
                channels *= height * width
                height = 1
                width = 1
                flat = true
            } else if kind == "relu" {
                s.kind = .relu
            } else if kind == "sigmoid" {
                s.kind = .sigmoid
            } else {
                throw CoreError("speech model: unknown step '" + kind + "'")
            }
            steps.append(s)
        }
        self.width = channels * height * width
        if names.count < self.width { throw CoreError("speech model: fewer names than outputs") }
        names.removeSubrange(self.width...)
    }

    /// Name of value i.
    public func name(_ i: Int) -> String { i >= 0 && i < width ? names[i] : "" }

    // One 80 x 16 window (mel[band][time]) -> width values. `t` is scratch space.
    fileprivate func run(_ window: UnsafePointer<Float>, _ out: UnsafeMutablePointer<Float>, _ t: SpeechScratch) {
        var ac = 1, ah = 80, aw = 16
        t.a.update(from: window, count: 80 * 16)
        for s in steps {
            switch s.kind {
            case .conv:
                var oh = 0, ow = 0, top = 0, left = 0
                if s.same {
                    oh = (ah + s.strideH - 1) / s.strideH
                    ow = (aw + s.strideW - 1) / s.strideW
                    top = cppMax((oh - 1) * s.strideH + s.kh - ah, 0) / 2
                    left = cppMax((ow - 1) * s.strideW + s.kw - aw, 0) / 2
                } else {
                    oh = (ah - s.kh) / s.strideH + 1
                    ow = (aw - s.kw) / s.strideW + 1
                }
                let k = s.inputs * s.kh * s.kw, pixels = oh * ow
                t.needCols(pixels * k)
                let cols = t.cols, a = t.a
                cols.update(repeating: 0.0, count: pixels * k)
                let inputs = s.inputs, kh = s.kh, kw = s.kw, strideH = s.strideH, strideW = s.strideW
                for r in 0..<oh {
                    for q in 0..<ow {
                        let col = cols + (r * ow + q) * k
                        for ch in 0..<inputs {
                            for i in 0..<kh {
                                let y = r * strideH + i - top
                                if y < 0 || y >= ah { continue }
                                for j in 0..<kw {
                                    let x = q * strideW + j - left
                                    if x < 0 || x >= aw { continue }
                                    col[(ch * kh + i) * kw + j] = a[(ch * ah + y) * aw + x]
                                }
                            }
                        }
                    }
                }
                t.needB(s.out * pixels)
                let b = t.b, weights = s.w.p, bias = s.b.p
                for o in 0..<s.out {
                    let weight = UnsafePointer(weights + o * k)
                    for p in 0..<pixels { b[o * pixels + p] = bias[o] + speechDot(weight, UnsafePointer(cols + p * k), k) }
                }
                ac = s.out; ah = oh; aw = ow
                t.swap()
            case .relu:
                let a = t.a
                for i in 0..<(ac * ah * aw) { a[i] = cppMax(a[i], 0.0) }
            case .sigmoid:
                let a = t.a
                for i in 0..<(ac * ah * aw) { a[i] = 1.0 / (1.0 + exp(-a[i])) }
            case .flatten:
                ac = ac * ah * aw
                ah = 1
                aw = 1
            case .scale, .shift:
                let per = ah * aw, a = t.a
                for ch in 0..<ac {
                    let value = s.w.count == 1 ? s.w.p[0] : s.w.p[ch]
                    for p in 0..<per {
                        let x = a[ch * per + p]
                        a[ch * per + p] = s.kind == .scale ? x * value : x + value
                    }
                }
            case .linear:
                t.needB(s.out)
                let b = t.b, a = UnsafePointer(t.a), weights = s.w.p, bias = s.b.p
                for o in 0..<s.out { b[o] = bias[o] + speechDot(UnsafePointer(weights + o * s.inputs), a, s.inputs) }
                ac = s.out; ah = 1; aw = 1
                t.swap()
            }
        }
        out.update(from: t.a, count: width)
    }
}

// {"closures": [{"t0": 4.195, "t1": 4.235, ...}, ...]}: the t0/t1 pairs, in order.
fileprivate func speechReadClosures(_ path: String, _ t0: inout [Double], _ t1: inout [Double]) throws {
    var text = try speechReadText(path)
    let size = text.count
    text.append(0)      // for strtod
    func find(_ key: [UInt8], _ from: Int) -> Int? {
        if key.isEmpty { return from <= size ? from : nil }
        var at = from
        while at + key.count <= size {
            var same = true
            for k in 0..<key.count where text[at + k] != key[k] {
                same = false
                break
            }
            if same { return at }
            at += 1
        }
        return nil
    }
    func numberAfter(_ key: String, _ from: Int, _ value: inout Double) -> Int? {
        let bytes = Array(key.utf8)
        guard let k = find(bytes, from) else { return nil }
        guard let colon = find([58], k + bytes.count) else { return nil }
        return text.withUnsafeBufferPointer { p -> Int in
            p.baseAddress!.withMemoryRebound(to: CChar.self, capacity: size + 1) { c -> Int in
                var end: UnsafeMutablePointer<CChar>? = nil
                value = strtod(c + colon + 1, &end)
                return UnsafePointer(end!) - c
            }
        }
    }
    var at = find(Array("\"closures\"".utf8), 0)
    while let from = at {
        var a = 0.0, b = 0.0
        guard let after = numberAfter("\"t0\"", from, &a) else { break }
        at = numberAfter("\"t1\"", after, &b)
        if at == nil { break }
        t0.append(a)
        t1.append(b)
    }
}

/// What turns the model's outputs into an avatar's weights; `SpeechOptions()` gives the defaults.
public struct SpeechOptions {
    public var fps: Double = 30                 // video frames per second
    public var jawOpeningMM: Double = 10        // how far a model output of 0.1 should open the lips
    public var jawMMPerUnit: Double = 32.758    // from the rig: mm the lips open per unit of jawOpen
    public var sealRatio: Double = 0.8412       // from the rig: how much mouthClose cancels one unit of jawOpen
    public var clamp: Bool = true               // limit weights to 0..1
    public var smoothMS: Double = 36            // one-pole low-pass time constant, 0 = off
    public var threads: Int = 0                 // 0 = as many as the processor has, at most 4
    public var configPath: String? = nil        // the model's config file (see config/speech_model.txt); its settings replace the
                                                // ones above. nil or "": the values above, each output to the shape of the same name
    public init() {}
}

// The model's config file (config/speech_model.txt): settings go into `o`, "map" lines are returned.
fileprivate struct SpeechConfig {
    var maps: [String: [(shape: String, weight: Double)]] = [:]       // model output -> (avatar shape or "-", gain)
}

fileprivate func speechReadConfig(_ path: String, _ o: inout SpeechOptions) throws -> SpeechConfig {
    var config = SpeechConfig()
    var number = 0
    for whole in speechLines(try speechReadText(path)) {
        number += 1
        var line = whole
        if let hash = line.firstIndex(of: 35) { line.removeSubrange(hash...) }
        var words = SpeechWords(line)
        guard let key = words.word() else { continue }
        let bad = CoreError("speech config: cannot read line \(number) of " + path + ": " + speechString(line))
        var value = 0.0
        if key == "map" {
            guard let from = words.word(), let to = words.word() else { throw bad }
            var weight = 1.0
            _ = words.read(&weight)
            config.maps[from, default: []].append((to, weight))
        } else if !words.read(&value) {
            throw bad
        } else if key == "fps" {
            o.fps = value
        } else if key == "jaw_opening_mm" {
            o.jawOpeningMM = value
        } else if key == "clamp" {
            o.clamp = value != 0
        } else if key == "smooth_ms" {
            o.smoothMS = value
        } else {
            throw bad
        }
    }
    return config
}

// Which model output drives which avatar shape, and how strongly: by name, or as the config says.
fileprivate struct SpeechRoute {
    var output: Int, shape: Int
    var weight: Double
}

fileprivate func speechRoutes(_ model: SpeechModel, _ config: SpeechConfig, _ shape: [String: Int]) throws -> [SpeechRoute] {
    var routes: [SpeechRoute] = []
    for c in 0..<model.width {
        let name = model.names[c]
        let listed = config.maps[name]
        let targets = listed ?? [(name, 1.0)]
        for (target, weight) in targets {
            if target == "-" { continue }
            guard let index = shape[target] else {
                if listed != nil { throw CoreError("speech config: the avatar has no shape '" + target + "'") }
                continue        // an output the avatar has no shape for
            }
            routes.append(SpeechRoute(output: c, shape: index, weight: weight))
        }
    }
    // In the order of the names' bytes, as the C++'s std::map keeps them.
    for name in config.maps.keys.sorted(by: { Array($0.utf8).lexicographicallyPrecedes(Array($1.utf8)) }) where !model.names.contains(name) {
        throw CoreError("speech config: the model has no output '" + name + "'")
    }
    return routes
}

/// The avatar's shapes by name; of two with the same name the first counts.
fileprivate func speechShapes(_ avatarNames: [String]) -> [String: Int] {
    var shape: [String: Int] = [:]
    for (a, name) in avatarNames.enumerated() where shape[name] == nil { shape[name] = a }
    return shape
}

fileprivate let speechOpeners = ["mouthFunnel", "mouthLowerDownLeft", "mouthLowerDownRight", "mouthUpperUpLeft", "mouthUpperUpRight", "mouthShrugUpper"]

/// A clip's weights and what they were made from.
public struct SpeechTake {
    public var frameCount = 0, modelWidth = 0, avatarWidth = 0
    public var modelScores: [Float] = []        // [frameCount * modelWidth]   straight from the network
    public var avatarFrames: [Float] = []       // [frameCount * avatarWidth]  the avatar's shapes after mapping, gain, limit,
                                                //                             smoothing and closures; shapes nothing drives stay 0
    public var mel: [Float] = []                // [80 * melFrames], band by band
    public var melFrames = 0
    public var jawGain = 0.0
    public var closureCount = 0
    public var sampleCount = 0                  // samples at 16 kHz
    public var secondsMel = 0.0, secondsModel = 0.0

    public init() {}
}

/// samples: one channel, -1..1, at sampleRate (resampled here when it is not 16 kHz).
/// closures: seconds during which the lips must be shut (M/B/P); may be empty.
/// avatarNames: the avatar's blendshape names in drawing order.
public func speechFromSamples(model: SpeechModel, samples: [Float], sampleRate: Double, closures: [(t0: Double, t1: Double)],
                              avatarNames: [String], options: SpeechOptions) throws -> SpeechTake {
    // An array without samples is what the C++ is given as no samples at all (an empty vector's data).
    if samples.isEmpty { throw CoreError("speech: missing model, samples or result") }
    var o = options
    var config = SpeechConfig()
    if let path = o.configPath, !path.isEmpty { config = try speechReadConfig(path, &o) }
    if !(o.fps > 0) || !(sampleRate > 0) { throw CoreError("speech: frame rate and sample rate must be positive") }
    var out = SpeechTake()
    let width = model.width, window = 16
    let avatarCount = avatarNames.count

    // 1. Mel spectrogram at 16 kHz.
    var clock = DispatchTime.now().uptimeNanoseconds
    let audio = samples.withUnsafeBufferPointer { speechTo16k($0, sampleRate) }
    let melConfig = SpeechMelConfig()
    let (mel, melFrames) = speechMelSpectrogram(audio, melConfig)
    if melFrames < window { throw CoreError("speech: the clip is too short (under 0.2 s)") }
    // 2. One window of 16 mel frames per video frame; the last one ends where the clip ends.
    var starts: [Int] = []
    var i = 0
    while true {
        let start = cppInt(Double(i) * (80.0 / o.fps))
        if start + window > melFrames {
            starts.append(cppMax(0, melFrames - window))
            break
        }
        starts.append(start)
        i += 1
    }
    let frames = starts.count
    let secondsMel = speechSince(clock)

    // 3. The network, frame by frame, on a few threads.
    clock = DispatchTime.now().uptimeNanoseconds
    var raw = [Float](repeating: 0, count: frames * width)
    var workers = o.threads > 0 ? o.threads : cppMax(1, cppMin(ProcessInfo.processInfo.activeProcessorCount, 4))
    workers = cppMin(workers, frames)
    raw.withUnsafeMutableBufferPointer { rawBuffer in
        mel.withUnsafeBufferPointer { melBuffer in
            starts.withUnsafeBufferPointer { startBuffer in
                guard let rawAt = rawBuffer.baseAddress, let melAt = melBuffer.baseAddress, let startAt = startBuffer.baseAddress else { return }
                // Worker `first` of `workers` takes frames first, first + workers, ...: every frame is worked out
                // on its own, so the result does not depend on how many threads there are.
                let work: (Int) -> Void = { first in
                    let scratch = SpeechScratch(width: width)
                    let input = scratch.input
                    var f = first
                    while f < frames {
                        let start = startAt[f]
                        for m in 0..<80 {
                            for t in 0..<window { input[m * window + t] = Float(melAt[m * melFrames + start + t]) }
                        }
                        model.run(input, rawAt + f * width, scratch)
                        f += workers
                    }
                }
                if workers > 1 {
                    DispatchQueue.concurrentPerform(iterations: workers, execute: work)
                } else {
                    work(0)
                }
            }
        }
    }
    let secondsModel = speechSince(clock)

    // 4. From the model's outputs to the avatar's shapes: by name, or as the config says.
    let shape = speechShapes(avatarNames)
    func find(_ name: String) -> Int { shape[name] ?? -1 }
    var s = [Double](repeating: 0.0, count: frames * cppMax(avatarCount, 1))
    for r in try speechRoutes(model, config, shape) {
        for f in 0..<frames { s[f * avatarCount + r.shape] += r.weight * Double(raw[f * width + r.output]) }
    }

    // 5. Shaping, in the order SpeechDriver.swift did it; from here on only the avatar's names matter.
    let jaw = find("jawOpen")
    let gain = o.jawOpeningMM / (0.1 * o.jawMMPerUnit)
    if jaw >= 0 {
        for f in 0..<frames { s[f * avatarCount + jaw] *= gain }
    }
    if o.clamp {
        for k in 0..<s.count { s[k] = cppMin(cppMax(s[k], 0.0), 1.0) }
    }
    if o.smoothMS > 0 {
        let keep = exp(-(1000.0 / o.fps) / o.smoothMS)
        var f = 1
        while f < frames {
            for a in 0..<avatarCount { s[f * avatarCount + a] = keep * s[(f - 1) * avatarCount + a] + (1 - keep) * s[f * avatarCount + a] }
            f += 1
        }
    }
    var usedClosures = 0
    if closures.count > 0 && jaw >= 0 {
        usedClosures = closures.count
        var env = [Double](repeating: 0.0, count: frames)
        let attack = 0.07, release = 0.05
        for closure in closures {
            for f in 0..<frames {
                let t = (Double(f) + 0.5) / o.fps
                let up = cppMin(cppMax((t - (closure.t0 - attack)) / attack, 0.0), 1.0)
                let down = cppMin(cppMax(((closure.t1 + release) - t) / release, 0.0), 1.0)
                var e = cppMin(up, down)
                e = e * e * (3 - 2 * e)
                env[f] = cppMax(env[f], e)
            }
            let mid = cppMin(cppMax(cppInt((closure.t0 + closure.t1) / 2 * o.fps), 0), frames - 1)
            env[mid] = 1        // at least one frame fully shut
        }
        let close = find("mouthClose"), press = [find("mouthPressLeft"), find("mouthPressRight")]
        let openers = speechOpeners.map(find)
        for f in 0..<frames {
            let e = env[f]
            if !(e > 0) { continue }
            let row = f * avatarCount
            for i in openers where i >= 0 { s[row + i] *= 1 - e }
            let lifted = s[row + jaw] * (1 - 0.5 * e)       // the jaw comes up part of the way...
            s[row + jaw] = lifted
            if close >= 0 { s[row + close] = cppMax(s[row + close], e * o.sealRatio * lifted) }      // ...and the lips cover the rest
            for i in press where i >= 0 { s[row + i] = cppMax(s[row + i], 0.2 * e) }
        }
    }

    // 6. Results.
    out.frameCount = frames
    out.modelWidth = width
    out.avatarWidth = avatarCount
    out.melFrames = melFrames
    out.jawGain = gain
    out.closureCount = usedClosures
    out.sampleCount = audio.count
    out.secondsMel = secondsMel
    out.secondsModel = secondsModel
    out.modelScores = raw
    out.mel = mel.map { Float($0) }
    out.avatarFrames = s[0..<(frames * avatarCount)].map { Float($0) }
    return out
}

/// The same from files: a WAV (PCM 8/16/24/32 bit or 32 bit float; several channels are averaged),
/// optionally the clip's closures JSON ({"closures": [{"t0": .., "t1": ..}, ..]}; nil or "" for none)
/// and a text file with the avatar's blendshape names, one per line (render data's blendshapes.txt).
public func speechFromWav(model: SpeechModel, wavPath: String, closuresJSONPath: String?, avatarNamesPath: String,
                          options: SpeechOptions) throws -> SpeechTake {
    let wav = try readWav(wavPath)
    var t0: [Double] = [], t1: [Double] = []
    if let path = closuresJSONPath, !path.isEmpty { try speechReadClosures(path, &t0, &t1) }
    let names = speechLines(try speechReadText(avatarNamesPath)).map(speechString)
    var closures: [(t0: Double, t1: Double)] = []
    for k in 0..<t0.count { closures.append((t0[k], t1[k])) }
    return try speechFromSamples(model: model, samples: wav.samples, sampleRate: wav.sampleRate, closures: closures, avatarNames: names, options: options)
}

// ------------------------------------------------------------------------------------ stream

/// The same for sound that arrives piece by piece (a voice being generated or sent over a network
/// while the avatar is already speaking): push the samples as they come and read the frames that
/// have become possible. A frame needs the sound up to about 0.21 s after its own moment
/// (`lookahead`), so the frames trail the sound that has arrived by that much, and playing must
/// start at least that long after the first piece arrived.
///
/// Pushed whole or in pieces of any size, a clip gives the same frames as speechFromSamples: the
/// same steps, each done as soon as the sound it needs has arrived. Use a stream from one thread at a time.
public final class SpeechFrameStream {
    private let model: SpeechModel
    private var o: SpeechOptions
    private var rate = 16000.0, ratio = 1.0, cutoff = 1.0, half = 16.0
    private var resample = false
    private var avatarCount = 0, jaw = -1, close = -1, press = [-1, -1]
    private var openers: [Int] = []
    private var routes: [SpeechRoute] = []
    private var gain = 1.0, keep = 0.0
    private let melConfig = SpeechMelConfig()
    private let maker: SpeechMelMaker

    private var sound: [Float] = []         // the sound at its own rate, from sample soundBase on (only when it must be resampled)
    private var soundBase = 0, soundTotal = 0, made16k = 0
    private var emph: [Double] = []         // 16 kHz, pre-emphasised, from sample emphBase on
    private var emphBase = 0, audioTotal = 0
    private var previous = 0.0              // the 16 kHz sample before the next one
    private var mel: [Double] = []          // [frame][band], from frame melBase on
    private var melBase = 0, melMade = 0
    private var frames: [Float] = []        // every frame made so far, [frame][avatar shape]
    private var framesMade = 0
    private var smooth: [Double]            // the frame before, after gain, limit and smoothing (before closures)
    private var t0: [Double] = [], t1: [Double] = []
    private var finished = false
    private let scratch: SpeechScratch      // the network's tensors, its window and its outputs
    private var row: [Double], shut: [Double] = [], piece: [Double] = []

    /// sampleRate: of the samples that will be pushed (one channel, -1..1).
    public init(model: SpeechModel, sampleRate: Double, avatarNames: [String], options: SpeechOptions) throws {
        self.model = model
        o = options
        maker = SpeechMelMaker(melConfig)
        scratch = SpeechScratch(width: model.width)
        row = [Double](repeating: 0, count: avatarNames.count)
        smooth = [Double](repeating: 0, count: avatarNames.count)
        var config = SpeechConfig()
        if let path = o.configPath, !path.isEmpty { config = try speechReadConfig(path, &o) }
        o.configPath = nil
        if !(o.fps > 0) || !(sampleRate > 0) { throw CoreError("speech: frame rate and sample rate must be positive") }
        rate = sampleRate
        resample = abs(sampleRate - 16000) >= 1e-6
        ratio = 16000 / sampleRate
        cutoff = cppMin(1.0, ratio)
        half = 16 / cutoff
        avatarCount = avatarNames.count
        let shape = speechShapes(avatarNames)
        func find(_ name: String) -> Int { shape[name] ?? -1 }
        routes = try speechRoutes(model, config, shape)
        jaw = find("jawOpen")
        close = find("mouthClose")
        press[0] = find("mouthPressLeft")
        press[1] = find("mouthPressRight")
        for name in speechOpeners {
            let i = find(name)
            if i >= 0 { openers.append(i) }
        }
        gain = o.jawOpeningMM / (0.1 * o.jawMMPerUnit)
        keep = o.smoothMS > 0 ? exp(-(1000.0 / o.fps) / o.smoothMS) : 0
    }

    private func add16k(_ x: Double) {
        emph.append(x - (audioTotal != 0 ? melConfig.preemphasis * previous : 0.0))
        previous = x
        audioTotal += 1
    }

    // To 16 kHz: the same sum as for a whole clip, for every output sample whose input has all arrived
    // (at the end: for the rest, cut off at the clip's end as there).
    private func convert(_ end: Bool) {
        let limit = end ? cppMax(cppLong((Double(soundTotal) * ratio).rounded(.down)), 0) : Int.max
        let ratio = self.ratio, half = self.half, cutoff = self.cutoff, soundTotal = self.soundTotal, soundBase = self.soundBase
        sound.withUnsafeBufferPointer { x in
            while made16k < limit {
                let at = Double(made16k) / ratio
                var sum = 0.0
                let first = cppLong((at - half).rounded(.up)), last = cppLong((at + half).rounded(.down))
                if !end && last > soundTotal - 1 { break }
                var j = cppMax(0, first)
                let stop = cppMin(soundTotal - 1, last)
                while j <= stop {
                    let t = Double(j) - at, s = cutoff * t
                    let sinc = abs(s) < 1e-12 ? 1.0 : sin(speechPI * s) / (speechPI * s)
                    sum += Double(x[j - soundBase]) * cutoff * sinc * (0.5 + 0.5 * cos(speechPI * t / half))
                    j += 1
                }
                add16k(sum)
                made16k += 1
            }
        }
        let needed = cppMax(0, cppLong((Double(made16k) / ratio - half).rounded(.up)))       // the next sample's first input
        if needed > self.soundBase + 4096 {
            sound.removeFirst(needed - self.soundBase)
            self.soundBase = needed
        }
    }

    private func makeMel(_ end: Bool) {
        let n = melConfig.nFFT, hop = melConfig.hop, mels = melConfig.mels
        let total = end ? 1 + audioTotal / hop : Int.max
        if piece.count != n { piece = [Double](repeating: 0, count: n) }
        while melMade < total {
            let centre = melMade * hop
            if !end && centre + n / 2 > audioTotal { break }
            mel.append(contentsOf: repeatElement(0.0, count: mels))
            let audioTotal = self.audioTotal, emphBase = self.emphBase, tail = mel.count - mels
            piece.withUnsafeMutableBufferPointer { piece in
                emph.withUnsafeBufferPointer { emph in
                    for k in 0..<n {
                        let index = centre + k - n / 2
                        piece[k] = index >= 0 && index < audioTotal ? emph[index - emphBase] : 0.0
                    }
                }
                mel.withUnsafeMutableBufferPointer { mel in
                    maker.frame(UnsafePointer(piece.baseAddress!), mel.baseAddress! + tail)
                }
            }
            melMade += 1
        }
        let needed = cppMax(0, melMade * hop - n / 2)
        if needed > emphBase + 4096 {
            emph.removeFirst(needed - emphBase)
            emphBase = needed
        }
    }

    private func startOf(_ frame: Int) -> Int { cppInt(Double(frame) * (80.0 / o.fps)) }

    private func makeFrames(_ end: Bool) throws {
        let window = 16
        while startOf(framesMade) + window <= melMade { emit(startOf(framesMade), false) }
        if end {
            if melMade < window { throw CoreError("speech: the clip is too short (under 0.2 s)") }
            emit(cppMax(0, melMade - window), true)         // the last window ends where the clip ends
        }
        // What the next frame can still need: its own window, or the last 16 mel frames if the clip ends here.
        let needed = cppMax(0, cppMin(startOf(framesMade), melMade - window))
        if needed > melBase + 256 {
            mel.removeFirst((needed - melBase) * melConfig.mels)
            melBase = needed
        }
    }

    private func emit(_ start: Int, _ last: Bool) {
        let window = 16, f = framesMade
        let input = scratch.input, raw = scratch.raw
        let melBase = self.melBase
        mel.withUnsafeBufferPointer { mel in
            for m in 0..<80 {
                for t in 0..<window { input[m * window + t] = Float(mel[(start + t - melBase) * 80 + m]) }
            }
        }
        model.run(input, raw, scratch)
        for i in 0..<avatarCount { row[i] = 0.0 }
        for r in routes { row[r.shape] += r.weight * Double(raw[r.output]) }
        if jaw >= 0 { row[jaw] *= gain }
        if o.clamp {
            for i in 0..<avatarCount { row[i] = cppMin(cppMax(row[i], 0.0), 1.0) }
        }
        if o.smoothMS > 0 && f > 0 {
            for i in 0..<avatarCount { row[i] = keep * smooth[i] + (1 - keep) * row[i] }
        }
        smooth = row
        // M/B/P: how far the lips must be shut in this frame, from the closures known by now.
        var e = 0.0
        if jaw >= 0 {
            let attack = 0.07, release = 0.05, t = (Double(f) + 0.5) / o.fps
            for k in 0..<t0.count {
                let up = cppMin(cppMax((t - (t0[k] - attack)) / attack, 0.0), 1.0)
                let down = cppMin(cppMax(((t1[k] + release) - t) / release, 0.0), 1.0)
                let x = cppMin(up, down)
                e = cppMax(e, x * x * (3 - 2 * x))
                let mid = cppMax(cppInt((t0[k] + t1[k]) / 2 * o.fps), 0)
                if mid == f || (last && mid > f) { e = 1 }      // at least one frame fully shut
            }
        }
        shut = row
        if e > 0 {
            for i in openers { shut[i] *= 1 - e }
            let lifted = shut[jaw] * (1 - 0.5 * e)
            shut[jaw] = lifted
            if close >= 0 { shut[close] = cppMax(shut[close], e * o.sealRatio * lifted) }
            for i in press where i >= 0 { shut[i] = cppMax(shut[i], 0.2 * e) }
        }
        for v in shut { frames.append(Float(v)) }
        framesMade += 1
    }

    private func advance(_ end: Bool) throws {
        if resample { convert(end) }
        makeMel(end)
        try makeFrames(end)
    }

    /// Seconds (from the stream's start) during which the lips must be shut (M/B/P). It shapes the frames
    /// made from now on, so it has to arrive before the sound about 0.3 s ahead of it does.
    public func addClosure(t0: Double, t1: Double) {
        self.t0.append(t0)
        self.t1.append(t1)
    }

    /// All the closures of a clip's closures JSON (as speechFromWav reads it). Returns how many.
    public func addClosuresJSON(path: String) throws -> Int {
        let before = t0.count
        try speechReadClosures(path, &t0, &t1)
        return t0.count - before
    }

    /// More sound. Returns the number of frames made so far, or -1 on failure.
    public func push(_ samples: [Float]) -> Int {
        samples.withUnsafeBufferPointer { push($0) }
    }

    public func push(_ samples: UnsafeBufferPointer<Float>) -> Int {
        if finished { return -1 }
        do {
            if resample {
                sound.append(contentsOf: samples)
                soundTotal += samples.count
            } else {
                for x in samples { add16k(Double(x)) }
            }
            try advance(false)
            return framesMade
        } catch {
            return -1
        }
    }

    /// No more sound will come: makes the frames the clip's end allows. Returns the number of frames in all.
    public func finish() throws -> Int {
        if finished { return framesMade }
        finished = true
        try advance(true)
        return framesMade
    }

    public var frameCount: Int { framesMade }

    /// Frames [first, first + count) that exist, in the avatar's order, one after the other.
    public func read(first: Int, count: Int) -> [Float] {
        if first < 0 || count <= 0 { return [] }
        let n = cppMin(count, framesMade - first)
        if n <= 0 { return [] }
        return Array(frames[(first * avatarCount)..<((first + n) * avatarCount)])
    }

    public var fps: Double { o.fps }

    /// Seconds of sound after a frame's own moment that must have arrived before the frame can be made.
    public var lookahead: Double {
        let c = melConfig
        // A frame's window is 16 mel frames from (at most one mel frame before) its own moment; the last of
        // them reaches half an FFT window further; resampling needs a few samples more.
        let seconds = (16.0 * Double(c.hop) + Double(c.nFFT) / 2.0) / c.sampleRate
        return seconds + (resample ? (half + 1) / rate : 0.0)
    }
}
