// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI
import Combine
import AVFAudio
import GameController
import UniformTypeIdentifiers

struct LibraryGame: Identifiable, Decodable, Equatable {
    let id: String
    let name: String
    let test: Bool
    let lastPlayed: Double
    let profile: Bool
    let kind: String
    let hidden: Bool
    var programKind: ProgramKind { ProgramKind(rawValue: kind) ?? .application }
}

struct GameSettings: Codable, Equatable {
    var executionMode = 1
    var width = 960
    var height = 540
    var renderScale = 2.0 / 3.0
    var graphicsPreset = "Handheld"
    var fpsLimit = 0
    var vsync = false
    var hdr = false
    var rayTracing = false
    var reduceMotionEffects = false
    var upscaler = "game"
    var upscaleQuality = "game"
    var adaptiveRefresh = true
    var frameGeneration = false
    var upscaleFactor = 1.5
    var textureLodBias = 0.0
    var drawableCount = 0
    var automaticProfile = true
    var touchControls = true
    var hideTouchWithController = true
    var touchOpacity = 0.5
    var touchScale = 1.0
    var controllerDeadzone = 0.12
    var controllerSensitivity = 1.0
    var hapticsEnabled = true
    var hapticsIntensity = 0.7
    var invertY = false
    var swapSticks = false
    var swapTriggers = false
    var showFPS = true
    var showStatistics = true
    var showRAM = true
    var showGPU = true
    var favorite = false
    var mappings: [String: Int] = [:]
    var kind = "application"
    var displayName = ""
    var launcherStore: String? = nil
    var windowsEnvironment: String? = nil
    var gameFolder: String? = nil
    var launchThroughStore: Bool? = nil
    var launchExecutable: String? = nil
    var hidden = false
    var inputMode = "trackpad"
    var pointerSensitivity = 1.0
    var launchArguments = ""
    var microphone: Bool? = nil
    var legacyDirect3D: Bool? = nil
    var programKind: ProgramKind { ProgramKind(rawValue: kind) ?? .application }

    var upscalingProfile: UpscalingProfile? { UpscalingProfile.matching(renderScale) }
    var renderWidth: Int { UpscalingProfile.dimension(width, scale: renderScale) }
    var renderHeight: Int { UpscalingProfile.dimension(height, scale: renderScale) }
    var upscalerName: String { upscaler == "fsr4-lite" ? "FSR 4" : upscaler.hasPrefix("metalfx") ? "MetalFX" : L10n.text("Choix du programme") }
    mutating func applyUpscalingProfile(_ preset: UpscalingProfile) {
        upscaleQuality = preset.rawValue
        renderScale = preset.scale
        upscaleFactor = preset.ratio
    }

    static func load(_ id: String) -> Self {
        let dictionary = MastFrontend.settings(forGame: id)
        guard let data = try? JSONSerialization.data(withJSONObject: dictionary),
              let settings = try? JSONDecoder().decode(Self.self, from: data) else { return Self() }
        return settings
    }
    func save(_ id: String) {
        guard let data = try? JSONEncoder().encode(self),
              let dictionary = (try? JSONSerialization.jsonObject(with: data)) as? [AnyHashable: Any] else { return }
        var stored = dictionary
        guard let arguments = try? LaunchArguments.parse(launchArguments) else { return }
        stored["arguments"] = arguments
        MastFrontend.saveSettings(stored, forGame: id)
    }
}

@MainActor final class ShellModel: ObservableObject {
    @Published var games: [LibraryGame] = []
    @Published private(set) var storeSnapshot = IOSStoreSnapshot()
    private var nativeGames: [LibraryGame] = []
    private var discoveryTask: Task<Void, Never>?
    private var requestingMicrophone = false
    var detectedGames: [String: IOSDetectedStoreGame] { Dictionary(storeSnapshot.games.map { ($0.id, $0) }, uniquingKeysWith: { first, _ in first }) }
    var windowsEnvironments: [IOSWindowsEnvironment] { IOSStorePaths.environments(in: documents) }
    private var documents: URL { FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0] }
    private var resources: URL { Bundle.main.bundleURL.appendingPathComponent("MastResources") }
    func store(of game: LibraryGame) -> String? { GameSettings.load(game.id).launcherStore ?? detectedGames[game.id]?.launcher.rawValue }
    func environment(for launcher: IOSLauncher) -> String {
        let key = "mast.launcher.environment." + launcher.rawValue
        if let id = UserDefaults.standard.string(forKey: key), IOSStorePaths.root(id, documents: documents).map(Files.isFolder) == true { return id }
        return storeSnapshot.clients.first(where: { $0.launcher == launcher })?.environment ?? "legacy"
    }
    func selectEnvironment(_ identifier: String, for launcher: IOSLauncher) {
        guard windowsEnvironments.contains(where: { $0.id == identifier }) else { return }
        UserDefaults.standard.set(identifier, forKey: "mast.launcher.environment." + launcher.rawValue)
        objectWillChange.send()
    }
    @discardableResult func createEnvironment(for launcher: IOSLauncher) throws -> String {
        let count = windowsEnvironments.filter { $0.launcher == launcher }.count
        let env = try IOSStorePaths.create(name: launcher.name + (count > 0 ? " (\(count + 1))" : ""), launcher: launcher, documents: documents)
        selectEnvironment(env.id, for: launcher); reloadGames(); return env.id
    }
    func prepareEnvironment(for launcher: IOSLauncher) throws -> String {
        if let selected = UserDefaults.standard.string(forKey: "mast.launcher.environment." + launcher.rawValue), windowsEnvironments.contains(where: { $0.id == selected }) { return selected }
        if let known = storeSnapshot.clients.first(where: { $0.launcher == launcher }) { selectEnvironment(known.environment, for: launcher); return known.environment }
        if let known = windowsEnvironments.first(where: { $0.launcher == launcher }) { selectEnvironment(known.id, for: launcher); return known.id }
        return try createEnvironment(for: launcher)
    }
    func detectedClients(for launcher: IOSLauncher) -> [LibraryGame] {
        storeSnapshot.clients.filter { $0.launcher == launcher && $0.environment == environment(for: launcher) }.map { client in
            games.first(where: { $0.id == client.programID }) ?? LibraryGame(id: client.programID, name: launcher.name, test: false, lastPlayed: 0, profile: false, kind: "application", hidden: false)
        }
    }
    func clientIsExecutable(_ game: LibraryGame) -> Bool {
        guard let file = IOSStorePaths.program(game.id, documents: documents, resources: resources) else { return false }
        return ProgramImport.isX64(file)
    }
    private func applyStoreSnapshot() {
        var merged = nativeGames
        let recent = UserDefaults.standard.dictionary(forKey: "mast.lastPlayed") ?? [:]
        for record in storeSnapshot.games {
            var settings = GameSettings.load(record.id)
            if settings.kind != ProgramKind.game.rawValue { settings.kind = ProgramKind.game.rawValue; settings.save(record.id) }
            let game = LibraryGame(id: record.id, name: settings.displayName.isEmpty ? record.name : settings.displayName, test: false,
                                   lastPlayed: (recent[record.id] as? NSNumber)?.doubleValue ?? 0, profile: false, kind: "game", hidden: settings.hidden)
            if let index = merged.firstIndex(where: { $0.id == game.id }) { merged[index] = game } else { merged.append(game) }
        }
        games = merged
    }
    @Published var running = false
    @Published var activeID = ""
    @Published var fps = 0.0
    @Published var controllers: [String] = []
    @Published var chromeHidden = false { didSet { MastFrontend.interfaceHidden(chromeHidden) } }
    @Published var chromeHint = false
    @Published var jitReady = false
    @Published var consoleMode = false
    @Published var menuVisible = false
    @Published var logsVisible = false
    @Published var settingsGame: LibraryGame?
    @Published var settingsPage = 0
    @Published var artworkGame: LibraryGame?
    @Published var profile = GameSettings()
    @Published var selected = 0
    @Published var closing = false
    @Published var profileNote = ""
    @Published var guestWidth = 960
    @Published var guestHeight = 540
    @Published var hasWindow = false
    @Published var miniPlayer = false
    @Published var ramBytes: Double?
    @Published var metalBytes = 0.0
    @Published var availableBytes = 0.0
    @Published var gpuPercent: Double?
    @Published var gpuName = L10n.text("GPU Apple")
    @Published var importVisible = false
    @Published var guideVisible = false
    @Published var message: String?
    @Published var dragLocked = false
    private var menuSentEscape = false
    @Published var thermal = "Normal"
    @Published var graphicsCapabilities: [String: Any] = [:]
    @Published var graphicsState: [String: Any] = [:]
    var currentGame: LibraryGame? { games.first { $0.id == activeID } }
    var library: [LibraryGame] {
        games.filter { !$0.test && !$0.hidden }.sorted {
            let a = GameSettings.load($0.id), b = GameSettings.load($1.id)
            if a.favorite != b.favorite { return a.favorite }
            return $0.lastPlayed > $1.lastPlayed
        }
    }
    var touchVisible: Bool { profile.programKind == .game && profile.touchControls && controllers.isEmpty }

    init() {
        consoleMode = UserDefaults.standard.bool(forKey: "mast.consoleMode")
        MastFrontend.consoleMode(consoleMode)
        reloadGames()
        refresh()
    }
    func reloadGames() {
        guard let data = try? JSONSerialization.data(withJSONObject: MastFrontend.games()),
              let items = try? JSONDecoder().decode([LibraryGame].self, from: data) else { return }
        nativeGames = items
        applyStoreSnapshot()
        discoveryTask?.cancel()
        let documents = documents
        discoveryTask = Task { @MainActor in
            let scan = Task.detached(priority: .utility) { IOSStoreDiscovery.scan(documents: documents) }
            let snapshot = await withTaskCancellationHandler { await scan.value } onCancel: { scan.cancel() }
            guard !Task.isCancelled else { return }
            storeSnapshot = snapshot
            applyStoreSnapshot()
        }
    }
    func refresh() {
        let state = MastFrontend.state()
        let nextRunning = state["running"] as? Bool ?? false
        let nextID = state["program"] as? String ?? ""
        if nextID != activeID || (nextRunning && !running) { activeID = nextID; profile = .load(nextID) }
        if running && !nextRunning {
            restoreMiniPlayer()
            chromeHidden = false
            if !closing, let note = state["lastSessionMessage"] as? String, !note.isEmpty { message = note }
            closing = false; menuVisible = false; settingsGame = nil
            MastFrontend.releaseControls()
            reloadGames()
        }
        running = nextRunning
        miniPlayer = nextRunning && (state["miniPlayerActive"] as? Bool ?? false)
        fps = state["fps"] as? Double ?? 0
        controllers = state["controllers"] as? [String] ?? []
        jitReady = state["jitReady"] as? Bool ?? false
        profileNote = state["profileNote"] as? String ?? ""
        guestWidth = state["width"] as? Int ?? 960
        guestHeight = state["height"] as? Int ?? 540
        hasWindow = state["hasWindow"] as? Bool ?? false
        ramBytes = state["memoryFootprintBytes"] as? Double
        metalBytes = state["metalAllocatedBytes"] as? Double ?? 0
        availableBytes = state["memoryAvailableBytes"] as? Double ?? 0
        gpuPercent = state["gpuBusyPercent"] as? Double
        gpuName = state["gpuName"] as? String ?? L10n.text("GPU Apple")
        thermal = state["thermalState"] as? String ?? "Normal"
        graphicsCapabilities = state["graphicsCapabilities"] as? [String: Any] ?? (MastFrontend.graphicsCapabilities() as? [String: Any] ?? [:])
        graphicsState = state["graphics"] as? [String: Any] ?? [:]
    }
    func launch(_ game: LibraryGame) {
        guard !requestingMicrophone else { return }
        if running {
            if game.id == activeID { restoreMiniPlayer() }
            else { message = L10n.text("Fermez le programme en cours avant d’en ouvrir un autre.") }
            return
        }
        profile = .load(game.id)
        do {
            let arguments = try LaunchArguments.parse(profile.launchArguments)
            let snapshot = IOSStoreDiscovery.scan(documents: documents)
            let record = snapshot.games.first(where: { $0.id == game.id })
            if game.programKind == .game { profile.kind = "game" }
            let inferred = IOSStorePaths.program(game.id, documents: documents, resources: resources).map { IOSStorePaths.environment(of: $0, documents: documents) }
            let plan = try IOSStoreLaunch.plan(profile: game.id, game: record, environment: profile.windowsEnvironment ?? inferred,
                                               userArguments: arguments, throughClient: profile.launchThroughStore ?? true,
                                               start: profile.launchExecutable.flatMap { $0.isEmpty ? nil : $0 },
                                               snapshot: snapshot, documents: documents, resources: resources)
            let preferLegacy = profile.legacyDirect3D == true && graphicsCapabilities["legacyDirect3D"] as? Bool == true
            let choices = try IOSStoreLaunch.choices(for: plan, game: record, arguments: profile.launchArguments,
                                                     start: profile.launchExecutable, documents: documents,
                                                     legacyDirect3D: preferLegacy)
            profile.save(game.id)
            let start = {
                self.activeID = game.id
                guard MastFrontend.startProgram(plan.executable, profile: plan.profile, environment: plan.environment,
                                                arguments: plan.arguments, choices: choices, preferLegacyDirect3D: preferLegacy && !plan.usesClient) else {
                    self.message = L10n.text("Le moteur n’a pas accepté ce lancement. Les fichiers et les réglages sont conservés.")
                    return
                }
                self.refresh()
            }
            if profile.microphone == true && AVAudioApplication.shared.recordPermission != .granted {
                requestingMicrophone = true
                Task {
                    let granted = await AVAudioApplication.requestRecordPermission()
                    requestingMicrophone = false
                    if !granted { message = L10n.text("iOS a refusé l’accès au microphone. Le programme démarre sans microphone.") }
                    start()
                }
            } else {
                start()
            }
        } catch { message = error.localizedDescription }
    }
    func press(_ key: Int32) {
        MastFrontend.key(key, down: true)
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.12) { MastFrontend.key(key, down: false) }
    }
    func openMenu(pause: Bool = true) {
        guard running, !menuVisible else { return }
        if miniPlayer { restoreMiniPlayer() }
        chromeHidden = false
        MastFrontend.releaseControls()
        dragLocked = false
        menuSentEscape = pause && profile.programKind == .game
        if menuSentEscape { press(41) }
        menuVisible = true
    }
    func resume() {
        menuVisible = false
        if menuSentEscape { press(41) }
        menuSentEscape = false
    }
    func configure(_ game: LibraryGame, page: Int = 0) {
        settingsPage = page
        settingsGame = game
    }
    func configureCurrent(page: Int = 0) {
        guard let game = currentGame else { return }
        menuVisible = false
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.3) { self.configure(game, page: page) }
    }
    func stop() {
        restoreMiniPlayer()
        closing = true; menuVisible = false; dragLocked = false
        MastFrontend.releaseControls()
        MastFrontend.stopGame()
    }
    func toggleStatistics() {
        guard let game = currentGame else { return }
        var settings = profile
        settings.showStatistics.toggle()
        save(settings, for: game)
    }
    func setTouchControls(_ enabled: Bool) {
        guard let game = currentGame, profile.programKind == .game else { return }
        MastFrontend.releaseControls()
        var settings = profile
        settings.touchControls = enabled
        settings.hideTouchWithController = true
        save(settings, for: game)
    }
    func toggleTouchControls() { setTouchControls(!profile.touchControls) }
    func hideChrome() {
        dragLocked = false
        MastFrontend.releaseControls(); chromeHidden = true; chromeHint = true
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) { self.chromeHint = false }
    }
    func revealChrome() { chromeHidden = false; chromeHint = false }
    func enterMiniPlayer() {
        guard running, hasWindow else { return }
        resume()
        chromeHidden = false
        miniPlayer = MastFrontend.setMiniPlayer(true)
    }
    func restoreMiniPlayer() {
        guard miniPlayer else { return }
        _ = MastFrontend.setMiniPlayer(false)
        miniPlayer = false; chromeHidden = false
    }
    func save(_ settings: GameSettings, for game: LibraryGame) {
        settings.save(game.id)
        if game.id == activeID { profile = settings }
        if !running { reloadGames() }
        objectWillChange.send()
    }
    func navigation(_ action: String) {
        if running {
            if action == "menu" { openMenu(pause: false) }
            return
        }
        guard !library.isEmpty else { return }
        if action == "next" { selected = (selected + 1) % library.count }
        if action == "previous" { selected = (selected + library.count - 1) % library.count }
        if action == "activate" { launch(library[min(selected, library.count - 1)]) }
    }
}

