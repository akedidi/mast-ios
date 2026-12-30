// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI
import UIKit

struct SessionToolbar: View {
    @ObservedObject var model: ShellModel
    @State private var textEntry = false
    @State private var text = ""
    var body: some View {
        ScrollView(.horizontal, showsIndicators: false) {
            HStack(spacing: 8) {
                Button { model.openMenu() } label: { Label("Mast", systemImage: "line.3.horizontal") }.accessibilityIdentifier("mastInGameMenu")
                if model.profile.programKind == .game {
                    Button { model.toggleTouchControls() } label: {
                        Label(model.controllers.isEmpty ? L10n.text("Touches") : L10n.text("Manette"), systemImage: model.controllers.isEmpty ? (model.touchVisible ? "eye.slash" : "hand.tap") : "gamecontroller.fill")
                    }.disabled(!model.controllers.isEmpty)
                        .accessibilityLabel(model.controllers.isEmpty ? (model.touchVisible ? L10n.text("Masquer les commandes tactiles") : L10n.text("Afficher les commandes tactiles")) : L10n.text("Manette connectée : commandes tactiles masquées"))
                        .accessibilityIdentifier("toggleTouchControls")
                }
                Button { MastFrontend.keyboard() } label: { Image(systemName: "keyboard") }.accessibilityLabel(L10n.text("Afficher ou masquer le clavier"))
                if model.profile.programKind != .game {
                    Button {
                        model.dragLocked = false; MastFrontend.releaseControls()
                        var settings = model.profile
                        settings.inputMode = settings.inputMode == "trackpad" ? "direct" : "trackpad"
                        if let game = model.currentGame { model.save(settings, for: game) }
                    } label: { Label(model.profile.inputMode == "trackpad" ? L10n.text("Pavé tactile") : L10n.text("Toucher direct"), systemImage: "cursorarrow") }
                    Button {
                        model.dragLocked.toggle(); MastFrontend.mouseButton(1, down: model.dragLocked)
                    } label: { Label(model.dragLocked ? L10n.text("Relâcher") : L10n.text("Glisser"), systemImage: "hand.draw") }.tint(model.dragLocked ? .orange : .primary)
                }
                Button { model.toggleStatistics() } label: { Image(systemName: model.profile.showStatistics ? "chart.bar.fill" : "chart.bar") }.accessibilityLabel(model.profile.showStatistics ? L10n.text("Masquer les statistiques") : L10n.text("Afficher les statistiques")).accessibilityIdentifier("toggleGraphicsStatistics")
                Button { model.hideChrome() } label: { Image(systemName: "arrow.up.left.and.arrow.down.right") }
                    .accessibilityLabel(L10n.text("Masquer les menus Mast")).accessibilityIdentifier("hideMastChrome")
                Menu {
                    Text(L10n.text("Menus masqués : touchez deux fois avec deux doigts pour les réafficher."))
                    Button(L10n.text("Saisir ou coller du texte"), systemImage: "text.cursor") { textEntry = true }
                    Button(L10n.text("Clic droit"), systemImage: "computermouse") { click(2) }
                    Button(L10n.text("Échap")) { model.press(41) }
                } label: { Image(systemName: "ellipsis.circle") }.accessibilityLabel(L10n.text("Autres commandes"))
            }.buttonStyle(.bordered).controlSize(.regular).frame(minHeight: 44)
        }.padding(.horizontal, 8).padding(.vertical, 4).background(Color.black.opacity(0.82), in: RoundedRectangle(cornerRadius: 18))
            .sheet(isPresented: $textEntry) {
                NavigationStack {
                    VStack(alignment: .leading, spacing: 16) {
                        Text(L10n.text("Le texte sera copié dans le presse-papiers Windows, puis collé dans le champ actif de l’application.")).font(.subheadline).foregroundStyle(.secondary)
                        TextEditor(text: $text).font(.body).border(.secondary.opacity(0.3))
                        Text(L10n.text("8 192 caractères maximum")).font(.caption).foregroundStyle(.secondary)
                    }.padding().navigationTitle(L10n.text("Saisir du texte")).navigationBarTitleDisplayMode(.inline)
                        .toolbar {
                            ToolbarItem(placement: .cancellationAction) { Button(L10n.text("Annuler")) { textEntry = false } }
                            ToolbarItem(placement: .confirmationAction) { Button(L10n.text("Coller")) { MastFrontend.typeText(text); text = ""; textEntry = false }.disabled(text.isEmpty || text.utf16.count > 8192) }
                        }
                }
            }
    }
    private func click(_ button: Int32) { MastFrontend.mouseButton(button, down: true); MastFrontend.mouseButton(button, down: false) }
}

struct DesktopKeyBar: View {
    @ObservedObject var model: ShellModel
    var body: some View {
        ScrollView(.horizontal, showsIndicators: false) {
            HStack(spacing: 8) {
                key(L10n.text("Échap"), 41); key("Tab", 43); key(L10n.text("Entrée"), 40)
                key(L10n.text("Tout sélectionner"), 4, 2); key(L10n.text("Copier"), 6, 2); key(L10n.text("Coller"), 25, 2)
                key(L10n.text("Enregistrer"), 22, 2); key(L10n.text("Annuler"), 29, 2)
                key("↑", 82); key("↓", 81); key("←", 80); key("→", 79)
                Menu {
                    ForEach(0..<12) { n in Button("F\(n + 1)") { MastFrontend.shortcut(Int32(n < 10 ? 58 + n : 68 + n - 10), modifiers: 0) } }
                    Button(L10n.text("Changer de fenêtre (Alt + Tab)")) { MastFrontend.shortcut(43, modifiers: 4) }
                    Button(L10n.text("Fermer la fenêtre (Alt + F4)")) { MastFrontend.shortcut(61, modifiers: 4) }
                } label: { Text("F1–F12 / Alt") }
            }.buttonStyle(.bordered).controlSize(.regular).frame(minHeight: 44)
        }.padding(8).background(Color.black.opacity(0.82), in: RoundedRectangle(cornerRadius: 18))
    }
    private func key(_ title: String, _ usage: Int32, _ modifiers: Int32 = 0) -> some View {
        Button(title) { MastFrontend.shortcut(usage, modifiers: modifiers) }.frame(minWidth: 44, minHeight: 44)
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
