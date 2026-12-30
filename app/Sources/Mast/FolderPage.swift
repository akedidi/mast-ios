// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import AppKit
import MastKit
import SwiftUI
import UniformTypeIdentifiers

/// A folder with a game's programs while a person looks at it, before it is kept.
struct FolderWork {
    enum Problem { case missing, refused, wide, inside }
    let id = UUID()
    let folder: URL
    var problem: Problem?
    /// Nil while the folder is looked through.
    var draft: FolderDraft?
    var containers: [(id: String, name: String)] = []
}

// Folders with several programs that are one game.
extension Model {
    var canAddFolders: Bool { framework?.readsFolders == true }

    func addFolder() { if let folder = pickFolder() { look(into: folder) } }

    /// `adding` are programs that the person named, from the folder on.
    func look(into picked: URL, adding: [String] = []) {
        guard let framework else { return }
        let folder = Files.real(picked), places = places
        // What a launcher installed is in the list already, and starts by way of it.
        if let there = ((libraries?.flatMap(\.games) ?? []) + others).first(where: { $0.own == nil && $0.folder.path == folder.path }) { game = there.id; return }
        let old = settings.own.first { $0.folder == folder.path && $0.shared != nil } ?? settings.own.first { $0.folder == folder.path }
        let choice = old.flatMap { settings.games[$0.id] }, work = FolderWork(folder: folder)
        (section, trouble, folderWork) = (.games, nil, work)
        Task {
            let found = try? await Command.aside { () -> (FolderWork.Problem?, FolderDraft?, [(id: String, name: String)]) in
                switch framework.fit(folder) {
                case .missing: return (.missing, nil, [])
                case .wide: return (.wide, nil, [])
                case .container: return (.inside, nil, [])
                case .yes: break
                }
                let scan = FolderScan(folder)
                if scan.isRefused { return (.refused, nil, []) }
                var draft = FolderDraft(scan, folder: folder, old: old, choice: choice, adding: adding)
                let containers = Container.names(in: places)
                // What the game has kept so far stays with it.
                if draft.container == nil, let start = draft.start, let has = framework.container(of: folder.appending(path: start)), containers.contains(where: { $0.id == has }) { draft.container = has }
                return (nil, draft, containers)
            }
            guard folderWork?.id == work.id, let found else { return }
            var done = work
            (done.problem, done.draft, done.containers) = found
            folderWork = done
        }
    }

    func addToFolder() {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = ["exe"].compactMap { UTType(filenameExtension: $0) }
        panel.directoryURL = folderWork?.folder
        guard panel.runModal() == .OK, let program = panel.url.map(Files.real) else { return }
        trouble = folderWork?.draft?.add(program) == false ? L("gamefolder.outside", program.lastPathComponent) : nil
    }

    func keepFolder() {
        guard let game = folderWork?.draft?.game else { return }
        settings.keep(game)
        (folderWork, self.game) = (nil, game.id)
    }

    /// Another program of the game's folder than the one that Play starts.
    func open(_ program: GameProgram, of game: Game) {
        guard let framework else { return }
        let name = program.path.split(separator: "/").last.map(String.init) ?? program.path
        guard Files.isFile(game.folder.appending(path: program.path)) else { return fail(L("gamefolder.nofile", name)) }
        begins(name, game: game.id, phase: .window)
        run(framework.process(for: game.folder.appending(path: program.path), settings: settings, places: places), name: name, game: game)
    }

    /// The person says where the folder of a game is now.
    func find(_ game: Game) {
        guard let own = game.own, let folder = pickFolder().map(Files.real) else { return }
        guard own.program.map({ Files.isFile(folder.appending(path: $0)) }) ?? true else { return fail(L("gamefolder.nofile", own.program ?? game.name)) }
        guard own.shared != nil, let framework else { settings.move(own.id, to: folder); return }
        Task {
            switch (try? await Command.aside { framework.fit(folder) }) ?? .missing {
            case .yes: settings.move(own.id, to: folder); trouble = nil
            case .wide: fail(L("gamefolder.wide") + " " + L("gamefolder.wide.text"))
            case .container: fail(L("gamefolder.inside") + " " + L("gamefolder.inside.text"))
            case .missing: fail(L("gamefolder.missing"))
            }
        }
    }
}

