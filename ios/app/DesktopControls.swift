// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI
import UIKit

struct SessionToolbar: View {
    @ObservedObject var model: ShellModel
    @State private var textEntry = false
    @State private var text = ""
    var body: some View {
        Group {
            if model.profile.programKind == .game {
                gameToolbar
            } else {
                programToolbar
            }
        }
        .sheet(isPresented: $textEntry) {
            NavigationStack {
                VStack(alignment: .leading, spacing: 16) {
                    Text(L10n.text("Le texte sera copié dans le presse-papiers Windows, puis collé dans le champ actif de l’application."))
                        .font(.subheadline).foregroundStyle(.secondary)
                    TextEditor(text: $text).font(.body).border(.secondary.opacity(0.3))
                    Text(L10n.text("8 192 caractères maximum")).font(.caption).foregroundStyle(.secondary)
                }
                .padding()
                .navigationTitle(L10n.text("Saisir du texte"))
                .navigationBarTitleDisplayMode(.inline)
                .toolbar {
                    ToolbarItem(placement: .cancellationAction) {
                        Button(L10n.text("Annuler")) { textEntry = false }
                    }
                    ToolbarItem(placement: .confirmationAction) {
                        Button(L10n.text("Coller")) {
                            MastFrontend.typeText(text)
                            text = ""
                            textEntry = false
                        }
                        .disabled(text.isEmpty || text.utf16.count > 8192)
                    }
                }
            }
        }
    }

    private var gameToolbar: some View {
        ScrollView(.horizontal, showsIndicators: false) {
            HStack(spacing: 8) {
                Button { model.openMenu() } label: { Label("Mast", systemImage: "line.3.horizontal") }.accessibilityIdentifier("mastInGameMenu")
                Button { model.toggleTouchControls() } label: {
                    Label(model.controllers.isEmpty ? L10n.text("Touches") : L10n.text("Manette"), systemImage: model.controllers.isEmpty ? (model.touchVisible ? "eye.slash" : "hand.tap") : "gamecontroller.fill")
                }
                .disabled(!model.controllers.isEmpty)
                .accessibilityLabel(model.controllers.isEmpty ? (model.touchVisible ? L10n.text("Masquer les commandes tactiles") : L10n.text("Afficher les commandes tactiles")) : L10n.text("Manette connectée : commandes tactiles masquées"))
                .accessibilityIdentifier("toggleTouchControls")
                keyboardButton
                Button { model.toggleStatistics() } label: { Image(systemName: model.profile.showStatistics ? "chart.bar.fill" : "chart.bar") }
                    .accessibilityLabel(statisticsTitle).accessibilityIdentifier("toggleGraphicsStatistics")
                Button { model.hideChrome() } label: { Image(systemName: "arrow.up.left.and.arrow.down.right") }
                    .accessibilityLabel(L10n.text("Masquer les menus Mast")).accessibilityIdentifier("hideMastChrome")
                Menu {
                    Text(L10n.text("Touchez deux fois avec deux doigts pour réafficher les menus."))
                    pasteText
                    rightClick
                    Button(L10n.text("Échap")) { model.press(41) }
                } label: { Image(systemName: "ellipsis.circle") }
                .accessibilityLabel(L10n.text("Autres commandes"))
            }
            .buttonStyle(.bordered).controlSize(.regular).frame(minHeight: 44)
        }
        .padding(.horizontal, 8).padding(.vertical, 4)
        .background(Color.black.opacity(0.82), in: RoundedRectangle(cornerRadius: 18))
    }

    private var programToolbar: some View {
        let shape = RoundedRectangle(cornerRadius: 16)
        return HStack(spacing: 0) {
            Button { model.openMenu() } label: { Image(systemName: "line.3.horizontal") }
                .accessibilityLabel(L10n.text("Menu Mast"))
                .accessibilityIdentifier("mastInGameMenu")
            Divider().frame(height: 22).padding(.horizontal, 2)
            keyboardButton
            ProgramShortcutMenu()
            pointerMenu
            Button {
                model.dragLocked.toggle()
                MastFrontend.mouseButton(1, down: model.dragLocked)
            } label: {
                Image(systemName: model.dragLocked ? "hand.draw.fill" : "hand.draw")
            }
            .buttonStyle(ProgramToolbarButtonStyle(selected: model.dragLocked))
            .accessibilityLabel(model.dragLocked ? L10n.text("Relâcher") : L10n.text("Glisser"))
            .accessibilityAddTraits(model.dragLocked ? .isSelected : [])
            Menu {
                pasteText
                Button(statisticsTitle, systemImage: model.profile.showStatistics ? "chart.bar.fill" : "chart.bar") { model.toggleStatistics() }
                    .accessibilityIdentifier("toggleGraphicsStatistics")
                Button(L10n.text("Masquer les menus Mast"), systemImage: "arrow.up.left.and.arrow.down.right") { model.hideChrome() }
                    .accessibilityIdentifier("hideMastChrome")
            } label: { Image(systemName: "ellipsis") }
            .accessibilityLabel(L10n.text("Autres commandes"))
        }
        .buttonStyle(ProgramToolbarButtonStyle())
        .fixedSize()
        .padding(3)
        .background(.regularMaterial, in: shape)
        .overlay { shape.strokeBorder(.white.opacity(0.14)).allowsHitTesting(false) }
        .shadow(color: .black.opacity(0.35), radius: 8, y: 3)
    }

