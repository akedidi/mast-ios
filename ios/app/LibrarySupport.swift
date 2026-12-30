// SPDX-License-Identifier: AGPL-3.0-only
import Foundation
import CoreGraphics

enum UpscalingProfile: String, CaseIterable, Identifiable {
    case performance, balanced, quality
    var id: String { rawValue }
    var ratio: Double { switch self { case .performance: return 2; case .balanced: return 1.7; case .quality: return 1.5 } }
    var scale: Double { 1 / ratio }
    var title: String { switch self { case .performance: return L10n.text("Performance"); case .balanced: return L10n.text("Équilibré"); case .quality: return L10n.text("Qualité") } }
    var icon: String { switch self { case .performance: return "speedometer"; case .balanced: return "scale.3d"; case .quality: return "sparkles" } }
    static func matching(_ scale: Double) -> Self? { allCases.first { abs($0.scale - scale) < 0.0005 } }
    static func dimension(_ output: Int, scale: Double) -> Int {
        let bounded = scale.isFinite ? min(1, max(0.5, scale)) : 2.0 / 3
        return max(2, Int((Double(output) * bounded).rounded(.toNearestOrEven)) & ~1)
    }
}

enum ProgramKind: String, CaseIterable, Identifiable {
    case application, game, installer
    var id: String { rawValue }
    var title: String { switch self { case .application: return L10n.text("Application"); case .game: return L10n.text("Jeu"); case .installer: return L10n.text("Installateur") } }
    var icon: String { switch self { case .application: return "macwindow"; case .game: return "gamecontroller.fill"; case .installer: return "shippingbox" } }
    static func suggested(for path: String) -> Self {
        let name = URL(fileURLWithPath: path).deletingPathExtension().lastPathComponent.lowercased()
        if name == "controlresonant" { return .game }
        if name.hasPrefix("setup") || name.hasPrefix("install") { return .installer }
        return .application
    }
}

enum LaunchArguments {
    // Small explicit grammar: whitespace separates arguments, double quotes
    // group them. Backslashes stay literal, including Windows paths.
    static func parse(_ text: String) throws -> [String] {
        guard text.utf8.count <= 8192, !text.contains("\0") else { throw LibraryFailure(L10n.text("Les arguments sont trop longs ou contiennent un caractère invalide.")) }
        var result: [String] = [], token = "", quoted = false, started = false
        for char in text {
            if char == "\"" { quoted.toggle(); started = true }
            else if char.isWhitespace && !quoted {
                if started { result.append(token); token = ""; started = false }
            } else { token.append(char); started = true }
        }
        guard !quoted else { throw LibraryFailure(L10n.text("Fermez les guillemets des arguments de lancement.")) }
        if started { result.append(token) }
        guard result.count <= 57 else { throw LibraryFailure(L10n.text("Utilisez au plus 57 arguments de lancement.")) }
        return result
    }
}

struct LibraryFailure: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
}

struct ImportedProgram: Identifiable, Sendable {
    let id: String
    let name: String
}
struct ProgramImportResult: Sendable {
    let entries: [ImportedProgram]
    let reused: Bool
    let folderName: String
}
struct ProgramImportProgress: Sendable {
    let copied: Int64
    let total: Int64
    let file: String
}

