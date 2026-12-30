// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import CoreGraphics
import CryptoKit
import Foundation
import ImageIO
import UniformTypeIdentifiers

/// The pictures of games: the person's own, then Steam's from its cache on this Mac, then those from Steam's public addresses, which get
/// the game's number and nothing else. A game that has none of these has the icon of its program. What is loaded is kept small, in Mast's
/// caches.
public struct Pictures: Sendable {
    let places: Places
    /// Where Steam is installed.
    let installs: [URL]
    let server: URL?

    public static let steam = URL(string: "https://cdn.cloudflare.steamstatic.com/steam/apps")!
    /// The upright picture first, and then the wide one that older games have.
    static let names = ["library_600x900.jpg", "library_capsule.jpg", "header.jpg", "library_header.jpg"]
    /// The longer side of what is kept, in pixels.
    static let side = 450

    /// Without a server only what is on this Mac.
    public init(places: Places, installs: [URL], server: URL?) { self.places = places; self.installs = installs; self.server = server }

    static func isApp(_ app: String) -> Bool { UInt32(app) != nil && app.utf8.allSatisfy { (48...57).contains($0) } }

    /// The name of a game that isn't Steam's can have anything in it.
    private static func name(_ app: String) -> String { isApp(app) ? app : SHA256.hash(data: Data(app.utf8)).prefix(16).map { String(format: "%02x", $0) }.joined() }
    public func own(_ app: String) -> URL { places.ownPictures.appending(path: "\(Self.name(app)).jpg") }
    private func kept(_ app: String) -> URL { places.pictures.appending(path: "\(app).jpg") }
    private func absent(_ app: String) -> URL { places.pictures.appending(path: "\(app).none") }

    /// The file on this Mac, or nil.
    public func local(_ app: String) -> URL? {
        if Files.isFile(own(app)) { return own(app) }
        guard Self.isApp(app) else { return nil }
        for install in installs {
            let cache = install.appending(path: "appcache/librarycache"), folder = cache.appending(path: app)
            // By game, by game and picture, or all in one folder: as Steam has had it over the years.
            let folders = [folder] + Files.names(in: folder).map { folder.appending(path: $0) }.filter(Files.isFolder)
            for name in Self.names {
                for folder in folders where Files.isFile(folder.appending(path: name)) { return folder.appending(path: name) }
                if Files.isFile(cache.appending(path: "\(app)_\(name)")) { return cache.appending(path: "\(app)_\(name)") }
            }
        }
        return Files.isFile(kept(app)) ? kept(app) : nil
    }

    /// Loads a picture from Steam's server if there is none here. A game without one is asked about again after a week.
    public func load(_ app: String) async -> URL? {
        guard let server, Self.isApp(app) else { return nil }
        if let asked = try? FileManager.default.attributesOfItem(atPath: absent(app).path)[.modificationDate] as? Date, asked.timeIntervalSinceNow > -7 * 86400 { return nil }
        for name in ["library_600x900.jpg", "header.jpg"] {
            guard let (data, answer) = try? await Self.session.data(from: server.appending(path: "\(app)/\(name)")), let code = (answer as? HTTPURLResponse)?.statusCode else { return nil }
            if code == 200, data.count < 8 << 20, let image = Self.small(CGImageSourceCreateWithData(data as CFData, nil), Self.side), (try? Self.write(image, to: kept(app))) != nil {
                return kept(app)
            }
            guard code == 200 || code == 404 || code == 403 else { return nil }
        }
        _ = try? Files.write(Data(), to: absent(app))
        return nil
    }

    /// The icon of a game's program, for a game without a picture. It is looked for once, and again after a week if there was none.
    public func icon(of game: Game) -> URL? {
        let kept = places.pictures.appending(path: "\(Self.name(game.app)).icon.png"), absent = places.pictures.appending(path: "\(Self.name(game.app)).icon.none")
        if Files.isFile(kept) { return kept }
        // A game on a drive that isn't there, or in a folder that macOS keeps from the app, has one all the same.
        guard (try? FileManager.default.contentsOfDirectory(atPath: game.folder.path)) != nil else { return nil }
        if let asked = try? FileManager.default.attributesOfItem(atPath: absent.path)[.modificationDate] as? Date, asked.timeIntervalSinceNow > -7 * 86400 { return nil }
        // Not every program has an icon: that of a game can be in the small one that starts the large one. But what a person added can lie
        // among other things, as in Downloads, whose icons aren't its own.
        let given = [game.program].compactMap { $0 }
        for program in given + (game.store == nil && !given.isEmpty ? [] : Self.likely(game).prefix(6)) {
            if let image = ProgramIcon.image(of: game.folder.appending(path: program)), (try? Self.write(image, to: kept, as: .png)) != nil { return kept }
        }
        _ = try? Files.write(Data(), to: absent)
        return nil
    }