private let accent = Color(red: 0.98, green: 0.41, blue: 0.23)
private let panel = Color(red: 0.095, green: 0.11, blue: 0.15)

struct MastShell: View {
    @StateObject private var model = ShellModel()
    @ObservedObject private var language = LibraryLanguage.shared
    private let clock = Timer.publish(every: 0.35, on: .main, in: .common).autoconnect()
    var body: some View {
        ZStack {
            if model.running && !model.miniPlayer { PlayerOverlay(model: model) }
            else { LibraryView(model: model) }
            if model.running && model.miniPlayer { MiniPlayer(model: model) }
        }
        .preferredColorScheme(.dark)
        .environment(\.locale, language.locale)
        .id(language.code)
        .tint(accent)
        .onReceive(clock) { _ in model.refresh() }
        .onReceive(NotificationCenter.default.publisher(for: Notification.Name("MastControllerNavigation"))) { note in
            model.navigation(note.userInfo?["action"] as? String ?? "")
        }
        .onReceive(NotificationCenter.default.publisher(for: Notification.Name("MastShellTestAction"))) { note in
            switch note.userInfo?["action"] as? String {
            case "launch-library":
                if let identifier = note.userInfo?["program"] as? String {
                    model.reloadGames()
                    Task { @MainActor in
                        for _ in 0..<100 {
                            if let game = model.games.first(where: { $0.id == identifier }) { model.launch(game); return }
                            try? await Task.sleep(for: .milliseconds(50))
                        }
                        model.message = L10n.text("Le programme à ouvrir est introuvable.")
                    }
                }
            case "menu": model.openMenu()
            case "resume": model.resume()
            case "quit": model.stop()
            case "settings": model.configureCurrent()
            case "settings-display":
                if model.running { model.configureCurrent(page: 1) }
                else if let game = model.library.first { model.configure(game, page: 1) }
            case "settings-close": model.settingsGame = nil
            case "mini-player": model.enterMiniPlayer()
            case "mini-player-restore": model.restoreMiniPlayer()
            case "console": model.consoleMode.toggle(); MastFrontend.consoleMode(model.consoleMode)
            case "statistics": model.toggleStatistics()
            case "touch-controls": model.toggleTouchControls()
            case "chrome-hide": model.hideChrome()
            case "chrome-show": model.revealChrome()
            case "haptics-test": MastFrontend.testHaptics()
            case "artwork-done": model.artworkGame = nil
            case "artwork-settings": model.artworkGame = model.library.first { $0.programKind == .game }
            case "language-fr": language.selection = "fr"
            case "language-es": language.selection = "es"
            case "language-en": language.selection = "en"
            case "language-system": language.selection = "system"
            default: break
            }
        }
        .sheet(isPresented: $model.importVisible, onDismiss: { model.reloadGames() }) { ProgramImportView(model: model) }
        .sheet(item: $model.artworkGame) { game in ArtworkPickerView(game: game) }
        .sheet(isPresented: $model.guideVisible) { ProgramGuideView() }
        .alert("Mast", isPresented: Binding(get: { model.message != nil }, set: { if !$0 { model.message = nil } })) { Button("OK") { model.message = nil } } message: { Text(model.message ?? "") }
        .sheet(isPresented: $model.menuVisible) { InGameMenu(model: model).interactiveDismissDisabled() }
        .sheet(item: $model.settingsGame, onDismiss: {
            if model.running && !model.miniPlayer { model.menuVisible = true }
        }) { game in GameSettingsView(model: model, game: game, initialPage: model.settingsPage).interactiveDismissDisabled(model.running) }
        .sheet(isPresented: $model.logsVisible, onDismiss: { if model.running && !model.miniPlayer { model.menuVisible = true } }) { LogView() }
    }
}

