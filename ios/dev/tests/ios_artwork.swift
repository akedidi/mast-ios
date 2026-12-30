// SPDX-License-Identifier: AGPL-3.0-only
import Foundation
import UIKit
import ImageIO

enum ArtworkChecks {
    @MainActor static func run() async throws -> [String: Any] {
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent("mast-artwork-" + UUID().uuidString)
        try fm.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: root) }
        let suite = "mast.artwork.tests." + UUID().uuidString
        let defaults = UserDefaults(suiteName: suite)!
        defer { defaults.removePersistentDomain(forName: suite) }
        defaults.set(false, forKey: "mast.artwork.automatic")
        let store = LibraryArtwork(folder: root.appendingPathComponent("art"), defaults: defaults)
        let id = "Apps/é😀/notes.exe"
        let format = UIGraphicsImageRendererFormat(); format.scale = 1
        let image = UIGraphicsImageRenderer(size: CGSize(width: 64, height: 64), format: format).image { context in
            UIColor.systemTeal.setFill(); context.fill(CGRect(x: 0, y: 0, width: 64, height: 64))
        }
        let png = image.pngData()!
        try store.set(png, for: id, record: ArtworkRecord(source: "custom"))
        let reloaded = LibraryArtwork(folder: root.appendingPathComponent("art"), defaults: defaults)
        precondition(reloaded.records[id]?.source == "custom" && reloaded.image(id) != nil)
        precondition(reloaded.image(id)!.size == CGSize(width: 64, height: 64))
        precondition(!reloaded.automatic)
        reloaded.automatic = true
        precondition(LibraryArtwork(folder: root, defaults: defaults).automatic)
        let program = LibraryGame(id: id, name: "Custom game", test: false, lastPlayed: 0, profile: false, kind: "game", hidden: false)
        await reloaded.prepare(program)
        precondition(reloaded.records[id]?.source == "custom")
        try reloaded.hide(id)
        precondition(LibraryArtwork(folder: root.appendingPathComponent("art"), defaults: defaults).image(id) == nil)
        precondition(LibraryArtwork(folder: root.appendingPathComponent("art"), defaults: defaults).records[id]?.source == "hidden")
        do { try store.set(Data("not an image".utf8), for: "invalid", record: ArtworkRecord(source: "custom")); preconditionFailure("Invalid image accepted") } catch {}
        precondition(store.records["invalid"] == nil)
        precondition(ArtworkNames.executable("../../outside.exe", documents: root) == nil)
        precondition(ArtworkNames.executable("@windows/../../outside.exe", documents: root) == nil)
        precondition(ArtworkNames.executable("@windows/drive_c/Program Files/a.exe", documents: root)?.path == root.appendingPathComponent("Windows/drive_c/Program Files/a.exe").path)
        precondition(ArtworkNames.fileKey(id).count == 64 && ArtworkNames.fileKey(id) != ArtworkNames.fileKey(id + "2"))
        let json = Data(#"[{"id":1,"name":"CONTROL Resonant","tiny_image":null,"type":"app","platforms":{"windows":true}},{"id":2,"name":"CONTROL Ultimate Edition","tiny_image":null,"type":"app","platforms":{"windows":true}}]"#.utf8)
        let items = try JSONDecoder().decode([SteamArtworkItem].self, from: json)
        precondition(ArtworkNames.exact("Control Resonant", in: items)?.id == 1)
        precondition(ArtworkNames.exact("Control", in: items) == nil)
        precondition(ArtworkNames.exact("CONTROL Resonant Demo", in: items) == nil)
        precondition(ArtworkNames.exact("CONTROL Resonant", in: items + [items[0]]) == nil)
        precondition(SteamArtworkService.allowedImage(URL(string: "https://shared.akamai.steamstatic.com/cover.jpg")!))
        for bad in ["http://steamstatic.com/a", "https://steamstatic.com.attacker.test/a", "https://evilsteamstatic.com/a", "https://u:p@steamstatic.com/a", "https://steamstatic.com:123/a"] { precondition(!SteamArtworkService.allowedImage(URL(string: bad)!)) }
        // Synthetic resource-only PE: PNG and legacy 32-bit DIB icons. No code.
        let exe = root.appendingPathComponent("icon.exe")
        try fixture(png).write(to: exe)
        let ico = ExecutableIcon.extract(exe)!
        let decodedPNG: UIImage
        do { decodedPNG = try LibraryArtwork.thumbnail(ico) }
        catch { throw NSError(domain: "PNG icon: \(String(describing: CGImageSourceCreateWithData(ico as CFData, nil))) / \(CGImageSourceCopyTypeIdentifiers())", code: 1) }
        precondition(decodedPNG.size == CGSize(width: 64, height: 64))
        var named = fixture(png)
        put(&named, 0x200 + 0x20 + 12, 1, bytes: 2); put(&named, 0x200 + 0x20 + 14, 0, bytes: 2)
        put(&named, 0x230, 0x8000_0120)
        put(&named, 0x320, 4, bytes: 2)
        for (i, character) in "MAIN".utf16.enumerated() { put(&named, 0x322 + i * 2, Int(character), bytes: 2) }
        try named.write(to: exe); precondition(ExecutableIcon.extract(exe) == ico)
        var dib = Data(repeating: 0, count: 40 + 16 + 8)
        put(&dib, 0, 40); put(&dib, 4, 2); put(&dib, 8, 4)
        put(&dib, 12, 1, bytes: 2); put(&dib, 14, 32, bytes: 2)
        for n in 0..<4 { dib.replaceSubrange((40 + n * 4)..<(44 + n * 4), with: [20, 130, 240, 255]) }
        try fixture(dib, width: 2).write(to: exe)
        let decodedDIB: UIImage
        do { decodedDIB = try LibraryArtwork.thumbnail(ExecutableIcon.extract(exe)!) }
        catch { throw NSError(domain: "DIB icon", code: 2) }
        precondition(decodedDIB.size == CGSize(width: 2, height: 2))
        let original = fixture(png)
        for count in [0, 1, 63, 64, 127, 151, 200, 511, 550, original.count - 1] {
            try original.prefix(count).write(to: exe); precondition(ExecutableIcon.extract(exe) == nil)
        }
        var malformed = original; put(&malformed, 0x200 + 0xb0, 0xffff_ffff)
        try malformed.write(to: exe); precondition(ExecutableIcon.extract(exe) == nil)
        return ["passed": true, "scope": "Offline image persistence, hide/reopen, thumbnail sizes, corrupt images, exact-title/ambiguity rules, HTTPS host validation, path isolation, synthetic PE PNG/DIB icons and truncated resources"]
    }
    static func put(_ data: inout Data, _ at: Int, _ value: Int, bytes: Int = 4) {
        for i in 0..<bytes { data[at + i] = UInt8(truncatingIfNeeded: value >> (i * 8)) }
    }
    static func fixture(_ pixels: Data, width: Int = 64) -> Data {
        let size = 0x140 + pixels.count
        var pe = Data(repeating: 0, count: 0x200 + size)
        put(&pe, 0, 0x5a4d, bytes: 2); put(&pe, 60, 0x80)
        put(&pe, 0x80, 0x4550); put(&pe, 0x86, 1, bytes: 2); put(&pe, 0x94, 240, bytes: 2)
        put(&pe, 0x98, 0x20b, bytes: 2); put(&pe, 0x98 + 128, 0x1000); put(&pe, 0x98 + 132, size)
        let section = 0x98 + 240
        put(&pe, section + 12, 0x1000); put(&pe, section + 16, size); put(&pe, section + 20, 0x200)
        func node(_ at: Int, _ pairs: [(Int, Int)]) {
            put(&pe, 0x200 + at + 14, pairs.count, bytes: 2)
            for (i, entry) in pairs.enumerated() { put(&pe, 0x200 + at + 16 + i * 8, entry.0); put(&pe, 0x200 + at + 20 + i * 8, entry.1) }
        }
        node(0, [(3, 0x8000_0040), (14, 0x8000_0020)])
        node(0x20, [(1, 0x8000_0060)]); node(0x40, [(7, 0x8000_0080)])
        node(0x60, [(1033, 0xa0)]); node(0x80, [(1033, 0xb0)])
        put(&pe, 0x2a0, 0x1100); put(&pe, 0x2a4, 20)
        put(&pe, 0x2b0, 0x1140); put(&pe, 0x2b4, pixels.count)
        put(&pe, 0x302, 1, bytes: 2); put(&pe, 0x304, 1, bytes: 2)
        pe[0x306] = UInt8(width); pe[0x307] = UInt8(width)
        put(&pe, 0x30a, 1, bytes: 2); put(&pe, 0x30c, 32, bytes: 2)
        put(&pe, 0x30e, pixels.count); put(&pe, 0x312, 7, bytes: 2)
        pe.replaceSubrange(0x340..<(0x340 + pixels.count), with: pixels)
        return pe
    }
}