/// Which programs a game's folder has, which one Play starts, and the container that all of them share.
struct FolderPage: View {
    @Environment(\.paint) private var paint
    @Environment(Model.self) private var model
    let work: FolderWork

    var body: some View {
        Page(title: L(work.draft?.old?.shared == nil ? "gamefolder.new" : "gamefolder.edit"), text: L("gamefolder.text"), back: (L("games.back"), leave)) {
            if let problem = work.problem { refusal(problem) } else if let draft = work.draft { content(draft) } else { Loading(text: L("gamefolder.looking")) }
        }
        .toggleStyle(SkeletonToggle())
    }

    private func leave() { (model.folderWork, model.trouble) = (nil, nil) }
    private func change(_ work: (inout FolderDraft) -> Void) { if var draft = model.folderWork?.draft { work(&draft); model.folderWork?.draft = draft } }

    private func refusal(_ problem: FolderWork.Problem) -> some View {
        let (title, text): (String, String?) = switch problem {
        case .missing: (L("gamefolder.missing"), nil)
        case .refused: (L("gamefolder.refused"), L("gamefolder.refused.text"))
        case .wide: (L("gamefolder.wide"), L("gamefolder.wide.text"))
        case .inside: (L("gamefolder.inside"), L("gamefolder.inside.text"))
        }
        return VStack(alignment: .leading, spacing: 18) {
            Text(verbatim: work.folder.path).font(Face.mono).foregroundStyle(paint.soft).environment(\.layoutDirection, .leftToRight)
            Note(title: title, text: text)
            Button(L("choose")) { model.addFolder() }.buttonStyle(SkeletonButton(kind: .main))
        }
    }

    @ViewBuilder private func content(_ draft: FolderDraft) -> some View {
        let main = draft.programs.filter { $0.kind == .program }, others = draft.programs.filter { $0.kind == .setup }
        Table {
            Row(title: L("gamefolder.folder"), text: draft.folder.path) { if draft.old == nil { Button(L("choose")) { model.addFolder() }.buttonStyle(SkeletonButton()) } }
            Row(title: L("gamefolder.name")) { Field(title: draft.folder.lastPathComponent, text: Binding { draft.name } set: { name in change { $0.name = name } }).frame(width: 300) }
            if !draft.chosen.isEmpty {
                Row(title: L("gamefolder.start")) {
                    PickerButton(label: L("gamefolder.start"), options: draft.chosen.map { .init(id: $0.path, title: name($0.path), text: above($0.path)) }, selected: draft.start ?? "") { path in change { $0.startWith(path) } }
                        .frame(width: 300)
                }
            }
        }
        Part(title: L("gamefolder.programs"), text: L("gamefolder.programs.text")) {
            if main.isEmpty { Note(title: L("gamefolder.none")) } else { Table { ForEach(main, content: toggle) } }
            if !others.isEmpty {
                Fold(id: "gamefolder others", title: L("gamefolder.others"), text: L("gamefolder.others.text"), note: others.count.asNumber) { Table { ForEach(others, content: toggle) } }
            }
            if !draft.chosen.isEmpty {
                Fold(id: "gamefolder options", title: L("gamefolder.options"), text: L("gamefolder.options.text")) { Table { ForEach(draft.chosen) { options($0, draft) } } }
            }
            if draft.isPartial { Note(title: L("gamefolder.partial")) }
            Button(L("gamefolder.more")) { model.addToFolder() }.buttonStyle(SkeletonButton(kind: .light))
        }
        Table {
            Row(title: L("gamefolder.container"), text: L("gamefolder.container.text")) {
                PickerButton(label: L("gamefolder.container"), options: containers(draft), selected: draft.container ?? "") { id in change { $0.container = id.isEmpty ? nil : id } }.frame(width: 240)
            }
        }
        HStack(spacing: 12) {
            Button(L("save")) { model.keepFolder() }.buttonStyle(SkeletonButton(kind: .main)).disabled(draft.chosen.isEmpty)
            Button(L("cancel"), action: leave).buttonStyle(SkeletonButton())
        }
    }

