// SPDX-License-Identifier: AGPL-3.0-only
import Foundation

struct IOSWindowsEnvironment: Codable, Equatable, Identifiable, Sendable {
    let id: String
    var name: String
    var launcher: Launcher?
    var isLegacy: Bool { id == "legacy" }
    func root(in documents: URL) -> URL { isLegacy ? documents.appendingPathComponent("Windows") : documents.appendingPathComponent("Containers/" + id) }
}

enum IOSStorePaths {
    static func validEnvironment(_ id: String) -> Bool {
        !id.isEmpty && id.utf8.count <= 80 && id != "." && !id.contains("..") &&
        id.utf8.allSatisfy { (48...57).contains($0) || (65...90).contains($0) || (97...122).contains($0) || $0 == 45 || $0 == 95 }
    }
    static func contains(_ file: URL, in root: URL) -> Bool {
        let base = root.standardizedFileURL.resolvingSymlinksInPath().path
        let path = file.standardizedFileURL.resolvingSymlinksInPath().path
        return path == base || path.hasPrefix(base + "/")
    }
    static func environments(in documents: URL) -> [IOSWindowsEnvironment] {
        var result = [IOSWindowsEnvironment(id: "legacy", name: L10n.text("Environnement existant"))]
        let folder = documents.appendingPathComponent("Containers")
        for id in Files.names(in: folder) where validEnvironment(id) {
            let root = folder.appendingPathComponent(id)
            guard Files.isFolder(root), contains(root, in: folder) else { continue }
            let metadata = root.appendingPathComponent(".mast-ios-environment.json")
            if let data = Files.data(metadata, limit: 4096), let saved = try? JSONDecoder().decode(IOSWindowsEnvironment.self, from: data), saved.id == id {
                result.append(saved)
            } else { result.append(IOSWindowsEnvironment(id: id, name: id)) }
        }
        return result
    }
    static func create(name: String, launcher: Launcher?, documents: URL, id: String = UUID().uuidString.lowercased()) throws -> IOSWindowsEnvironment {
        guard validEnvironment(id), id != "legacy" else { throw LibraryFailure(L10n.text("Identifiant d’environnement invalide.")) }
        let root = documents.appendingPathComponent("Containers/" + id)
        guard contains(root, in: documents.appendingPathComponent("Containers")) else { throw LibraryFailure(L10n.text("Le dossier sort de Mast.")) }
        let environment = IOSWindowsEnvironment(id: id, name: String(name.prefix(100)), launcher: launcher)
        // Never replace an existing environment, its registry or its saves.
        guard !FileManager.default.fileExists(atPath: root.path) else { throw CocoaError(.fileWriteFileExists) }
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        try JSONEncoder().encode(environment).write(to: root.appendingPathComponent(".mast-ios-environment.json"), options: .atomic)
        return environment
    }
    static func root(_ id: String, documents: URL) -> URL? {
        guard validEnvironment(id) else { return nil }
        let root = id == "legacy" ? documents.appendingPathComponent("Windows") : documents.appendingPathComponent("Containers/" + id)
        return contains(root, in: documents) ? root : nil
    }
    static func programID(_ file: URL, documents: URL, resources: URL? = nil) -> String? {
        let file = file.standardizedFileURL.resolvingSymlinksInPath()
        for (name, prefix) in [("Programs", ""), ("Windows", "@windows/"), ("Containers", "@container/")] {
            let root = documents.appendingPathComponent(name).standardizedFileURL.resolvingSymlinksInPath()
            if file.path.hasPrefix(root.path + "/") {
                let relative = String(file.path.dropFirst(root.path.count + 1))
                return GameFiles.canStart(relative) ? prefix + relative : nil
            }
        }
        if let resources, file == resources.appendingPathComponent("system/Windows/System32/msiexec.exe").standardizedFileURL.resolvingSymlinksInPath() { return "@system/msiexec.exe" }
        return nil
    }
    static func program(_ id: String, documents: URL, resources: URL? = nil) -> URL? {
        let root: URL, relative: String
        if id == "@system/msiexec.exe" { return resources?.appendingPathComponent("system/Windows/System32/msiexec.exe") }
        if id.hasPrefix("@container/") {
            let rest = String(id.dropFirst(11)), parts = rest.split(separator: "/", maxSplits: 1)
            guard parts.count == 2, validEnvironment(String(parts[0])), parts[0] != "legacy" else { return nil }
            root = documents.appendingPathComponent("Containers/" + parts[0]); relative = String(parts[1])
        } else if id.hasPrefix("@windows/") { root = documents.appendingPathComponent("Windows"); relative = String(id.dropFirst(9)) }
        else { guard !id.hasPrefix("@") else { return nil }; root = documents.appendingPathComponent("Programs"); relative = id }
        guard GameFiles.canStart(relative) else { return nil }
        let file = root.appendingPathComponent(relative)
        return contains(file, in: root) ? file : nil
    }
    static func environment(of file: URL, documents: URL) -> String {
        for env in environments(in: documents) where contains(file, in: env.root(in: documents)) { return env.id }
        return "legacy"
    }
}