struct LibraryView: View {
    @ObservedObject var model: ShellModel
    @ObservedObject private var language = LibraryLanguage.shared
    @ObservedObject private var artwork = LibraryArtwork.shared
    @Environment(\.dynamicTypeSize) private var textSize
    @AppStorage("mast.libraryFilter") private var filter = "all"
    @AppStorage("mast.libraryList") private var list = false
    @AppStorage("mast.librarySort") private var sort = "recent"
    @State private var search = ""
    @State private var tests = false
    var visible: [LibraryGame] {
        let entries = model.library.filter {
            (search.isEmpty || $0.name.localizedCaseInsensitiveContains(search)) &&
            (filter == "all" || $0.kind == filter || (filter == "favorites" && GameSettings.load($0.id).favorite))
        }
        return sort == "name" ? entries.sorted { $0.name.localizedStandardCompare($1.name) == .orderedAscending } : entries
    }
    var body: some View {
        NavigationStack {
            GeometryReader { size in
                ScrollView {
                    VStack(alignment: .leading, spacing: 22) {
                        if model.running {
                            Button { model.restoreMiniPlayer() } label: {
                                Label(L10n.text("Revenir au programme"), systemImage: "pip.exit").frame(maxWidth: .infinity, minHeight: 44)
                            }.buttonStyle(.bordered).accessibilityIdentifier("returnToRunningProgram")
                        }
                        ViewThatFits(in: .horizontal) {
                            HStack(alignment: .top) { heading; Spacer(minLength: 24); status }
                            VStack(alignment: .leading, spacing: 14) { heading; status }
                        }
                        if textSize.isAccessibilitySize {
                            VStack(spacing: 10) { searchField; addProgramButton }
                        } else { HStack(spacing: 10) { searchField; addProgramButton } }
                        NavigationLink { LauncherCatalogView(model: model) } label: {
                            Label(L10n.text("Launchers et boutiques"), systemImage: "bag").frame(minHeight: 44)
                        }.accessibilityIdentifier("launcherCatalog")
                        ScrollView(.horizontal, showsIndicators: false) {
                            HStack(spacing: 8) {
                                filterButton(L10n.text("Tout"), "all", "square.grid.2x2")
                                filterButton(L10n.text("Applications"), "application", "macwindow")
                                filterButton(L10n.text("Jeux"), "game", "gamecontroller")
                                filterButton(L10n.text("Installateurs"), "installer", "shippingbox")
                                filterButton(L10n.text("Favoris"), "favorites", "star")
                            }
                        }
                        HStack {
                            Text(L10n.programCount(visible.count)).font(.subheadline).foregroundStyle(.secondary)
                            Spacer()
                            Menu { Picker(L10n.text("Trier"), selection: $sort) { Text(L10n.text("Dernière utilisation")).tag("recent"); Text(L10n.text("Nom")).tag("name") } } label: { Image(systemName: "arrow.up.arrow.down").frame(minWidth: 44, minHeight: 44) }.accessibilityLabel(L10n.text("Trier les programmes"))
                            Button { list.toggle() } label: { Image(systemName: list ? "square.grid.2x2" : "list.bullet").frame(minWidth: 44, minHeight: 44) }.accessibilityLabel(list ? L10n.text("Afficher les cartes") : L10n.text("Afficher la liste"))
                        }
                        if visible.isEmpty {
                            ContentUnavailableView(search.isEmpty ? L10n.text("Votre espace Windows") : L10n.text("Aucun résultat"), systemImage: "macwindow.badge.plus", description: Text(search.isEmpty ? L10n.text("Importez le dossier complet d’une application portable ou son installateur .exe x64, puis choisissez le programme à ouvrir.") : L10n.text("Essayez un autre nom ou une autre catégorie.")))
                        }
                        if model.consoleMode, model.library.indices.contains(model.selected) {
                            let game = model.library[model.selected]
                            GameCard(game: game, large: true, launch: { model.launch(game) }, settings: { model.configure(game) }, display: { model.configure(game, page: 1) }).frame(minHeight: 260)
                        } else if list || textSize.isAccessibilitySize {
                            LazyVStack(spacing: 12) { ForEach(visible) { game in programRow(game) } }
                        } else {
                            let count = LibraryLayout.columns(width: size.size.width, largeText: false)
                            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 18), count: count), spacing: 18) {
                                ForEach(visible) { game in
                                    GameCard(game: game, large: model.consoleMode, launch: { model.launch(game) }, settings: { model.configure(game) }, display: { model.configure(game, page: 1) }).frame(minHeight: model.consoleMode ? 260 : 225)
                                }
                            }
                        }
                        if model.consoleMode { Text(L10n.text("Croix / A : ouvrir · Croix directionnelle : choisir")).font(.caption).foregroundStyle(.secondary) }
                        Button { model.guideVisible = true } label: {
                            HStack(spacing: 14) {
                                Image(systemName: "questionmark.circle").font(.title2)
                                VStack(alignment: .leading, spacing: 4) {
                                    Text(L10n.text("Bien démarrer avec vos applications")).font(.headline)
                                    Text(L10n.text("Fichiers, installation, clavier, souris et compatibilité")).font(.caption).foregroundStyle(.secondary)
                                }
                                Spacer(minLength: 0)
                                Image(systemName: "chevron.right")
                            }.padding(18).frame(maxWidth: .infinity, alignment: .leading).background(panel, in: RoundedRectangle(cornerRadius: 18))
                        }.buttonStyle(.plain)
                        if !model.games.filter({ $0.hidden }).isEmpty {
                            DisclosureGroup(L10n.text("Programmes masqués")) {
                                ForEach(model.games.filter(\.hidden)) { game in
                                    Button(L10n.format("Réafficher {0}", game.name)) { var settings = GameSettings.load(game.id); settings.hidden = false; model.save(settings, for: game) }.padding(.vertical, 8)
                                }
                            }.font(.subheadline)
                        }
                        if !model.games.filter({ $0.test }).isEmpty {
                            DisclosureGroup(L10n.text("Outils de validation"), isExpanded: $tests) {
                                ForEach(model.games.filter(\.test)) { game in
                                    Button { model.launch(game) } label: { Label(game.name, systemImage: "testtube.2").frame(maxWidth: .infinity, alignment: .leading).padding(.vertical, 8) }
                                }
                            }.font(.subheadline).foregroundStyle(.secondary)
                        }
                        Text(L10n.text("Exécution locale sur l’iPhone · Compatibilité selon l’application")).font(.caption2).foregroundStyle(.tertiary)
                    }.padding(size.size.width < 380 ? 16 : 24).frame(maxWidth: 1260).frame(maxWidth: .infinity)
                }.background(LinearGradient(colors: [Color(red: 0.055, green: 0.065, blue: 0.095), Color(red: 0.025, green: 0.03, blue: 0.045)], startPoint: .topLeading, endPoint: .bottomTrailing)).refreshable { model.reloadGames() }
            }
            .toolbar {
                ToolbarItemGroup(placement: .topBarTrailing) {
                    Button { model.reloadGames() } label: { Image(systemName: "arrow.clockwise") }.accessibilityLabel(L10n.text("Actualiser les programmes installés"))
                    Menu {
                        Picker(L10n.text("Langue de la bibliothèque"), selection: $language.selection) {
                            Text(L10n.text("Automatique (iPhone)")).tag("system")
                            Text(verbatim: "Français").tag("fr")
                            Text(verbatim: "Español").tag("es")
                            Text(verbatim: "English").tag("en")
                        }.accessibilityIdentifier("libraryLanguagePicker")
                        Toggle(L10n.text("Vignettes automatiques (Steam)"), isOn: $artwork.automatic)
                        Toggle(L10n.text("Mode console"), isOn: Binding(get: { model.consoleMode }, set: { model.consoleMode = $0; if $0 { filter = "all" }; MastFrontend.consoleMode($0) }))
                        Button(L10n.text("Aide et compatibilité"), systemImage: "questionmark.circle") { model.guideVisible = true }
                        Button(L10n.text("Journal Mast"), systemImage: "terminal") { model.logsVisible = true }
                    } label: { Image(systemName: "ellipsis.circle") }.accessibilityLabel(L10n.text("Options de Mast"))
                }
            }
        }
    }
    var searchField: some View {
        HStack(spacing: 10) {
            Image(systemName: "magnifyingglass").foregroundStyle(.secondary)
            TextField(L10n.text("Rechercher un programme"), text: $search).textInputAutocapitalization(.never).autocorrectionDisabled().accessibilityLabel(L10n.text("Rechercher une application ou un jeu"))
            if !search.isEmpty { Button { search = "" } label: { Image(systemName: "xmark.circle.fill").frame(minWidth: 44, minHeight: 44) }.accessibilityLabel(L10n.text("Effacer la recherche")) }
        }.padding(.horizontal, 14).frame(minHeight: 50).background(.white.opacity(0.055), in: RoundedRectangle(cornerRadius: 16))
            .overlay(RoundedRectangle(cornerRadius: 16).stroke(.white.opacity(0.06)))
    }
    var addProgramButton: some View {
        Button { model.importVisible = true } label: {
            Label(L10n.text("Ajouter"), systemImage: "plus").font(.subheadline.bold()).padding(.horizontal, 6).frame(minHeight: 38)
        }.buttonStyle(.borderedProminent).buttonBorderShape(.roundedRectangle(radius: 15)).accessibilityLabel(L10n.text("Ajouter un programme")).accessibilityIdentifier("addWindowsProgram")
    }
    var heading: some View {
        VStack(alignment: .leading, spacing: 7) {
            HStack(spacing: 10) {
                Image(systemName: "mountain.2.fill").foregroundStyle(accent).font(.title2)
                Text("Mast").font(textSize.isAccessibilitySize ? .title.bold() : .system(size: 34, weight: .bold, design: .rounded))
            }
            Text(L10n.text("Vos applications et jeux Windows")).font(.subheadline).foregroundStyle(.secondary)
        }
    }
    var status: some View {
        HStack(spacing: 8) {
            Label(model.jitReady ? L10n.text("JIT disponible") : L10n.text("JIT à activer"), systemImage: model.jitReady ? "bolt.fill" : "bolt.slash")
                .foregroundStyle(model.jitReady ? Color.green : Color.orange)
            if !model.controllers.isEmpty { Image(systemName: "gamecontroller.fill").foregroundStyle(.secondary).accessibilityLabel(L10n.format("{0} manette(s)", model.controllers.count)) }
        }.font(.caption.weight(.semibold)).padding(.horizontal, 12).padding(.vertical, 9).background(.white.opacity(0.055), in: Capsule())
    }
    func filterButton(_ title: String, _ id: String, _ symbol: String) -> some View {
        Button { filter = id } label: { Label(title, systemImage: symbol).font(.subheadline).padding(.horizontal, 13).frame(minHeight: 44).background(filter == id ? accent.opacity(0.22) : .white.opacity(0.035), in: Capsule()).overlay(Capsule().stroke(filter == id ? accent.opacity(0.7) : .white.opacity(0.08))) }.buttonStyle(.plain).accessibilityAddTraits(filter == id ? .isSelected : [])
    }
    func programRow(_ game: LibraryGame) -> some View {
        VStack(alignment: .leading, spacing: 10) {
        HStack(spacing: 12) {
            Button { model.launch(game) } label: {
                HStack(spacing: 14) {
                    ProgramArtwork(game: game).frame(width: 64, height: 54).clipShape(RoundedRectangle(cornerRadius: 8))
                    VStack(alignment: .leading, spacing: 5) { Text(game.name).font(.headline).multilineTextAlignment(.leading); Text(game.programKind.title).font(.caption).foregroundStyle(.secondary) }
                    Spacer(minLength: 0)
                    Image(systemName: "play.fill")
                }.frame(minHeight: 64)
            }.buttonStyle(.plain)
            Button { model.configure(game) } label: { Image(systemName: "slider.horizontal.3").frame(minWidth: 44, minHeight: 44) }.accessibilityLabel(L10n.format("Configurer {0}", game.name))
        }
        Button { model.configure(game, page: 1) } label: { Label(L10n.text("Affichage"), systemImage: "display").frame(maxWidth: .infinity, minHeight: 36, alignment: .leading) }
            .buttonStyle(.bordered).accessibilityLabel(L10n.format("Affichage de {0}", game.name)).accessibilityIdentifier("displaySettings.\(game.id)")
        }.padding(14).background(panel, in: RoundedRectangle(cornerRadius: 18))
            .contextMenu { Button(L10n.text("Modifier la vignette"), systemImage: "photo") { model.artworkGame = game } }
    }
}

