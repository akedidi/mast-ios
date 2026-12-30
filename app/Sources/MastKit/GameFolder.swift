// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import Darwin
import Foundation

/// One of the programs in a game's folder.
public struct GameProgram: Sendable, Equatable, Codable, Identifiable {
    /// From the game's folder on.
    public var path: String
    /// The folder that it starts in, from the game's folder on: `.` is that one itself, and nil the program's own.
    public var work: String?
    /// As a person types them, see `Start.words`.
    public var arguments: String?
    public var id: String { path }

    public init(path: String, work: String? = nil, arguments: String? = nil) { self.path = path; self.work = work; self.arguments = arguments }
}

/// What a folder with several programs has besides its name and the program that starts it: one container for all of them.
public struct SharedFolder: Sendable, Equatable, Codable {
    public var container: String
    public var programs: [GameProgram]
    public init(container: String, programs: [GameProgram]) { self.container = container; self.programs = programs }
}

/// `folders.conf`, by which the core finds the container of a program in such a folder, whoever opens it: see app/CORE.md.
public enum GameFolders {
    /// An id as the core makes them for programs. It takes no other for a folder.
    public static func isContainer(_ id: String) -> Bool { id.utf8.count == 32 && id.utf8.allSatisfy { (48...57).contains($0) || (97...102).contains($0) } }
    public static func newContainer() -> String { UUID().uuidString.replacing("-", with: "").lowercased() }

    static func file(for games: [OwnGame]) -> LineFile {
        var lines = [LineFile.Line("folders", "1")]
        func fits(_ text: String) -> Bool { !text.contains(where: \.isNewline) && !text.contains("\0") }
        for game in games {
            guard let shared = game.shared, isContainer(shared.container), game.folder.hasPrefix("/"), fits(game.folder) else { continue }
            lines += [.init("folder", game.folder), .init("container", shared.container)]
            for program in shared.programs where GameFiles.canStart(program.path) {
                lines.append(.init("program", program.path))
                if let work = program.work, GameFiles.canStart(work) { lines.append(.init("work", work)) }
                lines += (program.arguments.map(Start.words) ?? []).filter(fits).map { .init("argument", $0) }
            }
        }
        return LineFile(lines)
    }

    /// Writes the file if it says something else by now. Without such a folder there is none, until there was one.
    public static func write(_ games: [OwnGame], to places: Places) throws {
        let file = file(for: games)
        if file.lines.count > 1 || Files.isFile(places.folders) { try Files.write(Data(file.text.utf8), to: places.folders) }
    }
}

/// The programs below a folder. It reads names and sizes only, runs nothing, and follows no link, so it stays in the folder.
public struct FolderScan: Sendable, Equatable {
    public enum Kind: Sendable, Equatable { case program, setup }
    public struct Found: Sendable, Equatable { public let path: String; public let kind: Kind; public let size: Int64 }
    /// How far it looks: the levels below the folder, all that is in it, its programs, and the time.
    public struct Limits: Sendable {
        public var depth = 8, entries = 300_000, programs = 200, time = Duration.seconds(10)
        public init() {}
    }

    /// Those that may start the game, the largest first, and then setups and helpers.
    public private(set) var programs: [Found] = []
    /// It didn't look at everything, or some folders couldn't be read.
    public private(set) var isPartial = false
    /// The folder itself can't be read: macOS or its permissions don't allow it.
    public private(set) var isRefused = false

