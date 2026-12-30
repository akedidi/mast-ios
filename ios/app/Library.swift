// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI
import Combine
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
    var upscaler = "game"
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
    var hidden = false
    var inputMode = "trackpad"
    var pointerSensitivity = 1.0
    var launchArguments = ""
    var programKind: ProgramKind { ProgramKind(rawValue: kind) ?? .application }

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
    @Published var artworkGame: LibraryGame?
    @Published var profile = GameSettings()
    @Published var selected = 0
    @Published var closing = false
    @Published var profileNote = ""
    @Published var guestWidth = 960
    @Published var guestHeight = 540
    @Published var hasWindow = false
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
        games = items
    }
    func refresh() {
        let state = MastFrontend.state()
        let nextRunning = state["running"] as? Bool ?? false
        let nextID = state["program"] as? String ?? ""
        if nextID != activeID { activeID = nextID; profile = .load(nextID) }
        if running && !nextRunning {
            chromeHidden = false
            if !closing, let note = state["lastSessionMessage"] as? String, !note.isEmpty { message = note }
            closing = false; menuVisible = false; settingsGame = nil
            MastFrontend.releaseControls()
            reloadGames()
        }
        running = nextRunning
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
        profile = .load(game.id)
        do { _ = try LaunchArguments.parse(profile.launchArguments) }
        catch { message = error.localizedDescription; return }
        profile.save(game.id)
        activeID = game.id
        MastFrontend.startGame(game.id)
        refresh()
    }
    func press(_ key: Int32) {
        MastFrontend.key(key, down: true)
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.12) { MastFrontend.key(key, down: false) }
    }
    func openMenu(pause: Bool = true) {
        guard running, !menuVisible else { return }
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
    func configureCurrent() {
        guard let game = currentGame else { return }
        menuVisible = false
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.3) { self.settingsGame = game }
    }
    func stop() {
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
        MastFrontend.releaseControls(); chromeHidden = true; chromeHint = true
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) { self.chromeHint = false }
    }
    func revealChrome() { chromeHidden = false; chromeHint = false }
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
            if model.running { PlayerOverlay(model: model) }
            else { LibraryView(model: model) }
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
            case "menu": model.openMenu()
            case "resume": model.resume()
            case "quit": model.stop()
            case "settings": model.configureCurrent()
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
            if model.running { model.menuVisible = true }
        }) { game in GameSettingsView(model: model, game: game).interactiveDismissDisabled(model.running) }
        .sheet(isPresented: $model.logsVisible, onDismiss: { if model.running { model.menuVisible = true } }) { LogView() }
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
                        ViewThatFits(in: .horizontal) {
                            HStack(alignment: .top) { heading; Spacer(minLength: 24); status }
                            VStack(alignment: .leading, spacing: 14) { heading; status }
                        }
                        HStack(spacing: 10) {
                            Image(systemName: "magnifyingglass").foregroundStyle(.secondary)
                            TextField(L10n.text("Rechercher un programme"), text: $search).textInputAutocapitalization(.never).autocorrectionDisabled().accessibilityLabel(L10n.text("Rechercher une application ou un jeu"))
                            if !search.isEmpty { Button { search = "" } label: { Image(systemName: "xmark.circle.fill").frame(minWidth: 44, minHeight: 44) }.accessibilityLabel(L10n.text("Effacer la recherche")) }
                        }.padding(.horizontal, 14).frame(minHeight: 48).background(panel, in: RoundedRectangle(cornerRadius: 14))
                        Button { model.importVisible = true } label: {
                            Label(L10n.text("Ajouter un programme"), systemImage: "plus.circle.fill").font(.headline).frame(maxWidth: .infinity, minHeight: 48)
                        }.buttonStyle(.borderedProminent).accessibilityIdentifier("addWindowsProgram")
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
                            GameCard(game: game, large: true, launch: { model.launch(game) }, settings: { model.settingsGame = game }).frame(minHeight: 260)
                        } else if list || textSize.isAccessibilitySize {
                            LazyVStack(spacing: 12) { ForEach(visible) { game in programRow(game) } }
                        } else {
                            let count = LibraryLayout.columns(width: size.size.width, largeText: false)
                            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 18), count: count), spacing: 18) {
                                ForEach(visible) { game in
                                    GameCard(game: game, large: model.consoleMode, launch: { model.launch(game) }, settings: { model.settingsGame = game }).frame(minHeight: model.consoleMode ? 260 : 225)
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
                }.background(Color(red: 0.035, green: 0.045, blue: 0.065)).refreshable { model.reloadGames() }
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
    var heading: some View {
        VStack(alignment: .leading, spacing: 8) {
            Label("MAST / IOS", systemImage: "mountain.2.fill").font(.caption.weight(.black)).tracking(3).foregroundStyle(accent)
            Text(L10n.text("Votre espace Windows.")).font(textSize.isAccessibilitySize ? .title2.weight(.bold) : .largeTitle.weight(.bold)).fixedSize(horizontal: false, vertical: true)
            Text(L10n.text("Applications, outils et jeux. À portée de main.")).font(.subheadline).foregroundStyle(.secondary)
        }
    }
    var status: some View {
        VStack(alignment: .leading, spacing: 8) {
            Label(model.jitReady ? L10n.text("JIT disponible") : L10n.text("JIT à activer"), systemImage: model.jitReady ? "bolt.fill" : "bolt.slash")
            Label(model.controllers.isEmpty ? L10n.text("Tactile, clavier et souris") : L10n.format("{0} manette(s)", model.controllers.count), systemImage: "keyboard")
        }.font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
    }
    func filterButton(_ title: String, _ id: String, _ symbol: String) -> some View {
        Button { filter = id } label: { Label(title, systemImage: symbol).font(.subheadline).padding(.horizontal, 13).frame(minHeight: 44).background(filter == id ? accent.opacity(0.22) : panel, in: Capsule()) }.buttonStyle(.plain).accessibilityAddTraits(filter == id ? .isSelected : [])
    }
    func programRow(_ game: LibraryGame) -> some View {
        HStack(spacing: 12) {
            Button { model.launch(game) } label: {
                HStack(spacing: 14) {
                    ProgramArtwork(game: game).frame(width: 64, height: 54).clipShape(RoundedRectangle(cornerRadius: 8))
                    VStack(alignment: .leading, spacing: 5) { Text(game.name).font(.headline).multilineTextAlignment(.leading); Text(game.programKind.title).font(.caption).foregroundStyle(.secondary) }
                    Spacer(minLength: 0)
                    Image(systemName: "play.fill")
                }.frame(minHeight: 64)
            }.buttonStyle(.plain)
            Button { model.settingsGame = game } label: { Image(systemName: "slider.horizontal.3").frame(minWidth: 44, minHeight: 44) }.accessibilityLabel(L10n.format("Configurer {0}", game.name))
        }.padding(14).background(panel, in: RoundedRectangle(cornerRadius: 18))
            .contextMenu { Button(L10n.text("Modifier la vignette"), systemImage: "photo") { model.artworkGame = game } }
    }
}

