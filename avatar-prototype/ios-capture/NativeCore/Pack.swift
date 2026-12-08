// The "AVPK" array container (see avatarproto/pack.py), read and written in Swift.
// Part of the iPhone's own writing of the shared code (core/src/pack.h is the C++ one).
import Foundation

public struct CoreError: Error, CustomStringConvertible {
    public let message: String
    public init(_ message: String) { self.message = message }
    public var description: String { message }
}

public struct PackArray {
    public var type: Int        // 0 float32, 1 int32, 2 uint8
    public var shape: [Int]
    public var data: [UInt8]    // the values as they are in the file (little endian)

    public init(type: Int, shape: [Int], data: [UInt8]) {
        self.type = type
        self.shape = shape
        self.data = data
    }

    public var count: Int { shape.reduce(1, *) }

    /// The values as floats (a copy). Only for an array of type 0.
    public var floats: [Float] { PackArray.copy(data, count) }
    /// The values as 32-bit integers (a copy). Only for an array of type 1.
    public var ints32: [Int32] { PackArray.copy(data, count) }
    /// The values as Int (a copy). Only for an array of type 1.
    public var ints: [Int] { ints32.map { Int($0) } }
    public var bytes: [UInt8] { data }

    public static func floats(_ shape: [Int], _ values: [Float]) -> PackArray {
        PackArray(type: 0, shape: shape, data: values.withUnsafeBytes { Array($0) })
    }
    public static func ints(_ shape: [Int], _ values: [Int32]) -> PackArray {
        PackArray(type: 1, shape: shape, data: values.withUnsafeBytes { Array($0) })
    }
    public static func bytes(_ shape: [Int], _ values: [UInt8]) -> PackArray {
        PackArray(type: 2, shape: shape, data: values)
    }

    private static func copy<T>(_ data: [UInt8], _ count: Int) -> [T] {
        guard count > 0 else { return [] }
        return [T](unsafeUninitializedCapacity: count) { buffer, initialized in
            data.withUnsafeBytes { raw in
                _ = memcpy(buffer.baseAddress!, raw.baseAddress!, count * MemoryLayout<T>.stride)
            }
            initialized = count
        }
    }
}

public typealias Pack = [String: PackArray]

public func readPack(_ path: String) throws -> Pack {
    guard let f = fopen(path, "rb") else { throw CoreError("cannot open " + path) }
    defer { fclose(f) }
    func need(_ n: Int) throws -> [UInt8] {
        guard n > 0 else { return [] }
        var got = 0
        let out = [UInt8](unsafeUninitializedCapacity: n) { buffer, initialized in
            got = fread(buffer.baseAddress!, 1, n, f)
            initialized = got
        }
        if got != n { throw CoreError("truncated file: " + path) }
        return out
    }
    func u32(_ b: [UInt8], _ at: Int = 0) -> Int {
        Int(b[at]) | Int(b[at + 1]) << 8 | Int(b[at + 2]) << 16 | Int(b[at + 3]) << 24
    }
    let magic = try need(4)
    if magic != Array("AVPK".utf8) { throw CoreError("not a pack file: " + path) }
    let count = u32(try need(4))
    var out = Pack()
    for _ in 0..<count {
        let lenBytes = try need(2)
        let len = Int(lenBytes[0]) | Int(lenBytes[1]) << 8
        let name = String(decoding: try need(len), as: UTF8.self)
        let head = try need(2)
        let type = Int(head[0]), ndim = Int(head[1])
        let dims = try need(4 * ndim)
        let shape = (0..<ndim).map { u32(dims, 4 * $0) }
        let size = shape.reduce(1, *) * (type == 2 ? 1 : 4)
        out[name] = PackArray(type: type, shape: shape, data: try need(size))
    }
    return out
}

/// Writes the arrays in the order of their names' bytes, as the C++ writer does (std::map).
public func writePack(_ path: String, _ pack: Pack) throws {
    guard let f = fopen(path, "wb") else { throw CoreError("cannot write " + path) }
    defer { fclose(f) }
    func put(_ bytes: [UInt8]) {
        if !bytes.isEmpty { _ = bytes.withUnsafeBytes { fwrite($0.baseAddress!, 1, bytes.count, f) } }
    }
    func le32(_ v: Int) -> [UInt8] { [UInt8(v & 255), UInt8((v >> 8) & 255), UInt8((v >> 16) & 255), UInt8((v >> 24) & 255)] }
    put(Array("AVPK".utf8))
    put(le32(pack.count))
    let names = pack.keys.sorted { Array($0.utf8).lexicographicallyPrecedes(Array($1.utf8)) }
    for name in names {
        let a = pack[name]!
        let utf8 = Array(name.utf8)
        put([UInt8(utf8.count & 255), UInt8(utf8.count >> 8)])
        put(utf8)
        put([UInt8(a.type), UInt8(a.shape.count)])
        for s in a.shape { put(le32(s)) }
        put(a.data)
    }
}
