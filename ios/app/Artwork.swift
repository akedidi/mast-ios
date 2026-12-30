// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI
import UIKit
import ImageIO
import UniformTypeIdentifiers

struct ArtworkRecord: Codable {
    var source: String
    var title: String = ""
    var steamID: Int? = nil
    var hasImage = false
    var query: String? = nil
    var checkedAt: Double = 0
}

@MainActor final class LibraryArtwork: ObservableObject {
    static let shared = LibraryArtwork()
    @Published private(set) var records: [String: ArtworkRecord]
    @Published var automatic: Bool {
        didSet { defaults.set(automatic, forKey: "mast.artwork.automatic") }
    }
    let service: SteamArtworkService
    private let folder: URL
    private let defaults: UserDefaults
    private let images = NSCache<NSString, UIImage>()
    private var prepared = Set<String>()
    private var pending: [(String, String)] = []
    private var working = false
    private var versions: [String: Int] = [:]

    init(folder: URL? = nil, defaults: UserDefaults = .standard, service: SteamArtworkService = SteamArtworkService()) {
        self.folder = folder ?? FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("MastArtwork")
        self.defaults = defaults; self.service = service
        automatic = defaults.object(forKey: "mast.artwork.automatic") as? Bool ?? true
        records = (try? JSONDecoder().decode([String: ArtworkRecord].self, from: Data(contentsOf: self.folder.appendingPathComponent("index.json")))) ?? [:]
        images.totalCostLimit = 24 * 1_048_576
    }
    func image(_ id: String) -> UIImage? {
        guard records[id]?.hasImage == true else { return nil }
        if let image = images.object(forKey: id as NSString) { return image }
        guard let image = UIImage(contentsOfFile: imageURL(id).path) else { return nil }
        images.setObject(image, forKey: id as NSString, cost: Int(image.size.width * image.size.height * 4))
        return image
    }
    func source(_ id: String) -> String {
        switch records[id]?.source {
        case "steam": return L10n.format("Visuel Steam · {0}", records[id]?.title ?? "")
        case "custom": return L10n.text("Image personnelle")
        case "executable": return L10n.text("Icône du programme Windows")
        case "hidden": return L10n.text("Vignette masquée")
        default: return L10n.text("Aucune vignette")
        }
    }
    private func imageURL(_ id: String) -> URL { folder.appendingPathComponent(ArtworkNames.fileKey(id) + ".jpg") }
    private func persist() throws {
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        try JSONEncoder().encode(records).write(to: folder.appendingPathComponent("index.json"), options: .atomic)
    }
    static func thumbnail(_ data: Data) throws -> UIImage {
        guard data.count <= 20 * 1_048_576, let source = CGImageSourceCreateWithData(data as CFData, nil),
              let properties = CGImageSourceCopyPropertiesAtIndex(source, 0, nil) as? [CFString: Any],
              let width = properties[kCGImagePropertyPixelWidth] as? Int, let height = properties[kCGImagePropertyPixelHeight] as? Int,
              width > 0, height > 0, width <= 32768, height <= 32768, width * height <= 100_000_000,
              let cg = CGImageSourceCreateThumbnailAtIndex(source, 0, [kCGImageSourceCreateThumbnailFromImageAlways: true,
                    kCGImageSourceCreateThumbnailWithTransform: true, kCGImageSourceThumbnailMaxPixelSize: 1000] as CFDictionary) else {
            if let icon = legacyIcon(data) { return icon }
            throw ArtworkFailure.image
        }
        return UIImage(cgImage: cg)
    }
    // ImageIO accepts PNG icons but rejects some legacy DIB icon resources on
    // iOS. Decode their small, uncompressed bitmap and 1-bit transparency mask.
    // Layout: public BITMAPINFOHEADER / ICO specifications, no Windows code.
    private static func legacyIcon(_ data: Data) -> UIImage? {
        func number(_ at: Int, _ bytes: Int = 4) -> Int? {
            guard at >= 0, at <= data.count - bytes else { return nil }
            return (0..<bytes).reduce(0) { $0 | Int(data[at + $1]) << ($1 * 8) }
        }
        guard number(0, 2) == 0, number(2, 2) == 1, number(4, 2) == 1,
              let base = number(18), base >= 22, let size = number(14), size <= data.count - base,
              let header = number(base), [40, 108, 124].contains(header), let width = number(base + 4),
              let doubledHeight = number(base + 8), width > 0, width <= 256, doubledHeight > 0, doubledHeight <= 512, doubledHeight % 2 == 0,
              number(base + 12, 2) == 1, let bits = number(base + 14, 2), [1, 4, 8, 24, 32].contains(bits),
              number(base + 16) == 0, let used = number(base + 32) else { return nil }
        let height = doubledHeight / 2
        let colors = bits <= 8 ? (used == 0 ? 1 << bits : used) : 0
        guard colors <= 256, bits > 8 || colors <= 1 << bits else { return nil }
        let pixels = base + header + colors * 4
        let stride = ((width * bits + 31) / 32) * 4, maskStride = ((width + 31) / 32) * 4
        let mask = pixels + stride * height
        guard mask + maskStride * height <= base + size else { return nil }
        let hasAlpha = bits == 32 && (0..<height).contains { row in
            (0..<width).contains { data[pixels + row * stride + $0 * 4 + 3] != 0 }
        }
        var rgba = Data(repeating: 0, count: width * height * 4)
        for y in 0..<height {
            let sourceY = height - 1 - y
            for x in 0..<width {
                let at: Int
                if bits <= 8 {
                    let packed = data[pixels + sourceY * stride + x * bits / 8]
                    let index = Int(packed >> (8 - bits - (x * bits % 8))) & ((1 << bits) - 1)
                    guard index < colors else { return nil }; at = base + header + index * 4
                } else { at = pixels + sourceY * stride + x * bits / 8 }
                let transparent = data[mask + sourceY * maskStride + x / 8] & (0x80 >> (x % 8)) != 0
                let alpha: UInt8 = transparent ? 0 : hasAlpha ? data[at + 3] : 255
                let target = (y * width + x) * 4
                rgba[target] = data[at + 2]; rgba[target + 1] = data[at + 1]; rgba[target + 2] = data[at]; rgba[target + 3] = alpha
            }
        }
        guard let provider = CGDataProvider(data: rgba as CFData), let cg = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32,
              bytesPerRow: width * 4, space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.last.rawValue),
              provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent) else { return nil }
        return UIImage(cgImage: cg)
    }
    func set(_ data: Data, for id: String, record: ArtworkRecord) throws {
        let image = try Self.thumbnail(data)
        // Flatten transparency onto the library background before JPEG encoding.
        let format = UIGraphicsImageRendererFormat(); format.scale = 1; format.opaque = true
        let renderer = UIGraphicsImageRenderer(size: image.size, format: format)
        let jpg = renderer.image { context in
            UIColor(red: 0.095, green: 0.11, blue: 0.15, alpha: 1).setFill()
            context.fill(CGRect(origin: .zero, size: image.size)); image.draw(at: .zero)
        }.jpegData(compressionQuality: 0.86)
        guard let jpg else { throw ArtworkFailure.image }
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        try jpg.write(to: imageURL(id), options: .atomic)
        var record = record; record.hasImage = true
        let old = records[id]; records[id] = record
        do { try persist() } catch { records[id] = old; throw error }
        images.removeObject(forKey: id as NSString)
        versions[id, default: 0] += 1
    }
    func hide(_ id: String) throws {
        let old = records[id]; records[id] = ArtworkRecord(source: "hidden")
        do { try persist() } catch { records[id] = old; throw error }
        versions[id, default: 0] += 1; images.removeObject(forKey: id as NSString)
        try? FileManager.default.removeItem(at: imageURL(id))
    }
    func reset(_ game: LibraryGame) async throws {
        let old = records[game.id]; records[game.id] = nil
        do { try persist() } catch { records[game.id] = old; throw error }
        versions[game.id, default: 0] += 1; images.removeObject(forKey: game.id as NSString)
        try? FileManager.default.removeItem(at: imageURL(game.id))
        prepared = prepared.filter { !$0.hasPrefix(game.id + "|") }
        await prepare(game)
    }
    func prepare(_ game: LibraryGame) async {
        guard !game.test else { return }
        let key = game.id + "|" + game.name + "|" + game.kind + "|" + String(automatic)
        guard prepared.insert(key).inserted else { return }
        let version = versions[game.id, default: 0]
        if records[game.id] == nil {
            let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            if let file = ArtworkNames.executable(game.id, documents: documents) {
                let data = await Task.detached(priority: .utility) { ExecutableIcon.extract(file) }.value
                guard versions[game.id, default: 0] == version else { return }
                if let data { try? set(data, for: game.id, record: ArtworkRecord(source: "executable")) }
            }
        }
        let record = records[game.id]
        guard automatic, game.programKind == .game, !["steam", "custom", "hidden"].contains(record?.source ?? ""),
              record?.query != game.name || Date().timeIntervalSince1970 - (record?.checkedAt ?? 0) > 86_400 else { return }
        if !pending.contains(where: { $0.0 == game.id }) { pending.append((game.id, game.name)) }
        guard !working else { return }; working = true
        Task {
            while !pending.isEmpty {
                let (id, name) = pending.removeFirst()
                if automatic { await automaticImage(id: id, name: name) }
                if !pending.isEmpty { try? await Task.sleep(for: .seconds(1)) }
            }
            working = false
        }
    }
    private func automaticImage(id: String, name: String) async {
        guard !["steam", "custom", "hidden"].contains(records[id]?.source ?? "") else { return }
        let version = versions[id, default: 0]
        do {
            let items = try await service.search(name, language: L10n.language)
            guard automatic, versions[id, default: 0] == version else { return }
            if let item = ArtworkNames.exact(name, in: items) {
                let data = try await service.image(for: item)
                guard automatic, versions[id, default: 0] == version else { return }
                try set(data, for: id, record: ArtworkRecord(source: "steam", title: item.name, steamID: item.id, query: name, checkedAt: Date().timeIntervalSince1970))
            } else {
                var record = records[id] ?? ArtworkRecord(source: "missing")
                record.query = name; record.checkedAt = Date().timeIntervalSince1970
                records[id] = record; try? persist()
            }
        } catch {
            // Keep the local icon on network failure. No automatic retry loop.
        }
    }
    func select(_ item: SteamArtworkItem, for id: String) async throws {
        versions[id, default: 0] += 1
        let version = versions[id, default: 0]
        let data = try await service.image(for: item)
        guard versions[id, default: 0] == version else { throw CancellationError() }
        try set(data, for: id, record: ArtworkRecord(source: "steam", title: item.name, steamID: item.id))
    }
}