    /// The programs of a game that may have its icon: those named like it first, as `cs2.exe` for Counter-Strike 2, and then the largest.
    private static func likely(_ game: Game) -> [String] {
        func plain(_ text: String) -> String { String(text.lowercased().filter { $0.isLetter || $0.isNumber }) }
        let first = game.name.split { !($0.isLetter || $0.isNumber) }.compactMap(\.first)
        let names = [plain(game.name), plain(game.folder.lastPathComponent)].filter { !$0.isEmpty }, short = first.count > 1 ? plain(String(first)) : ""
        let others = ["start_protected", "physx", "console", "server", "editor"]
        let all = Stores.programs(in: game.folder).map { path in
            let file = (path as NSString).lastPathComponent.lowercased(), name = plain((file as NSString).deletingPathExtension)
            return (path: path, like: name == short || names.contains { name.count > 2 && (name.hasPrefix($0) || $0.hasPrefix(name)) }, other: others.contains { file.contains($0) })
        }
        return all.filter { $0.like && !$0.other }.map(\.path) + all.filter { !$0.like && !$0.other }.map(\.path)
    }

    /// No cookies and nothing kept, and no more than a few at a time.
    private static let session: URLSession = {
        let plan = URLSessionConfiguration.ephemeral
        plan.httpShouldSetCookies = false
        plan.httpCookieAcceptPolicy = .never
        plan.urlCache = nil
        plan.httpMaximumConnectionsPerHost = 4
        plan.timeoutIntervalForRequest = 15
        plan.httpAdditionalHeaders = ["User-Agent": "Mast"]
        return URLSession(configuration: plan)
    }()

    /// A picture in the size that it is shown in. A large one isn't unpacked whole for that.
    public static func image(_ url: URL, side: Int) -> CGImage? { small(CGImageSourceCreateWithURL(url as CFURL, nil), side) }

    private static func small(_ source: CGImageSource?, _ side: Int) -> CGImage? {
        guard let source else { return nil }
        return CGImageSourceCreateThumbnailAtIndex(source, 0, [
            kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceShouldCacheImmediately: true, kCGImageSourceThumbnailMaxPixelSize: side,
        ] as CFDictionary)
    }

    private static func write(_ image: CGImage, to url: URL, as type: UTType = .jpeg) throws {
        let data = NSMutableData()
        guard let to = CGImageDestinationCreateWithData(data, type.identifier as CFString, 1, nil) else { throw CocoaError(.fileWriteUnknown) }
        CGImageDestinationAddImage(to, image, [kCGImageDestinationLossyCompressionQuality: 0.8] as CFDictionary)
        guard CGImageDestinationFinalize(to) else { throw CocoaError(.fileWriteUnknown) }
        try Files.write(data as Data, to: url)
    }

    /// Keeps a small copy of a picture that the person chose. The file itself isn't needed afterwards.
    public func choose(_ picture: URL, for app: String) throws {
        guard let image = Self.image(picture, side: Self.side) else { throw CocoaError(.fileReadCorruptFile) }
        try Self.write(image, to: own(app))
    }
    public func forgetOwn(_ app: String) throws {
        if Files.isFile(own(app)) { try FileManager.default.removeItem(at: own(app)) }
    }

    // What was loaded.

    private var loaded: [URL] { Files.names(in: places.pictures).filter { $0.hasSuffix(".jpg") || $0.hasSuffix(".png") || $0.hasSuffix(".none") }.map { places.pictures.appending(path: $0) } }
    public func size() -> Int64 { loaded.reduce(0) { $0 + ShaderCaches.size($1) } }
    public func clear() { for url in loaded { try? FileManager.default.removeItem(at: url) } }

    /// Once at a start: the oldest go when there is too much.
    public func tidy(room: Int = 64 << 20) {
        var all = loaded.map { url in (url, ShaderCaches.size(url), (try? FileManager.default.attributesOfItem(atPath: url.path)[.modificationDate] as? Date) ?? .distantPast) }
        var total = all.reduce(0) { $0 + $1.1 }
        guard total > room else { return }
        all.sort { $0.2 < $1.2 }
        for (url, size, _) in all where total > room / 4 * 3 { if (try? FileManager.default.removeItem(at: url)) != nil { total -= size } }
    }
}