struct IOSDetectedClient: Equatable, Sendable {
    let launcher: Launcher
    let environment: String
    let program: URL
    let programID: String
    var canExecute: Bool { ProgramImport.isX64(program) }
}
struct IOSDetectedStoreGame: Equatable, Sendable, Identifiable {
    let id: String
    let launcher: Launcher
    let number: String
    let name: String
    let folder: URL
    let environment: String
    let program: URL?
    let state: Game.State
    let metadata: String
    var byLauncher = true
}
struct IOSStoreSnapshot: Equatable, Sendable {
    var environments: [IOSWindowsEnvironment] = []
    var clients: [IOSDetectedClient] = []
    var games: [IOSDetectedStoreGame] = []
}

/// Platform adapter only. VDF, manifest, registry and store launch argument
/// parsing are the unchanged original MastKit implementation in MastStoreCore.
enum IOSStoreDiscovery {
    static func scan(documents: URL) -> IOSStoreSnapshot {
        var snapshot = IOSStoreSnapshot(environments: IOSStorePaths.environments(in: documents))
        var seen = Set<String>()
        func append(_ game: Game, environment: String, metadata: String) {
            guard let store = game.store, IOSStorePaths.contains(game.folder, in: documents) else { return }
            let path = game.program ?? Stores.program(in: game.folder)
            let program = path.flatMap { GameFiles.canStart($0) ? game.folder.appendingPathComponent($0) : nil }
                .flatMap { IOSStorePaths.contains($0, in: game.folder) && Files.isFile($0) ? $0 : nil }
            let executable = program.flatMap { IOSStorePaths.programID($0, documents: documents) }
            let number = game.isSteams ? game.app : game.number
            let encoded = number.addingPercentEncoding(withAllowedCharacters: .alphanumerics) ?? ""
            let id = executable ?? "@store/\(environment)/\(store.rawValue)/\(encoded)"
            guard seen.insert(environment + ":" + game.folder.standardizedFileURL.resolvingSymlinksInPath().path).inserted else { return }
            snapshot.games.append(IOSDetectedStoreGame(id: id, launcher: store, number: number, name: game.name, folder: game.folder,
                                                       environment: environment, program: program, state: game.state, metadata: metadata, byLauncher: game.byLauncher))
        }
        for env in snapshot.environments {
            let root = env.root(in: documents)
            guard IOSStorePaths.contains(root, in: documents), Files.isFolder(root) else { continue }
            for launcher in Launcher.allCases {
                if let program = Launcher.program(of: launcher, in: root), IOSStorePaths.contains(program, in: root), let id = IOSStorePaths.programID(program, documents: documents) {
                    snapshot.clients.append(IOSDetectedClient(launcher: launcher, environment: env.id, program: program, programID: id))
                }
            }
            let drives = Steam.drives(ofContainer: root)
            var libraries = Steam.installs.map { root.appendingPathComponent($0) }
            for install in libraries {
                for list in ["steamapps/libraryfolders.vdf", "config/libraryfolders.vdf"] {
                    libraries += Steam.folders(inList: install.appendingPathComponent(list)).compactMap { Steam.macFolder($0, container: root, drives: drives) }
                }
            }
            libraries = libraries.filter { IOSStorePaths.contains($0, in: documents) }
            let places = Places(containers: root.appendingPathComponent(".no-nested-environments"), volumes: root.appendingPathComponent(".no-external-volumes"))
            let steam = Steam(places: places, added: libraries).find()
            for library in steam.libraries {
                for game in library.games { append(game, environment: env.id, metadata: "steamapps/appmanifest_*.acf") }
            }
            for game in Stores.games(in: WindowsRoot(container: root)) {
                append(Game(game), environment: env.id, metadata: game.store == .epic ? "Epic/Data/Manifests" : ".mast.registry")
            }
        }
        // Offline GOG games carry their own published metadata alongside the
        // executable and do not require Galaxy. Importing keeps this file intact.
        for name in Files.names(in: documents.appendingPathComponent("Programs")) {
            let folder = documents.appendingPathComponent("Programs/" + name)
            guard IOSStorePaths.contains(folder, in: documents), let info = Stores.gog(folder) else { continue }
            let game = StoreGame(store: .gog, number: info.number, name: info.name ?? name, folder: folder, program: info.program)
            var own = Game(game); own.byLauncher = false
            append(own, environment: "legacy", metadata: "goggame-*.info")
        }
        snapshot.games.sort { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
        return snapshot
    }
}

struct IOSStoreLaunchPlan: Equatable, Sendable {
    let profile: String
    let executable: String
    let environment: String
    let arguments: [String]
    let usesClient: Bool
}

enum IOSStoreLaunch {
    /// Keep arguments for launcher-started children in the core's original
    /// choices format, never on the launcher's own command line.
    static func choices(for plan: IOSStoreLaunchPlan, game: IOSDetectedStoreGame?, arguments: String, start: String? = nil,
                        documents: URL, legacyDirect3D: Bool = false) throws -> String? {
        guard plan.usesClient || legacyDirect3D else { return nil }
        let program = IOSStorePaths.program(plan.executable, documents: documents)
        let target = plan.usesClient ? game?.folder : program?.deletingLastPathComponent()
        guard let target else { return nil }
        let line = plan.usesClient ? arguments.trimmingCharacters(in: .whitespaces) : ""
        guard line.utf8.count <= 2000, LineFile.canHold(line),
              LineFile.canHold(target.path), target.path.utf8.count <= 1024,
              IOSStorePaths.contains(target, in: documents), IOSStorePaths.validEnvironment(plan.environment) else {
            throw LibraryFailure(L10n.text("Les arguments de lancement sont invalides."))
        }
        let support = documents.deletingLastPathComponent().appendingPathComponent("Library/Application Support/Mast/LauncherChoices")
        let folder = support.appendingPathComponent(plan.environment)
        guard IOSStorePaths.contains(folder, in: support), IOSStorePaths.contains(folder, in: documents.deletingLastPathComponent()) else {
            throw LibraryFailure(L10n.text("Le dossier sort de Mast."))
        }
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let file = folder.appendingPathComponent("choices.conf")
        guard IOSStorePaths.contains(file, in: folder) else { throw LibraryFailure(L10n.text("Le dossier sort de Mast.")) }
        var lines: [LineFile.Line] = [.init("choices", "1"), .init("apps", "off"), .init("game", target.path)]
        if plan.usesClient { lines.append(.init("arguments", line)) }
        if legacyDirect3D { lines.append(.init("bridges", "DXVK")) }
        if plan.usesClient, let start, !start.isEmpty {
            let file = target.appendingPathComponent(start)
            guard GameFiles.canStart(start), IOSStorePaths.contains(file, in: target), Files.isFile(file) else {
                throw LibraryFailure(L10n.text("Choisissez l’exécutable de ce jeu dans ses réglages."))
            }
            lines.append(.init("start", start))
        }
        let text = LineFile(lines).text
        try Data(text.utf8).write(to: file, options: .atomic)
        return file.path
    }
    static func plan(profile: String, game: IOSDetectedStoreGame?, environment: String?, userArguments: [String], throughClient: Bool = true, start: String? = nil,
                     snapshot: IOSStoreSnapshot, documents: URL, resources: URL? = nil) throws -> IOSStoreLaunchPlan {
        let env = game?.environment ?? environment ?? "legacy"
        guard let root = IOSStorePaths.root(env, documents: documents), Files.isFolder(root) else { throw LibraryFailure(L10n.text("L’environnement Windows est introuvable.")) }
        var executable = profile, arguments = userArguments, client = false
        if let game {
            guard game.state != .missing else { throw LibraryFailure(L10n.text("L’installation de ce jeu est absente ou incomplète. Terminez-la dans son launcher.")) }
            let installed = snapshot.clients.first { $0.launcher == game.launcher && $0.environment == env }
            if game.launcher == .steam && throughClient {
                // Steam has its own path in Mast's Playing.swift, separate from Start.
                guard let installed, let own = Launcher.steam.startArguments(game.number) else {
                    throw LibraryFailure(L10n.format("Installez {0} dans l’environnement de ce jeu avant de le lancer.", game.launcher.name))
                }
                executable = installed.programID; arguments = own; client = true
            } else {
                let relative = game.program.map { String($0.path.dropFirst(game.folder.path.count + 1)) }
                let original = Game(app: game.number, name: game.name, folder: game.folder, size: 0, state: game.state,
                                    store: game.launcher, number: game.number, program: relative, byLauncher: game.byLauncher && throughClient)
                let launchers = installed.map { [Launcher.Installed(launcher: $0.launcher, program: $0.program, container: env, root: root)] } ?? []
                guard let selected = Start(original, choice: GameChoice(start: start), launchers: launchers),
                      (IOSStorePaths.contains(selected.program, in: game.folder) || selected.program == installed?.program),
                      let id = IOSStorePaths.programID(selected.program, documents: documents) else {
                    throw LibraryFailure(L10n.text("Choisissez l’exécutable de ce jeu dans ses réglages."))
                }
                executable = id
                client = installed.map { selected.program == $0.program } ?? false
                arguments = client ? selected.arguments : userArguments
            }
            if game.state == .updating && !client {
                throw LibraryFailure(L10n.text("L’installation de ce jeu est absente ou incomplète. Terminez-la dans son launcher."))
            }
        }
        guard let file = IOSStorePaths.program(executable, documents: documents, resources: resources), Files.isFile(file) else { throw LibraryFailure(L10n.text("Le programme à ouvrir est introuvable.")) }
        if file.pathExtension.lowercased() == "msi" {
            guard LauncherInstallerFormat.inspect(file) == .msi, let installer = resources?.appendingPathComponent("system/Windows/System32/msiexec.exe"), ProgramImport.isX64(installer) else {
                throw LibraryFailure(L10n.text("Le service Windows Installer x64 de Mast est indisponible."))
            }
            guard userArguments.count <= 55, userArguments.reduce(0, { $0 + $1.utf8.count }) <= 6000,
                  !userArguments.contains(where: { $0.contains("\0") }), GameFiles.canStart(file.lastPathComponent) else {
                throw LibraryFailure(L10n.text("Les arguments de lancement sont invalides."))
            }
            let folder = root.appendingPathComponent("MastInstallers/" + UUID().uuidString, isDirectory: true)
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            let copy = folder.appendingPathComponent(file.lastPathComponent)
            try FileManager.default.copyItem(at: file, to: copy)
            let path = "C:\\MastInstallers\\" + folder.lastPathComponent + "\\" + file.lastPathComponent
            return IOSStoreLaunchPlan(profile: profile, executable: "@system/msiexec.exe", environment: env, arguments: ["/i", path] + userArguments, usesClient: false)
        }
        guard ProgramImport.isX64(file) else { throw LibraryFailure(L10n.text("Ce client ou programme est en 32 bits. Le moteur iOS ne peut pas encore l’exécuter.")) }
        guard arguments.count <= 57, arguments.reduce(0, { $0 + $1.utf8.count }) <= 8192, !arguments.contains(where: { $0.contains("\0") }) else {
            throw LibraryFailure(L10n.text("Les arguments de lancement sont invalides."))
        }
        return IOSStoreLaunchPlan(profile: profile, executable: executable, environment: env, arguments: arguments, usesClient: client)
    }
}