    private func containers(_ draft: FolderDraft) -> [PickerRequest.Option] {
        var all = work.containers
        // One that was deleted is made again when a program starts.
        if let id = draft.old?.shared?.container, !all.contains(where: { $0.id == id }) { all.append((id, draft.name)) }
        return [.init(id: "", title: L("gamefolder.container.new"))] + all.map { .init(id: $0.id, title: $0.name) }
    }

    private func toggle(_ program: FolderDraft.Program) -> some View {
        Toggle(isOn: Binding { program.isOn } set: { on in change { $0.change(program.path) { $0.isOn = on } } }) {
            Words(title: name(program.path), text: [above(program.path), program.size.map(\.asSize) ?? L("games.missing")].compactMap { $0 }.joined(separator: " · "))
        }
        .padding(14)
    }

    private func options(_ program: FolderDraft.Program, _ draft: FolderDraft) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            Words(title: name(program.path), text: above(program.path))
            Field(title: L("launch.arguments"), text: Binding { program.arguments } set: { line in change { $0.change(program.path) { $0.arguments = line } } }).environment(\.layoutDirection, .leftToRight)
            HStack(spacing: 12) {
                Text(verbatim: L("gamefolder.work")).font(Face.text).foregroundStyle(paint.soft)
                PickerButton(label: L("gamefolder.work"), options: draft.folders(for: program.path).map { .init(id: $0 ?? "", title: $0 == nil ? L("gamefolder.work.own") : $0 == "." ? L("gamefolder.work.game") : $0!) }, selected: program.work ?? "") { work in
                    change { $0.change(program.path) { $0.work = work.isEmpty ? nil : work } }
                }
                .frame(width: 260)
            }
        }
        .padding(14).frame(maxWidth: .infinity, alignment: .leading)
    }
}

private func name(_ path: String) -> String { path.split(separator: "/").last.map(String.init) ?? path }
private func above(_ path: String) -> String? { path.lastIndex(of: "/").map { String(path[..<$0]) } }

/// The programs of a game that is a folder, on its page.
struct FolderPrograms: View {
    @Environment(Model.self) private var model
    let game: Game
    let shared: SharedFolder
    var body: some View {
        Part(title: L("gamefolder.programs"), text: L("gamefolder.text")) {
            Table {
                ForEach(shared.programs) { program in
                    let isDefault = program.path == game.program
                    Row(title: name(program.path), text: [above(program.path), isDefault ? L("gamefolder.default") : nil].compactMap { $0 }.joined(separator: " · "), mark: isDefault ? .full : .empty) {
                        Button(L("run.open")) { model.open(program, of: game) }.buttonStyle(SkeletonButton()).disabled(model.framework == nil || game.state == .missing)
                            .accessibilityLabel(Text(verbatim: "\(L("run.open")): \(name(program.path))"))
                    }
                }
            }
            Button(L("gamefolder.change")) { model.look(into: game.folder) }.buttonStyle(SkeletonButton()).disabled(!model.canAddFolders || game.state == .missing)
        }
    }
}

/// Where a game was whose folder isn't there, and what helps.
struct FolderGone: View {
    @Environment(Model.self) private var model
    let game: Game
    var body: some View {
        if game.own != nil, game.state == .missing {
            let away = Choices.isAway(game.folder.path, volumes: model.places.volumes)
            HStack(spacing: 12) {
                Note(title: L(away ? "gamefolder.away" : "gamefolder.gone"), text: game.folder.path)
                Button(L("gamefolder.find")) { model.find(game) }.buttonStyle(SkeletonButton())
            }
        }
    }
}