struct GameCard: View {
    let game: LibraryGame
    let large: Bool
    let launch: () -> Void
    let settings: () -> Void
    @State private var artworkVisible = false
    var body: some View {
        ZStack(alignment: .bottomLeading) {
            LinearGradient(colors: game.profile ? [Color(red: 0.38, green: 0.07, blue: 0.10), .black] : [Color.indigo.opacity(0.45), panel], startPoint: .topTrailing, endPoint: .bottomLeading)
            ProgramArtwork(game: game, cover: true)
            LinearGradient(colors: [.black.opacity(0.12), .black.opacity(0.88)], startPoint: .top, endPoint: .bottom)
            VStack(alignment: .leading, spacing: 14) {
                HStack {
                    Label(game.programKind.title, systemImage: game.programKind.icon).font(.caption.weight(.semibold)).foregroundStyle(.secondary)
                    Spacer()
                    Button(action: settings) { Image(systemName: "slider.horizontal.3").frame(minWidth: 44, minHeight: 44).background(.white.opacity(0.09), in: Circle()) }.accessibilityLabel(L10n.format("Configurer {0}", game.name))
                }
                Spacer(minLength: 12)
                Text(game.name).font(.title2.weight(.bold)).lineLimit(3).fixedSize(horizontal: false, vertical: true)
                HStack {
                    Button(action: launch) { Label(game.programKind == .game ? L10n.text("Jouer") : game.programKind == .installer ? L10n.text("Installer…") : L10n.text("Ouvrir"), systemImage: "play.fill").font(.subheadline.weight(.bold)).padding(.horizontal, 18).frame(minHeight: 44).background(accent, in: Capsule()) }.buttonStyle(.plain)
                    Spacer()
                    if GameSettings.load(game.id).favorite { Image(systemName: "star.fill").foregroundStyle(.yellow) }
                    if game.profile { Text("Control v1").font(.caption2).foregroundStyle(.secondary) }
                }
            }.padding(20)
        }.clipShape(RoundedRectangle(cornerRadius: 22)).overlay(RoundedRectangle(cornerRadius: 22).stroke(.white.opacity(0.08)))
            .contextMenu { Button(L10n.text("Modifier la vignette"), systemImage: "photo") { artworkVisible = true } }
            .sheet(isPresented: $artworkVisible) { ArtworkPickerView(game: game) }
    }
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
                    if model.profile.programKind != .game { DesktopKeyBar(model: model) }
                }.padding(.top, max(8, geometry.safeAreaInsets.top)).padding(.bottom, max(8, geometry.safeAreaInsets.bottom)).padding(.horizontal, max(8, geometry.safeAreaInsets.leading)) }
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
                Text(model.fps > 0 ? String(format: "%.1f FPS · %.1f ms", locale: L10n.locale, model.fps, 1000 / model.fps) : "FPS —").fontWeight(.bold).accessibilityIdentifier("gameFPS")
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
                        Image(systemName: "gamecontroller.fill").foregroundStyle(accent).font(.title)
                        VStack(alignment: .leading, spacing: 5) { Text(model.currentGame?.name ?? L10n.text("Programme en cours")).font(.headline); Text(String(format: "%.1f FPS · %d × %d", locale: L10n.locale, model.fps, model.guestWidth, model.guestHeight)).font(.caption.monospacedDigit()).foregroundStyle(.secondary) }
                    }.padding(.vertical, 10)
                    Button { model.resume() } label: { Label(L10n.text("Reprendre"), systemImage: "play.fill") }
                }
                Section(L10n.text("Pendant l’utilisation")) {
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
}

