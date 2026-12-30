// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI

private extension IOSLauncher {
    var color: Color {
        switch self {
        case .steam: return Color(red: 0.30, green: 0.68, blue: 0.97)
        case .gog: return Color(red: 0.80, green: 0.49, blue: 0.98)
        case .epic: return Color(red: 0.80, green: 0.84, blue: 0.90)
        case .ubisoft: return Color(red: 0.45, green: 0.57, blue: 1)
        case .ea: return Color(red: 1, green: 0.44, blue: 0.45)
        case .battlenet: return Color(red: 0.25, green: 0.77, blue: 0.97)
        case .rockstar: return Color(red: 1, green: 0.74, blue: 0.25)
        }
    }
    var monogram: String {
        switch self {
        case .steam: return "S"
        case .gog: return "GOG"
        case .epic: return "E"
        case .ubisoft: return "U"
        case .ea: return "EA"
        case .battlenet: return "B"
        case .rockstar: return "R★"
        }
    }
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
        case .epic: return L10n.text("Connectez-vous dans le client Epic Games. L’installateur MSI ne s’ouvre pas encore dans Mast iOS.")
        default: return L10n.text("Connectez-vous dans le client officiel et validez la double authentification si nécessaire.")
        }
    }
}

private struct LauncherMark: View {
    let launcher: IOSLauncher
    var size: CGFloat = 44
    var body: some View {
        Text(launcher.monogram).font(.system(size: size * (launcher == .gog ? 0.25 : 0.38), weight: .heavy, design: .rounded))
            .foregroundStyle(launcher.color).frame(width: size, height: size)
            .background(launcher.color.opacity(0.15), in: RoundedRectangle(cornerRadius: size * 0.28))
            .overlay(RoundedRectangle(cornerRadius: size * 0.28).strokeBorder(launcher.color.opacity(0.25)))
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

struct LauncherCatalogView: View {
    @ObservedObject var model: ShellModel
    @Environment(\.dynamicTypeSize) private var textSize
    @Environment(\.scenePhase) private var scenePhase
    @State private var selected: IOSLauncher?
    @State private var search = ""
    @State private var filter = "all"
    @State private var importVisible = false
    @State private var importKind = ProgramKind.application
    @State private var guideVisible = false
    @State private var downloading: IOSLauncher?
    @State private var worker: Task<Void, Never>?
    @State private var received: Int64 = 0
    @State private var expected: Int64 = 0
    @State private var importing = false
    @State private var saved: [IOSLauncher: LauncherSavedDownload] = [:]
    @State private var notices: [IOSLauncher: LauncherNotice] = [:]

    init(model: ShellModel, initialSelection: IOSLauncher? = nil) {
        self.model = model
        _selected = State(initialValue: initialSelection)
    }
    private var documents: URL { FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0] }
    private func clients(_ launcher: IOSLauncher) -> [LibraryGame] {
        model.games.filter { !$0.test && launcher.isClient($0.id, kind: $0.programKind) }
    }
    private func installers(_ launcher: IOSLauncher) -> [LibraryGame] {
        model.games.filter { !$0.test && launcher.isInstaller($0.id, kind: $0.programKind) }
    }
    private func status(_ launcher: IOSLauncher) -> String {
        if !clients(launcher).isEmpty { return L10n.text("Client détecté") }
        if !installers(launcher).isEmpty || saved[launcher]?.format.canImport == true { return L10n.text("Installateur prêt") }
        if saved[launcher] != nil { return L10n.text("Format non pris en charge") }
        return L10n.text("À ajouter")
    }
    private var visible: [IOSLauncher] {
        IOSLauncher.allCases.filter {
            (search.isEmpty || $0.name.localizedCaseInsensitiveContains(search)) &&
            (filter == "all" || (filter == "detected" ? !clients($0).isEmpty : clients($0).isEmpty))
        }
    }
    var body: some View {
        GeometryReader { geometry in
            let split = LauncherLayout.usesSplit(width: geometry.size.width, largeText: textSize.isAccessibilitySize)
            VStack(spacing: 0) {
                if let downloading { transferBanner(downloading) }
                if split {
                    HStack(alignment: .top, spacing: 0) {
                        catalog(sidebar: true, width: 280).frame(width: 280)
                        Divider().overlay(.white.opacity(0.06))
                        detail(selected ?? .steam).frame(maxWidth: .infinity)
                    }.accessibilityIdentifier("launcherSplitLayout")
                } else if let selected {
                    detail(selected).accessibilityIdentifier("launcherCompactDetail")
                } else {
                    catalog(sidebar: false, width: geometry.size.width).accessibilityIdentifier("launcherCompactCatalog")
                }
            }
            .background(Color(red: 0.035, green: 0.045, blue: 0.065))
            .navigationTitle(!split && selected != nil ? selected!.shortName : L10n.text("Launchers et boutiques"))
            .navigationBarTitleDisplayMode(.inline)
            .navigationBarBackButtonHidden(!split && selected != nil)
            .toolbar {
                if !split && selected != nil {
                    ToolbarItem(placement: .topBarLeading) {
                        Button { selected = nil } label: { Label(L10n.text("Boutiques"), systemImage: "chevron.left") }
                            .accessibilityIdentifier("backToLauncherCatalog")
                    }
                }
                ToolbarItem(placement: .topBarTrailing) {
                    Button { guideVisible = true } label: { Image(systemName: "questionmark.circle") }
                        .accessibilityLabel(L10n.text("Aide pour les launchers"))
                }
            }
        }
        .sheet(isPresented: $importVisible, onDismiss: refresh) {
            ProgramImportView(model: model, preferredKind: importKind, showsLauncherCatalog: false)
        }
        .sheet(isPresented: $guideVisible) { ProgramGuideView() }
        .onAppear(perform: refresh)
        .onChange(of: scenePhase) { _, phase in if phase == .active { refresh() } }
        .onChange(of: model.games) { _, _ in refreshDownloads() }
        .onDisappear { worker?.cancel() }
    }

    private func catalog(sidebar: Bool, width: CGFloat) -> some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 18) {
                VStack(alignment: .leading, spacing: 6) {
                    Text(L10n.text("Vos boutiques")).font(.title2.bold())
                    Text(L10n.text("Tous vos launchers, un même espace.")).font(.subheadline).foregroundStyle(.secondary)
                }
                HStack(spacing: 8) {
                    Image(systemName: "magnifyingglass").foregroundStyle(.secondary)
                    TextField(L10n.text("Rechercher une boutique"), text: $search).autocorrectionDisabled()
                        .textInputAutocapitalization(.never).accessibilityIdentifier("launcherSearch")
                    if !search.isEmpty {
                        Button { search = "" } label: { Image(systemName: "xmark.circle.fill") }
                            .accessibilityLabel(L10n.text("Effacer la recherche"))
                    }
                }.padding(12).background(.white.opacity(0.06), in: RoundedRectangle(cornerRadius: 14))
                Picker(L10n.text("Filtrer les boutiques"), selection: $filter) {
                    Text(L10n.text("Tout")).tag("all")
                    Text(L10n.text("Détectés")).tag("detected")
                    Text(L10n.text("À ajouter")).tag("add")
                }.pickerStyle(.segmented).accessibilityIdentifier("launcherFilter")
                if visible.isEmpty {
                    ContentUnavailableView(L10n.text("Aucune boutique trouvée"), systemImage: "bag", description: Text(L10n.text("Modifiez la recherche ou le filtre. Aucun fichier n’a été supprimé.")))
                } else {
                    let count = LauncherLayout.columns(width: width, largeText: textSize.isAccessibilitySize, sidebar: sidebar)
                    LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 12), count: count), spacing: 12) {
                        ForEach(visible) { launcher in
                            Button { selected = launcher } label: { storeCard(launcher, row: sidebar || count == 1) }
                                .buttonStyle(.plain).accessibilityIdentifier("launcherCard-" + launcher.rawValue)
                                .accessibilityAddTraits(selected == launcher ? .isSelected : [])
                        }
                    }
                }
                Label(L10n.text("Clients Windows : compatibilité à vérifier"), systemImage: "info.circle")
                    .font(.caption).foregroundStyle(.secondary).padding(.top, 4)
            }.padding(sidebar ? 16 : 20)
        }.scrollDismissesKeyboard(.interactively)
    }
    private func storeCard(_ launcher: IOSLauncher, row: Bool) -> some View {
        Group {
            if row {
                HStack(spacing: 12) { LauncherMark(launcher: launcher); storeTitle(launcher); Spacer(minLength: 0); Image(systemName: "chevron.right").font(.caption).foregroundStyle(.secondary) }
            } else {
                VStack(alignment: .leading, spacing: 15) {
                    HStack { LauncherMark(launcher: launcher); Spacer(); Image(systemName: "arrow.up.right").font(.caption).foregroundStyle(.secondary) }
                    storeTitle(launcher).frame(maxWidth: .infinity, alignment: .leading)
                }
            }
        }
        .padding(16).frame(maxWidth: .infinity, minHeight: row ? 78 : 152, alignment: .leading)
        .background(LinearGradient(colors: [launcher.color.opacity(selected == launcher ? 0.17 : 0.08), .white.opacity(0.035)], startPoint: .topLeading, endPoint: .bottomTrailing), in: RoundedRectangle(cornerRadius: 20))
        .overlay(RoundedRectangle(cornerRadius: 20).strokeBorder(selected == launcher ? launcher.color.opacity(0.7) : .white.opacity(0.08)))
        .contentShape(RoundedRectangle(cornerRadius: 20))
    }
    private func storeTitle(_ launcher: IOSLauncher) -> some View {
        VStack(alignment: .leading, spacing: 5) {
            Text(launcher.name).font(.headline).foregroundStyle(.primary).fixedSize(horizontal: false, vertical: true)
            Text(status(launcher)).font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
        }
    }

    private func detail(_ launcher: IOSLauncher) -> some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 20) {
                HStack(alignment: .center, spacing: 16) {
                    LauncherMark(launcher: launcher, size: 64)
                    VStack(alignment: .leading, spacing: 7) {
                        Text(launcher.name).font(.title2.bold()).fixedSize(horizontal: false, vertical: true)
                        Text(status(launcher)).font(.caption.weight(.semibold)).padding(.horizontal, 10).padding(.vertical, 5)
                            .background(launcher.color.opacity(0.13), in: Capsule())
                    }
                }.padding(.vertical, 4)
                VStack(alignment: .leading, spacing: 14) {
                    Label(L10n.text("Sur cet iPhone"), systemImage: "iphone").font(.headline)
                    clientActions(launcher)
                    if let notice = notices[launcher] {
                        Label(notice.text, systemImage: notice.failure ? "exclamationmark.triangle" : "info.circle")
                            .font(.subheadline).foregroundStyle(notice.failure ? .orange : .secondary)
                            .accessibilityIdentifier("launcherNotice-" + launcher.rawValue)
                        if notice.failure {
                            Button(L10n.text("Réessayer")) { download(launcher) }.disabled(downloading != nil)
                        }
                    }
                    if let download = saved[launcher] {
                        Divider()
                        Label(download.format.title, systemImage: download.format.canImport ? "shippingbox" : "exclamationmark.triangle")
                            .font(.subheadline).accessibilityIdentifier("launcherFileFormat")
                        Text(download.file.lastPathComponent).font(.caption).foregroundStyle(.secondary).textSelection(.enabled)
                        if !download.format.canImport {
                            Text(L10n.text("Fichier conservé. L’interface iOS actuelle ne peut pas exécuter ce format.")).font(.caption).foregroundStyle(.secondary)
                        }
                        ShareLink(item: download.file) { Label(L10n.text("Partager le fichier"), systemImage: "square.and.arrow.up") }.font(.subheadline)
                    }
                    Text(L10n.text("Client Windows non testé sur iOS. Un fichier détecté ne garantit pas son fonctionnement.")).font(.caption).foregroundStyle(.secondary)
                    if model.running { Text(L10n.text("Fermez le programme en cours avant d’en ouvrir un autre.")).font(.caption).foregroundStyle(.orange) }
                }.launcherPanel()
                VStack(alignment: .leading, spacing: 14) {
                    Label(L10n.text("Votre parcours"), systemImage: "point.topleft.down.to.point.bottomright.curvepath").font(.headline)
                    step(1, title: L10n.text("Ajouter le launcher"), text: launcher == .epic ? L10n.text("MSI : téléchargement possible, installation directe indisponible. Importez un client x64 déjà installé.") : L10n.text("Téléchargez le client officiel ou importez son dossier complet. Seuls les exécutables x64 peuvent être ouverts."))
                    step(2, title: L10n.text("Se connecter"), text: launcher.connectionHint)
                    step(3, title: L10n.text("Installer vos jeux"), text: L10n.text("Si le client fonctionne, utilisez sa bibliothèque pour installer vos jeux, puis ajoutez leurs dossiers dans Mast."))
                    Text(L10n.text("Vos identifiants se saisissent dans le client officiel. Mast ne propose pas de connexion native à ces comptes.")).font(.caption).foregroundStyle(.secondary)
                }.launcherPanel()
                VStack(alignment: .leading, spacing: 12) {
                    Label(L10n.text("Vos jeux"), systemImage: "gamecontroller").font(.headline)
                    Text(L10n.text("Ajoutez le dossier d’un jeu déjà installé. La synchronisation automatique des bibliothèques n’est pas disponible.")).font(.subheadline).foregroundStyle(.secondary)
                    Button { beginImport(.game) } label: { Label(L10n.text("Ajouter un jeu installé"), systemImage: "folder.badge.plus").frame(minHeight: 44) }
                        .accessibilityIdentifier("importLauncherGame-" + launcher.rawValue).disabled(downloading != nil)
                }.launcherPanel()
                VStack(alignment: .leading, spacing: 12) {
                    Label(L10n.text("Confort sur iPhone et Duo"), systemImage: "rectangle.expand.vertical").font(.headline)
                    Text(L10n.text("Pavé tactile, clic droit, clavier et orientation restent accessibles pendant l’exécution. Réglez l’affichage avant d’ouvrir le client.")).font(.subheadline).foregroundStyle(.secondary)
                    Link(L10n.text("Ouvrir la boutique web"), destination: launcher.website)
                    Link(L10n.text("Adresse officielle du téléchargement"), destination: launcher.installer).font(.caption)
                }.launcherPanel()
            }.padding(20).frame(maxWidth: 760).frame(maxWidth: .infinity)
        }.id(launcher).accessibilityIdentifier("launcherDetail-" + launcher.rawValue)
    }
    @ViewBuilder private func clientActions(_ launcher: IOSLauncher) -> some View {
        let found = clients(launcher)
        let ready = installers(launcher)
        if !found.isEmpty {
            ForEach(found) { game in
                Button { model.launch(game) } label: { Label(L10n.format("Ouvrir {0}", launcher.shortName), systemImage: "play.fill").frame(maxWidth: .infinity, minHeight: 44) }
                    .buttonStyle(.borderedProminent).tint(launcher.color).foregroundStyle(.black)
                    .disabled(model.running || downloading != nil).accessibilityIdentifier("openLauncher-" + launcher.rawValue)
                Button { model.configure(game) } label: { Label(L10n.text("Réglages"), systemImage: "slider.horizontal.3").frame(minHeight: 44) }
                Text(game.id).font(.caption2).foregroundStyle(.secondary).lineLimit(2).textSelection(.enabled)
            }
        } else if !ready.isEmpty {
            ForEach(ready) { game in
                Button { model.launch(game) } label: { Label(L10n.text("Ouvrir l’installateur"), systemImage: "shippingbox").frame(maxWidth: .infinity, minHeight: 44) }
                    .buttonStyle(.borderedProminent).disabled(model.running || downloading != nil)
                    .accessibilityIdentifier("installLauncher-" + launcher.rawValue)
            }
        } else if let saved = saved[launcher], saved.format.canImport {
            Button { addSavedInstaller(saved.file, launcher: launcher) } label: { Label(L10n.text("Ajouter l’installateur"), systemImage: "plus.circle").frame(maxWidth: .infinity, minHeight: 44) }
                .buttonStyle(.borderedProminent).disabled(downloading != nil)
        } else if saved[launcher] == nil {
            downloadButton(launcher, prominent: true)
        }
        Button { beginImport(.application) } label: { Label(L10n.text("Importer un client installé"), systemImage: "folder.badge.plus").frame(minHeight: 44) }
            .disabled(downloading != nil).accessibilityIdentifier("importLauncher-" + launcher.rawValue)
        if !found.isEmpty || !ready.isEmpty || saved[launcher] != nil { downloadButton(launcher, prominent: false) }
        Text(launcher == .epic ? L10n.text("MSI · installation directe indisponible") : L10n.text("EXE · format vérifié après téléchargement")).font(.caption).foregroundStyle(.secondary)
    }
    private func downloadButton(_ launcher: IOSLauncher, prominent: Bool) -> some View {
        Button { download(launcher) } label: {
            Label(prominent ? L10n.text("Télécharger l’installateur officiel") : L10n.text("Télécharger à nouveau"), systemImage: "arrow.down.circle")
                .frame(maxWidth: .infinity, minHeight: 44)
        }.buttonStyle(.bordered).tint(launcher.color).disabled(downloading != nil)
            .accessibilityIdentifier("downloadLauncher-" + launcher.rawValue)
    }
    private func step(_ number: Int, title: String, text: String) -> some View {
        HStack(alignment: .top, spacing: 12) {
            Text(String(number)).font(.caption.bold()).frame(width: 26, height: 26).background(.white.opacity(0.08), in: Circle()).accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 4) { Text(title).font(.subheadline.weight(.semibold)); Text(text).font(.caption).foregroundStyle(.secondary) }
        }
    }
    private func transferBanner(_ launcher: IOSLauncher) -> some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                VStack(alignment: .leading, spacing: 3) {
                    Text(launcher.name).font(.subheadline.bold())
                    Text(importing ? L10n.text("Ajout à la bibliothèque…") : L10n.text("Téléchargement…")).font(.caption).foregroundStyle(.secondary)
                }
                Spacer(minLength: 8)
                Button(L10n.text("Annuler")) { worker?.cancel() }.frame(minHeight: 44).accessibilityIdentifier("cancelLauncherDownload")
            }
            if !importing && expected > 0 {
                ProgressView(value: Double(received), total: Double(max(received, expected)))
                Text(L10n.format("{0} sur {1}", L10n.byteCount(received), L10n.byteCount(expected))).font(.caption.monospacedDigit()).foregroundStyle(.secondary)
            } else { ProgressView().frame(maxWidth: .infinity, alignment: .leading) }
        }.padding(16).background(.ultraThinMaterial).accessibilityIdentifier("launcherTransfer")
    }
    private func beginImport(_ kind: ProgramKind) { importKind = kind; importVisible = true }
    private func refresh() { model.reloadGames(); refreshDownloads() }
    private func refreshDownloads() {
        saved = Dictionary(uniqueKeysWithValues: IOSLauncher.allCases.compactMap { launcher in
            LauncherSavedDownload.latest(for: launcher, documents: documents).map { (launcher, $0) }
        })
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

private extension View {
    func launcherPanel() -> some View {
        padding(18).frame(maxWidth: .infinity, alignment: .leading)
            .background(.white.opacity(0.045), in: RoundedRectangle(cornerRadius: 20))
            .overlay(RoundedRectangle(cornerRadius: 20).strokeBorder(.white.opacity(0.07)))
    }
}