struct GameCard: View {
    let game: LibraryGame
    let large: Bool
    let launch: () -> Void
    let settings: () -> Void
    let display: () -> Void
    @State private var artworkVisible = false
    var body: some View {
        ZStack(alignment: .bottomLeading) {
            LinearGradient(colors: game.profile ? [Color(red: 0.38, green: 0.07, blue: 0.10), .black] : [Color.indigo.opacity(0.45), panel], startPoint: .topTrailing, endPoint: .bottomLeading)
            ProgramArtwork(game: game, cover: true)
            LinearGradient(colors: [.black.opacity(0.12), .black.opacity(0.88)], startPoint: .top, endPoint: .bottom)
            VStack(alignment: .leading, spacing: 14) {
                HStack {
                    Label(game.programKind.title, systemImage: game.programKind.icon).font(.caption.weight(.semibold)).foregroundStyle(.secondary)
                    if GameSettings.load(game.id).favorite { Image(systemName: "star.fill").font(.caption).foregroundStyle(.yellow) }
                    Spacer()
                    Button(action: settings) { Image(systemName: "slider.horizontal.3").frame(minWidth: 44, minHeight: 44).background(.white.opacity(0.09), in: Circle()) }.accessibilityLabel(L10n.format("Configurer {0}", game.name))
                }
                Spacer(minLength: 12)
                Text(game.name).font(large ? .largeTitle.weight(.bold) : .title2.weight(.bold)).lineLimit(3).fixedSize(horizontal: false, vertical: true)
                if game.programKind == .game { GameProfileBadges(settings: GameSettings.load(game.id)) }
                ViewThatFits(in: .horizontal) {
                    HStack(spacing: 8) { launchButton.fixedSize(); displayButton.fixedSize(); Spacer(minLength: 0) }
                    VStack(alignment: .leading, spacing: 8) { launchButton; displayButton }
                }
            }.padding(20)
        }.clipShape(RoundedRectangle(cornerRadius: 24)).overlay(RoundedRectangle(cornerRadius: 24).stroke(.white.opacity(0.13))).shadow(color: .black.opacity(0.18), radius: 14, y: 7)
            .contextMenu { Button(L10n.text("Modifier la vignette"), systemImage: "photo") { artworkVisible = true } }
            .sheet(isPresented: $artworkVisible) { ArtworkPickerView(game: game) }
    }
    private var launchButton: some View {
        Button(action: launch) { Label(game.programKind == .game ? L10n.text("Jouer") : game.programKind == .installer ? L10n.text("Installer…") : L10n.text("Ouvrir"), systemImage: "play.fill").font(.subheadline.weight(.bold)).padding(.horizontal, 18).frame(minHeight: 44).background(accent, in: Capsule()) }.buttonStyle(.plain)
    }
    private var displayButton: some View {
        Button(action: display) { Label(L10n.text("Affichage"), systemImage: "display").font(.subheadline.weight(.semibold)).padding(.horizontal, 12).frame(minHeight: 44).background(.white.opacity(0.12), in: Capsule()) }
            .buttonStyle(.plain).accessibilityLabel(L10n.format("Affichage de {0}", game.name)).accessibilityIdentifier("displaySettings.\(game.id)")
    }
}

private struct GameProfileBadges: View {
    let settings: GameSettings
    var body: some View {
        ViewThatFits(in: .horizontal) {
            HStack(spacing: 8) { engine; quality; fps }
            VStack(alignment: .leading, spacing: 6) { HStack(spacing: 8) { engine; quality }; fps }
        }.font(.caption2.weight(.semibold))
    }
    private var engine: some View { Text(settings.upscaler == "game" ? L10n.text("Choix du programme") : settings.upscalerName).padding(.horizontal, 9).padding(.vertical, 5).background(.black.opacity(0.4), in: Capsule()) }
    private var quality: some View { Text(settings.upscalingProfile?.title ?? L10n.text("Échelle personnalisée")).padding(.horizontal, 9).padding(.vertical, 5).background(.black.opacity(0.4), in: Capsule()) }
    private var fps: some View { Text(settings.fpsLimit == 0 ? "∞ FPS" : "\(settings.fpsLimit) FPS").padding(.horizontal, 9).padding(.vertical, 5).background(.black.opacity(0.4), in: Capsule()).accessibilityLabel(settings.fpsLimit == 0 ? L10n.text("Sans limite") : "\(settings.fpsLimit) FPS") }
}

private struct SessionChromeHeights: PreferenceKey {
    static var defaultValue: [String: CGFloat] = [:]
    static func reduce(value: inout [String: CGFloat], nextValue: () -> [String: CGFloat]) { value.merge(nextValue(), uniquingKeysWith: max) }
}

struct PlayerOverlay: View {
    @ObservedObject var model: ShellModel
    @State private var chromeHeights: [String: CGFloat] = [:]
    var body: some View {
        GeometryReader { geometry in
            ZStack {
                if !model.hasWindow {
                    Color.black
                    VStack(spacing: 18) {
                        ProgressView().controlSize(.large)
                        Text(model.profile.programKind == .game ? L10n.text("Préparation du jeu") : L10n.text("Ouverture de l’application")).font(.title3.bold())
                        Text(model.jitReady ? L10n.text("Chargement du programme et de ses ressources…") : L10n.text("Activation du JIT, puis ouverture du programme…")).font(.caption).foregroundStyle(.secondary)
                    }
                }
                DesktopPointerSurface(model: model)
                if model.touchVisible && model.hasWindow && !model.menuVisible && model.settingsGame == nil && !model.logsVisible {
                    TouchController(opacity: model.profile.touchOpacity, scale: model.profile.touchScale)
                        .padding(.top, max(8, geometry.safeAreaInsets.top) + (model.chromeHidden ? 0 : (chromeHeights["toolbar"] ?? 52) + 16 + (model.profile.showStatistics ? 8 + (chromeHeights["statistics"] ?? 58) : 0)))
                        .padding(.bottom, max(12, geometry.safeAreaInsets.bottom))
                        .padding(.leading, max(12, geometry.safeAreaInsets.leading))
                        .padding(.trailing, max(12, geometry.safeAreaInsets.trailing))
                }
                if !model.chromeHidden { VStack(alignment: .leading, spacing: 8) {
                    SessionToolbar(model: model).background(GeometryReader { reader in
                        Color.clear.preference(key: SessionChromeHeights.self, value: ["toolbar": reader.size.height])
                    })
                    if model.profile.showStatistics {
                        StatisticsHUD(model: model).padding(.horizontal, 12).background(GeometryReader { reader in
                            Color.clear.preference(key: SessionChromeHeights.self, value: ["statistics": reader.size.height])
                        })
                    }
                    Spacer()
                }.padding(.top, max(8, geometry.safeAreaInsets.top))
                    .padding(.bottom, max(8, geometry.safeAreaInsets.bottom))
                    .padding(.leading, max(8, geometry.safeAreaInsets.leading))
                    .padding(.trailing, max(8, geometry.safeAreaInsets.trailing)) }
                ChromeRevealGesture { model.revealChrome() }.frame(width: 0, height: 0).allowsHitTesting(false)
                if model.chromeHidden && model.chromeHint {
                    Text(L10n.text("Touchez deux fois avec deux doigts pour réafficher les menus.")).font(.caption).padding(12)
                        .background(.black.opacity(0.8), in: Capsule()).frame(maxHeight: .infinity, alignment: .top).padding(.top, 12).allowsHitTesting(false)
                }
                if model.closing {
                    VStack(spacing: 14) { ProgressView(); Text(L10n.text("Retour à la bibliothèque…")) }.padding(30).background(.regularMaterial, in: RoundedRectangle(cornerRadius: 20))
                }
            }.ignoresSafeArea(.container)
        }.onPreferenceChange(SessionChromeHeights.self) { chromeHeights = $0 }
            .onChange(of: model.touchVisible) { _, visible in if !visible { MastFrontend.releaseControls() } }
            .onDisappear { MastFrontend.releaseControls() }
    }
}

