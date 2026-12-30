// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI

private extension IOSLauncher {
    var website: URL {
        let address: String
        switch self {
        case .steam: address = "https://store.steampowered.com"
        case .gog: address = "https://www.gog.com"
        case .epic: address = "https://store.epicgames.com"
        case .ubisoft: address = "https://www.ubisoft.com/ubisoft-connect"
        case .ea: address = "https://www.ea.com/ea-app"
        case .battlenet: address = "https://www.blizzard.com/apps/battle.net/desktop"
        case .rockstar: address = "https://www.rockstargames.com/rockstar-games-launcher"
        }
        return URL(string: address)!
    }
    var connectionHint: String {
        switch self {
        case .steam: return L10n.text("Connectez-vous dans Steam et validez Steam Guard si nécessaire.")
        case .gog: return L10n.text("Connectez-vous dans Galaxy, ou importez un jeu GOG x64 déjà installé depuis vos installateurs hors ligne.")
        case .epic: return L10n.text("Connectez-vous dans le client Epic Games. L’installateur MSI passe par Windows Installer de Mast ; certains composants peuvent rester incompatibles.")
        default: return L10n.text("Connectez-vous dans le client officiel et validez la double authentification si nécessaire.")
        }
    }
}

/// Bundled service marks keep store identity consistent in every layout.
private struct LauncherMark: View {
    let store: IOSLauncher
    var size: CGFloat = 24
    var body: some View {
        Image(uiImage: UIImage(contentsOfFile: Bundle.main.path(forResource: store.rawValue, ofType: "png", inDirectory: "LauncherIcons") ?? "") ?? UIImage())
            .resizable().scaledToFit().frame(width: size, height: size)
            .accessibilityHidden(true)
    }
}

private struct LauncherNotice {
    var text: String
    var failure = false
}

// A per-task delegate keeps byte counts tied to the active transfer. URLSession's
// async download API forwards task cancellation to the underlying download.
private final class LauncherTransferProgress: NSObject, URLSessionDownloadDelegate, @unchecked Sendable {
    let update: @Sendable (Int64, Int64) -> Void
    init(update: @escaping @Sendable (Int64, Int64) -> Void) { self.update = update }
    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didFinishDownloadingTo location: URL) {}
    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didWriteData bytesWritten: Int64,
                    totalBytesWritten: Int64, totalBytesExpectedToWrite: Int64) {
        update(totalBytesWritten, totalBytesExpectedToWrite)
    }
}

/// Mirrors the original app's hierarchy: store selection -> local games, with
/// the client as a compact action. Setup and help are secondary surfaces.
struct LauncherCatalogView: View {
    @ObservedObject var model: ShellModel
    @Environment(\.dynamicTypeSize) private var textSize
    @Environment(\.scenePhase) private var scenePhase
    @AppStorage("mast.launcherLibrary.list") private var list = false
    @State private var selection: String
    @State private var search = ""
    @FocusState private var searchFocused: Bool
    @State private var setupLauncher: IOSLauncher?
    @State private var attachVisible = false
    @State private var managementVisible = false
    @State private var managementAction: (() -> Void)?
    @State private var importVisible = false
    @State private var importKind = ProgramKind.game
    @State private var importLauncher: IOSLauncher?
    @State private var importEnvironment: String?
    @State private var downloading: IOSLauncher?
    @State private var worker: Task<Void, Never>?
    @State private var received: Int64 = 0
    @State private var expected: Int64 = 0
    @State private var importing = false
    @State private var saved: [IOSLauncher: LauncherSavedDownload] = [:]
    @State private var notices: [IOSLauncher: LauncherNotice] = [:]
    private let ink = Color(red: 0.66, green: 0.70, blue: 1)
    private let paper = Color(red: 0.055, green: 0.06, blue: 0.075)