private var controlChoices: [(Int, String)] { [(0,L10n.text("Désactivé")),(4096,L10n.text("Croix / A")),(8192,L10n.text("Rond / B")),(16384,L10n.text("Carré / X")),(32768,L10n.text("Triangle / Y")),(256,"L1 / LB"),(512,"R1 / RB"),(64,"L3"),(128,"R3"),(16,L10n.text("Options / Menu")),(32,L10n.text("Share / Retour")),(1,L10n.text("Haut")),(2,L10n.text("Bas")),(4,L10n.text("Gauche")),(8,L10n.text("Droite"))] }

struct GameSettingsView: View {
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
            Form {
                Picker(L10n.text("Rubrique"), selection: $page) { Text(L10n.text("Général")).tag(0); Text(L10n.text("Affichage")).tag(1); Text(L10n.text("Manettes")).tag(2); Text(L10n.text("Commandes")).tag(3) }.pickerStyle(.menu)
                if page == 0 { gameOptions }
                if page == 1 { graphics }
                if page == 2 { controllers }
                if page == 3 { touch }
            }.navigationTitle(game.name).navigationBarTitleDisplayMode(.inline)
                .toolbar { ToolbarItem(placement: .confirmationAction) { Button(L10n.text("Terminé")) { model.save(settings, for: game); dismiss() }.bold().disabled(argumentError != nil) } }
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
            Picker(L10n.text("Type"), selection: $settings.kind) { ForEach(ProgramKind.allCases) { Text($0.title).tag($0.rawValue) } }
            Text(game.id).font(.caption.monospaced()).textSelection(.enabled).foregroundStyle(.secondary)
            Text(L10n.text("Dossier de travail : celui de l’exécutable.")).font(.caption).foregroundStyle(.secondary)
            Toggle(L10n.text("Favori"), isOn: $settings.favorite)
            Picker(L10n.text("Exécution"), selection: $settings.executionMode) {
                Text(L10n.text("JIT avec le Mac")).tag(1); Text(L10n.text("JIT avec StikDebug")).tag(0); Text(L10n.text("Interprétation")).tag(2)
            }
            Toggle(L10n.text("Afficher les statistiques"), isOn: $settings.showStatistics)
            Toggle(L10n.text("FPS et temps par image"), isOn: $settings.showFPS).disabled(!settings.showStatistics)
            Toggle(L10n.text("RAM de l’application"), isOn: $settings.showRAM).disabled(!settings.showStatistics)
            Toggle(L10n.text("Mémoire Metal et GPU"), isOn: $settings.showGPU).disabled(!settings.showStatistics)
        }
        Section(L10n.text("Lancement")) {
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
            if game.profile {
                Label(L10n.text("Control · recette locale v1"), systemImage: "checkmark.seal.fill").foregroundStyle(accent)
                Text(L10n.text("Mode portable, protections mémoire iOS préservées et réglages graphiques cohérents. Les exécutables du jeu ne sont pas modifiés.")).font(.caption).foregroundStyle(.secondary)
                Button(L10n.text("Rétablir les réglages portables")) { settings.width = 960; settings.height = 540; settings.renderScale = 2.0 / 3.0; settings.graphicsPreset = "Handheld"; settings.rayTracing = false; settings.hdr = false; settings.automaticProfile = true }
            } else { Text(L10n.text("Affichage et commandes personnalisables. Les réglages propres au logiciel restent dans ses préférences Windows.")).font(.caption).foregroundStyle(.secondary) }
        }
        Section { Text(L10n.text("La signature de cette version autorise Memory+. Le JIT doit être activé après chaque fermeture complète de l’application ; il reste disponible en revenant à la bibliothèque.")).font(.caption).foregroundStyle(.secondary) }
        Section(L10n.text("Mesures")) {
            Text(model.gpuName).font(.caption)
            Text(L10n.text("La mémoire Metal partage la RAM de l’iPhone : ces valeurs ne s’additionnent pas. Le GPU observé mesure les commandes Metal disponibles ; n/d indique une mesure indisponible.")).font(.caption).foregroundStyle(.secondary)
        }
    }
    @ViewBuilder var graphics: some View {
        Section(L10n.text("Affichage Mast")) {
            Picker(L10n.text("Résolution Windows"), selection: Binding(get: { "\(settings.width)x\(settings.height)" }, set: { value in
                let parts = value.split(separator: "x").compactMap { Int($0) }; if parts.count == 2 { settings.width = parts[0]; settings.height = parts[1] }
            })) {
                Text(L10n.text("640 × 480 · texte plus grand")).tag("640x480"); Text("800 × 600").tag("800x600"); Text(L10n.text("1024 × 768 · bureau")).tag("1024x768"); Text(L10n.text("768 × 1024 · portrait")).tag("768x1024")
                Text(L10n.text("960 × 540 · portable")).tag("960x540"); Text("1280 × 720").tag("1280x720"); Text("1600 × 900").tag("1600x900"); Text("1920 × 1080").tag("1920x1080")
            }
            Text(L10n.text("L’image conserve ses proportions. Pour lire plus facilement une application, choisissez une résolution Windows plus basse. Les applications acceptent le portrait et le paysage.")).font(.caption).foregroundStyle(.secondary)
            Toggle(L10n.text("Compteur FPS"), isOn: $settings.showFPS)
        }
        Section {
            Picker(L10n.text("Mise à l’échelle"), selection: $settings.upscaler) {
                Text(L10n.text("Traitement du jeu / de l’application")).tag("game")
                Text("MetalFX Spatial").tag("metalfx-spatial").disabled(!supportsGraphics("spatial"))
            }
            if settings.upscaler == "metalfx-spatial" {
                Picker(L10n.text("Facteur de sortie"), selection: $settings.upscaleFactor) { Text("1.25×").tag(1.25); Text("1.5×").tag(1.5); Text("2×").tag(2.0) }
                Text(L10n.text("MetalFX reconstruit l’image finale Direct3D 11/12, interface comprise. Il suit la taille native de la fenêtre quand elle est disponible ; le facteur sert sinon. Baissez la résolution Windows pour réduire le travail du jeu.")).font(.caption).foregroundStyle(.secondary)
            }
            Picker(L10n.text("Limite d’images"), selection: $settings.fpsLimit) {
                Text(L10n.text("Sans limite")).tag(0); Text("30 FPS").tag(30); Text("40 FPS").tag(40); Text("60 FPS").tag(60); Text("120 FPS").tag(120)
            }
            Toggle(L10n.text("Sortie HDR"), isOn: $settings.hdr).disabled(!supportsGraphics("hdr"))
            Text(L10n.text("Le HDR demande un écran compatible et un logiciel qui produit une image HDR. Les images SDR restent SDR. La luminosité disponible varie avec iOS.")).font(.caption).foregroundStyle(.secondary)
        } header: { Text(L10n.text("Traitement graphique Mast")) } footer: { Text(L10n.text("Direct3D 11 et 12. Les fonctions incompatibles utilisent le rendu normal. Les options du moteur sont appliquées au prochain lancement.")) }
        Section(L10n.text("Textures et mémoire")) {
            LabeledContent(L10n.text("Détail des textures"), value: String(format: "%+.2f", locale: L10n.locale, settings.textureLodBias))
            Slider(value: $settings.textureLodBias, in: -1...1, step: 0.25)
            Text(L10n.text("Valeur négative : textures plus détaillées, avec davantage de scintillement et de mémoire possibles. Valeur positive : textures plus douces. 0 conserve le choix du logiciel.")).font(.caption).foregroundStyle(.secondary)
            Picker(L10n.text("Images en attente d’affichage"), selection: $settings.drawableCount) {
                Text(L10n.text("Choix du moteur")).tag(0); Text(L10n.text("2 · moins de mémoire et de latence")).tag(2); Text(L10n.text("3 · plus de souplesse")).tag(3)
            }
            Text(L10n.text("Ce réglage concerne les tampons d’affichage Metal. Il ne génère aucune image supplémentaire.")).font(.caption).foregroundStyle(.secondary)
        }
        if game.profile {
            Section {
                Menu(L10n.text("Optimisations rapides")) {
                    Button(L10n.text("Autonomie · 30 FPS")) { optimizeControl("battery") }
                    Button(L10n.text("Équilibré · 40 FPS")) { optimizeControl("balanced") }
                    Button(L10n.text("Qualité · 60 FPS maximum")) { optimizeControl("quality") }
                }
                Picker(L10n.text("Préréglage"), selection: $settings.graphicsPreset) { ForEach(["Handheld","Low","Medium","High"], id: \.self) { Text(L10n.text($0)).tag($0) } }
                LabeledContent(L10n.text("Échelle de rendu"), value: "\(Int(settings.renderScale * 100)) %")
                Slider(value: $settings.renderScale, in: 0.5...1, step: 1.0 / 12.0)
                Text(L10n.format("Rendu : {0} × {1}", Int(Double(settings.width) * settings.renderScale) & ~1, Int(Double(settings.height) * settings.renderScale) & ~1)).font(.caption).foregroundStyle(.secondary)
                Toggle(L10n.text("Synchronisation verticale"), isOn: $settings.vsync)
                Toggle(L10n.text("Ray tracing"), isOn: $settings.rayTracing).disabled(!supportsGraphics("rayTracing"))
            } header: { Text(L10n.text("Moteur de Control")) } footer: { Text(L10n.text("Le profil automatique doit être activé. Ces réglages sont appliqués au prochain lancement. Le mode SDR sans ray tracing est celui validé sur le Duo.")) }
        }
        Section(L10n.text("Capacités de cet appareil")) {
            capability("MetalFX Spatial", available: supportsGraphics("spatial"))
            capability("MetalFX Temporal", available: supportsGraphics("temporal"))
            capability(L10n.text("Interpolation MetalFX · matériel"), available: supportsGraphics("frameInterpolationHardware"))
            capability(L10n.text("Écran HDR"), available: supportsGraphics("hdr"))
            Text(L10n.text("MetalFX Temporal et l’interpolation nécessitent les vecteurs de mouvement et la profondeur du jeu. Le pont expose ces API aux logiciels compatibles ; cette version ne les impose pas à Control.")).font(.caption).foregroundStyle(.secondary)
            LabeledContent("FSR 4", value: L10n.text("Non intégré"))
            LabeledContent(L10n.text("Génération d’images de Control"), value: L10n.text("Non intégrée"))
            Text(L10n.text("Le port FSR4 de WinMac et ses correctifs propres à GTA nécessitent une intégration distincte. MetalFX Spatial ne remplace pas FSR4 ni la génération d’images.")).font(.caption).foregroundStyle(.secondary)
        }
        if model.running { Section { Label(L10n.text("Réglages graphiques : prochain lancement du jeu"), systemImage: "arrow.clockwise").font(.caption).foregroundStyle(.secondary) } }
    }
    private func supportsGraphics(_ key: String) -> Bool { model.graphicsCapabilities[key] as? Bool ?? false }
    private func capability(_ title: String, available: Bool) -> some View {
        LabeledContent(title) { Image(systemName: available ? "checkmark.circle.fill" : "minus.circle").foregroundStyle(available ? Color.green : Color.secondary).accessibilityLabel(available ? L10n.text("Disponible") : L10n.text("Indisponible")) }
    }
    private func optimizeControl(_ mode: String) {
        settings.automaticProfile = true
        settings.width = mode == "quality" ? 1280 : 960; settings.height = mode == "quality" ? 720 : 540
        settings.renderScale = mode == "battery" ? 0.5 : mode == "quality" ? 1 : 2.0 / 3.0
        settings.graphicsPreset = mode == "quality" ? "Medium" : "Handheld"
        settings.fpsLimit = mode == "battery" ? 30 : mode == "quality" ? 60 : 40
        settings.upscaler = supportsGraphics("spatial") ? "metalfx-spatial" : "game"
        settings.upscaleFactor = 1.5; settings.textureLodBias = 0; settings.drawableCount = 2
        settings.rayTracing = false; settings.hdr = false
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
