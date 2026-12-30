// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI
import UIKit

final class LayoutHarnessController: UIViewController {
    private var started = false
    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        guard !started else { return }; started = true
        if ProcessInfo.processInfo.environment["MAST_UI_SETTINGS"] != nil {
            if ProcessInfo.processInfo.environment["MAST_UI_RESET_PROFILE"] != nil {
                UserDefaults.standard.removeObject(forKey: "CONTROLResonant/CONTROLResonant.exe")
            }
            LibraryArtwork.shared.automatic = false
            LibraryLanguage.shared.selection = "fr"
            UserDefaults.standard.set("all", forKey: "mast.libraryFilter")
            UserDefaults.standard.set(false, forKey: "mast.libraryList")
            UserDefaults.standard.set(false, forKey: "mast.consoleMode")
            MastMockGameSession(ProcessInfo.processInfo.environment["MAST_UI_SETTINGS_SESSION"] != nil)
            MastMockControllers(false)
            let host = UIHostingController(rootView: MastShell())
            addChild(host); view.addSubview(host.view); host.didMove(toParent: self)
            host.view.frame = view.bounds; host.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            return
        }
        if ProcessInfo.processInfo.environment["MAST_UI_INTERACTIVE"] != nil {
            MastMockGameSession(true); MastMockControllers(false)
            let model = ShellModel(); model.setTouchControls(true)
            let host = UIHostingController(rootView: ZStack { Color.black; PlayerOverlay(model: model) }.preferredColorScheme(.dark))
            addChild(host); view.addSubview(host.view); host.didMove(toParent: self)
            host.view.frame = view.bounds; host.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            return
        }
        Task { @MainActor in await snapshots() }
    }
    private func snapshots() async {
        let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
        let mini = MiniPlayerChecks.run()
        try? JSONSerialization.data(withJSONObject: mini, options: [.prettyPrinted, .sortedKeys]).write(to: documents.appendingPathComponent("mini-player-results.json"))
        let graphics = MastGraphicsPolicyChecks()
        try? JSONSerialization.data(withJSONObject: graphics, options: [.prettyPrinted, .sortedKeys]).write(to: documents.appendingPathComponent("graphics-results.json"))
        guard graphics["passed"] as? Bool == true else { return }
        do {
            let result = try await ArtworkChecks.run()
            try JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys]).write(to: documents.appendingPathComponent("artwork-results.json"))
        } catch {
            try? JSONSerialization.data(withJSONObject: ["passed": false, "error": String(describing: error)]).write(to: documents.appendingPathComponent("artwork-results.json"))
            return
        }
        do {
            let result = try TouchControlChecks.run()
            try JSONSerialization.data(withJSONObject: result, options: [.prettyPrinted, .sortedKeys]).write(to: documents.appendingPathComponent("touch-controls-results.json"))
        } catch {
            try? JSONSerialization.data(withJSONObject: ["passed": false, "error": String(describing: error)]).write(to: documents.appendingPathComponent("touch-controls-results.json"))
            return
        }
        LibraryArtwork.shared.automatic = false
        let cases: [(String, CGFloat, CGFloat, String, DynamicTypeSize)] = [
            ("compact-portrait", 320, 568, "library", .large),
            ("iphone-portrait", 393, 852, "library", .large),
            ("iphone-landscape", 852, 393, "library", .large),
            ("duo-open", 956, 673, "library", .large),
            ("duo-portrait", 673, 956, "library", .large),
            ("large-text", 375, 812, "library", .accessibility3),
            ("import-compact", 320, 568, "import", .large),
            ("settings-compact", 320, 568, "settings", .large),
            ("artwork-compact", 320, 568, "artwork", .large),
            ("artwork-duo", 956, 673, "artwork", .large),
            ("desktop-portrait", 393, 852, "session", .large),
            ("desktop-duo", 956, 673, "session", .large),
            ("game-iphone-landscape", 852, 393, "game", .large),
            ("game-small-landscape", 568, 320, "game", .large),
            ("game-portrait", 393, 852, "game", .large),
            ("game-duo", 956, 673, "game", .large),
            ("game-max-scale", 852, 393, "game-max", .large),
            ("game-hidden", 956, 673, "game-hidden", .large),
            ("game-controller", 956, 673, "game-controller", .large),
            ("graphics-compact", 320, 568, "graphics", .large),
            ("graphics-duo", 956, 673, "graphics", .large),
            ("graphics-large-text", 375, 812, "graphics", .accessibility3),
            ("pip-compact", 320, 568, "pip", .large),
            ("pip-duo", 956, 673, "pip", .large)
        ]
        var recorded: [[String: Any]] = []
        for code in ["fr", "es", "en"] {
        LibraryLanguage.shared.selection = code
        for (caseName, width, height, scenario, textSize) in cases {
            let name = code + "-" + caseName
            MastMockSession(scenario == "session")
            MastMockControllers(scenario == "game-controller")
            if scenario.hasPrefix("game") { MastMockGameSession(true) }
            if scenario == "pip" { MastMockGameSession(true) }
            let model = ShellModel()
            if scenario == "pip" { model.enterMiniPlayer() }
            if scenario.hasPrefix("game") {
                model.profile.touchControls = scenario != "game-hidden"
                model.profile.hideTouchWithController = true
                model.profile.touchScale = scenario == "game-max" ? 1.25 : 1
                model.profile.showStatistics = true
            }
            let content: AnyView
            if scenario.hasPrefix("game") {
                content = AnyView(ZStack { Color(red: 0.07, green: 0.10, blue: 0.14); Text("Aperçu des commandes\nMoteur Windows simulé").multilineTextAlignment(.center).foregroundStyle(.secondary); PlayerOverlay(model: model) })
            } else { switch scenario {
            case "pip": content = AnyView(ZStack { LibraryView(model: model); MiniPlayer(model: model) })
            case "artwork": content = AnyView(ArtworkPickerView(game: model.games[1]))
            case "import": content = AnyView(ProgramImportView(model: model))
            case "settings": content = AnyView(GameSettingsView(model: model, game: model.games[0]))
            case "graphics": content = AnyView(GameSettingsView(model: model, game: model.games[1], initialPage: 1))
            case "session": content = AnyView(ZStack { Color(red: 0.07, green: 0.10, blue: 0.14); Text("Écran Windows\nValidation de la mise en page").multilineTextAlignment(.center).foregroundStyle(.secondary); PlayerOverlay(model: model) })
            default: content = AnyView(LibraryView(model: model))
            } }
            let host = UIHostingController(rootView: content.environment(\.locale, Locale(identifier: code)).environment(\.dynamicTypeSize, textSize).environment(\.colorScheme, .dark).tint(Color(red: 0.98, green: 0.41, blue: 0.23)))
            host.overrideUserInterfaceStyle = .dark
            addChild(host); view.addSubview(host.view); host.didMove(toParent: self)
            host.view.frame = CGRect(x: 0, y: 0, width: width, height: height)
            host.view.backgroundColor = .black
            host.view.setNeedsLayout(); host.view.layoutIfNeeded()
            try? await Task.sleep(for: .milliseconds(650))
            let renderer = UIGraphicsImageRenderer(size: CGSize(width: width, height: height), format: UIGraphicsImageRendererFormat.default())
            let image = renderer.image { _ in host.view.drawHierarchy(in: host.view.bounds, afterScreenUpdates: true) }
            try? image.pngData()?.write(to: documents.appendingPathComponent(name + ".png"))
            recorded.append(["name": name, "language": code, "width": width, "height": height, "scenario": scenario, "scope": "Real SwiftUI views, mock runtime; layout only"])
            host.willMove(toParent: nil); host.view.removeFromSuperview(); host.removeFromParent()
        }
        }
        let data = try? JSONSerialization.data(withJSONObject: recorded, options: [.prettyPrinted, .sortedKeys])
        try? data?.write(to: documents.appendingPathComponent("layout-results.json"))
    }
}

@_cdecl("MastCreateLayoutHarness")
@MainActor func makeLayoutHarness() -> UnsafeMutableRawPointer { Unmanaged.passRetained(LayoutHarnessController()).toOpaque() }
