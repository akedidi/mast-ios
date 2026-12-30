// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI
import UniformTypeIdentifiers

struct ProgramImportView: View {
    @ObservedObject var model: ShellModel
    var preferredKind: ProgramKind? = nil
    var preferredLauncher: IOSLauncher? = nil
    var preferredEnvironment: String? = nil
    var showsLauncherCatalog = true
    @Environment(\.dismiss) private var dismiss
    @State private var picker = false
    @State private var folderPicker = true
    @State private var busy = false
    @State private var progress: ProgramImportProgress?
    @State private var result: ProgramImportResult?
    @State private var selected: Set<String> = []
    @State private var kind = ProgramKind.application
    @State private var shareGameFolder = false
    @State private var title = ""
    @State private var error: String?
    @State private var worker: Task<ProgramImportResult, Error>?
    var body: some View {
        NavigationStack {
            Form {
                if busy {
                    Section(L10n.text("Copie sur l’iPhone")) {
                        if let progress {
                            ProgressView(value: Double(progress.copied), total: Double(max(1, progress.total)))
                            Text(L10n.format("{0} sur {1}", bytes(progress.copied), bytes(progress.total))).font(.subheadline.monospacedDigit())
                            Text(progress.file).font(.caption).lineLimit(2).foregroundStyle(.secondary)
                        } else { ProgressView(L10n.text("Analyse du dossier…")) }
                        Text(L10n.text("Gardez Mast ouvert pendant l’import.")).font(.caption).foregroundStyle(.secondary)
                    }
                } else if let result {
                    Section {
                        Label(result.reused ? L10n.text("Fichiers déjà dans Mast") : L10n.text("Copie terminée"), systemImage: "checkmark.circle.fill").foregroundStyle(.green)
                        Text(L10n.text("Choisissez les exécutables à ajouter à la bibliothèque. Aucun ne sera lancé automatiquement.")).font(.subheadline)
                        ForEach(result.entries) { entry in
                            Toggle(isOn: Binding(get: { selected.contains(entry.id) }, set: { if $0 { selected.insert(entry.id) } else { selected.remove(entry.id) } })) {
                                VStack(alignment: .leading, spacing: 4) {
                                    Text(entry.name)
                                    Text(entry.id).font(.caption2).foregroundStyle(.secondary).lineLimit(3)
                                }
                            }
                        }
                    } header: { Text(L10n.text("Programmes trouvés")) }
                    Section(L10n.text("Présentation")) {
                        if selected.count == 1 { TextField(L10n.text("Nom facultatif dans la bibliothèque"), text: $title) }
                        Picker(L10n.text("Type"), selection: $kind) { ForEach(ProgramKind.allCases) { Text($0.title).tag($0) } }
                        if canShareGameFolder(result) {
                            Toggle(L10n.text("Partager le dossier et le lecteur C: des programmes sélectionnés"), isOn: $shareGameFolder)
                        }
                    }
                    Section {
                        Button(L10n.text("Ajouter à la bibliothèque"), systemImage: "plus.circle.fill", action: finish).disabled(selected.isEmpty).accessibilityIdentifier("confirmProgramImport")
                    } footer: { Text(L10n.text("Un installateur devra ensuite être ouvert pour installer le logiciel. À sa fermeture, Mast recherche les applications x64 installées dans Program Files.")) }
                } else {
                    if showsLauncherCatalog {
                        Section {
                            NavigationLink { LauncherCatalogView(model: model) } label: {
                                Label(L10n.text("Launchers et boutiques"), systemImage: "bag")
                            }.accessibilityIdentifier("launcherCatalog")
                        }
                    }
                    Section {
                        Label(L10n.text("Applications, outils et jeux Windows"), systemImage: "macwindow.badge.plus").font(.headline)
                        Text(L10n.text("Pour une application portable, importez son dossier complet : l’exécutable, ses DLL et ses données restent ensemble."))
                        Button { folderPicker = true; picker = true } label: { Label(L10n.text("Choisir un dossier complet"), systemImage: "folder.badge.plus") }.accessibilityIdentifier("importProgramFolder")
                        Button { folderPicker = false; picker = true } label: { Label(L10n.text("Choisir un fichier .exe ou .msi"), systemImage: "doc.badge.plus") }.accessibilityIdentifier("importProgramEXE")
                    } footer: { Text(L10n.text("Un .exe seul convient à un logiciel autonome ou à un installateur autonome. Les installateurs dépendant d’autres fichiers doivent être importés avec leur dossier.")) }
                    Section(L10n.text("Déjà copié depuis Fichiers ?")) {
                        Text(L10n.text("Dossier : Sur mon iPhone → Mast iOS → Programs. Pour de gros logiciels, le partage de fichiers USB du Finder évite une nouvelle copie depuis le nuage."))
                        Button(L10n.text("Rechercher les programmes déjà présents")) { model.reloadGames(); dismiss() }
                    }
                    Section(L10n.text("Formats pris en charge")) {
                        Text(L10n.text("Importez un exécutable Windows x64 ou un MSI. Les MSI passent par Windows Installer de Mast ; leurs composants 32 bits peuvent rester incompatibles. Décompressez les archives dans Fichiers avant l’import.")).font(.subheadline)
                        Text(L10n.text("L’ajout à la bibliothèque ne garantit pas la compatibilité du logiciel avec le moteur Windows de Mast.")).font(.caption).foregroundStyle(.secondary)
                    }
                }
                if let error { Section { Label(error, systemImage: "exclamationmark.triangle").foregroundStyle(.orange) } }
            }
            .navigationTitle(L10n.text("Ajouter un programme")).navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .cancellationAction) {
                Button(busy ? L10n.text("Annuler l’import") : L10n.text("Fermer")) { if busy { worker?.cancel() } else { dismiss() } }
            } }
            .fileImporter(isPresented: $picker, allowedContentTypes: folderPicker ? [.folder] : [UTType(filenameExtension: "exe") ?? .data, UTType(filenameExtension: "msi") ?? .data], allowsMultipleSelection: false) { outcome in
                switch outcome {
                case .success(let urls): if let url = urls.first { start(url) }
                case .failure(let failure): error = failure.localizedDescription
                }
            }
        }.interactiveDismissDisabled(busy).presentationDetents([.large])
    }
    private func bytes(_ count: Int64) -> String { L10n.byteCount(count) }
    private func start(_ url: URL) {
        busy = true; error = nil; progress = nil
        let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
        let task = Task.detached(priority: .userInitiated) {
            try ProgramImport.run(source: url, documents: documents) { value in
                Task { @MainActor in self.progress = value }
            }
        }
        worker = task
        Task { @MainActor in
            defer { busy = false; worker = nil }
            do {
                let imported = try await task.value
                result = imported
                let preferred = imported.entries.sorted { left, right in
                    let l = left.id.split(separator: "/").count, r = right.id.split(separator: "/").count
                    return l == r ? left.name.localizedStandardCompare(right.name) == .orderedAscending : l < r
                }.first
                selected = Set(preferred.map { [$0.id] } ?? [])
                kind = preferredKind ?? ProgramKind.suggested(for: preferred?.id ?? "")
            } catch is CancellationError { self.error = L10n.text("Import annulé. Les fichiers déjà présents dans Mast sont conservés.") }
            catch { self.error = error.localizedDescription }
        }
    }
    private func canShareGameFolder(_ result: ProgramImportResult) -> Bool {
        let programs = result.entries.filter { selected.contains($0.id) }
        return preferredEnvironment == nil && preferredLauncher == nil && result.gameFolder != nil &&
            programs.count > 1 && programs.allSatisfy { $0.id.lowercased().hasSuffix(".exe") }
    }
    private func finish() {
        guard let result else { return }
        var sharedEnvironment: String?
        if shareGameFolder && canShareGameFolder(result) {
            let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            do {
                sharedEnvironment = try IOSStorePaths.create(name: result.folderName, launcher: nil, documents: documents).id
            } catch {
                self.error = error.localizedDescription
                return
            }
        }
        for entry in result.entries {
            var settings = GameSettings.load(entry.id)
            if selected.contains(entry.id) {
                settings.hidden = false; settings.kind = kind.rawValue
                if let sharedEnvironment {
                    settings.windowsEnvironment = sharedEnvironment
                    settings.gameFolder = result.gameFolder
                } else if let preferredEnvironment {
                    settings.windowsEnvironment = preferredEnvironment
                }
                if kind == .game, let preferredLauncher { settings.launcherStore = preferredLauncher.rawValue }
                settings.inputMode = kind == .game ? "relative" : "trackpad"
                settings.touchControls = kind == .game
                settings.showStatistics = kind == .game
                if selected.count == 1 { settings.displayName = title.trimmingCharacters(in: .whitespacesAndNewlines) }
                if kind == .game && !entry.id.lowercased().contains("controlresonant") { settings.width = 960; settings.height = 540 }
            } else if !result.reused { settings.hidden = true }
            settings.save(entry.id)
        }
        model.reloadGames(); dismiss()
    }
}

