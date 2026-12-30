// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import CoreGraphics
import Foundation
import ImageIO

/// The icon that a Windows program has in its resources, as Explorer would show it: the first group of icons, and of those the largest.
/// The file can be anything, so each number in it is checked before it is used, and only the pieces that are needed are read.
public struct ProgramIcon {
    private let file: FileHandle
    private var sections: [(address: Int, size: Int, at: Int)] = []
    /// Where the tree of resources begins, in the file.
    private var tree = 0

    public static func image(of program: URL) -> CGImage? {
        guard let file = try? FileHandle(forReadingFrom: program) else { return nil }
        defer { try? file.close() }
        return ProgramIcon(file)?.largest()
    }

    private init?(_ file: FileHandle) {
        self.file = file
        guard let start = read(0, 64), start.prefix(2).elementsEqual([0x4D, 0x5A]) else { return nil }
        let header = Self.number(start, 60, 4)
        guard let head = read(header, 24), head.prefix(4).elementsEqual([0x50, 0x45, 0, 0]) else { return nil }
        let count = Self.number(head, 6, 2), optional = Self.number(head, 20, 2)
        guard count <= 96, let more = read(header + 24, optional), more.count >= 2 else { return nil }
        // The table of directories is 16 bytes further on in a 64-bit program. Resources are its third.
        let directories = Self.number(more, 0, 2) == 0x20B ? 112 : 96
        guard more.count >= directories + 24, let table = read(header + 24 + optional, count * 40) else { return nil }
        for i in 0..<count {
            sections.append((Self.number(table, i * 40 + 12, 4), Self.number(table, i * 40 + 16, 4), Self.number(table, i * 40 + 20, 4)))
        }
        let address = Self.number(more, directories + 16, 4)
        guard address != 0, let tree = place(address) else { return nil }
        self.tree = tree
    }

    private static func number(_ data: Data, _ at: Int, _ size: Int) -> Int { (0..<size).reduce(0) { $0 | Int(data[data.startIndex + at + $1]) << (8 * $1) } }

    /// So many bytes or none.
    private func read(_ at: Int, _ count: Int) -> Data? {
        guard at >= 0, count > 0, count <= 16 << 20, (try? file.seek(toOffset: UInt64(at))) != nil, let data = try? file.read(upToCount: count), data.count == count else { return nil }
        return data
    }

    /// Where an address of the loaded program is in its file.
    private func place(_ address: Int) -> Int? { sections.first { address >= $0.address && address - $0.address < $0.size }.map { $0.at + address - $0.address } }

    /// The entries of a folder in the tree: those with names first, whose number is `nil`.
    private func entries(_ folder: Int) -> [(id: Int?, to: Int)] {
        guard let head = read(tree + folder, 16) else { return [] }
        let count = Self.number(head, 12, 2) + Self.number(head, 14, 2)
        guard count > 0, count <= 4096, let all = read(tree + folder + 16, count * 8) else { return [] }
        return (0..<count).map { i in
            let id = Self.number(all, i * 8, 4)
            return (id & 0x8000_0000 == 0 ? id : nil, Self.number(all, i * 8 + 4, 4))
        }
    }

    /// The bytes of a resource, in the first of its languages.
    private func data(kind: Int, _ wanted: (Int?) -> Bool) -> Data? {
        let folder = 0x8000_0000
        guard let kinds = entries(0).first(where: { $0.id == kind }), kinds.to & folder != 0,
              let one = entries(kinds.to & ~folder).first(where: { wanted($0.id) }), one.to & folder != 0,
              let language = entries(one.to & ~folder).first, language.to & folder == 0,
              let entry = read(tree + language.to, 16), let at = place(Self.number(entry, 0, 4)) else { return nil }
        return read(at, Self.number(entry, 4, 4))
    }

    private func largest() -> CGImage? {
        // A group of icons is what an .ico file begins with, but it has the number of a resource where that has a place in the file.
        guard let group = data(kind: 14, { _ in true }), group.count >= 6 else { return nil }
        let count = min(Self.number(group, 4, 2), (group.count - 6) / 14)
        let all = (0..<count).map { i -> (width: Int, bits: Int, entry: Data, id: Int) in
            let at = 6 + i * 14, width = Self.number(group, at, 1)
            return (width == 0 ? 256 : width, Self.number(group, at + 6, 2), group.dropFirst(at).prefix(8), Self.number(group, at + 12, 2))
        }
        for one in all.sorted(by: { ($0.width, $0.bits) > ($1.width, $1.bits) }) {
            guard let picture = data(kind: 3, { $0 == one.id }) else { continue }
            var file = Data([0, 0, 1, 0, 1, 0]) + one.entry
            for number in [picture.count, 22] { withUnsafeBytes(of: UInt32(number).littleEndian) { file.append(contentsOf: $0) } }
            file.append(picture)
            if let source = CGImageSourceCreateWithData(file as CFData, nil), let image = CGImageSourceCreateImageAtIndex(source, 0, nil), image.width <= 1024, image.height <= 1024 { return image }
        }
        return nil
    }
}