struct ProgramArtwork: View {
    let game: LibraryGame
    var cover = false
    @ObservedObject private var artwork = LibraryArtwork.shared
    var body: some View {
        GeometryReader { geometry in
            if let image = artwork.image(game.id) {
                if cover && artwork.records[game.id]?.source != "executable" {
                    Image(uiImage: image).resizable().scaledToFill().frame(width: geometry.size.width, height: geometry.size.height).clipped()
                } else {
                    Image(uiImage: image).resizable().scaledToFit().padding(cover ? 28 : 0).frame(width: geometry.size.width, height: geometry.size.height, alignment: cover ? .topTrailing : .center).opacity(cover ? 0.38 : 1)
                }
            } else {
                Image(systemName: game.programKind.icon).font(cover ? .system(size: 90) : .title2)
                    .foregroundStyle(cover ? Color.white.opacity(0.07) : .orange)
                    .padding(cover ? 20 : 0).frame(width: geometry.size.width, height: geometry.size.height, alignment: cover ? .topTrailing : .center)
            }
        }.accessibilityHidden(true)
            .task(id: game.id + "|" + game.name + "|" + game.kind + "|" + String(artwork.automatic)) { await artwork.prepare(game) }
    }
}

struct ArtworkPickerView: View {
    let game: LibraryGame
    @ObservedObject private var artwork = LibraryArtwork.shared
    @Environment(\.dismiss) private var dismiss
    @State private var query: String
    @State private var results: [SteamArtworkItem] = []
    @State private var searched = false
    @State private var busy = false
    @State private var importing = false
    @State private var error: String?
    init(game: LibraryGame) { self.game = game; _query = State(initialValue: game.name) }
    var body: some View {
        NavigationStack {
            List {
                Section {
                    ProgramArtwork(game: game).frame(height: 140)
                    Text(artwork.source(game.id)).font(.caption).foregroundStyle(.secondary)
                    if let id = artwork.records[game.id]?.steamID, let page = URL(string: "https://store.steampowered.com/app/\(id)/") {
                        Link(L10n.text("Voir la source sur Steam"), destination: page)
                    }
                    Button(L10n.text("Choisir une image dans Fichiers"), systemImage: "photo") { importing = true }.disabled(busy)
                    Button(L10n.text("Rechercher à nouveau automatiquement"), systemImage: "arrow.clockwise") {
                        run { try await artwork.reset(game) }
                    }.disabled(busy)
                    Button(L10n.text("Masquer la vignette"), systemImage: "eye.slash") {
                        do { try artwork.hide(game.id) } catch { self.error = L10n.text("Impossible d’enregistrer la vignette.") }
                    }.disabled(busy)
                } header: { Text(game.name) }
                Section {
                    TextField(L10n.text("Nom sur Steam"), text: $query).textInputAutocapitalization(.never).autocorrectionDisabled().submitLabel(.search).onSubmit { search() }
                    Button(L10n.text("Rechercher sur Steam"), systemImage: "magnifyingglass", action: search).disabled(busy || query.trimmingCharacters(in: .whitespacesAndNewlines).count < 2)
                    if busy { ProgressView() }
                    if let error { Text(error).font(.caption).foregroundStyle(.orange) }
                    if searched && results.isEmpty && !busy { Text(L10n.text("Aucun visuel trouvé. Essayez un autre nom ou choisissez une image.")).font(.subheadline).foregroundStyle(.secondary) }
                    ForEach(results) { item in
                        Button {
                            run { try await artwork.select(item, for: game.id); dismiss() }
                        } label: {
                            HStack { VStack(alignment: .leading, spacing: 5) { Text(item.name).foregroundStyle(.primary); Text(L10n.text("Utiliser ce visuel Steam")).font(.caption).foregroundStyle(.secondary) }; Spacer(); Image(systemName: "photo.badge.checkmark") }.padding(.vertical, 5)
                        }.disabled(busy)
                    }
                } header: { Text(L10n.text("Catalogue gratuit Steam")) } footer: {
                    Text(L10n.text("Sans compte ni clé API. Seul le nom recherché est envoyé à Steam. Les images restent disponibles hors connexion après téléchargement. Les visuels appartiennent à leurs ayants droit."))
                }
            }.navigationTitle(L10n.text("Vignette du programme")).navigationBarTitleDisplayMode(.inline)
                .toolbar { ToolbarItem(placement: .confirmationAction) { Button(L10n.text("Terminé")) { dismiss() } } }
        }.onReceive(NotificationCenter.default.publisher(for: Notification.Name("MastShellTestAction"))) { note in
            if note.userInfo?["action"] as? String == "artwork-search" { search() }
        }.fileImporter(isPresented: $importing, allowedContentTypes: [.image]) { result in
            switch result {
            case .failure: error = L10n.text("Impossible de lire cette image.")
            case .success(let url):
                run {
                    let data = try await Task.detached(priority: .utility) {
                        let access = url.startAccessingSecurityScopedResource()
                        defer { if access { url.stopAccessingSecurityScopedResource() } }
                        let size = try url.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? 0
                        guard size <= 20 * 1_048_576 else { throw ArtworkFailure.tooLarge }
                        let file = try FileHandle(forReadingFrom: url); defer { try? file.close() }
                        guard let data = try file.read(upToCount: 20 * 1_048_576 + 1), data.count <= 20 * 1_048_576 else { throw ArtworkFailure.tooLarge }
                        return data
                    }.value
                    try artwork.set(data, for: game.id, record: ArtworkRecord(source: "custom"))
                }
            }
        }
    }
    private func search() {
        guard !busy else { return }
        let term = query
        run { results = try await artwork.service.search(term, language: L10n.language); searched = true }
    }
    private func run(_ operation: @escaping @MainActor () async throws -> Void) {
        busy = true; error = nil
        Task { do { try await operation() } catch is CancellationError {} catch { self.error = L10n.text("Le visuel n’a pas pu être chargé. Vérifiez la connexion ou choisissez une autre image.") }; busy = false }
    }
}