struct ProgramGuideView: View {
    @Environment(\.dismiss) private var dismiss
    var body: some View {
        NavigationStack {
            List {
                Section(L10n.text("1. Ajouter vos fichiers")) {
                    Label(L10n.text("Application portable : son dossier complet"), systemImage: "folder")
                    Label(L10n.text("Installateur autonome : son .exe x64"), systemImage: "shippingbox")
                    Text(L10n.text("Choisissez ensuite l’exécutable et le type Application, Jeu ou Installateur. Un fichier déjà dans Mast est référencé sans être recopié."))
                }
                Section(L10n.text("2. Installer, si nécessaire")) {
                    Text(L10n.text("Ouvrez l’installateur depuis la bibliothèque et suivez ses étapes. Les applications x64 placées dans Program Files, Program Files (x86) ou AppData/Local/Programs sont recherchées au retour dans Mast."))
                    Text(L10n.text("Les MSI utilisent Windows Installer de Mast. Un environnement séparé conserve son propre registre et ses sauvegardes ; les raccourcis .lnk ne sont pas importés directement.")).font(.caption).foregroundStyle(.secondary)
                }
                Section(L10n.text("3. Travailler avec une application")) {
                    Text(L10n.text("Le mode Application démarre sans manette tactile. Utilisez le pavé tactile ou le toucher direct, un clic droit à deux doigts, le défilement à deux doigts et les raccourcis clavier de la barre du bas. Un clavier et une souris externes restent utilisables."))
                    Text(L10n.text("Pour faciliter la lecture sur un petit écran, choisissez 640 × 480 ou 800 × 600 dans Affichage. Les applications peuvent s’utiliser en portrait ou en paysage, y compris lorsque la taille d’écran change sur le Duo."))
                }
                Section(L10n.text("Vos documents")) {
                    Text(L10n.text("Les fichiers du programme importé restent dans Programs. Les documents enregistrés dans le lecteur C: de Windows sont dans Fichiers → Sur mon iPhone → Mast iOS → Windows. Le dossier utilisateur Windows est Users/User."))
                    Text(L10n.text("Enregistrez dans l’application avant de revenir à la bibliothèque. Masquer une entrée n’efface aucun fichier."))
                    Text(L10n.text("Les programmes d’un même environnement partagent leurs composants Windows. Dans la gestion d’une boutique, choisissez son environnement ou créez-en un autre. L’environnement existant et ses sauvegardes sont conservés.")).font(.caption).foregroundStyle(.secondary)
                }
                Section(L10n.text("Compatibilité")) {
                    Text(L10n.text("Le moteur actuel cible Windows x64. L’interface s’adapte à la taille disponible ; les performances et les fonctions Windows prises en charge dépendent du logiciel, de l’iPhone et de la mémoire disponible. Les programmes 32 bits, certains moteurs graphiques, .NET et les vues web restent incomplets ou indisponibles."))
                    Text(L10n.text("Le JIT accélère l’exécution et doit être réactivé après une fermeture complète de Mast. Le mode interprété reste disponible dans les réglages du programme."))
                }
                Section("WinMac / FSR4") {
                    Text("Contains code from WinMac by sahib453 and the WinMac contributors\nhttps://github.com/sahib453/WinMac").font(.caption)
                    Text("FSR4 native Metal · MIT / AMD · GPL-3.0-or-later (WinMac adapter)").font(.caption)
                }
            }.navigationTitle(L10n.text("Applications Windows")).navigationBarTitleDisplayMode(.inline)
                .toolbar { ToolbarItem(placement: .confirmationAction) { Button(L10n.text("Terminé")) { dismiss() } } }
        }
    }
}
