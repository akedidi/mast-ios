// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
import Foundation
struct Hive {
    var data = Data("MASTHIVE".utf8) + Data([1, 0, 0, 0, 0, 0, 0, 0])
    static let user = "\\Registry\\User\\S-1-5-21-1000-1000-1000-1001"
    static let machine = "\\Registry\\Machine\\Software"

    private static func bytes(_ n: UInt32) -> Data { withUnsafeBytes(of: n.littleEndian) { Data($0) } }
    private static func wide(_ s: String) -> Data { Data(s.utf16.flatMap { [UInt8($0 & 0xFF), UInt8($0 >> 8)] }) }

    mutating func add(kind: UInt32 = 2, _ path: String, _ name: String = "", type: UInt32 = 0, _ value: Data = Data(), at date: Date = Date(timeIntervalSince1970: 0)) {
        let time = UInt64((date.timeIntervalSince1970 + 11_644_473_600) * 10_000_000)
        var body = [kind, UInt32(path.utf16.count), UInt32(name.utf16.count), type, UInt32(value.count), 0, UInt32(time & 0xFFFF_FFFF), UInt32(time >> 32)].map(Self.bytes).reduce(Data(), +)
        body += Self.wide(path) + Self.wide(name) + value
        body += Data(count: (8 - body.count % 8) % 8)
        data += Self.bytes(UInt32(body.count + 8)) + Self.bytes(Registry.crc(body)) + body
    }
    mutating func text(_ path: String, _ name: String, _ value: String) { add(path, name, type: 1, Self.wide(value + "\0")) }
    mutating func number(_ path: String, _ name: String, _ value: UInt32, at date: Date = Date(timeIntervalSince1970: 0)) { add(path, name, type: 4, Self.bytes(value), at: date) }
}

