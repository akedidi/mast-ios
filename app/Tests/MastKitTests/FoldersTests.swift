// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import Foundation
import Testing
@testable import MastKit

/// A folder with several programs that are one game: what is found in it, what a person chooses, and what the core gets to read.
@Suite struct FoldersTests {
    static let id = "0123456789abcdef0123456789abcdef"

    static func game(_ stand: Stand) throws -> URL {
        try stand.file("Games/Kite/Launcher.exe", "MZ")
        try stand.file("Games/Kite/bin/Game.exe", "MZ, the largest")
        try stand.file("Games/Kite/tools/Settings.exe", "MZ, some")
        try stand.file("Games/Kite/_Redist/VC_redist.x64.exe", "MZ, the largest of all of them")
        try stand.file("Games/Kite/unins000.exe", "MZ")
        try stand.file("Games/Kite/readme.txt", "no program")
        try stand.file("Games/Other/Other.exe", "MZ")
        return stand.root.appending(path: "Games/Kite")
    }

    @Test func findsProgramsAndTellsSetupsApart() throws {
        let stand = try Stand(), folder = try Self.game(stand), manager = FileManager.default
        // Neither a link out of the folder nor one back into it is followed.
        try manager.createSymbolicLink(at: folder.appending(path: "beside"), withDestinationURL: stand.root.appending(path: "Games/Other"))
        try manager.createSymbolicLink(at: folder.appending(path: "bin/again"), withDestinationURL: folder)
        try manager.createSymbolicLink(at: folder.appending(path: "Link.exe"), withDestinationURL: stand.root.appending(path: "Games/Other/Other.exe"))
        try manager.createDirectory(at: folder.appending(path: "Folder.exe"), withIntermediateDirectories: true)
        let scan = FolderScan(folder)
        #expect(scan.programs.filter { $0.kind == .program }.map(\.path) == ["bin/Game.exe", "tools/Settings.exe", "Launcher.exe"])
        #expect(scan.programs.filter { $0.kind == .setup }.map(\.path) == ["_Redist/VC_redist.x64.exe", "unins000.exe"])
        #expect(!scan.isPartial && !scan.isRefused)
    }

    @Test func stopsAtItsLimits() throws {
        let stand = try Stand(), folder = try Self.game(stand)
        try stand.file("Games/Kite/a/b/c/Deep.exe", "MZ")
        var limits = FolderScan.Limits()
        limits.depth = 2
        let near = FolderScan(folder, limits: limits)
        #expect(near.isPartial && near.programs.count == 5)
        limits = .init()
        limits.programs = 2
        #expect(FolderScan(folder, limits: limits).programs.count == 2)
        limits = .init()
        for i in 0..<40 { try stand.file("Games/Kite/data/\(i).pak", "") }
        limits.entries = 20
        #expect(FolderScan(folder, limits: limits).isPartial)
        #expect(!FolderScan(folder).isPartial)
    }

    @Test func saysWhenAFolderCantBeRead() throws {
        let stand = try Stand(), folder = try Self.game(stand), manager = FileManager.default
        try manager.setAttributes([.posixPermissions: 0], ofItemAtPath: folder.path)
        defer { try? manager.setAttributes([.posixPermissions: 0o755], ofItemAtPath: folder.path) }
        #expect(FolderScan(folder).isRefused)
        let gone = FolderScan(stand.root.appending(path: "gone"))
        #expect(!gone.isRefused && gone.isPartial && gone.programs.isEmpty)
    }