    private var keyboardButton: some View {
        Button { MastFrontend.keyboard() } label: { Image(systemName: "keyboard") }
            .accessibilityLabel(L10n.text("Afficher ou masquer le clavier"))
    }

    private var pointerMenu: some View {
        Menu {
            Picker(selection: Binding(get: { model.profile.inputMode }, set: { mode in
                guard let game = model.currentGame else { return }
                model.dragLocked = false
                MastFrontend.releaseControls()
                var settings = model.profile
                settings.inputMode = mode
                model.save(settings, for: game)
            })) {
                Label(L10n.text("Pavé tactile"), systemImage: "trackpad").tag("trackpad")
                Label(L10n.text("Toucher direct"), systemImage: "hand.tap").tag("direct")
            } label: { Text(L10n.text("Mode de pointage")) }
            rightClick
        } label: {
            Image(systemName: model.profile.inputMode == "trackpad" ? "cursorarrow" : "hand.tap")
        }
        .accessibilityLabel(L10n.text("Mode de pointage"))
        .accessibilityValue(model.profile.inputMode == "trackpad" ? L10n.text("Pavé tactile") : L10n.text("Toucher direct"))
    }

    private var pasteText: some View {
        Button(L10n.text("Saisir ou coller du texte"), systemImage: "text.cursor") { textEntry = true }
    }

    private var rightClick: some View {
        Button(L10n.text("Clic droit"), systemImage: "computermouse") {
            MastFrontend.mouseButton(2, down: true)
            MastFrontend.mouseButton(2, down: false)
        }
    }

    private var statisticsTitle: String {
        model.profile.showStatistics ? L10n.text("Masquer les statistiques") : L10n.text("Afficher les statistiques")
    }
}

private struct ProgramToolbarButtonStyle: ButtonStyle {
    var selected = false
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 17, weight: .medium))
            .foregroundStyle(selected ? Color.orange : Color.primary)
            .frame(width: 44, height: 44)
            .background(.primary.opacity(configuration.isPressed || selected ? 0.12 : 0), in: RoundedRectangle(cornerRadius: 12))
            .contentShape(Rectangle())
    }
}

private struct ProgramShortcutMenu: View {
    var body: some View {
        Menu {
            Section {
                key(L10n.text("Échap"), symbol: "escape", 41)
                key("Tab", symbol: "arrow.right.to.line", 43)
                key(L10n.text("Entrée"), symbol: "return", 40)
            }
            Menu(L10n.text("Édition"), systemImage: "doc.on.clipboard") {
                key(L10n.text("Tout sélectionner"), symbol: "selection.pin.in.out", 4, modifiers: 2)
                key(L10n.text("Copier"), symbol: "doc.on.doc", 6, modifiers: 2)
                key(L10n.text("Coller"), symbol: "clipboard", 25, modifiers: 2)
                key(L10n.text("Enregistrer"), symbol: "arrow.down.to.line", 22, modifiers: 2)
                key(L10n.text("Annuler"), symbol: "arrow.uturn.backward", 29, modifiers: 2)
            }
            Menu(L10n.text("Flèches"), systemImage: "arrow.up.and.down.and.arrow.left.and.right") {
                key(L10n.text("Haut"), symbol: "arrow.up", 82)
                key(L10n.text("Bas"), symbol: "arrow.down", 81)
                key(L10n.text("Gauche"), symbol: "arrow.left", 80)
                key(L10n.text("Droite"), symbol: "arrow.right", 79)
            }
            Menu(L10n.text("Fenêtres"), systemImage: "macwindow.on.rectangle") {
                key(L10n.text("Changer de fenêtre (Alt + Tab)"), symbol: "rectangle.on.rectangle", 43, modifiers: 4)
                key(L10n.text("Fermer la fenêtre (Alt + F4)"), symbol: "xmark", 61, modifiers: 4)
            }
            Menu(L10n.text("Touches de fonction"), systemImage: "function") {
                ForEach(1...12, id: \.self) { number in
                    Button("F\(number)") { MastFrontend.shortcut(Int32(57 + number), modifiers: 0) }
                }
            }
        } label: { Image(systemName: "command") }
        .accessibilityLabel(L10n.text("Raccourcis clavier"))
        .accessibilityIdentifier("windowsKeyboardShortcuts")
    }