    init(model: ShellModel, initialSelection: IOSLauncher? = nil) {
        self.model = model
        _selection = State(initialValue: initialSelection?.rawValue ?? "all")
    }
    private var launcher: IOSLauncher? { IOSLauncher(rawValue: selection) }
    private var documents: URL { FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0] }
    private var localGames: [LibraryGame] { model.library.filter { $0.programKind == .game } }
    private func store(of game: LibraryGame) -> String? { model.store(of: game) }
    private var shown: [LibraryGame] {
        localGames.filter { game in
            let matches = selection == "all" || (selection == "other" ? IOSLauncher(rawValue: store(of: game) ?? "") == nil : store(of: game) == selection)
            return matches && (search.isEmpty || game.name.localizedCaseInsensitiveContains(search))
        }
    }
    private func count(_ id: String) -> Int {
        if id == "all" { return localGames.count }
        return localGames.filter { id == "other" ? IOSLauncher(rawValue: store(of: $0) ?? "") == nil : store(of: $0) == id }.count
    }
    private func clients(_ launcher: IOSLauncher) -> [LibraryGame] {
        let found = model.detectedClients(for: launcher)
        let known = Set(found.map(\.id))
        return found + model.games.filter {
            !$0.test && !known.contains($0.id) && launcher.isClient($0.id, kind: $0.programKind) &&
            (GameSettings.load($0.id).windowsEnvironment ?? IOSStorePaths.program($0.id, documents: documents).map { IOSStorePaths.environment(of: $0, documents: documents) } ?? "legacy") == model.environment(for: launcher)
        }
    }
    private func installers(_ launcher: IOSLauncher) -> [LibraryGame] { model.games.filter { !$0.test && launcher.isInstaller($0.id, kind: $0.programKind) && (GameSettings.load($0.id).windowsEnvironment ?? "legacy") == model.environment(for: launcher) } }
    private func status(_ launcher: IOSLauncher) -> String {
        if let client = clients(launcher).first { return model.clientIsExecutable(client) ? L10n.text("Client détecté") : L10n.text("Client 32 bits détecté") }
        if !installers(launcher).isEmpty || saved[launcher]?.format.canImport == true { return L10n.text("Installateur prêt") }
        if saved[launcher] != nil { return L10n.text("Format non pris en charge") }
        return L10n.text("Non installé")
    }
    var body: some View {
        GeometryReader { geometry in
            let wide = LauncherLayout.usesSplit(width: geometry.size.width, largeText: textSize.isAccessibilitySize)
            VStack(spacing: 0) {
                if let downloading { transferBanner(downloading) }
                HStack(spacing: 0) {
                    if wide { sidebar.frame(width: 204); Divider() }
                    VStack(spacing: 0) {
                        if !wide { storeTabs }
                        libraryContent(width: geometry.size.width - (wide ? 205 : 0), wide: wide)
                    }.frame(maxWidth: .infinity, maxHeight: .infinity)
                }
            }
            .background(paper).tint(ink)
            .navigationTitle(L10n.text("Jeux et boutiques"))
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Button { managementVisible = true } label: { Image(systemName: "plus") }
                    .accessibilityLabel(L10n.text("Ajouter ou gérer une boutique")).accessibilityIdentifier("launcherAddMenu")
                }
            }
        }
        .sheet(isPresented: $managementVisible, onDismiss: {
            let action = managementAction
            managementAction = nil
            action?()
        }) {
            NavigationStack {
                List {
                    Button(L10n.text("Ajouter un jeu installé"), systemImage: "folder.badge.plus") {
                        managementAction = { beginImport(.game) }; managementVisible = false
                    }
                    Button(L10n.text("Organiser les jeux existants"), systemImage: "square.stack.3d.up") {
                        managementAction = { attachVisible = true }; managementVisible = false
                    }
                    Section(L10n.text("Boutiques")) {
                        ForEach(IOSLauncher.allCases) { store in
                            Button {
                                managementAction = { setupLauncher = store }; managementVisible = false
                            } label: { HStack(spacing: 12) { LauncherMark(store: store); Text(store.name) } }
                        }
                    }
                }
                .navigationTitle(L10n.text("Jeux et boutiques")).navigationBarTitleDisplayMode(.inline)
                .toolbar { ToolbarItem(placement: .confirmationAction) { Button(L10n.text("Fermer")) { managementVisible = false } } }
            }.tint(ink).preferredColorScheme(.dark)
        }
        .sheet(item: $setupLauncher) { store in setup(store) }
        .sheet(isPresented: $attachVisible) { organizeGames }
        .sheet(isPresented: $importVisible, onDismiss: refresh) {
            ProgramImportView(model: model, preferredKind: importKind, preferredLauncher: importLauncher, preferredEnvironment: importEnvironment, showsLauncherCatalog: false)
        }
        .onAppear(perform: refresh)
        .onChange(of: scenePhase) { _, phase in if phase == .active { refresh() } }
        .onChange(of: model.games) { _, _ in refreshDownloads() }
        .onDisappear { worker?.cancel() }
    }
    private var sidebar: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 3) {
                Text(L10n.text("BIBLIOTHÈQUE")).font(.caption2.weight(.semibold)).tracking(1.6).foregroundStyle(.secondary).padding(.horizontal, 12).padding(.top, 22).padding(.bottom, 10)
                storeButton("all", L10n.text("Tous les jeux"), sidebar: true)
                Divider().padding(.vertical, 12).padding(.horizontal, 12)
                Text(L10n.text("BOUTIQUES")).font(.caption2.weight(.semibold)).tracking(1.6).foregroundStyle(.secondary).padding(.horizontal, 12).padding(.bottom, 7)
                ForEach(IOSLauncher.allCases) { store in storeButton(store.rawValue, store.shortName, sidebar: true) }
                Divider().padding(.vertical, 12).padding(.horizontal, 12)
                storeButton("other", L10n.text("Autres jeux"), sidebar: true)
            }.padding(.horizontal, 10)
        }.background(.white.opacity(0.015)).accessibilityIdentifier("launcherSidebar")
    }
    private var storeTabs: some View {
        ScrollViewReader { reader in
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 22) {
                    storeButton("all", L10n.text("Tout"), sidebar: false).id("all")
                    ForEach(IOSLauncher.allCases) { store in storeButton(store.rawValue, store.shortName, sidebar: false).id(store.rawValue) }
                    storeButton("other", L10n.text("Autres jeux"), sidebar: false).id("other")
                }.padding(.horizontal, 20)
            }.overlay(alignment: .bottom) { Divider() }
                .onAppear { reader.scrollTo(selection, anchor: .center) }
                .onChange(of: selection) { _, id in reader.scrollTo(id, anchor: .center) }
        }.accessibilityIdentifier("launcherStoreTabs")
    }
    private func storeButton(_ id: String, _ title: String, sidebar: Bool) -> some View {
        let chosen = selection == id
        return Button { selection = id; search = ""; searchFocused = false } label: {
            HStack(spacing: 9) {
                if let store = IOSLauncher(rawValue: id) { LauncherMark(store: store, size: 22) }
                if sidebar && id == "all" { Image(systemName: "square.grid.2x2").font(.subheadline) }
                Text(title).font(.subheadline.weight(chosen ? .semibold : .regular)).lineLimit(1)
                if sidebar { Spacer(minLength: 0) }
                if count(id) > 0 { Text(String(count(id))).font(.caption.monospacedDigit()).foregroundStyle(chosen ? ink : .secondary) }
            }
            .foregroundStyle(chosen ? Color.white : Color.secondary)
            .padding(.horizontal, sidebar ? 12 : 0).frame(minHeight: 44)
            .background(sidebar && chosen ? ink.opacity(0.12) : .clear, in: RoundedRectangle(cornerRadius: 8))
            .overlay(alignment: .bottom) { if !sidebar && chosen { ink.frame(height: 2) } }
            .contentShape(Rectangle())
        }.buttonStyle(.plain).accessibilityIdentifier("launcherCard-" + id).accessibilityAddTraits(chosen ? .isSelected : [])
    }
    private func libraryContent(width: CGFloat, wide: Bool) -> some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 22) {
                HStack(alignment: .firstTextBaseline) {
                    VStack(alignment: .leading, spacing: 5) {
                        Text(launcher?.name ?? (selection == "other" ? L10n.text("Autres jeux") : L10n.text("Tous les jeux")))
                            .font(.system(.title, design: .default, weight: .semibold)).fixedSize(horizontal: false, vertical: true)
                        Text(count(selection) == 1 ? L10n.format("{0} jeu sur cet iPhone", count(selection)) : L10n.format("{0} jeux sur cet iPhone", count(selection))).font(.subheadline).foregroundStyle(.secondary)
                    }
                    Spacer(minLength: 8)
                    Button { list.toggle() } label: { Image(systemName: list ? "square.grid.2x2" : "list.bullet").frame(width: 44, height: 44) }
                        .buttonStyle(.plain).foregroundStyle(.secondary).accessibilityLabel(L10n.text("Changer la présentation des jeux")).accessibilityIdentifier("launcherLayoutToggle")
                }
                if let launcher { clientStrip(launcher) }
                if !localGames.isEmpty {
                    HStack(spacing: 10) {
                        Image(systemName: "magnifyingglass").foregroundStyle(.secondary)
                        TextField(L10n.text("Rechercher un jeu"), text: $search).autocorrectionDisabled().textInputAutocapitalization(.never).focused($searchFocused).accessibilityIdentifier("launcherGameSearch")
                        if !search.isEmpty { Button { search = "" } label: { Image(systemName: "xmark.circle.fill") }.accessibilityLabel(L10n.text("Effacer la recherche")) }
                    }.padding(.horizontal, 12).frame(minHeight: 44).background(.white.opacity(0.04), in: RoundedRectangle(cornerRadius: 8))
                }
                if shown.isEmpty {
                    emptyLibrary.frame(minHeight: wide ? 260 : 240)
                } else if list || textSize.isAccessibilitySize {
                    LazyVStack(spacing: 0) {
                        ForEach(shown) { game in gameRow(game); Divider().opacity(0.5) }
                    }
                } else {
                    let minimum: CGFloat = width < 370 ? 122 : 150
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: minimum), spacing: 16, alignment: .top)], alignment: .leading, spacing: 24) {
                        ForEach(shown) { game in gameTile(game) }
                    }
                }
            }.padding(wide ? 28 : 20)
        }.scrollDismissesKeyboard(.interactively).refreshable { refresh() }
    }
    private func clientStrip(_ store: IOSLauncher) -> some View {
        HStack(spacing: 10) {
            LauncherMark(store: store, size: 30)
            Circle().fill(clients(store).isEmpty ? Color.secondary.opacity(0.5) : ink).frame(width: 6, height: 6).accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 3) {
                Text(store.shortName).font(.subheadline.weight(.medium)).lineLimit(1).truncationMode(.tail)
                Text(status(store)).font(.caption).foregroundStyle(.secondary)
            }
            Spacer(minLength: 8)
            if let client = clients(store).first {
                Button(L10n.text("Ouvrir")) { model.launch(client) }.disabled(model.running || downloading != nil || !model.clientIsExecutable(client)).buttonStyle(LauncherActionStyle(prominent: false)).accessibilityIdentifier("openLauncher-" + store.rawValue)
            } else if let installer = installers(store).first {
                Button(L10n.text("Installer…")) { model.launch(installer) }.disabled(model.running || downloading != nil).buttonStyle(LauncherActionStyle(prominent: false)).accessibilityIdentifier("installLauncher-" + store.rawValue)
            } else {
                Button(L10n.text("Installer…")) { setupLauncher = store }.buttonStyle(LauncherActionStyle(prominent: false)).accessibilityIdentifier("setupLauncher-" + store.rawValue)
            }
            Button { setupLauncher = store } label: { Image(systemName: "ellipsis").frame(width: 44, height: 44).contentShape(Rectangle()) }
                .buttonStyle(.plain).foregroundStyle(.secondary).accessibilityLabel(L10n.format("Gérer {0}", store.name)).accessibilityIdentifier("manageLauncher-" + store.rawValue)
        }.padding(.vertical, 10).padding(.horizontal, 12)
            .background(.white.opacity(0.025), in: RoundedRectangle(cornerRadius: 10))
            .overlay(RoundedRectangle(cornerRadius: 10).strokeBorder(.white.opacity(0.08)))
    }
    private var emptyLibrary: some View {
        VStack(spacing: 12) {
            Image(systemName: search.isEmpty ? "gamecontroller" : "magnifyingglass").font(.system(size: 32, weight: .light)).foregroundStyle(.secondary.opacity(0.65)).padding(.bottom, 4)
            Text(search.isEmpty ? L10n.text("Vos jeux prennent place ici") : L10n.text("Aucun résultat")).font(.headline)
            Text(search.isEmpty ? L10n.text("Les jeux installés dans cet environnement apparaissent automatiquement. Vous pouvez aussi importer un dossier existant.") : L10n.text("Essayez un autre nom."))
                .font(.subheadline).foregroundStyle(.secondary).multilineTextAlignment(.center).frame(maxWidth: 330)
            if search.isEmpty {
                Button(L10n.text("Ajouter un jeu")) { beginImport(.game) }.buttonStyle(LauncherActionStyle(prominent: true)).padding(.top, 8)
                    .accessibilityIdentifier("importLauncherGame-" + selection).disabled(downloading != nil)
                Button(L10n.text("Choisir dans Mast")) { attachVisible = true }.font(.subheadline).frame(minHeight: 44).disabled(localGames.isEmpty).accessibilityIdentifier("attachLauncherGames")
            }
        }.frame(maxWidth: .infinity).padding(.vertical, 22)
    }
    private func gameTile(_ game: LibraryGame) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            Button { model.launch(game) } label: {
                ProgramArtwork(game: game, cover: true).aspectRatio(4.0 / 3.0, contentMode: .fit)
                    .background(.white.opacity(0.045)).clipShape(RoundedRectangle(cornerRadius: 9))
                    .overlay(alignment: .bottomTrailing) { Image(systemName: "play.fill").font(.caption).foregroundStyle(.white).frame(width: 32, height: 32).background(.black.opacity(0.65), in: Circle()).padding(8) }
            }.buttonStyle(.plain).disabled(model.running || downloading != nil).accessibilityLabel(L10n.format("Jouer à {0}", game.name)).accessibilityIdentifier("launcherPlay-" + game.id)
            HStack(alignment: .top, spacing: 4) {
                VStack(alignment: .leading, spacing: 4) {
                    Text(game.name).font(.subheadline.weight(.semibold)).lineLimit(2)
                    Text(IOSLauncher(rawValue: store(of: game) ?? "")?.shortName ?? L10n.text("Autres jeux")).font(.caption).foregroundStyle(.secondary)
                }
                Spacer(minLength: 0)
                gameMenu(game)
            }
        }
    }
    private func gameRow(_ game: LibraryGame) -> some View {
        HStack(spacing: 12) {
            ProgramArtwork(game: game).frame(width: 54, height: 54).background(.white.opacity(0.04), in: RoundedRectangle(cornerRadius: 6))
            Text(game.name).font(.subheadline.weight(.medium)).frame(maxWidth: .infinity, alignment: .leading)
            gameMenu(game)
            Button { model.launch(game) } label: { Image(systemName: "play.fill").frame(width: 44, height: 44) }.buttonStyle(.plain).disabled(model.running || downloading != nil).accessibilityLabel(L10n.format("Jouer à {0}", game.name)).accessibilityIdentifier("launcherPlay-" + game.id)
        }.padding(.vertical, 10)
    }
    private func gameMenu(_ game: LibraryGame) -> some View {
        Menu {
            Button(L10n.text("Réglages"), systemImage: "slider.horizontal.3") { model.configure(game) }
            Button(L10n.text("Modifier la vignette"), systemImage: "photo") { model.artworkGame = game }
            Menu(L10n.text("Classer dans une boutique")) {
                ForEach(IOSLauncher.allCases) { store in Button(store.name) { assign(game, to: store) } }
                Button(L10n.text("Autres jeux")) { assign(game, to: nil) }
            }
        } label: { Image(systemName: "ellipsis").frame(width: 44, height: 44).contentShape(Rectangle()) }
            .foregroundStyle(.secondary).accessibilityLabel(L10n.format("Configurer {0}", game.name)).accessibilityIdentifier("launcherGameMenu-" + game.id)
    }
    private func setup(_ store: IOSLauncher) -> some View {
        NavigationStack {
            Form {
                Section {
                    HStack(spacing: 12) { LauncherMark(store: store, size: 36); Text(store.name).font(.headline) }
                        .padding(.vertical, 4)
                    Picker(L10n.text("Environnement"), selection: Binding(get: { model.environment(for: store) }, set: { model.selectEnvironment($0, for: store) })) {
                        ForEach(model.windowsEnvironments) { environment in Text(environment.name).tag(environment.id) }
                    }.accessibilityIdentifier("launcherEnvironment")
                    Button(L10n.text("Créer un environnement séparé"), systemImage: "plus") {
                        do { try model.createEnvironment(for: store) }
                        catch { notices[store] = LauncherNotice(text: error.localizedDescription, failure: true) }
                    }.disabled(downloading != nil)
                } header: { Text(L10n.text("Environnement Windows")) } footer: { Text(L10n.text("Chaque environnement conserve ses installations, son registre et ses sauvegardes. Les données existantes ne sont pas déplacées.")) }
                Section {
                    LabeledContent(L10n.text("État"), value: status(store))
                    if let client = clients(store).first {
                        Button { model.launch(client) } label: { Label(L10n.format("Ouvrir {0}", store.shortName), systemImage: "play.fill") }.disabled(model.running || downloading != nil || !model.clientIsExecutable(client))
                        if !model.clientIsExecutable(client) { Text(L10n.text("Ce client ou programme est en 32 bits. Le moteur iOS ne peut pas encore l’exécuter.")).font(.caption).foregroundStyle(.secondary) }
                        Button(L10n.text("Réglages")) { setupLauncher = nil; DispatchQueue.main.asyncAfter(deadline: .now() + 0.35) { model.configure(client) } }
                    } else if let installer = installers(store).first {
                        Button { model.launch(installer) } label: { Label(L10n.text("Ouvrir l’installateur"), systemImage: "shippingbox") }.disabled(model.running || downloading != nil)
                    } else if let file = saved[store], file.format.canImport {
                        Button(L10n.text("Ajouter l’installateur")) { addSavedInstaller(file.file, launcher: store) }.disabled(downloading != nil)
                    }
                    Button { download(store) } label: { Label(saved[store] == nil ? L10n.text("Télécharger l’installateur officiel") : L10n.text("Télécharger à nouveau"), systemImage: "arrow.down.circle") }
                        .disabled(downloading != nil).accessibilityIdentifier("downloadLauncher-" + store.rawValue)
                    Button { beginImport(.application) } label: { Label(L10n.text("Importer un client installé"), systemImage: "folder") }.disabled(downloading != nil)
                        .accessibilityIdentifier("importLauncher-" + store.rawValue)
                } footer: {
                    Text(store == .epic ? L10n.text("MSI · Windows Installer de Mast") : L10n.text("EXE · format vérifié après téléchargement"))
                }
                if let notice = notices[store] {
                    Section {
                        Text(notice.text).font(.subheadline).foregroundStyle(notice.failure ? Color.orange : Color.secondary)
                        if notice.failure { Button(L10n.text("Réessayer")) { download(store) }.disabled(downloading != nil) }
                    }
                }
                if let file = saved[store] {
                    Section(L10n.text("Fichier téléchargé")) {
                        Label(file.format.title, systemImage: file.format.canImport ? "shippingbox" : "exclamationmark.triangle").accessibilityIdentifier("launcherFileFormat")
                        Text(file.file.lastPathComponent).font(.caption).textSelection(.enabled)
                        if !file.format.canImport { Text(L10n.text("Fichier conservé. L’interface iOS actuelle ne peut pas exécuter ce format.")).font(.caption).foregroundStyle(.secondary) }
                        ShareLink(item: file.file) { Label(L10n.text("Partager le fichier"), systemImage: "square.and.arrow.up") }
                    }
                }
                Section {
                    DisclosureGroup(L10n.text("Installation et connexion")) {
                        Text(store.connectionHint).font(.subheadline).padding(.vertical, 8)
                        Text(L10n.text("Vos identifiants se saisissent dans le client officiel. Mast ne propose pas de connexion native à ces comptes.")).font(.caption).foregroundStyle(.secondary)
                    }
                    Link(L10n.text("Ouvrir la boutique web"), destination: store.website)
                }
                Section(L10n.text("Compatibilité")) {
                    Text(L10n.text("Client Windows non testé sur iOS. Un fichier détecté ne garantit pas son fonctionnement.")).font(.subheadline)
                    Text(L10n.text("Les manifestes Steam et Epic et le registre des autres boutiques sont lus par les mêmes composants que Mast d’origine. Les jeux utilisent leur client quand un protocole de lancement est disponible. La compatibilité du client lui-même dépend du moteur iOS.")).font(.caption).foregroundStyle(.secondary)
                }
            }
            .navigationTitle(store.name).navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button(L10n.text("Fermer")) { setupLauncher = nil } } }
            .safeAreaInset(edge: .bottom) { if let downloading { transferBanner(downloading).background(.regularMaterial) } }
        }.tint(ink)
    }
    private var organizeGames: some View {
        NavigationStack {
            List {
                Section {
                    Text(L10n.text("Ce classement organise les jeux déjà présents. Aucun fichier n’est déplacé.")).font(.subheadline).foregroundStyle(.secondary)
                }
                ForEach(localGames) { game in
                    Picker(game.name, selection: Binding(get: { store(of: game) ?? "other" }, set: { assign(game, to: IOSLauncher(rawValue: $0)) })) {
                        Text(L10n.text("Autres jeux")).tag("other")
                        ForEach(IOSLauncher.allCases) { store in Text(store.name).tag(store.rawValue) }
                    }.pickerStyle(.navigationLink).accessibilityIdentifier("assignLauncher-" + game.id)
                }
            }.navigationTitle(L10n.text("Organiser les jeux existants")).navigationBarTitleDisplayMode(.inline)
                .toolbar { ToolbarItem(placement: .confirmationAction) { Button(L10n.text("Terminé")) { attachVisible = false } } }
        }.tint(ink)
    }
    private func assign(_ game: LibraryGame, to store: IOSLauncher?) {
        var settings = GameSettings.load(game.id); settings.launcherStore = store?.rawValue; model.save(settings, for: game)
    }
    private func beginImport(_ kind: ProgramKind) {
        importKind = kind; importLauncher = launcher ?? setupLauncher
        importEnvironment = importLauncher.map { model.environment(for: $0) }
        if setupLauncher != nil {
            setupLauncher = nil
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.35) { importVisible = true }
        } else { importVisible = true }
    }
    private func transferBanner(_ store: IOSLauncher) -> some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                Text(store.name).font(.subheadline.weight(.semibold))
                Text(importing ? L10n.text("Ajout à la bibliothèque…") : L10n.text("Téléchargement…")).font(.caption).foregroundStyle(.secondary)
                Spacer()
                Button(L10n.text("Annuler")) { worker?.cancel() }.frame(minHeight: 44).accessibilityIdentifier("cancelLauncherDownload")
            }
            if !importing && expected > 0 { ProgressView(value: Double(received), total: Double(max(received, expected))) }
            else { ProgressView().frame(maxWidth: .infinity, alignment: .leading) }
        }.padding(.horizontal, 20).padding(.vertical, 8)
    }
    private func refresh() { model.reloadGames(); refreshDownloads() }
    private func refreshDownloads() {
        saved = Dictionary(uniqueKeysWithValues: IOSLauncher.allCases.compactMap { store in LauncherSavedDownload.latest(for: store, documents: documents).map { (store, $0) } })
    }
    private func addSavedInstaller(_ file: URL, launcher: IOSLauncher) {
        downloading = launcher; importing = true; notices[launcher] = nil
        worker = Task { @MainActor in
            defer { downloading = nil; importing = false; worker = nil; refreshDownloads() }
            do { try await importInstaller(file, launcher: launcher) }
            catch { report(error, launcher: launcher) }
        }
    }
    @MainActor private func importInstaller(_ file: URL, launcher: IOSLauncher) async throws {
        let documents = documents
        let task = Task.detached(priority: .userInitiated) { try ProgramImport.run(source: file, documents: documents) { _ in } }
        let result = try await withTaskCancellationHandler { try await task.value } onCancel: { task.cancel() }
        for entry in result.entries {
            var settings = GameSettings.load(entry.id)
            settings.windowsEnvironment = try model.prepareEnvironment(for: launcher)
            settings.kind = ProgramKind.installer.rawValue; settings.displayName = L10n.format("Installer {0}", launcher.name)
            settings.inputMode = "trackpad"; settings.touchControls = false; settings.showStatistics = false; settings.hidden = false
            settings.save(entry.id)
        }
        model.reloadGames()
        notices[launcher] = LauncherNotice(text: L10n.text("Installateur prêt. Ouvrez-le quand vous le souhaitez ; rien n’a été lancé automatiquement."))
    }
    @MainActor private func report(_ error: Error, launcher: IOSLauncher) {
        let cancelled = error is CancellationError || (error as? URLError)?.code == .cancelled
        notices[launcher] = LauncherNotice(text: cancelled ? L10n.text("Téléchargement annulé. Les fichiers déjà enregistrés sont conservés.") : error.localizedDescription, failure: !cancelled)
    }
    private func download(_ launcher: IOSLauncher) {
        guard downloading == nil else { return }
        downloading = launcher; received = 0; expected = 0; importing = false; notices[launcher] = nil
        worker = Task { @MainActor in
            defer { downloading = nil; importing = false; worker = nil; refreshDownloads() }
            do {
                _ = try model.prepareEnvironment(for: launcher)
                let progress = LauncherTransferProgress { bytes, total in
                    Task { @MainActor in
                        guard downloading == launcher, !importing else { return }
                        received = bytes; expected = total
                    }
                }
                let (temporary, response) = try await URLSession.shared.download(from: launcher.installer, delegate: progress)
                defer { try? FileManager.default.removeItem(at: temporary) }
                guard let http = response as? HTTPURLResponse, (200...299).contains(http.statusCode), response.url?.scheme == "https" else {
                    throw LibraryFailure(L10n.text("Le serveur n’a pas fourni l’installateur. Réessayez plus tard."))
                }
                try Task.checkCancellation()
                let folder = documents.appendingPathComponent("Launchers/" + launcher.rawValue + "/" + UUID().uuidString, isDirectory: true)
                try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
                let file = folder.appendingPathComponent(launcher.installerFilename)
                try FileManager.default.moveItem(at: temporary, to: file)
                let format = LauncherInstallerFormat.inspect(file)
                if format.canImport {
                    importing = true
                    try await importInstaller(file, launcher: launcher)
                } else {
                    notices[launcher] = LauncherNotice(text: L10n.text("Fichier enregistré dans Fichiers → Mast iOS → Launchers. Importez un client x64 déjà installé pour poursuivre."))
                }
            } catch { report(error, launcher: launcher) }
        }
    }
}

private struct LauncherActionStyle: ButtonStyle {
    var prominent = false
    func makeBody(configuration: Configuration) -> some View {
        configuration.label.font(.subheadline.weight(.semibold)).lineLimit(1).fixedSize(horizontal: true, vertical: false)
            .padding(.horizontal, 16).frame(minHeight: 44)
            .foregroundStyle(prominent ? Color.black : Color.primary)
            .background((prominent ? Color(red: 0.66, green: 0.70, blue: 1) : Color.white.opacity(0.07)).opacity(configuration.isPressed ? 0.65 : 1), in: RoundedRectangle(cornerRadius: 8))
    }
}
