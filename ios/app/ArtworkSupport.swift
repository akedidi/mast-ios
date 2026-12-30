// SPDX-License-Identifier: AGPL-3.0-only
import Foundation
import CryptoKit

struct SteamArtworkItem: Decodable, Identifiable, Equatable {
    let id: Int
    let name: String
    let tiny_image: URL?
    let type: String
    let platforms: Platforms?
    struct Platforms: Decodable, Equatable { let windows: Bool? }
    var page: URL { URL(string: "https://store.steampowered.com/app/\(id)/")! }
}

enum ArtworkFailure: Error { case response, tooLarge, image, path }

enum ArtworkNames {
    static func normalized(_ name: String) -> String {
        name.folding(options: [.caseInsensitive, .diacriticInsensitive], locale: Locale(identifier: "en_US_POSIX"))
            .unicodeScalars.filter { CharacterSet.alphanumerics.contains($0) }.map(String.init).joined()
    }
    // Exact title only: do not turn a sequel, demo or edition into a different game.
    static func exact(_ name: String, in items: [SteamArtworkItem]) -> SteamArtworkItem? {
        let key = normalized(name)
        let found = items.filter { normalized($0.name) == key }
        return !key.isEmpty && found.count == 1 ? found[0] : nil
    }
    static func fileKey(_ id: String) -> String { SHA256.hash(data: Data(id.utf8)).map { String(format: "%02x", $0) }.joined() }
    static func executable(_ id: String, documents: URL) -> URL? {
        let windows = id.hasPrefix("@windows/")
        let relative = windows ? String(id.dropFirst(9)) : id
        guard !relative.isEmpty, !relative.hasPrefix("/"), !relative.split(separator: "/").contains("..") else { return nil }
        let root = documents.appendingPathComponent(windows ? "Windows" : "Programs").resolvingSymlinksInPath().standardizedFileURL
        let file = root.appendingPathComponent(relative).resolvingSymlinksInPath().standardizedFileURL
        return file.path.hasPrefix(root.path + "/") ? file : nil
    }
}

actor SteamArtworkService {
    private let session: URLSession
    init(session: URLSession? = nil) {
        let config = URLSessionConfiguration.ephemeral
        config.timeoutIntervalForRequest = 15; config.timeoutIntervalForResource = 25
        config.httpCookieAcceptPolicy = .never; config.httpShouldSetCookies = false
        self.session = session ?? URLSession(configuration: config)
    }
    static func allowedImage(_ url: URL) -> Bool {
        guard url.scheme == "https", url.user == nil, url.password == nil, url.port == nil, let host = url.host?.lowercased() else { return false }
        return ["steamstatic.com", "steampowered.com"].contains { host == $0 || host.hasSuffix("." + $0) }
    }
    private func bytes(_ url: URL, limit: Int) async throws -> Data {
        let (stream, response) = try await session.bytes(from: url)
        guard let response = response as? HTTPURLResponse, response.statusCode == 200,
              response.url?.scheme == "https", let final = response.url,
              final.host == "store.steampowered.com" || Self.allowedImage(final) else { throw ArtworkFailure.response }
        guard response.expectedContentLength <= limit else { throw ArtworkFailure.tooLarge }
        var data = Data(); data.reserveCapacity(min(limit, 256_000))
        for try await byte in stream {
            if data.count >= limit { throw ArtworkFailure.tooLarge }
            data.append(byte)
        }
        return data
    }
    func search(_ term: String, language: String) async throws -> [SteamArtworkItem] {
        let term = term.trimmingCharacters(in: .whitespacesAndNewlines)
        guard term.count >= 2, term.utf8.count <= 250 else { return [] }
        var url = URLComponents(string: "https://store.steampowered.com/api/storesearch/")!
        let language = ["fr": "french", "es": "spanish", "en": "english"][language] ?? "english"
        url.queryItems = [URLQueryItem(name: "term", value: term), URLQueryItem(name: "l", value: language), URLQueryItem(name: "cc", value: "FR")]
        struct Result: Decodable { let items: [SteamArtworkItem] }
        let result = try JSONDecoder().decode(Result.self, from: await bytes(url.url!, limit: 512_000))
        return Array(result.items.filter { $0.type == "app" && $0.id > 0 && $0.platforms?.windows == true }.prefix(20))
    }
    func image(for item: SteamArtworkItem) async throws -> Data {
        var url = URLComponents(string: "https://store.steampowered.com/api/appdetails")!
        url.queryItems = [URLQueryItem(name: "appids", value: String(item.id)), URLQueryItem(name: "filters", value: "basic")]
        struct Details: Decodable { let success: Bool; let data: Images? }
        struct Images: Decodable { let header_image: URL? }
        let details = try JSONDecoder().decode([String: Details].self, from: await bytes(url.url!, limit: 1_048_576))
        let header = details[String(item.id)].flatMap { $0.success ? $0.data?.header_image : nil }
        for image in [header, item.tiny_image].compactMap({ $0 }) where Self.allowedImage(image) {
            do { return try await bytes(image, limit: 8 * 1_048_576) }
            catch is CancellationError { throw CancellationError() }
            catch { continue }
        }
        throw ArtworkFailure.image
    }
}