    public init(_ root: URL, limits: Limits = Limits()) {
        let began = ContinuousClock.now
        var waiting = [(path: "", depth: 0)], next = 0, entries = 0
        // Level by level, so that what lies near the top is found before a limit is reached.
        while next < waiting.count {
            let (path, depth) = waiting[next]
            next += 1
            guard let folder = opendir(path.isEmpty ? root.path : root.path + "/" + path) else {
                if path.isEmpty { isRefused = errno == EPERM || errno == EACCES }
                isPartial = true
                continue
            }
            defer { closedir(folder) }
            while let entry = readdir(folder) {
                entries += 1
                if entries > limits.entries || programs.count >= limits.programs || (entries % 1024 == 0 && ContinuousClock.now - began > limits.time) { isPartial = true; next = waiting.count; break }
                let name = withUnsafePointer(to: &entry.pointee.d_name) { $0.withMemoryRebound(to: CChar.self, capacity: Int(entry.pointee.d_namlen) + 1) { String(cString: $0) } }
                if name.hasPrefix(".") { continue }
                let inside = path.isEmpty ? name : path + "/" + name, lower = name.lowercased()
                var kind = Int32(entry.pointee.d_type), info = stat()
                let isProgram = lower.hasSuffix(".exe")
                // Some disks don't say what an entry is.
                if kind == DT_UNKNOWN || (isProgram && kind == DT_REG) {
                    guard lstat(root.path + "/" + inside, &info) == 0 else { continue }
                    kind = info.st_mode & S_IFMT == S_IFDIR ? DT_DIR : info.st_mode & S_IFMT == S_IFREG ? DT_REG : DT_LNK
                }
                if kind == DT_DIR, !lower.hasSuffix(".app") {
                    if depth < limits.depth { waiting.append((inside, depth + 1)) } else { isPartial = true }
                } else if kind == DT_REG, isProgram, GameFiles.canStart(inside) {
                    programs.append(Found(path: inside, kind: Stores.isHelper(inside) ? .setup : .program, size: Int64(info.st_size)))
                }
            }
        }
        programs.sort { a, b in
            if a.kind != b.kind { return a.kind == .program }
            return a.kind == .program && a.size != b.size ? a.size > b.size : a.path.localizedStandardCompare(b.path) == .orderedAscending
        }
    }
}

/// What a person sees and changes before a folder is one game: its programs, which of them starts it, and the container.
public struct FolderDraft: Sendable, Equatable {
    public struct Program: Sendable, Equatable, Identifiable {
        public let path: String
        public let kind: FolderScan.Kind
        /// Nil for one that was chosen before and isn't there now.
        public let size: Int64?
        public var isOn: Bool
        public var work: String?
        public var arguments = ""
        public var id: String { path }
    }
    /// The game that it changes, or nil for a new one.
    public let old: OwnGame?
    public let folder: URL
    public let isPartial: Bool
    public var name: String
    public private(set) var programs: [Program]
    public private(set) var start: String?
    /// The container that is there already, or nil for a new one.
    public var container: String?

    /// `choice` has what an entry for a single program started with, and `adding` the programs that a person has named.
    public init(_ scan: FolderScan, folder: URL, old: OwnGame? = nil, choice: GameChoice? = nil, adding: [String] = []) {
        let had = old?.shared?.programs ?? [], first = old?.shared == nil ? choice?.start ?? old?.program : old?.program
        self.old = old
        self.folder = folder
        isPartial = scan.isPartial
        name = old?.name ?? folder.lastPathComponent
        container = old?.shared?.container
        programs = scan.programs.map { found in
            let known = had.first { $0.path == found.path }
            let isOn = known != nil || adding.contains(found.path) || found.path == first || (old?.shared == nil && found.kind == .program)
            return Program(path: found.path, kind: found.kind, size: found.size, isOn: isOn, work: known?.work, arguments: known?.arguments ?? "")
        }
        // The scan has limits, and files may be gone. What the person chose stays until they take it out.
        for path in had.map(\.path) + adding + [first].compactMap({ $0 }) where !programs.contains(where: { $0.path == path }) {
            let known = had.first { $0.path == path }, file = folder.appending(path: path)
            programs.append(Program(path: path, kind: .program, size: Files.isFile(file) ? Files.size(file) : nil, isOn: true, work: known?.work, arguments: known?.arguments ?? ""))
        }
        start = first ?? adding.first ?? programs.first { $0.isOn }?.path
        if old?.shared == nil, let line = choice?.arguments, let start { change(start) { $0.arguments = line } }
    }