enum ProgramImport {
    private struct Item { let url: URL; let relative: String; let directory: Bool; let size: Int64 }
    static func isX64(_ url: URL) -> Bool {
        guard let file = try? FileHandle(forReadingFrom: url) else { return false }
        defer { try? file.close() }
        guard let header = try? file.read(upToCount: 64), header.count == 64,
              header[0] == 0x4d, header[1] == 0x5a else { return false }
        let offset = header[60..<64].enumerated().reduce(UInt64(0)) { $0 | UInt64($1.element) << ($1.offset * 8) }
        guard offset >= 64, offset < 16 * 1024 * 1024 else { return false }
        do {
            try file.seek(toOffset: offset)
            guard let pe = try file.read(upToCount: 6), pe.count == 6 else { return false }
            return Array(pe) == [0x50, 0x45, 0, 0, 0x64, 0x86]
        } catch { return false }
    }
    static func relativeID(_ url: URL, documents: URL) -> String? {
        let path = url.standardizedFileURL.resolvingSymlinksInPath().path
        for (folder, prefix) in [("Programs", ""), ("Windows", "@windows/")] {
            let root = documents.appendingPathComponent(folder).standardizedFileURL.resolvingSymlinksInPath().path + "/"
            if path.hasPrefix(root) { return prefix + path.dropFirst(root.count) }
        }
        return nil
    }
    private static func inventory(_ source: URL) throws -> [Item] {
        let keys: [URLResourceKey] = [.isDirectoryKey, .isRegularFileKey, .isSymbolicLinkKey, .fileSizeKey]
        let values = try source.resourceValues(forKeys: Set(keys))
        guard values.isSymbolicLink != true else { throw LibraryFailure(L10n.text("Choisissez le dossier original, sans lien symbolique.")) }
        if values.isDirectory != true {
            guard values.isRegularFile == true, source.pathExtension.lowercased() == "exe", isX64(source) else {
                throw LibraryFailure(L10n.text("Choisissez un dossier complet ou un fichier Windows .exe 64 bits (x64). Les .msi, archives et programmes 32 bits ne sont pas importés par cet assistant."))
            }
            return [Item(url: source, relative: source.lastPathComponent, directory: false, size: Int64(values.fileSize ?? 0))]
        }
        var enumerationError: Error?
        let directory = source.standardizedFileURL.resolvingSymlinksInPath()
        guard let files = FileManager.default.enumerator(at: directory, includingPropertiesForKeys: keys, errorHandler: { _, error in enumerationError = error; return false }) else {
            throw LibraryFailure(L10n.text("Ce dossier ne peut pas être lu."))
        }
        var items: [Item] = []
        let prefix = directory.path + "/"
        for case let url as URL in files {
            try Task.checkCancellation()
            guard items.count < 200_000 else { throw LibraryFailure(L10n.text("Ce dossier contient trop de fichiers. Choisissez seulement le dossier de l’application.")) }
            let v = try url.resourceValues(forKeys: Set(keys))
            guard v.isSymbolicLink != true else { throw LibraryFailure(L10n.text("Le dossier contient un lien symbolique. Importez une copie contenant les fichiers originaux.")) }
            guard v.isDirectory == true || v.isRegularFile == true else { throw LibraryFailure(L10n.text("Le dossier contient un fichier spécial non pris en charge.")) }
            let canonical = url.standardizedFileURL.resolvingSymlinksInPath().path
            guard canonical.hasPrefix(prefix) else { throw LibraryFailure(L10n.text("Un fichier se trouve hors du dossier sélectionné.")) }
            items.append(Item(url: url, relative: String(canonical.dropFirst(prefix.count)), directory: v.isDirectory == true, size: Int64(v.fileSize ?? 0)))
        }
        if let enumerationError { throw enumerationError }
        guard items.contains(where: { !$0.directory && $0.url.pathExtension.lowercased() == "exe" && isX64($0.url) }) else {
            throw LibraryFailure(L10n.text("Aucun exécutable Windows x64 trouvé dans ce dossier. Mast iOS ne lance pas encore les programmes 32 bits."))
        }
        return items
    }
    static func run(source: URL, documents: URL,
                    progress: @escaping @Sendable (ProgramImportProgress) -> Void) throws -> ProgramImportResult {
        let access = source.startAccessingSecurityScopedResource()
        defer { if access { source.stopAccessingSecurityScopedResource() } }
        var coordinationError: NSError?, outcome: Result<ProgramImportResult, Error>?
        NSFileCoordinator().coordinate(readingItemAt: source, options: [], error: &coordinationError) { coordinated in
            outcome = Result { try copy(source: coordinated, documents: documents, progress: progress) }
        }
        if let coordinationError { throw coordinationError }
        guard let outcome else { throw LibraryFailure(L10n.text("L’accès au fichier n’a pas abouti. Réessayez depuis Fichiers.")) }
        return try outcome.get()
    }
    private static func copy(source: URL, documents: URL,
                             progress: @escaping @Sendable (ProgramImportProgress) -> Void) throws -> ProgramImportResult {
        let fm = FileManager.default
        let items = try inventory(source)
        let executables = items.filter { !$0.directory && $0.url.pathExtension.lowercased() == "exe" && isX64($0.url) }
        if let first = executables.first, relativeID(first.url, documents: documents) != nil {
            return ProgramImportResult(entries: executables.compactMap { item in
                relativeID(item.url, documents: documents).map { ImportedProgram(id: $0, name: item.url.lastPathComponent) }
            }, reused: true, folderName: source.lastPathComponent)
        }
        let root = documents.appendingPathComponent("Programs", isDirectory: true)
        let canonical = source.standardizedFileURL.resolvingSymlinksInPath().path + "/"
        guard !root.standardizedFileURL.resolvingSymlinksInPath().path.hasPrefix(canonical) else {
            throw LibraryFailure(L10n.text("Choisissez seulement le dossier de l’application, pas le dossier entier de Mast."))
        }
        try fm.createDirectory(at: root, withIntermediateDirectories: true)
        let total = items.filter { !$0.directory }.reduce(Int64(0)) { $0 + $1.size }
        let space = try root.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey]).volumeAvailableCapacityForImportantUsage
        if let space, total > max(0, space - 64 * 1024 * 1024) { throw LibraryFailure(L10n.format("Espace insuffisant : libérez au moins {0} avant l’import.", L10n.byteCount(total))) }
        let staging = documents.appendingPathComponent(".mast-imports/" + UUID().uuidString, isDirectory: true)
        try fm.createDirectory(at: staging, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: staging) }
        let payload = staging.appendingPathComponent("payload", isDirectory: true)
        try fm.createDirectory(at: payload, withIntermediateDirectories: true)
        var copied: Int64 = 0
        for item in items {
            try Task.checkCancellation()
            let destination = payload.appendingPathComponent(item.relative)
            if item.directory { try fm.createDirectory(at: destination, withIntermediateDirectories: true) }
            else {
                try fm.createDirectory(at: destination.deletingLastPathComponent(), withIntermediateDirectories: true)
                guard fm.createFile(atPath: destination.path, contents: nil) else { throw LibraryFailure(L10n.text("Impossible de créer le fichier de destination.")) }
                let reader = try FileHandle(forReadingFrom: item.url), writer = try FileHandle(forWritingTo: destination)
                do {
                    var fileCopied: Int64 = 0, lastUpdate = Date.distantPast
                    while let chunk = try reader.read(upToCount: 4 * 1024 * 1024), !chunk.isEmpty {
                        try Task.checkCancellation()
                        try writer.write(contentsOf: chunk)
                        fileCopied += Int64(chunk.count)
                        if Date().timeIntervalSince(lastUpdate) > 0.15 {
                            lastUpdate = Date()
                            progress(ProgramImportProgress(copied: copied + fileCopied, total: total, file: item.url.lastPathComponent))
                        }
                    }
                    try reader.close(); try writer.close()
                } catch { try? reader.close(); try? writer.close(); throw error }
                let size = try destination.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? -1
                guard Int64(size) == item.size else { throw LibraryFailure(L10n.format("La copie de {0} est incomplète. Réessayez l’import.", item.url.lastPathComponent)) }
                copied += item.size
            }
            progress(ProgramImportProgress(copied: copied, total: total, file: item.url.lastPathComponent))
        }
        try Task.checkCancellation()
        let directory = (try source.resourceValues(forKeys: [.isDirectoryKey])).isDirectory == true
        let name = directory ? source.lastPathComponent : source.deletingPathExtension().lastPathComponent
        var final = root.appendingPathComponent(name, isDirectory: true), suffix = 2
        while fm.fileExists(atPath: final.path) { final = root.appendingPathComponent("\(name) (\(suffix))", isDirectory: true); suffix += 1 }
        try fm.moveItem(at: payload, to: final)
        return ProgramImportResult(entries: executables.map { item in
            let url = final.appendingPathComponent(item.relative)
            return ImportedProgram(id: relativeID(url, documents: documents)!, name: url.lastPathComponent)
        }, reused: false, folderName: final.lastPathComponent)
    }
}