// Read resource data only, never code. Written from the published PE resource
// directory and GRPICONDIR layouts; no Windows implementation is used.
// https://learn.microsoft.com/en-us/windows/win32/debug/pe-format#the-rsrc-section
// https://devblogs.microsoft.com/oldnewthing/20120720-00/?p=7083
enum ExecutableIcon {
    static func extract(_ url: URL) -> Data? {
        guard let file = try? FileHandle(forReadingFrom: url) else { return nil }
        defer { try? file.close() }
        func read(_ offset: Int, _ count: Int) -> Data? {
            guard offset >= 0, count > 0, count <= 16 * 1_048_576 else { return nil }
            do { try file.seek(toOffset: UInt64(offset)); let data = try file.read(upToCount: count); return data?.count == count ? data : nil } catch { return nil }
        }
        guard let dos = read(0, 64), dos.u16(0) == 0x5a4d, let pe = dos.u32(60), pe >= 64, pe < 16_777_216,
              let coff = read(pe, 24), coff.u32(0) == 0x4550, let sections = coff.u16(6), sections > 0, sections <= 96,
              let optionalSize = coff.u16(20), optionalSize <= 4096, let optional = read(pe + 24, optionalSize),
              let magic = optional.u16(0), magic == 0x20b || magic == 0x10b else { return nil }
        let directory = magic == 0x20b ? 112 : 96
        guard let rva = optional.u32(directory + 16), rva > 0, let size = optional.u32(directory + 20), size >= 16,
              let table = read(pe + 24 + optionalSize, sections * 40) else { return nil }
        func location(_ address: Int, count: Int) -> Int? {
            for i in 0..<sections {
                let at = i * 40
                guard let virtual = table.u32(at + 12), let rawSize = table.u32(at + 16), let raw = table.u32(at + 20) else { continue }
                if address >= virtual, count <= rawSize, address - virtual <= rawSize - count { return raw + address - virtual }
            }
            return nil
        }
        guard let base = location(rva, count: size), let resources = read(base, size) else { return nil }
        func entries(_ offset: Int) -> [(Int, Int, Bool)] {
            guard let named = resources.u16(offset + 12), let ids = resources.u16(offset + 14), named + ids <= 4096 else { return [] }
            return (0..<(named + ids)).compactMap { i in
                guard let id = resources.u32(offset + 16 + i * 8),
                      let value = resources.u32(offset + 20 + i * 8) else { return nil }
                // A group can have a string name (e.g. MAINICON). Traversal
                // needs its child, not the name; icon IDs themselves are numeric.
                return (id < 0x8000_0000 ? id : -1, value & 0x7fff_ffff, value & 0x8000_0000 != 0)
            }
        }
        func leaf(_ offset: Int, depth: Int = 0) -> Data? {
            guard depth <= 2 else { return nil }
            for (_, value, directory) in entries(offset) {
                if directory { if let data = leaf(value, depth: depth + 1) { return data } }
                else if let address = resources.u32(value), let count = resources.u32(value + 4), count <= 1_048_576,
                        let at = location(address, count: count), let data = read(at, count) { return data }
            }
            return nil
        }
        let types = entries(0)
        guard let groupType = types.first(where: { $0.0 == 14 && $0.2 }), let iconType = types.first(where: { $0.0 == 3 && $0.2 }),
              let group = leaf(groupType.1), group.u16(0) == 0, group.u16(2) == 1,
              let count = group.u16(4), count > 0, count <= 256, group.count >= 6 + count * 14 else { return nil }
        let ranked = (0..<count).sorted { a, b in
            let aw = Int(group[6 + a * 14]), bw = Int(group[6 + b * 14])
            return (aw == 0 ? 256 : aw) > (bw == 0 ? 256 : bw)
        }
        for i in ranked {
            let at = 6 + i * 14
            guard let id = group.u16(at + 12), let icon = entries(iconType.1).first(where: { $0.0 == id && $0.2 }),
                  let pixels = leaf(icon.1), let declared = group.u32(at + 8), pixels.count == declared else { continue }
            var ico = Data([0, 0, 1, 0, 1, 0]); ico.append(group[at..<(at + 12)])
            ico.append(contentsOf: [22, 0, 0, 0]); ico.append(pixels)
            return ico
        }
        return nil
    }
}

private extension Data {
    func u16(_ at: Int) -> Int? { guard at >= 0, at <= count - 2 else { return nil }; return Int(self[at]) | Int(self[at + 1]) << 8 }
    func u32(_ at: Int) -> Int? { guard let a = u16(at), let b = u16(at + 2) else { return nil }; return a | b << 16 }
}