    public var chosen: [Program] { programs.filter(\.isOn) }
    public mutating func change(_ path: String, _ work: (inout Program) -> Void) {
        guard let i = programs.firstIndex(where: { $0.path == path }) else { return }
        work(&programs[i])
        // Something has to start the game as long as anything can.
        if start == nil || !programs.contains(where: { $0.isOn && $0.path == start }) { start = chosen.first?.path }
    }
    public mutating func startWith(_ path: String) {
        change(path) { $0.isOn = true }
        start = path
    }
    /// A program that the scan didn't find: false if it isn't below the folder.
    public mutating func add(_ program: URL) -> Bool {
        let inside = folder.path + "/"
        guard program.path.hasPrefix(inside), Files.isFile(program) else { return false }
        let path = String(program.path.dropFirst(inside.count))
        guard GameFiles.canStart(path) else { return false }
        if !programs.contains(where: { $0.path == path }) { programs.append(Program(path: path, kind: .program, size: Files.size(program), isOn: true)) }
        change(path) { $0.isOn = true }
        return true
    }
    /// Where a program can start: its own folder is nil, then the game's, and those of its other programs.
    public func folders(for path: String) -> [String?] {
        func above(_ path: String) -> String { path.lastIndex(of: "/").map { String(path[..<$0]) } ?? "." }
        let own = above(path)
        var all = Set(chosen.map { above($0.path) }).union(["."]).subtracting([own])
        if let work = programs.first(where: { $0.path == path })?.work { all.insert(work) }
        return [nil] + all.sorted { ($0 == "." ? 0 : 1, $0) < ($1 == "." ? 0 : 1, $1) }
    }

    /// The game as it is kept, or nil if no program is chosen.
    public var game: OwnGame? {
        guard let start, !chosen.isEmpty else { return nil }
        let typed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        var game = old ?? OwnGame(name: "", folder: folder.path)
        game.name = typed.isEmpty ? folder.lastPathComponent : typed
        (game.folder, game.program) = (folder.path, start)
        game.shared = SharedFolder(container: container ?? GameFolders.newContainer(), programs: chosen.map { GameProgram(path: $0.path, work: $0.work, arguments: GameChoice.arguments($0.arguments)) })
        return game
    }
}

extension Preferences {
    /// The game whose folder a program is in, of those with several programs: the innermost, as in the core. The path has no links.
    public func folderGame(around program: URL) -> OwnGame? {
        own.filter { $0.shared != nil && program.path.hasPrefix($0.folder + "/") }.max { $0.folder.utf8.count < $1.folder.utf8.count }
    }
    /// Keeps a folder as one game. What an entry for a single program started with is the folder's programs' now.
    public mutating func keep(_ game: OwnGame) {
        if let i = own.firstIndex(where: { $0.id == game.id }) { own[i] = game } else { own.append(game) }
        guard var choice = games[game.id] else { return }
        (choice.start, choice.arguments, choice.folder) = (nil, nil, game.folder)
        games[game.id] = choice.isEmpty ? nil : choice
    }
    /// The game's folder is somewhere else now.
    public mutating func move(_ id: String, to folder: URL) {
        guard let i = own.firstIndex(where: { $0.id == id }) else { return }
        own[i].folder = folder.path
        games[id]?.folder = folder.path
    }
}

extension Framework {
    /// Whether programs of a folder that the person added share one container in it.
    public var readsFolders: Bool { features["folders"] == 1 }
    public enum Fit: Sendable, Equatable { case yes, missing, wide, container }
    /// Whether a folder can be one game's. It asks the command, so it isn't for the main thread.
    public func fit(_ folder: URL) -> Fit {
        guard let result = try? Command.run(command.path, ["folders", "check", folder.path]) else { return .missing }
        return switch String(decoding: result.output, as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines) { case "yes": .yes; case "wide": .wide; case "container": .container; default: .missing }
    }
}