struct StatisticsHUD: View {
    @ObservedObject var model: ShellModel
    private func memory(_ bytes: Double) -> String { String(format: L10n.text("%.2f Go"), locale: L10n.locale, bytes / 1_073_741_824) }
    var body: some View {
        VStack(alignment: .leading, spacing: 3) {
            if model.profile.showFPS {
                if let framegen = model.graphicsState["frameGeneration"] as? [String: Any], framegen["externalGenerationActive"] as? Bool == true {
                    Text(model.fps > 0 ? String(format: "%.1f FPS", locale: L10n.locale, model.fps) : "FPS —").fontWeight(.bold).accessibilityIdentifier("gameFPS")
                    Text(L10n.text("Génération d’images gérée par le jeu"))
                } else if let framegen = model.graphicsState["frameGeneration"] as? [String: Any], framegen["requested"] as? Bool == true {
                    Text(L10n.format("Rendu {0} FPS · affichage {1} FPS", String(framegen["renderFPS"] as? Int ?? 0), String(framegen["displayFPS"] as? Int ?? 0))).fontWeight(.bold).accessibilityIdentifier("gameFPS")
                    if (framegen["generatedPresentedFrames"] as? Int ?? 0) == 0 { Text(L10n.text("Interpolation en attente de données du jeu")) }
                } else {
                    Text(model.fps > 0 ? String(format: "%.1f FPS · %.1f ms", locale: L10n.locale, model.fps, 1000 / model.fps) : "FPS —").fontWeight(.bold).accessibilityIdentifier("gameFPS")
                }
                if let fsr = model.graphicsState["fsr4"] as? [String: Any], model.profile.upscaler == "fsr4-lite" {
                    Text(fsr["nativeActive"] as? Bool == true ? L10n.text("FSR4 natif actif") : L10n.text("Repli MetalFX Temporal"))
                }
                if model.profile.upscaler == "metalfx-temporal", let temporal = model.graphicsState["temporal"] as? [String: Any] {
                    let source = temporal["lastSource"] as? Int ?? 0
                    Text(source == 1 ? L10n.text("MetalFX Temporal · entrée AMD") : source == 2 || source == 3 ? L10n.text("MetalFX Temporal · entrée DLSS/NGX") : L10n.text("En attente des données temporelles du jeu"))
                }
            }
            if model.profile.showRAM {
                Text(L10n.format("RAM app {0} · dispo {1}", model.ramBytes.map(memory) ?? L10n.text("n/d"), memory(model.availableBytes)))
            }
            if model.profile.showGPU {
                Text(L10n.format("Metal {0} · GPU observé {1}", memory(model.metalBytes), model.gpuPercent.map { String(format: "%.0f %%", locale: L10n.locale, $0) } ?? L10n.text("n/d")))
            }
            if model.thermal != "Normal" { Text(L10n.text(model.thermal)).foregroundStyle(.orange) }
        }.font(.system(size: 10, design: .monospaced)).padding(.horizontal, 10).padding(.vertical, 7).background(.black.opacity(0.7), in: RoundedRectangle(cornerRadius: 10)).allowsHitTesting(false).accessibilityIdentifier("graphicsStatisticsHUD")
    }
}


struct TouchController: View {
    let opacity: Double
    let scale: Double
    var body: some View { NativeTouchController(opacity: opacity, scale: scale) }
}

struct TouchModePicker: View {
    @Binding var automatic: Bool
    var body: some View {
        Picker(L10n.text("Mode des commandes"), selection: $automatic) {
            Text(L10n.text("Automatique")).tag(true)
            Text(L10n.text("Manette")).tag(false)
        }.pickerStyle(.menu)
    }
}

struct InGameMenu: View {
    @ObservedObject var model: ShellModel
    @State private var confirmQuit = false
    var body: some View {
        NavigationStack {
            List {
                Section {
                    HStack {
                        Image(systemName: model.profile.programKind == .game ? "gamecontroller.fill" : "macwindow")
                            .foregroundStyle(accent).font(.title)
                        VStack(alignment: .leading, spacing: 5) {
                            Text(model.currentGame?.name ?? L10n.text("Programme en cours")).font(.headline)
                            if model.profile.programKind == .game {
                                Text(String(format: "%.1f FPS · %d × %d", locale: L10n.locale, model.fps, model.guestWidth, model.guestHeight))
                                    .font(.caption.monospacedDigit()).foregroundStyle(.secondary)
                            } else if model.hasWindow {
                                Text("\(model.guestWidth) × \(model.guestHeight)")
                                    .font(.caption.monospacedDigit()).foregroundStyle(.secondary)
                            }
                        }
                    }.padding(.vertical, 10)
                    HStack(spacing: 8) {
                        shortcut(L10n.text("Reprendre"), "play.fill", id: "resumeFromMenu") { model.resume() }
                        shortcut(L10n.text("Affichage"), "display", id: "inGameDisplaySettings") { model.configureCurrent(page: 1) }
                        shortcut(L10n.text("Mini-fenêtre"), "pip.enter", id: "enterMiniPlayer", enabled: model.hasWindow) { model.enterMiniPlayer() }
                    }.listRowBackground(Color.clear).listRowInsets(EdgeInsets(top: 4, leading: 0, bottom: 10, trailing: 0))
                }
                Section(L10n.text("Pendant l’utilisation")) {
                    Text(L10n.text("Le programme reste visible pendant la navigation dans Mast. Glissez son en-tête pour le déplacer, pincez pour le redimensionner. Ce mode reste dans Mast.")).font(.caption).foregroundStyle(.secondary)
                    Button(L10n.text("Masquer les menus Mast"), systemImage: "arrow.up.left.and.arrow.down.right") { model.resume(); model.hideChrome() }
                    Text(L10n.text("Touchez deux fois avec deux doigts pour réafficher les menus.")).font(.caption).foregroundStyle(.secondary)
                    if model.profile.programKind == .game {
                        TouchModePicker(automatic: Binding(get: { model.profile.touchControls }, set: { model.setTouchControls($0) }))
                        if !model.controllers.isEmpty {
                            Label(L10n.text("Manette connectée : commandes tactiles masquées"), systemImage: "gamecontroller.fill").font(.caption).foregroundStyle(.secondary)
                        }
                        Text(L10n.text("Automatique : les touches reviennent sans manette. Manette : elles restent masquées. Le bouton Touches permet de changer pendant la partie.")).font(.caption).foregroundStyle(.secondary)
                    }
                    Toggle(L10n.text("Statistiques graphiques"), isOn: Binding(get: { model.profile.showStatistics }, set: { _ in model.toggleStatistics() }))
                    Button { model.configureCurrent() } label: { Label(L10n.text("Manettes, commandes et réglages"), systemImage: "slider.horizontal.3") }
                    Button { model.menuVisible = false; DispatchQueue.main.asyncAfter(deadline: .now() + 0.3) { model.logsVisible = true } } label: { Label(L10n.text("Journal de diagnostic"), systemImage: "terminal") }
                    HStack { Label(L10n.text("Manettes connectées"), systemImage: "gamecontroller"); Spacer(); Text("\(model.controllers.count)").foregroundStyle(.secondary) }
                    ForEach(model.controllers, id: \.self) { Text($0).font(.caption).foregroundStyle(.secondary) }
                }
                Section {
                    Button(role: .destructive) { confirmQuit = true } label: { Label(L10n.text("Fermer le programme et revenir à Mast"), systemImage: "rectangle.portrait.and.arrow.right") }.accessibilityIdentifier("returnToMast")
                } footer: { Text(L10n.text("Maintenez Options / Menu sur une manette pour ouvrir ce menu Mast.")) }
            }.navigationTitle(L10n.text("Menu Mast")).navigationBarTitleDisplayMode(.inline)
                .confirmationDialog(L10n.text("Fermer le programme ?"), isPresented: $confirmQuit, titleVisibility: .visible) {
                    Button(L10n.text("Fermer le programme"), role: .destructive) { model.stop() }
                } message: { Text(L10n.text("Enregistrez vos documents ou votre progression dans le programme avant de le fermer. Mast restera ouvert.")) }
        }.tint(accent).presentationDetents([.large])
    }
    private func shortcut(_ title: String, _ symbol: String, id: String, enabled: Bool = true, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            VStack(spacing: 8) { Image(systemName: symbol).font(.title3); Text(title).font(.caption.weight(.semibold)).multilineTextAlignment(.center) }
                .frame(maxWidth: .infinity, minHeight: 78).padding(.horizontal, 4).background(accent.opacity(0.13), in: RoundedRectangle(cornerRadius: 15))
        }.buttonStyle(.plain).foregroundStyle(accent).disabled(!enabled).accessibilityIdentifier(id)
    }

}

private var controlChoices: [(Int, String)] { [(0,L10n.text("Désactivé")),(4096,L10n.text("Croix / A")),(8192,L10n.text("Rond / B")),(16384,L10n.text("Carré / X")),(32768,L10n.text("Triangle / Y")),(256,"L1 / LB"),(512,"R1 / RB"),(64,"L3"),(128,"R3"),(16,L10n.text("Options / Menu")),(32,L10n.text("Share / Retour")),(1,L10n.text("Haut")),(2,L10n.text("Bas")),(4,L10n.text("Gauche")),(8,L10n.text("Droite"))] }

private struct SettingsChoice<Value: Hashable>: Identifiable {
    let id: Value
    let title: String
    init(_ id: Value, _ title: String) { self.id = id; self.title = title }
}

private struct SettingsChoiceGrid<Value: Hashable>: View {
    @Binding var selection: Value
    let options: [SettingsChoice<Value>]
    let identifier: String
    var minimum: CGFloat = 76
    var body: some View {
        LazyVGrid(columns: [GridItem(.adaptive(minimum: minimum), spacing: 8)], spacing: 8) {
            ForEach(options) { option in
                Button { selection = option.id } label: {
                    Text(option.title).font(.subheadline.weight(.semibold)).multilineTextAlignment(.center)
                        .padding(.horizontal, 8).frame(maxWidth: .infinity, minHeight: 44)
                        .background(selection == option.id ? accent.opacity(0.20) : Color.primary.opacity(0.05), in: RoundedRectangle(cornerRadius: 10))
                        .overlay(RoundedRectangle(cornerRadius: 10).stroke(selection == option.id ? accent : Color.primary.opacity(0.12)))
                }.buttonStyle(.plain).foregroundStyle(selection == option.id ? accent : .primary)
                    .accessibilityAddTraits(selection == option.id ? .isSelected : [])
                    .accessibilityIdentifier("\(identifier).\(String(describing: option.id))")
            }
        }.padding(.vertical, 4)
    }
}

