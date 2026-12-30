// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import CoreGraphics
import Foundation
import ImageIO
import Testing
@testable import MastKit

@Suite struct PicturesTests {
    static func picture(_ width: Int, _ height: Int) throws -> Data {
        let space = CGColorSpace(name: CGColorSpace.sRGB)!
        let context = try #require(CGContext(data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 0, space: space, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue))
        context.setFillColor(CGColor(red: 0.2, green: 0.4, blue: 0.8, alpha: 1))
        context.fill(CGRect(x: 0, y: 0, width: width, height: height))
        let data = NSMutableData(), to = try #require(CGImageDestinationCreateWithData(data, "public.jpeg" as CFString, 1, nil))
        CGImageDestinationAddImage(to, try #require(context.makeImage()), nil)
        #expect(CGImageDestinationFinalize(to))
        return data as Data
    }

    @Test func takesSteamsOwnInEachOfItsLayouts() throws {
        let stand = try Stand(), data = try Self.picture(60, 90), cache = "Steam/appcache/librarycache"
        for path in ["10/library_600x900.jpg", "20_library_600x900.jpg", "30/0a1b2c/library_600x900.jpg", "40/header.jpg", "10/header.jpg"] { try stand.file("\(cache)/\(path)", data) }
        let pictures = Pictures(places: stand.places, installs: [stand.root.appending(path: "Steam")], server: nil)
        let found = ["10", "20", "30", "40", "50", "../10"].map { pictures.local($0)?.path.components(separatedBy: "librarycache/").last }
        #expect(found == ["10/library_600x900.jpg", "20_library_600x900.jpg", "30/0a1b2c/library_600x900.jpg", "40/header.jpg", nil, nil])
    }

    @Test func loadsWhatIsMissingOnceAndKeepsItSmall() async throws {
        let stand = try Stand(), server = try await Server()
        let base = server.page("/apps", Data())
        server.page("/apps/10/library_600x900.jpg", try Self.picture(600, 900))
        server.page("/apps/20/header.jpg", try Self.picture(460, 215))
        server.page("/apps/40/library_600x900.jpg", Data("<html>".utf8))
        server.page("/apps/50/library_600x900.jpg", Data(), code: 500)
        let pictures = Pictures(places: stand.places, installs: [], server: base)
        let ten = try #require(await pictures.load("10")), image = try #require(Pictures.image(ten, side: 4000))
        #expect(image.width == 300 && image.height == 450 && pictures.local("10") == ten)
        #expect(await pictures.load("20") != nil)
        // None there: it isn't asked for again soon. A server in trouble is.
        for app in ["30", "40", "50"] { #expect(await pictures.load(app) == nil) }
        #expect(Files.names(in: stand.places.pictures) == ["10.jpg", "20.jpg", "30.none", "40.none"])
        server.page("/apps/30/library_600x900.jpg", try Self.picture(600, 900))
        #expect(await pictures.load("30") == nil)
        #expect(await Pictures(places: stand.places, installs: [], server: nil).load("60") == nil)
        #expect(pictures.size() > 0)
        pictures.tidy(room: 1)
        #expect(!Files.names(in: stand.places.pictures).contains("10.jpg"))
    }

    @Test func thePersonsOwnComesFirstAndStays() throws {
        let stand = try Stand(), mine = try stand.file("mine.png", try Self.picture(1200, 1800))
        try stand.file("Steam/appcache/librarycache/10/library_600x900.jpg", try Self.picture(60, 90))
        let pictures = Pictures(places: stand.places, installs: [stand.root.appending(path: "Steam")], server: nil)
        try pictures.choose(mine, for: "10")
        #expect(pictures.local("10") == pictures.own("10") && Pictures.image(pictures.own("10"), side: 9999)?.height == 450)
        pictures.clear()
        #expect(pictures.local("10") == pictures.own("10"))
        #expect(throws: (any Error).self) { try pictures.choose(stand.file("text.png", "no picture"), for: "20") }
        try pictures.forgetOwn("10")
        #expect(pictures.local("10")?.path.contains("librarycache") == true)
    }
}

@Suite struct ProgramIconTests {
    static func bytes(_ numbers: (Int, Int)...) -> Data { numbers.reduce(into: Data()) { data, n in for i in 0..<n.1 { data.append(UInt8(truncatingIfNeeded: n.0 >> (8 * i))) } } }

    /// 32-bit pixels of one colour, as icons had them before PNG: from the bottom up, twice as high for the mask behind them.
    static func bitmap(_ side: Int) -> Data {
        let mask = (side + 31) / 32 * 4 * side
        return bytes((40, 4), (side, 4), (side * 2, 4), (1, 2), (32, 2), (0, 4), (side * side * 4 + mask, 4), (0, 16))
            + Data((0..<side * side).flatMap { _ in [0x20, 0x40, 0xE0, 0xFF] as [UInt8] }) + Data(count: mask)
    }

    /// A program with nothing but a group of icons in it.
    static func program(_ icons: [(side: Int, data: Data)], wide: Bool = true) -> Data {
        let folder = 0x8000_0000, address = 0x1000, at = 512
        func head(_ count: Int) -> Data { Data(count: 12) + bytes((0, 2), (count, 2)) }
        // The folder of kinds, that of icons, that of groups, and one language for each of them.
        let kinds = 0, iconsAt = 32, groupsAt = iconsAt + 16 + 8 * icons.count, languages = groupsAt + 24, entries = languages + 24 * (icons.count + 1)
        var place = entries + 16 * (icons.count + 1), tree = Data(), data = Data()
        let group = bytes((0, 2), (1, 2), (icons.count, 2)) + icons.enumerated().reduce(into: Data()) { $0 += bytes((($1.element.side) & 255, 1), ($1.element.side & 255, 1), (0, 2), (1, 2), (32, 2), ($1.element.data.count, 4), ($1.offset + 1, 2)) }
        let all = icons.map(\.data) + [group]
        tree += head(2) + bytes((3, 4), (iconsAt | folder, 4), (14, 4), (groupsAt | folder, 4))
        tree += head(icons.count) + icons.indices.reduce(into: Data()) { $0 += bytes(($1 + 1, 4), ((languages + 24 * $1) | folder, 4)) }
        tree += head(1) + bytes((101, 4), ((languages + 24 * icons.count) | folder, 4))
        for i in all.indices { tree += head(1) + bytes((1033, 4), (entries + 16 * i, 4)) }
        for one in all { tree += bytes((address + place, 4), (one.count, 4), (0, 8)); place += one.count; data += one }
        #expect(kinds == 0 && tree.count == entries + 16 * all.count)
        tree += data
        let directories = wide ? 112 : 96, optional = directories + 128
        var file = Data([0x4D, 0x5A]) + Data(count: 58) + bytes((64, 4)) + Data([0x50, 0x45, 0, 0])
        file += bytes((wide ? 0x8664 : 0x14C, 2), (1, 2), (0, 12), (optional, 2), (2, 2))
        file += bytes((wide ? 0x20B : 0x10B, 2)) + Data(count: directories + 14) + bytes((address, 4), (tree.count, 4)) + Data(count: 104)
        file += Data(".rsrc".utf8) + Data(count: 3) + bytes((tree.count, 4), (address, 4), (tree.count, 4), (at, 4), (0, 16))
        return file + Data(count: at - file.count) + tree
    }

    @Test(arguments: [true, false]) func takesTheLargestOfTheFirstGroup(wide: Bool) throws {
        let stand = try Stand()
        let some = try stand.file("some.exe", Self.program([(16, Self.bitmap(16)), (48, Self.bitmap(48)), (32, Self.bitmap(32))], wide: wide))
        let image = try #require(ProgramIcon.image(of: some))
        #expect(image.width == 48 && image.height == 48)
        // 256 is written as 0, and such a one is a PNG.
        let png = NSMutableData(), to = try #require(CGImageDestinationCreateWithData(png, "public.png" as CFString, 1, nil))
        CGImageDestinationAddImage(to, try #require(CGImageSourceCreateImageAtIndex(CGImageSourceCreateWithData(PicturesTests.picture(256, 256) as CFData, nil)!, 0, nil)), nil)
        #expect(CGImageDestinationFinalize(to))
        #expect(ProgramIcon.image(of: try stand.file("large.exe", Self.program([(48, Self.bitmap(48)), (256, png as Data)], wide: wide)))?.width == 256)
        // The next one if the largest can't be read.
        #expect(ProgramIcon.image(of: try stand.file("part.exe", Self.program([(48, Data("nothing".utf8)), (32, Self.bitmap(32))], wide: wide)))?.width == 32)
    }

    @Test func anythingElseIsNoIcon() throws {
        let stand = try Stand(), good = Self.program([(32, Self.bitmap(32))])
        for (i, bad) in [Data(), Data("MZ".utf8), Data("MZ".utf8) + Data(repeating: 0xFF, count: 600), Self.program([]), good.prefix(700)].enumerated() {
            #expect(ProgramIcon.image(of: try stand.file("\(i).exe", bad)) == nil)
        }
        #expect(ProgramIcon.image(of: stand.root) == nil && ProgramIcon.image(of: stand.root.appending(path: "none.exe")) == nil)
        // Wrong numbers anywhere in the headers and the tree: it says no or gives an icon, and doesn't stop.
        for at in 0..<700 { var bad = good; for i in 0..<4 { bad[at + i] = 0xFF }; _ = ProgramIcon.image(of: try stand.file("bad.exe", bad)) }
        for at in 512..<700 { var bad = good; bad[at] = 0x80; _ = ProgramIcon.image(of: try stand.file("bad.exe", bad)) }
    }

    @Test func aGameWithoutAPictureHasTheIconOfItsProgram() throws {
        let stand = try Stand(), pictures = Pictures(places: stand.places, installs: [], server: nil)
        func game(_ app: String, _ folder: String, _ program: String? = nil) -> Game { Game(app: app, name: folder, folder: stand.root.appending(path: folder), size: 0, state: .installed, store: nil, program: program) }
        // The large one has none, and the installer's isn't the game's.
        try stand.file("Isle/Isle.exe", Self.program([(32, Self.bitmap(32))]))
        try stand.file("Isle/bin/Isle-Shipping.exe", Data("MZ".utf8) + Data(count: 100_000))
        try stand.file("Isle/setup.exe", Self.program([(64, Self.bitmap(64))]) + Data(count: 200_000))
        let isle = try #require(pictures.icon(of: game("own-isle", "Isle")))
        #expect(Pictures.image(isle, side: 999)?.width == 32 && pictures.local("own-isle") == nil)
        // What the store says comes first.
        #expect(pictures.icon(of: game("own-other", "Isle", "setup.exe")).flatMap { Pictures.image($0, side: 999) }?.width == 64)
        #expect(pictures.size() > 0)
        // What a person added by itself takes nothing from what lies beside it.
        try stand.file("Isle/tool.exe", "MZ")
        #expect(pictures.icon(of: game("own-tool", "Isle", "tool.exe")) == nil)
        pictures.clear()
        // Of several, the one that is named like the game.
        try stand.file("Deep Blue 2/tools/shaders.exe", Self.program([(48, Self.bitmap(48))]) + Data(count: 100_000))
        try stand.file("Deep Blue 2/bin/db2.exe", Self.program([(16, Self.bitmap(16))]))
        #expect(pictures.icon(of: game("40", "Deep Blue 2")).flatMap { Pictures.image($0, side: 999) }?.width == 16)
        pictures.clear()
        // None there: it isn't looked for again soon. A game that isn't there now is.
        try stand.file("Plain/Plain.exe", "MZ")
        #expect(pictures.icon(of: game("20", "Plain")) == nil && pictures.icon(of: game("30", "Gone")) == nil)
        #expect(Files.names(in: stand.places.pictures).filter { $0.hasSuffix(".none") } == ["20.icon.none"])
        pictures.clear()
        #expect(Files.names(in: stand.places.pictures).isEmpty)
    }
}

@Suite struct ReportTests {
    @Test func leavesThePersonOut() throws {
        #expect(Cleaner(home: "/Users/kim", user: "kim", others: []).clean("/Users/kim/Library kim Kimono Kim-x") == "~/Library … Kimono …-x")
        let stand = try Stand()
        try stand.file("Support/choices.conf", "choices 1\nlibrary \(NSHomeDirectory())/Games\n")
        let text = Report.text(app: "0.1", framework: nil, places: stand.places)
        #expect(text.contains("library ~/Games") && !text.contains(NSHomeDirectory()) && text.contains("== macOS"))
    }
}