    private func key(_ title: String, symbol: String, _ usage: Int32, modifiers: Int32 = 0) -> some View {
        Button(title, systemImage: symbol) { MastFrontend.shortcut(usage, modifiers: modifiers) }
    }
}

struct DesktopPointerSurface: UIViewRepresentable {
    @ObservedObject var model: ShellModel
    func makeUIView(context: Context) -> PointerView { let view = PointerView(); view.configure(mode: model.profile.inputMode, sensitivity: model.profile.pointerSensitivity); return view }
    func updateUIView(_ view: PointerView, context: Context) { view.configure(mode: model.profile.inputMode, sensitivity: model.profile.pointerSensitivity) }
    static func dismantleUIView(_ view: PointerView, coordinator: ()) { view.release() }
}

final class PointerView: UIView, UIGestureRecognizerDelegate {
    private var mode = "trackpad", sensitivity = 1.0
    private var dragging = false
    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = .clear; isMultipleTouchEnabled = true
        let pan = UIPanGestureRecognizer(target: self, action: #selector(pointerPan(_:))); pan.maximumNumberOfTouches = 1
        let scroll = UIPanGestureRecognizer(target: self, action: #selector(scroll(_:))); scroll.minimumNumberOfTouches = 2; scroll.maximumNumberOfTouches = 2
        let tap = UITapGestureRecognizer(target: self, action: #selector(tap(_:)))
        let right = UITapGestureRecognizer(target: self, action: #selector(right(_:))); right.numberOfTouchesRequired = 2
        let hold = UILongPressGestureRecognizer(target: self, action: #selector(hold(_:))); hold.minimumPressDuration = 0.5
        tap.require(toFail: right); tap.require(toFail: hold)
        for gesture in [pan, scroll, tap, right, hold] { gesture.delegate = self; addGestureRecognizer(gesture) }
        accessibilityLabel = L10n.text("Écran du programme Windows"); accessibilityIdentifier = "windowsPointerSurface"
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is not used") }
    func configure(mode: String, sensitivity: Double) { if self.mode != mode { release() }; self.mode = mode; self.sensitivity = sensitivity.isFinite ? min(3, max(0.5, sensitivity)) : 1 }
    func release() { if dragging { MastFrontend.mouseButton(1, down: false); dragging = false } }
    private func position(_ gesture: UIGestureRecognizer, phase: Int32, button: Int32 = 1) {
        guard let host = window?.rootViewController?.view else { return }
        let p = gesture.location(in: host)
        MastFrontend.pointerViewX(p.x, y: p.y, button: button, phase: phase)
    }
    @objc private func pointerPan(_ gesture: UIPanGestureRecognizer) {
        if mode == "direct" {
            if gesture.state == .began { dragging = true; position(gesture, phase: 1) }
            if gesture.state == .changed { position(gesture, phase: 0) }
            if gesture.state == .ended || gesture.state == .cancelled { position(gesture, phase: 2); dragging = false }
        } else {
            let delta = gesture.translation(in: self); gesture.setTranslation(.zero, in: self)
            MastFrontend.mouseX(Int32((delta.x * sensitivity * 2).rounded()), y: Int32((delta.y * sensitivity * 2).rounded()))
        }
    }
    @objc private func scroll(_ gesture: UIPanGestureRecognizer) {
        let delta = gesture.translation(in: self); gesture.setTranslation(.zero, in: self)
        MastFrontend.scrollX(Int32((delta.x * 4).rounded()), y: Int32((delta.y * 4).rounded()))
    }
    @objc private func tap(_ gesture: UITapGestureRecognizer) {
        if mode == "trackpad" { MastFrontend.mouseButton(1, down: true); MastFrontend.mouseButton(1, down: false) }
        else { position(gesture, phase: 1); position(gesture, phase: 2) }
    }
    @objc private func right(_ gesture: UITapGestureRecognizer) { rightClick(gesture) }
    @objc private func hold(_ gesture: UILongPressGestureRecognizer) { if gesture.state == .began { rightClick(gesture) } }
    private func rightClick(_ gesture: UIGestureRecognizer) {
        if mode == "direct" { position(gesture, phase: 1, button: 2); position(gesture, phase: 2, button: 2) }
        else { MastFrontend.mouseButton(2, down: true); MastFrontend.mouseButton(2, down: false) }
    }
}