struct GameSettingsView: View {
    @Environment(\.dynamicTypeSize) private var settingsTextSize
    @ObservedObject var model: ShellModel
    let game: LibraryGame
    @Environment(\.dismiss) private var dismiss
    @State private var settings: GameSettings
    @State private var page = 0
    @State private var artworkVisible = false
    @ObservedObject private var artwork = LibraryArtwork.shared
    init(model: ShellModel, game: LibraryGame, initialPage: Int = 0) { self.model = model; self.game = game; _settings = State(initialValue: .load(game.id)); _page = State(initialValue: initialPage) }
    var body: some View {
        NavigationStack {
            TabView(selection: $page) {
                Form { gameOptions }.tabItem { Label(L10n.text("Général"), systemImage: "gearshape") }.tag(0)
                Form { graphics }.accessibilityIdentifier("displaySettingsForm").tabItem { Label(L10n.text("Affichage"), systemImage: "display") }.tag(1)
                Form { controllers }.tabItem { Label(L10n.text("Manettes"), systemImage: "gamecontroller") }.tag(2)
                Form { touch }.tabItem { Label(L10n.text("Commandes"), systemImage: "hand.draw") }.tag(3)
            }.navigationTitle([L10n.text("Général"), L10n.text("Affichage"), L10n.text("Manettes"), L10n.text("Commandes")][max(0, min(3, page))]).navigationBarTitleDisplayMode(.inline)
                .toolbar {
                    ToolbarItem(placement: .principal) {
                        VStack(spacing: 2) {
                            Text([L10n.text("Général"), L10n.text("Affichage"), L10n.text("Manettes"), L10n.text("Commandes")][max(0, min(3, page))]).font(.headline)
                            Text(game.name).font(.caption2).foregroundStyle(.secondary).lineLimit(1)
                        }.accessibilityElement(children: .combine)
                    }
                    ToolbarItem(placement: .confirmationAction) { Button(L10n.text("Terminé")) { model.save(settings, for: game); dismiss() }.bold().disabled(argumentError != nil) }
                }
                .onChange(of: settings) { _, value in model.save(value, for: game) }
        }.presentationDetents([.large])
            .sheet(isPresented: $artworkVisible) { ArtworkPickerView(game: game) }
    }
    var argumentError: String? { do { _ = try LaunchArguments.parse(settings.launchArguments); return nil } catch { return error.localizedDescription } }
    @ViewBuilder var gameOptions: some View {
        Section(L10n.text("Vignette du programme")) {
            HStack(spacing: 14) {
                ProgramArtwork(game: game).frame(width: 96, height: 64).clipShape(RoundedRectangle(cornerRadius: 10))
                VStack(alignment: .leading, spacing: 6) {
                    Text(artwork.source(game.id)).font(.caption).foregroundStyle(.secondary)
                    Button(L10n.text("Modifier la vignette")) { artworkVisible = true }
                }
            }
            Text(L10n.text("Jeux : visuels Steam si le titre correspond exactement. Applications : icône Windows locale. Vous pouvez aussi choisir votre propre image.")).font(.caption).foregroundStyle(.secondary)
        }
        Section(L10n.text("Ce programme")) {
            TextField(L10n.text("Nom dans la bibliothèque"), text: $settings.displayName)
            Picker(L10n.text("Type"), selection: $settings.kind) { ForEach(ProgramKind.allCases) { Text($0.title).tag($0.rawValue) } }.accessibilityIdentifier("program.kind")
            Text(game.id).font(.caption.monospaced()).textSelection(.enabled).foregroundStyle(.secondary)
            Text(L10n.text("Dossier de travail : celui de l’exécutable.")).font(.caption).foregroundStyle(.secondary)
            Toggle(L10n.text("Favori"), isOn: $settings.favorite)
            Toggle(L10n.text("Autoriser le microphone"), isOn: Binding(get: { settings.microphone ?? false }, set: { settings.microphone = $0 }))
            Picker(L10n.text("Exécution"), selection: $settings.executionMode) {
                Text(L10n.text("JIT avec le Mac")).tag(1); Text(L10n.text("JIT avec StikDebug")).tag(0); Text(L10n.text("Interprétation")).tag(2)
            }
            Toggle(L10n.text("Afficher les statistiques"), isOn: $settings.showStatistics)
            Toggle(L10n.text("FPS et temps par image"), isOn: $settings.showFPS).disabled(!settings.showStatistics)
            Toggle(L10n.text("RAM de l’application"), isOn: $settings.showRAM).disabled(!settings.showStatistics)
            Toggle(L10n.text("Mémoire Metal et GPU"), isOn: $settings.showGPU).disabled(!settings.showStatistics)
        }
        Section(L10n.text("Lancement")) {
            if let detected = model.detectedGames[game.id] {
                LabeledContent(L10n.text("Boutique"), value: detected.launcher.name)
                LabeledContent(L10n.text("Environnement"), value: model.windowsEnvironments.first(where: { $0.id == detected.environment })?.name ?? detected.environment)
                TextField(L10n.text("Exécutable"), text: Binding(get: { settings.launchExecutable ?? "" }, set: { settings.launchExecutable = $0.isEmpty ? nil : $0 }))
                    .textInputAutocapitalization(.never).autocorrectionDisabled()
                    .accessibilityIdentifier("program.launchExecutable")
                if detected.launcher.startArguments(detected.number) != nil {
                    Toggle(L10n.text("Lancer via le client de la boutique"), isOn: Binding(get: { settings.launchThroughStore ?? true }, set: { settings.launchThroughStore = $0 }))
                }
                Text(L10n.format("Détecté via {0}", detected.metadata)).font(.caption).foregroundStyle(.secondary)
            } else {
                Picker(L10n.text("Environnement Windows"), selection: Binding(get: { settings.windowsEnvironment ?? "legacy" }, set: { settings.windowsEnvironment = $0 })) {
                    ForEach(model.windowsEnvironments) { environment in Text(environment.name).tag(environment.id) }
                }
            }
            if supportsGraphics("legacyDirect3D") && !game.test && !game.id.hasPrefix("@system/") {
                Toggle(L10n.text("Direct3D 3 à 9 via DXVK/D7VK"), isOn: Binding(get: { settings.legacyDirect3D ?? false }, set: { settings.legacyDirect3D = $0 }))
            }
            TextField(L10n.text("Arguments facultatifs"), text: $settings.launchArguments, axis: .vertical).textInputAutocapitalization(.never).autocorrectionDisabled()
            if let error = argumentError { Text(error).font(.caption).foregroundStyle(.red) }
            Text(L10n.text("Séparez les arguments par des espaces. Entourez un chemin avec espaces de guillemets. Ils seront utilisés au prochain lancement.")).font(.caption).foregroundStyle(.secondary)
        }
        Section(L10n.text("Bibliothèque")) {
            Toggle(L10n.text("Masquer cette entrée"), isOn: $settings.hidden)
            Text(L10n.text("Les fichiers et les documents restent sur l’iPhone. Vous pouvez réafficher cette entrée depuis la bibliothèque.")).font(.caption).foregroundStyle(.secondary)
        }
        Section(L10n.text("Profil automatique")) {
            Toggle(L10n.text("Appliquer le profil recommandé"), isOn: $settings.automaticProfile)
            if settings.programKind == .game && game.profile {
                Label(L10n.text("Control · recette locale v1"), systemImage: "checkmark.seal.fill").foregroundStyle(accent)
                Text(L10n.text("Mode portable, protections mémoire iOS préservées et réglages graphiques cohérents. Les exécutables du jeu ne sont pas modifiés.")).font(.caption).foregroundStyle(.secondary)
                Button(L10n.text("Rétablir les réglages portables")) { settings.width = 960; settings.height = 540; settings.renderScale = 2.0 / 3.0; settings.graphicsPreset = "Handheld"; settings.upscaleQuality = "quality"; settings.fpsLimit = 0; settings.adaptiveRefresh = true; settings.rayTracing = false; settings.hdr = false; settings.automaticProfile = true }
            } else { Text(L10n.text("Affichage et commandes personnalisables. Les réglages propres au logiciel restent dans ses préférences Windows.")).font(.caption).foregroundStyle(.secondary) }
        }
        Section { Text(L10n.text("La signature de cette version autorise Memory+. Le JIT doit être activé après chaque fermeture complète de l’application ; il reste disponible en revenant à la bibliothèque.")).font(.caption).foregroundStyle(.secondary) }
        Section(L10n.text("Mesures")) {
            Text(model.gpuName).font(.caption)
            Text(L10n.text("La mémoire Metal partage la RAM de l’iPhone : ces valeurs ne s’additionnent pas. Le GPU observé mesure les commandes Metal disponibles ; n/d indique une mesure indisponible.")).font(.caption).foregroundStyle(.secondary)
        }
    }
    @ViewBuilder var graphics: some View {
        if settings.programKind == .game {
            Section {
                SettingsChoiceGrid(selection: $settings.frameGeneration, options: [SettingsChoice(false, L10n.text("Désactivée")), SettingsChoice(true, L10n.text("Activée · ×2"))], identifier: "graphics.frameGeneration", minimum: 125)
                    .disabled(!supportsGraphics("frameGenerationIntegrated"))
                Text(settings.frameGeneration ? L10n.text("MetalFX ajoute une image intermédiaire. Les FPS rendus et affichés restent distincts ; cette option utilise aussi le GPU.") : L10n.text("Chaque image affichée est rendue par le jeu. Aucune image intermédiaire n’est ajoutée."))
                    .font(.caption).foregroundStyle(.secondary)
            } header: { Text(L10n.text("Génération d’images")) } footer: {
                Text(L10n.text("Indépendant du moteur FSR 4 ou MetalFX choisi ci-dessous. Nécessite les données de profondeur et de mouvement d’un jeu compatible."))
            }
        Section {
            VStack(alignment: .leading, spacing: 16) {
                Text(L10n.text("Reconstruction de l’image")).font(.subheadline.bold())
                LazyVGrid(columns: [GridItem(.flexible()), GridItem(.flexible())], spacing: 10) {
                    engineCard("FSR 4", subtitle: L10n.text("Reconstruction AMD"), value: "fsr4-lite", icon: "cpu", available: supportsGraphics("fsr4Integrated"), selected: settings.upscaler == "fsr4-lite")
                    engineCard("MetalFX", subtitle: L10n.text("Reconstruction Apple"), value: supportsGraphics("temporal") ? "metalfx-temporal" : "metalfx-spatial", icon: "sparkles", available: supportsGraphics("temporal") || supportsGraphics("spatial"), selected: settings.upscaler.hasPrefix("metalfx"))
                }
                Button { settings.upscaler = "game" } label: {
                    HStack { Image(systemName: settings.upscaler == "game" ? "checkmark.circle.fill" : "circle"); Text(L10n.text("Choix du programme")).font(.subheadline); Spacer() }
                        .padding(12).background(Color.primary.opacity(0.04), in: RoundedRectangle(cornerRadius: 12))
                }.buttonStyle(.plain).foregroundStyle(settings.upscaler == "game" ? accent : .secondary)
                    .accessibilityAddTraits(settings.upscaler == "game" ? .isSelected : []).accessibilityIdentifier("graphics.upscaler.game")
            }.padding(.vertical, 6)
        }.listRowBackground(Color.clear).listRowInsets(EdgeInsets(top: 4, leading: 0, bottom: 4, trailing: 0))
        Section {
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 8), count: settingsTextSize.isAccessibilitySize ? 1 : 3), spacing: 8) {
                ForEach(UpscalingProfile.allCases) { preset in
                    Button {
                        settings.applyUpscalingProfile(preset)
                        if game.profile { settings.automaticProfile = true }
                    } label: {
                        VStack(spacing: 7) {
                            Image(systemName: preset.icon).font(.title3)
                            Text(preset.title).font(.caption.weight(.semibold)).multilineTextAlignment(.center)
                            Text("\(Int((preset.scale * 100).rounded())) %").font(.caption2.monospacedDigit()).foregroundStyle(.secondary)
                        }.frame(maxWidth: .infinity, minHeight: 78).padding(.horizontal, 5)
                            .background(settings.upscalingProfile == preset ? accent.opacity(0.18) : Color.primary.opacity(0.04), in: RoundedRectangle(cornerRadius: 14))
                            .overlay(RoundedRectangle(cornerRadius: 14).stroke(settings.upscalingProfile == preset ? accent : Color.primary.opacity(0.08)))
                    }.buttonStyle(.plain).foregroundStyle(settings.upscalingProfile == preset ? accent : .primary)
                        .accessibilityAddTraits(settings.upscalingProfile == preset ? .isSelected : []).accessibilityIdentifier("graphics.quality.\(preset.rawValue)")
                }
            }.padding(.vertical, 4)
            if game.profile {
                Label(L10n.format("Rendu : {0} × {1}", settings.renderWidth, settings.renderHeight), systemImage: "rectangle.inset.filled").font(.caption.monospacedDigit()).accessibilityIdentifier("graphics.renderSize")
            }
            if settings.upscalingProfile == nil { Text(L10n.text("Échelle personnalisée")).font(.caption).foregroundStyle(.secondary) }
        } header: { Text(L10n.text("Qualité de reconstruction")) } footer: {
            Text(L10n.text("La qualité de reconstruction ne change pas la limite de FPS."))
        }
        Section {
            Text(L10n.text("Limite d’images")).font(.subheadline.weight(.semibold))
            SettingsChoiceGrid(selection: $settings.fpsLimit, options: [SettingsChoice(0, L10n.text("Sans limite")), SettingsChoice(30, "30 FPS"), SettingsChoice(40, "40 FPS"), SettingsChoice(60, "60 FPS"), SettingsChoice(120, "120 FPS")], identifier: "graphics.fps")
            Toggle(L10n.text("Rafraîchissement adaptatif · ProMotion"), isOn: $settings.adaptiveRefresh)
                .disabled(!supportsGraphics("adaptiveRefresh")).accessibilityIdentifier("graphics.adaptiveRefresh")
            Text(L10n.text("iOS ajuste la cadence dans la plage autorisée par l’écran. Ce mode demande un écran ProMotion ; le système garde le contrôle du rafraîchissement.")).font(.caption).foregroundStyle(.secondary)
            Toggle(L10n.text("Compteur FPS"), isOn: $settings.showFPS)
            if settings.frameGeneration {
                Text(L10n.text("La limite concerne les FPS rendus, plafonnés à la moitié du rafraîchissement de l’écran. L’interpolation utilise du GPU et peut réduire les FPS rendus.")).font(.caption).foregroundStyle(.secondary)
            }
        } header: { Text(L10n.text("Fluidité")) } footer: { Text(L10n.text("Sans limite est le choix par défaut. La cadence maximale reste liée à l’écran, au jeu et à la génération d’images.")) }
        }
        Section {
            LabeledContent(L10n.text("Résolution Windows"), value: "\(settings.width) × \(settings.height)")
            SettingsChoiceGrid(selection: Binding(get: { "\(settings.width)x\(settings.height)" }, set: { value in
                let dimensions = value.split(separator: "x").compactMap { Int($0) }
                if dimensions.count == 2 { settings.width = dimensions[0]; settings.height = dimensions[1] }
            }), options: [SettingsChoice("640x360", "640 × 360"), SettingsChoice("640x480", "640 × 480"), SettingsChoice("800x450", "800 × 450"), SettingsChoice("800x600", "800 × 600"), SettingsChoice("1024x768", "1024 × 768"), SettingsChoice("768x1024", "768 × 1024"), SettingsChoice("960x540", "960 × 540"), SettingsChoice("1280x720", "1280 × 720"), SettingsChoice("1600x900", "1600 × 900"), SettingsChoice("1920x1080", "1920 × 1080")], identifier: "graphics.resolution", minimum: 110)
            Toggle(L10n.text("Sortie HDR"), isOn: $settings.hdr).disabled(!supportsGraphics("hdr"))
        } header: { Text(L10n.text("Affichage Mast")) } footer: { Text(L10n.text("L’image conserve ses proportions. Pour lire plus facilement une application, choisissez une résolution Windows plus basse. Les applications acceptent le portrait et le paysage.")) }
        if settings.programKind != .game {
            Section {
                Toggle(L10n.text("Rafraîchissement adaptatif · ProMotion"), isOn: $settings.adaptiveRefresh)
                    .disabled(!supportsGraphics("adaptiveRefresh"))
                Text(L10n.text("Pour une application, la résolution règle la lisibilité. La reconstruction et la génération d’images sont réservées aux jeux."))
                    .font(.caption).foregroundStyle(.secondary)
            }
        }
        if settings.programKind == .game && game.profile {
            Section {
                DisclosureGroup(L10n.text("Détails du jeu")) {
                    Text(L10n.text("Préréglage")).font(.subheadline)
                    SettingsChoiceGrid(selection: $settings.graphicsPreset, options: ["Handheld","Low","Medium","High"].map { SettingsChoice($0, L10n.text($0)) }, identifier: "graphics.preset", minimum: 100)
                    LabeledContent(L10n.text("Échelle de rendu"), value: "\(Int(settings.renderScale * 100)) %")
                    Slider(value: Binding(get: { settings.renderScale }, set: { settings.renderScale = $0; settings.upscaleQuality = "game" }), in: 0.5...1, step: 1.0 / 12.0)
                    Toggle(L10n.text("Synchronisation verticale"), isOn: $settings.vsync)
                    Toggle(L10n.text("Ray tracing"), isOn: $settings.rayTracing).disabled(!supportsGraphics("rayTracing"))
                    Toggle(L10n.text("Réduire les effets de mouvement"), isOn: $settings.reduceMotionEffects)
                        .disabled(!settings.automaticProfile).accessibilityIdentifier("graphics.reduceMotionEffects")
                    Text(L10n.text("Désactive le flou de mouvement, la profondeur de champ, le grain et la distorsion. S’applique au prochain lancement avec le profil automatique.")).font(.caption).foregroundStyle(.secondary)
                }
            } header: { Text(L10n.text("Moteur de Control")) } footer: { Text(L10n.text("Le profil automatique doit être activé. Ces réglages sont appliqués au prochain lancement. Le mode SDR sans ray tracing est celui validé sur le Duo.")) }
        }
        if settings.programKind == .game {
        Section {
            DisclosureGroup(L10n.text("Options avancées")) {
                upscalerChoice("MetalFX Spatial", "metalfx-spatial", "arrow.up.left.and.arrow.down.right", available: supportsGraphics("spatial"))
                if settings.upscaler == "metalfx-spatial" {
                    Text(L10n.text("Facteur de sortie")).font(.subheadline)
                    SettingsChoiceGrid(selection: $settings.upscaleFactor, options: [SettingsChoice(1.25, "1.25×"), SettingsChoice(1.5, "1.5×"), SettingsChoice(1.7, "1.7×"), SettingsChoice(2.0, "2×")], identifier: "graphics.factor")
                }
                LabeledContent(L10n.text("Détail des textures"), value: String(format: "%+.2f", locale: L10n.locale, settings.textureLodBias))
                Slider(value: $settings.textureLodBias, in: -1...1, step: 0.25)
                Text(L10n.text("Images en attente d’affichage")).font(.subheadline)
                SettingsChoiceGrid(selection: $settings.drawableCount, options: [SettingsChoice(0, L10n.text("Choix du moteur")), SettingsChoice(2, "2"), SettingsChoice(3, "3")], identifier: "graphics.buffers", minimum: 90)
                Text(L10n.text("Ce réglage concerne les tampons d’affichage Metal. Il ne génère aucune image supplémentaire.")).font(.caption).foregroundStyle(.secondary)
            }
            DisclosureGroup(L10n.text("Comprendre les options graphiques")) {
                Text(L10n.text("Ces profils règlent la résolution interne de Control et les demandes de qualité AMD compatibles. Les autres jeux peuvent aussi demander un réglage dans leurs propres options. La limite de FPS reste indépendante.")).font(.caption).foregroundStyle(.secondary)
                Text(L10n.text("FSR4 natif pour les jeux Direct3D 12 utilisant l’API AMD compatible. Control utilise ses images, sa profondeur et ses mouvements. Les replis sont indiqués dans les statistiques.")).font(.caption).foregroundStyle(.secondary)
                Text(L10n.text("Les appels DLSS/NGX ou AMD compatibles sont reconstruits par MetalFX sur le GPU Apple. Le modèle NVIDIA n’est pas exécuté. Activez DLSS dans les jeux compatibles ; le profil automatique de Control utilise son entrée AMD. La source réellement reçue apparaît dans les statistiques.")).font(.caption).foregroundStyle(.secondary)
                Text(L10n.text("La génération MetalFX ×2 utilise les données AMD ou DLSS/NGX Direct3D 12 compatibles. Le jeu doit fournir profondeur et mouvements ; la génération reste en attente sans ces données. Les modèles NVIDIA ne sont pas exécutés.")).font(.caption).foregroundStyle(.secondary)
            }
            DisclosureGroup(L10n.text("Capacités de cet appareil")) {
                capability("FSR 4.1.2 INT8 Lite", available: supportsGraphics("fsr4Integrated"))
                capability("MetalFX Temporal", available: supportsGraphics("temporal"))
                capability("MetalFX Spatial", available: supportsGraphics("spatial"))
                capability(L10n.text("Rafraîchissement adaptatif · ProMotion"), available: supportsGraphics("adaptiveRefresh"))
                capability(L10n.text("Génération d’images MetalFX ×2"), available: supportsGraphics("frameGenerationIntegrated"))
                capability(L10n.text("Écran HDR"), available: supportsGraphics("hdr"))
            }
        } footer: { Text(L10n.text("Direct3D 11 et 12. Les fonctions incompatibles utilisent le rendu normal. Les options du moteur sont appliquées au prochain lancement.")) }
        }
        if model.running && settings.programKind == .game { Section { Label(L10n.text("Réglages graphiques : prochain lancement du jeu"), systemImage: "arrow.clockwise").font(.caption).foregroundStyle(.secondary) } }
    }
    private func engineCard(_ title: String, subtitle: String, value: String, icon: String, available: Bool, selected: Bool) -> some View {
        Button {
            settings.upscaler = value
            if game.profile { settings.automaticProfile = true }
        } label: {
            VStack(alignment: .leading, spacing: 10) {
                HStack { Image(systemName: icon).font(.title2); Spacer(minLength: 4); Image(systemName: selected ? "checkmark.circle.fill" : "circle").font(.subheadline) }
                Text(title).font(.headline)
                Text(available ? subtitle : L10n.text("Indisponible sur cet appareil")).font(.caption).foregroundStyle(Color.white.opacity(0.65)).fixedSize(horizontal: false, vertical: true)
            }.frame(maxWidth: .infinity, minHeight: 78, alignment: .leading).padding(12)
                .background(LinearGradient(colors: selected ? [accent.opacity(0.24), accent.opacity(0.07)] : [Color.primary.opacity(0.07), Color.primary.opacity(0.02)], startPoint: .topLeading, endPoint: .bottomTrailing), in: RoundedRectangle(cornerRadius: 18))
                .overlay(RoundedRectangle(cornerRadius: 18).stroke(selected ? accent : Color.primary.opacity(0.10)))
        }.buttonStyle(.plain).foregroundStyle(selected ? accent : .primary).disabled(!available)
            .accessibilityAddTraits(selected ? .isSelected : []).accessibilityIdentifier("graphics.upscaler.\(value)")
    }
    private func upscalerChoice(_ title: String, _ value: String, _ symbol: String, available: Bool = true) -> some View {
        Button { settings.upscaler = value } label: {
            HStack(spacing: 12) { Image(systemName: symbol); Text(title).font(.subheadline); Spacer(); Image(systemName: settings.upscaler == value ? "checkmark.circle.fill" : "circle") }.frame(minHeight: 44)
        }.buttonStyle(.plain).disabled(!available).accessibilityAddTraits(settings.upscaler == value ? .isSelected : []).accessibilityIdentifier("graphics.upscaler.\(value)")
    }
    private func supportsGraphics(_ key: String) -> Bool { model.graphicsCapabilities[key] as? Bool ?? false }
    private func capability(_ title: String, available: Bool) -> some View {
        LabeledContent(title) { Image(systemName: available ? "checkmark.circle.fill" : "minus.circle").foregroundStyle(available ? Color.green : Color.secondary).accessibilityLabel(available ? L10n.text("Disponible") : L10n.text("Indisponible")) }
    }
    @ViewBuilder var controllers: some View {
        Section(L10n.text("Connexion pendant la partie")) {
            if model.controllers.isEmpty { Label(L10n.text("Aucune manette physique connectée"), systemImage: "gamecontroller") }
            ForEach(model.controllers, id: \.self) { Label($0, systemImage: "checkmark.circle.fill").foregroundStyle(.green) }
            Button(L10n.text("Rechercher une manette")) { MastFrontend.discoverControllers() }
            Text(L10n.text("Branchez une manette USB ou associez-la dans les réglages Bluetooth d’iOS. La connexion et la déconnexion sont prises en compte sans fermer le jeu.")).font(.caption).foregroundStyle(.secondary)
        }
        Section(L10n.text("Sticks et gâchettes")) {
            LabeledContent(L10n.text("Zone morte"), value: "\(Int(settings.controllerDeadzone * 100)) %")
            Slider(value: $settings.controllerDeadzone, in: 0...0.4, step: 0.01)
            LabeledContent(L10n.text("Sensibilité"), value: String(format: "%.2f×", locale: L10n.locale, settings.controllerSensitivity))
            Slider(value: $settings.controllerSensitivity, in: 0.25...2, step: 0.05)
            Toggle(L10n.text("Inverser l’axe vertical droit"), isOn: $settings.invertY)
            Toggle(L10n.text("Permuter les sticks"), isOn: $settings.swapSticks)
            Toggle(L10n.text("Permuter L2 et R2"), isOn: $settings.swapTriggers)
        }
        Section(L10n.text("Vibrations")) {
            Toggle(L10n.text("Retours haptiques"), isOn: $settings.hapticsEnabled)
            if settings.hapticsEnabled {
                LabeledContent(L10n.text("Intensité des vibrations"), value: "\(Int(settings.hapticsIntensity * 100)) %")
                Slider(value: $settings.hapticsIntensity, in: 0...1, step: 0.05)
                Button(L10n.text("Tester les vibrations")) { MastFrontend.testHaptics() }
            }
            Text(L10n.text("Les boutons tactiles répondent par une vibration. Les vibrations du jeu sont transmises à l’iPhone ou aux moteurs de la manette compatible.")).font(.caption).foregroundStyle(.secondary)
        }
        Section {
            ForEach(controlChoices.filter { $0.0 != 0 }, id: \.0) { input in
                let index = input.0.trailingZeroBitCount
                Picker(input.1, selection: Binding(get: { settings.mappings[String(index)] ?? input.0 }, set: { settings.mappings[String(index)] = $0 })) {
                    ForEach(controlChoices, id: \.0) { target in Text(target.1).tag(target.0) }
                }
            }
            Button(L10n.text("Rétablir les commandes standard")) { settings.mappings = [:]; settings.controllerDeadzone = 0.12; settings.controllerSensitivity = 1; settings.invertY = false; settings.swapSticks = false; settings.swapTriggers = false }
        } header: { Text(L10n.text("Attribution des boutons")) } footer: { Text(L10n.text("Modifications immédiates pour la manette principale et les commandes tactiles. Les réglages sont conservés pour ce jeu.")) }
    }
    @ViewBuilder var touch: some View {
        Section(L10n.text("Clavier et souris")) {
            Picker(L10n.text("Pointeur tactile"), selection: $settings.inputMode) { Text(L10n.text("Pavé tactile")).tag("trackpad"); Text(L10n.text("Toucher direct")).tag("direct"); Text(L10n.text("Mouvement relatif / caméra")).tag("relative") }
            LabeledContent(L10n.text("Sensibilité du pointeur"), value: String(format: "%.1f×", locale: L10n.locale, settings.pointerSensitivity))
            Slider(value: $settings.pointerSensitivity, in: 0.5...3, step: 0.1)
            Text(L10n.text("Pavé tactile : glissez un doigt pour déplacer le pointeur, touchez pour cliquer, deux doigts pour défiler ou faire un clic droit. Le bouton Glisser maintient le clic gauche pour déplacer une fenêtre. Le toucher direct suit votre doigt.")).font(.caption).foregroundStyle(.secondary)
        }
        Section {
            TouchModePicker(automatic: Binding(get: { settings.touchControls }, set: { settings.touchControls = $0; settings.hideTouchWithController = true })).disabled(settings.programKind != .game)
            Text(L10n.text("Automatique : les touches reviennent sans manette. Manette : elles restent masquées. Le bouton Touches permet de changer pendant la partie.")).font(.caption).foregroundStyle(.secondary)
            LabeledContent(L10n.text("Opacité"), value: "\(Int(settings.touchOpacity * 100)) %")
            Slider(value: $settings.touchOpacity, in: 0.15...0.9, step: 0.05)
            LabeledContent(L10n.text("Taille"), value: "\(Int(settings.touchScale * 100)) %")
            Slider(value: $settings.touchScale, in: 0.7...1.25, step: 0.05)
        } header: { Text(L10n.text("Manette à l’écran")) } footer: { Text(L10n.text("Deux sticks analogiques, croix directionnelle, quatre boutons, L1/R1, L2/R2, L3/R3 et Options. Les zones libres permettent de déplacer la caméra ou de toucher un menu du jeu.")) }
        Section {
            NativeTouchController(opacity: settings.touchOpacity, scale: settings.touchScale).frame(height: 220).padding(.vertical, 12).allowsHitTesting(false)
        }
    }
}

struct LogView: View {
    @Environment(\.dismiss) var dismiss
    @State private var text = ""
    private let timer = Timer.publish(every: 1, on: .main, in: .common).autoconnect()
    var body: some View {
        NavigationStack {
            ScrollView { Text(text).font(.system(size: 10, design: .monospaced)).textSelection(.enabled).frame(maxWidth: .infinity, alignment: .leading).padding() }
                .background(.black).navigationTitle(L10n.text("Journal Mast")).navigationBarTitleDisplayMode(.inline)
                .toolbar { ToolbarItem(placement: .confirmationAction) { Button(L10n.text("Fermer")) { dismiss() } } }
        }.onAppear { text = MastFrontend.consoleText() }.onReceive(timer) { _ in text = MastFrontend.consoleText() }
    }
}

@_cdecl("MastCreateLibraryController")
@MainActor public func makeMastLibraryController() -> UnsafeMutableRawPointer {
    let controller = UIHostingController(rootView: MastShell())
    controller.view.backgroundColor = .clear
    return Unmanaged.passRetained(controller).toOpaque()
}