    @Test func becomesOneGame() throws {
        let stand = try Stand(), folder = try Self.game(stand)
        var draft = FolderDraft(FolderScan(folder), folder: folder)
        #expect(draft.chosen.map(\.path) == ["bin/Game.exe", "tools/Settings.exe", "Launcher.exe"] && draft.start == "bin/Game.exe" && draft.name == "Kite")
        draft.startWith("Launcher.exe")
        draft.change("tools/Settings.exe") { $0.isOn = false }
        draft.change("bin/Game.exe") { $0.arguments = "-a \"b c\""; $0.work = "." }
        #expect(draft.folders(for: "Launcher.exe") == [nil, "bin"] && draft.folders(for: "bin/Game.exe") == [nil, "."])
        // A program that the scan has left out, and one that lies elsewhere.
        try stand.file("Games/Kite/late/Late.exe", "MZ")
        let late = draft.add(folder.appending(path: "late/Late.exe")), other = draft.add(stand.root.appending(path: "Games/Other/Other.exe"))
        #expect(late && !other)
        draft.container = Self.id
        let game = try #require(draft.game)
        #expect(game.program == "Launcher.exe" && game.folder == folder.path)
        #expect(game.shared?.programs == [GameProgram(path: "bin/Game.exe", work: ".", arguments: "-a \"b c\""), GameProgram(path: "Launcher.exe"), GameProgram(path: "late/Late.exe")])
        #expect(GameFolders.file(for: [OwnGame(name: "One", folder: "/g/One"), game]).text == """
            folders 1
            folder \(folder.path)
            container \(Self.id)
            program bin/Game.exe
            work .
            argument -a
            argument b c
            program Launcher.exe
            program late/Late.exe

            """)
        // Another default leaves the rest as it is, and so does a program whose file is away.
        try FileManager.default.removeItem(at: folder.appending(path: "bin/Game.exe"))
        var again = FolderDraft(FolderScan(folder), folder: folder, old: game)
        #expect(again.programs.first { $0.path == "bin/Game.exe" }?.size == nil && again.chosen.count == 3 && !again.chosen.contains { $0.path == "tools/Settings.exe" })
        again.startWith("late/Late.exe")
        let changed = try #require(again.game)
        #expect(changed.id == game.id && changed.program == "late/Late.exe" && Set(changed.shared!.programs.map(\.path)) == Set(game.shared!.programs.map(\.path)) && changed.shared?.container == Self.id)
        #expect(changed.shared?.programs.first { $0.path == "bin/Game.exe" } == game.shared?.programs.first)
        // Without a program there is nothing to keep, and a new container is one that the core takes.
        for one in again.chosen { again.change(one.path) { $0.isOn = false } }
        #expect(again.game == nil && again.start == nil)
        #expect(GameFolders.isContainer(GameFolders.newContainer()) && !GameFolders.isContainer("shared"))
    }

    @Test func takesOverAnEntryForOneProgram() throws {
        let stand = try Stand(), folder = try Self.game(stand)
        var settings = Preferences()
        let one = OwnGame(id: "own-1", name: "My Kite", folder: folder.path, program: "Launcher.exe")
        settings.own = [one]
        var choice = GameChoice(engine: .dxvk)
        (choice.arguments, choice.folder) = ("-w", folder.path)
        settings.games["own-1"] = choice
        let draft = FolderDraft(FolderScan(folder), folder: folder, old: one, choice: choice, adding: ["tools/Settings.exe"])
        #expect(draft.start == "Launcher.exe" && draft.name == "My Kite" && draft.programs.first { $0.path == "Launcher.exe" }?.arguments == "-w")
        settings.keep(try #require(draft.game))
        #expect(settings.own.count == 1 && settings.own[0].id == "own-1" && settings.games["own-1"]?.engine == .dxvk && settings.games["own-1"]?.arguments == nil)
        // The core has the arguments and the container, so neither is given twice.
        let start = try #require(Start(Game(settings.own[0]), choice: settings.games["own-1"]!, launchers: []))
        #expect(start.program == folder.appending(path: "Launcher.exe") && start.container == nil && start.arguments.isEmpty)
        #expect(settings.folderGame(around: folder.appending(path: "bin/Game.exe"))?.id == "own-1")
        #expect(settings.folderGame(around: stand.root.appending(path: "Games/Kite 2/Game.exe")) == nil)
        settings.own.append(OwnGame(id: "own-2", name: "Inner", folder: folder.path + "/bin", shared: SharedFolder(container: Self.id, programs: [])))
        #expect(settings.folderGame(around: folder.appending(path: "bin/Game.exe"))?.id == "own-2")
        settings.move("own-1", to: URL(filePath: "/elsewhere/Kite"))
        #expect(settings.own[0].folder == "/elsewhere/Kite" && settings.games["own-1"]?.folder == "/elsewhere/Kite")
    }

    @Test func keepsItInTheSettingsAndTellsTheCore() throws {
        let stand = try Stand(), file = PreferencesFile(stand.places.settings)
        try GameFolders.write([OwnGame(name: "One", folder: "/g/One")], to: stand.places)
        #expect(!stand.has(stand.places.folders))
        var settings = Preferences()
        settings.own = [OwnGame(id: "own-1", name: "Kite", folder: "/g/Kite", program: "a.exe", shared: SharedFolder(container: Self.id, programs: [GameProgram(path: "a.exe")])),
                        OwnGame(id: "own-2", name: "Bad", folder: "/g/B\nad", shared: SharedFolder(container: Self.id, programs: [])),
                        OwnGame(id: "own-3", name: "Bad", folder: "/g/Bad", shared: SharedFolder(container: "shared", programs: []))]
        try file.save(settings)
        #expect(file.load().own == settings.own)
        try GameFolders.write(settings.own, to: stand.places)
        #expect(try String(contentsOf: stand.places.folders, encoding: .utf8) == "folders 1\nfolder /g/Kite\ncontainer \(Self.id)\nprogram a.exe\n")
        // Taken off the list, the folder is gone for the core too.
        try GameFolders.write([], to: stand.places)
        #expect(try String(contentsOf: stand.places.folders, encoding: .utf8) == "folders 1\n")
    }

    /// Two programs that lie loose in one folder, as in Downloads, are two games.
    @Test func tellsLooseProgramsApart() {
        let one = Game(OwnGame(name: "One", folder: "/d", program: "one.exe")), two = Game(OwnGame(name: "Two", folder: "/d", program: "two.exe"))
        #expect(one.id != two.id)
    }
}