enum LibraryLayout {
    static func columns(width: Double, largeText: Bool) -> Int {
        if largeText || width < 570 { return 1 }
        return max(1, min(4, Int((width - 48) / 280)))
    }
}

// Positions are computed inside the space below Mast's toolbar. Scaling each
// control separately keeps the top triggers away from the face buttons even
// in a short landscape viewport; scaling the whole overlay did not.
struct TouchControllerLayout {
    let scale: CGFloat
    let frames: [String: CGRect]
    let short: Bool
    init(size: CGSize, requestedScale: Double) {
        let w = max(1, size.width), h = max(1, size.height)
        short = h < 400
        let requested = requestedScale.isFinite ? min(1.25, max(0.7, requestedScale)) : 1
        scale = max(0.1, min(CGFloat(requested), (w - 24) / (short ? 500 : 284), (h - 16) / (short ? 230 : 380)))
        let s = scale
        var result: [String: CGRect] = [:]
        func place(_ id: String, _ x: CGFloat, _ y: CGFloat, _ width: CGFloat, _ height: CGFloat, factor: CGFloat = 1) {
            let scaledWidth: CGFloat = width * s * factor
            let scaledHeight: CGFloat = height * s * factor
            let originX: CGFloat = x - scaledWidth / 2
            let originY: CGFloat = y - scaledHeight / 2
            let rectangle = CGRect(x: originX, y: originY, width: scaledWidth, height: scaledHeight)
            result[id] = rectangle
        }
        let shoulderY = short ? 17.5 * s : h - 362.5 * s
        place("L2", 31 * s, shoulderY, 62, 35); place("L1", 103 * s, shoulderY, 62, 35)
        place("R1", w - 103 * s, shoulderY, 62, 35); place("R2", w - 31 * s, shoulderY, 62, 35)
        let stickY = h - 103 * s
        place("leftStick", 56 * s, stickY, 112, 112)
        place("rightStick", w - (short ? 192 : 56) * s, stickY, 112, 112)
        let faceX = w - 60 * s, faceY = h - (short ? 121 : 251) * s
        place("triangle", faceX, faceY - 50 * s, 48, 48)
        place("square", faceX - 36 * s, faceY, 48, 48)
        place("circle", faceX + 36 * s, faceY, 48, 48)
        place("cross", faceX, faceY + 50 * s, 48, 48)
        let d = CGFloat(0.73), dpadX = (short ? 172 : 56) * s, dpadY = short ? stickY : faceY
        place("up", dpadX, dpadY - 50 * s * d, 48, 48, factor: d)
        place("left", dpadX - 36 * s * d, dpadY, 48, 48, factor: d)
        place("right", dpadX + 36 * s * d, dpadY, 48, 48, factor: d)
        place("down", dpadX, dpadY + 50 * s * d, 48, 48, factor: d)
        let bottomY = h - 17.5 * s
        place("L3", (short ? 56 : 31) * s, bottomY, 62, 35)
        place("R3", w - (short ? 192 : 31) * s, bottomY, 62, 35)
        let middle = w / 2 - (short ? 68 : 0) * s
        place("share", middle - 37 * s, bottomY, 62, 35)
        place("options", middle + 37 * s, bottomY, 62, 35)
        frames = result
    }
}
