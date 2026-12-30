// SPDX-License-Identifier: AGPL-3.0-only
import XCTest

final class TouchDeliveryUITests: XCTestCase {
    @MainActor func testProgramToolbar() throws {
        continueAfterFailure = false
        XCUIDevice.shared.orientation = .portrait
        let app = XCUIApplication(bundleIdentifier: "fr.aniskedidi.mast.layout")
        app.launchEnvironment["MAST_UI_INTERACTIVE"] = "program"
        app.launch()

        let shortcuts = app.buttons["windowsKeyboardShortcuts"]
        XCTAssertTrue(shortcuts.waitForExistence(timeout: 8))
        XCTAssertFalse(app.buttons["Échap"].exists)
        XCTAssertTrue(app.buttons["Afficher ou masquer le clavier"].isHittable)
        let toolbar = XCTAttachment(screenshot: app.screenshot())
        toolbar.name = "Barre des programmes"
        toolbar.lifetime = .keepAlways
        add(toolbar)

        shortcuts.tap()
        XCTAssertTrue(app.buttons["Échap"].waitForExistence(timeout: 5))
        let menu = XCTAttachment(screenshot: app.screenshot())
        menu.name = "Raccourcis des programmes"
        menu.lifetime = .keepAlways
        add(menu)
        app.buttons["Échap"].tap()

        shortcuts.tap()
        app.buttons["Édition"].tap()
        app.buttons["Tout sélectionner"].tap()

        let drag = app.buttons["Glisser"]
        XCTAssertTrue(drag.isHittable)
        drag.tap()
        XCTAssertTrue(app.buttons["Relâcher"].exists)
        let pointer = app.buttons["Mode de pointage"]
        pointer.tap()
        app.buttons["Toucher direct"].tap()
        XCTAssertEqual(pointer.value as? String, "Toucher direct")
        XCTAssertTrue(drag.exists, "Le changement de pointage relâche le glisser")
    }

    @MainActor func testLauncherAdaptiveLibrary() throws {
        continueAfterFailure = false
        XCUIDevice.shared.orientation = .portrait
        let app = XCUIApplication(bundleIdentifier: "fr.aniskedidi.mast.layout")
        app.launchEnvironment["MAST_UI_SETTINGS"] = "1"
        app.launchEnvironment["MAST_UI_LAUNCHER_FIXTURE"] = "all"
        app.launchEnvironment["MAST_UI_RESET_LAUNCHER_PROFILES"] = "1"
        app.launch()
        func item(_ id: String) -> XCUIElement { app.descendants(matching: .any).matching(identifier: id).firstMatch }
        func selectStore(_ id: String) {
            let button = item("launcherCard-" + id)
            for _ in 0..<6 {
                let rect = button.frame
                if rect.minX >= app.frame.minX && rect.maxX <= app.frame.maxX { break }
                let tabs = app.scrollViews["launcherStoreTabs"]
                let start: CGFloat = rect.minX < app.frame.minX ? 0.15 : 0.85
                tabs.coordinate(withNormalizedOffset: CGVector(dx: start, dy: 0.85)).press(forDuration: 0.05,
                    thenDragTo: tabs.coordinate(withNormalizedOffset: CGVector(dx: 1 - start, dy: 0.85)))
            }
            button.tap()
        }
        XCTAssertTrue(item("launcherCatalog").waitForExistence(timeout: 8)); item("launcherCatalog").tap()
        selectStore("steam")
        XCTAssertTrue(item("installLauncher-steam").waitForExistence(timeout: 5))
        XCTAssertTrue(item("launcherPlay-CONTROLResonant/CONTROLResonant.exe").exists)
        app.textFields["launcherGameSearch"].tap(); app.textFields["launcherGameSearch"].typeText("introuvable")
        XCTAssertTrue(app.staticTexts["Aucun résultat"].waitForExistence(timeout: 5))
        selectStore("gog")
        XCTAssertTrue(item("openLauncher-gog").waitForExistence(timeout: 5))
        XCTAssertFalse(app.keyboards.firstMatch.exists, "Changing store dismisses the game search keyboard")
        XCUIDevice.shared.orientation = .landscapeLeft
        if app.frame.width >= 880 { XCTAssertTrue(app.staticTexts["BIBLIOTHÈQUE"].waitForExistence(timeout: 8)) }
        let hittable = NSPredicate(format: "hittable == true")
        expectation(for: hittable, evaluatedWith: item("openLauncher-gog"))
        waitForExpectations(timeout: 8)
        let shot = XCTAttachment(screenshot: app.screenshot()); shot.name = "Refactored adaptive store library"; shot.lifetime = .keepAlways; add(shot)
        XCUIDevice.shared.orientation = .portrait
        XCTAssertTrue(item("openLauncher-gog").waitForExistence(timeout: 8))
        selectStore("epic"); item("setupLauncher-epic").tap()
        XCTAssertTrue(item("downloadLauncher-epic").waitForExistence(timeout: 5))
        XCTAssertTrue(app.staticTexts["MSI · Windows Installer de Mast"].exists)
        app.buttons["Fermer"].firstMatch.tap()
        item("importLauncherGame-epic").tap()
        XCTAssertTrue(app.navigationBars["Ajouter un programme"].waitForExistence(timeout: 5))
        app.buttons["Fermer"].firstMatch.tap()
        app.terminate()
    }
    @MainActor func testLauncherNavigation() throws {
        continueAfterFailure = false
        XCUIDevice.shared.orientation = .portrait
        let app = XCUIApplication(bundleIdentifier: "fr.aniskedidi.mast.layout")
        app.launchEnvironment["MAST_UI_SETTINGS"] = "1"
        app.launchEnvironment["MAST_UI_LAUNCHER_FIXTURE"] = "all"
        app.launchEnvironment["MAST_UI_RESET_LAUNCHER_PROFILES"] = "1"
        app.launch()
        let game = "CONTROLResonant/CONTROLResonant.exe"
        func item(_ id: String) -> XCUIElement { app.descendants(matching: .any).matching(identifier: id).firstMatch }
        func gameButton() -> XCUIElement { app.buttons["Jouer à CONTROL Resonant"].firstMatch }
        func selectStore(_ id: String) {
            let button = item("launcherCard-" + id)
            for _ in 0..<6 {
                let rect = button.frame
                if rect.minX >= app.frame.minX && rect.maxX <= app.frame.maxX { break }
                let tabs = app.scrollViews["launcherStoreTabs"]
                let from: CGFloat = rect.minX < app.frame.minX ? 0.15 : 0.85
                let to: CGFloat = 1 - from
                tabs.coordinate(withNormalizedOffset: CGVector(dx: from, dy: 0.85)).press(forDuration: 0.05,
                    thenDragTo: tabs.coordinate(withNormalizedOffset: CGVector(dx: to, dy: 0.85)))
            }
            XCTAssertTrue(button.isHittable, id); button.tap()
        }
        XCTAssertTrue(item("launcherCatalog").waitForExistence(timeout: 8)); item("launcherCatalog").tap()
        selectStore("steam")
        XCTAssertTrue(item("installLauncher-steam").waitForExistence(timeout: 5))
        XCTAssertFalse(item("openLauncher-steam").exists, "An installer is not the installed client")
        if !gameButton().waitForExistence(timeout: 5) {
            let info = XCTAttachment(string: app.debugDescription); info.name = "Missing game accessibility tree"; info.lifetime = .keepAlways; add(info)
            let screen = XCTAttachment(screenshot: app.screenshot()); screen.lifetime = .keepAlways; add(screen)
        }
        XCTAssertTrue(gameButton().exists)
        let search = app.textFields["launcherGameSearch"]
        search.tap(); search.typeText("introuvable")
        XCTAssertTrue(app.staticTexts["Aucun résultat"].waitForExistence(timeout: 5))
        app.buttons["Effacer la recherche"].tap()
        selectStore("gog")
        XCTAssertTrue(item("openLauncher-gog").waitForExistence(timeout: 5))
        XCTAssertFalse(gameButton().exists, "Steam-assigned game is not automatically a GOG game")
        XCUIDevice.shared.orientation = .landscapeLeft
        if app.frame.width >= 880 { XCTAssertTrue(app.staticTexts["BIBLIOTHÈQUE"].waitForExistence(timeout: 8)) }
        let hittable = NSPredicate(format: "hittable == true")
        expectation(for: hittable, evaluatedWith: item("openLauncher-gog"))
        waitForExpectations(timeout: 8)
        let wide = XCTAttachment(screenshot: app.screenshot()); wide.name = "Store library expanded"; wide.lifetime = .keepAlways; add(wide)
        XCUIDevice.shared.orientation = .portrait
        XCTAssertTrue(item("openLauncher-gog").waitForExistence(timeout: 8))
        item("launcherAddMenu").tap()
        app.buttons["Organiser les jeux existants"].tap()
        let assignment = item("assignLauncher-" + game)
        XCTAssertTrue(assignment.waitForExistence(timeout: 5)); assignment.tap()
        app.buttons["GOG Galaxy"].firstMatch.tap()
        app.buttons["Terminé"].firstMatch.tap()
        XCTAssertTrue(gameButton().waitForExistence(timeout: 5))
        let populated = XCTAttachment(screenshot: app.screenshot()); populated.name = "GOG local game library"; populated.lifetime = .keepAlways; add(populated)
        app.terminate()
        app.launchEnvironment.removeValue(forKey: "MAST_UI_RESET_LAUNCHER_PROFILES")
        app.launch()
        XCTAssertTrue(item("launcherCatalog").waitForExistence(timeout: 8)); item("launcherCatalog").tap()
        selectStore("gog")
        XCTAssertTrue(gameButton().waitForExistence(timeout: 5), "Store assignment survives reopening")
        selectStore("epic")
        item("setupLauncher-epic").tap()
        XCTAssertTrue(item("downloadLauncher-epic").waitForExistence(timeout: 5))
        XCTAssertTrue(app.staticTexts["MSI · Windows Installer de Mast"].exists)
        let setup = XCTAttachment(screenshot: app.screenshot()); setup.name = "Epic secondary setup"; setup.lifetime = .keepAlways; add(setup)
        app.buttons["Fermer"].firstMatch.tap()
        item("importLauncherGame-epic").tap()
        XCTAssertTrue(app.navigationBars["Ajouter un programme"].waitForExistence(timeout: 5))
        XCTAssertFalse(item("launcherCatalog").exists)
        app.buttons["Fermer"].firstMatch.tap()
        XCTAssertTrue(item("setupLauncher-epic").waitForExistence(timeout: 5))
        app.terminate()
    }
    @MainActor func testUpscalingProfilesAndUnlimitedDefault() throws {
        continueAfterFailure = false
        XCUIDevice.shared.orientation = .portrait
        let app = XCUIApplication(bundleIdentifier: "fr.aniskedidi.mast.layout")
        app.launchEnvironment["MAST_UI_SETTINGS"] = "1"
        app.launchEnvironment["MAST_UI_RESET_PROFILE"] = "1"
        app.launch()
        func reveal(_ id: String) -> XCUIElement {
            let element = app.descendants(matching: .any).matching(identifier: id).firstMatch
            for _ in 0..<7 { if element.exists && element.isHittable { return element }; app.swipeUp() }
            XCTAssertTrue(element.isHittable, id); return element
        }
        let displayID = "displaySettings.CONTROLResonant/CONTROLResonant.exe"
        reveal(displayID).tap()
        let fsr = app.buttons["graphics.upscaler.fsr4-lite"]
        XCTAssertTrue(fsr.waitForExistence(timeout: 5)); fsr.tap()
        reveal("graphics.quality.performance").tap()
        XCTAssertTrue(app.staticTexts["graphics.renderSize"].label.contains("480 × 270"))
        let unlimited = reveal("graphics.fps.0")
        XCTAssertTrue(unlimited.isSelected)
        reveal("graphics.fps.40").tap()
        let adaptive = reveal("graphics.adaptiveRefresh")
        XCTAssertEqual(adaptive.value as? String, "1")
        adaptive.coordinate(withNormalizedOffset: CGVector(dx: 0.9, dy: 0.5)).tap()
        XCTAssertEqual(adaptive.value as? String, "0")
        for _ in 0..<3 { app.swipeDown() }
        reveal("graphics.upscaler.metalfx-temporal").tap()
        reveal("graphics.quality.balanced").tap()
        XCTAssertTrue(app.staticTexts["graphics.renderSize"].label.contains("564 × 318"))
        XCTAssertTrue(reveal("graphics.fps.40").isSelected)
        app.buttons["Terminé"].tap()
        reveal(displayID).tap()
        XCTAssertTrue(app.buttons["graphics.upscaler.metalfx-temporal"].waitForExistence(timeout: 5))
        XCTAssertTrue(app.buttons["graphics.upscaler.metalfx-temporal"].isSelected)
        XCTAssertTrue(app.buttons["graphics.quality.balanced"].isSelected)
        XCTAssertTrue(reveal("graphics.fps.40").isSelected)
        XCTAssertEqual(reveal("graphics.adaptiveRefresh").value as? String, "0")
        reveal("graphics.fps.0").tap()
        XCTAssertTrue(app.buttons["graphics.fps.0"].isSelected)
        let image = XCTAttachment(screenshot: app.screenshot()); image.name = "Unlimited FPS and adaptive refresh settings"; image.lifetime = .keepAlways; add(image)
        app.buttons["Terminé"].tap(); app.terminate()
    }
    @MainActor func testMiniPlayerNavigation() throws {
        continueAfterFailure = false
        XCUIDevice.shared.orientation = .portrait
        let app = XCUIApplication(bundleIdentifier: "fr.aniskedidi.mast.layout")
        app.launchEnvironment["MAST_UI_SETTINGS"] = "1"
        app.launchEnvironment["MAST_UI_SETTINGS_SESSION"] = "1"
        app.launch()
        let menu = app.buttons["mastInGameMenu"]
        XCTAssertTrue(menu.waitForExistence(timeout: 8)); menu.tap()
        let enter = app.buttons["enterMiniPlayer"]
        XCTAssertTrue(enter.waitForExistence(timeout: 5)); enter.tap()
        let restore = app.buttons["returnToRunningProgram"]
        XCTAssertTrue(restore.waitForExistence(timeout: 5))
        XCTAssertFalse(app.descendants(matching: .any).matching(identifier: "touch-leftStick").firstMatch.exists)
        let handle = app.descendants(matching: .any).matching(identifier: "miniPlayerDragHandle").firstMatch
        XCTAssertTrue(handle.isHittable)
        let previous = handle.frame.origin
        let start = handle.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5))
        start.press(forDuration: 0.1, thenDragTo: start.withOffset(CGVector(dx: -50, dy: -130)), withVelocity: .slow, thenHoldForDuration: 0.1)
        XCTAssertLessThan(handle.frame.minY, previous.y - 40)
        let expand = app.buttons["expandMiniPlayer"]
        let previousWidth = expand.frame.maxX - handle.frame.minX
        app.buttons["resizeMiniPlayer"].tap()
        XCTAssertGreaterThan(expand.frame.maxX - handle.frame.minX, previousWidth + 20)
        XCUIDevice.shared.orientation = .landscapeLeft
        XCTAssertTrue(expand.waitForExistence(timeout: 5)); XCTAssertTrue(expand.isHittable)
        let screen = app.frame
        XCTAssertGreaterThanOrEqual(handle.frame.minX, screen.minX)
        XCTAssertGreaterThanOrEqual(handle.frame.minY, screen.minY)
        XCTAssertLessThanOrEqual(expand.frame.maxX, screen.maxX)
        let capture = XCTAttachment(screenshot: app.screenshot()); capture.name = "Movable mini player"; capture.lifetime = .keepAlways; add(capture)
        expand.tap()
        XCTAssertTrue(menu.waitForExistence(timeout: 5))
        XCTAssertFalse(restore.exists)
        menu.tap(); enter.tap()
        XCTAssertTrue(restore.waitForExistence(timeout: 5)); restore.tap()
        XCTAssertTrue(menu.waitForExistence(timeout: 5))
        app.terminate()
    }
    @MainActor func testDisplaySettingsNavigation() throws {
        continueAfterFailure = false
        XCUIDevice.shared.orientation = .portrait
        let app = XCUIApplication(bundleIdentifier: "fr.aniskedidi.mast.layout")
        app.launchEnvironment["MAST_UI_SETTINGS"] = "1"
        app.launch()
        let display = app.buttons["displaySettings.CONTROLResonant/CONTROLResonant.exe"].firstMatch
        for _ in 0..<5 {
            if display.exists && display.isHittable { break }
            app.swipeUp()
        }
        XCTAssertTrue(display.isHittable)
        display.tap()
        let displayTab = app.tabBars.buttons["Affichage"].firstMatch
        XCTAssertTrue(displayTab.waitForExistence(timeout: 8))
        XCTAssertTrue(displayTab.isSelected)
        let fsr = app.buttons["graphics.upscaler.fsr4-lite"]
        XCTAssertTrue(fsr.waitForExistence(timeout: 5))
        if !fsr.isHittable { app.swipeUp() }
        fsr.tap()
        XCTAssertTrue(fsr.isSelected)
        app.tabBars.buttons["Général"].tap()
        XCTAssertTrue(app.textFields["Nom dans la bibliothèque"].waitForExistence(timeout: 5))
        displayTab.tap()
        XCTAssertTrue(fsr.isSelected)
        for _ in 0..<5 { app.swipeDown() }
        let generation = app.buttons["graphics.frameGeneration.true"]
        XCTAssertTrue(generation.isHittable)
        generation.tap()
        XCTAssertTrue(generation.isSelected)
        app.buttons["graphics.frameGeneration.false"].tap()
        XCTAssertFalse(generation.isSelected)
        generation.tap()
        app.buttons["Terminé"].tap()
        XCTAssertTrue(display.waitForExistence(timeout: 5))
        display.tap()
        XCTAssertTrue(displayTab.waitForExistence(timeout: 5))
        XCTAssertTrue(displayTab.isSelected)
        XCTAssertTrue(fsr.isSelected)
        XCTAssertTrue(generation.isSelected)
        XCTAssertFalse(app.buttons["Rubrique"].exists)
        let screenshot = XCTAttachment(screenshot: app.screenshot())
        screenshot.name = "Display settings opened from library"; screenshot.lifetime = .keepAlways
        add(screenshot)
        app.terminate()
        app.launchEnvironment["MAST_UI_SETTINGS_SESSION"] = "1"
        app.launch()
        let menu = app.buttons["mastInGameMenu"]
        XCTAssertTrue(menu.waitForExistence(timeout: 8))
        menu.tap()
        let inGameDisplay = app.buttons["inGameDisplaySettings"]
        XCTAssertTrue(inGameDisplay.waitForExistence(timeout: 5))
        if !inGameDisplay.isHittable { app.swipeUp() }
        inGameDisplay.tap()
        XCTAssertTrue(displayTab.waitForExistence(timeout: 8))
        XCTAssertTrue(displayTab.isSelected)
        XCTAssertTrue(generation.exists)
    }
    @MainActor func testApplicationDisplaySettings() throws {
        continueAfterFailure = false
        XCUIDevice.shared.orientation = .portrait
        let app = XCUIApplication(bundleIdentifier: "fr.aniskedidi.mast.layout")
        app.launchEnvironment["MAST_UI_SETTINGS"] = "1"
        app.launchEnvironment["MAST_UI_RESET_PROFILE"] = "1"
        app.launch()
        func reveal(_ id: String) -> XCUIElement {
            let element = app.descendants(matching: .any).matching(identifier: id).firstMatch
            for _ in 0..<8 { if element.exists && element.isHittable { return element }; app.swipeUp() }
            XCTAssertTrue(element.isHittable, id); return element
        }
        reveal("displaySettings.Notes/Notes.exe").tap()
        XCTAssertTrue(app.staticTexts["Résolution Windows"].waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["graphics.frameGeneration.true"].exists)
        XCTAssertFalse(app.buttons["graphics.upscaler.fsr4-lite"].exists)
        app.buttons["Terminé"].tap()
        reveal("displaySettings.CONTROLResonant/CONTROLResonant.exe").tap()
        app.buttons["graphics.frameGeneration.true"].tap()
        app.tabBars.buttons["Général"].tap()
        reveal("program.kind").tap(); app.buttons["Application"].firstMatch.tap()
        app.tabBars.buttons["Affichage"].tap()
        XCTAssertTrue(app.staticTexts["Résolution Windows"].waitForExistence(timeout: 5))
        XCTAssertFalse(app.buttons["graphics.frameGeneration.true"].exists)
        XCTAssertFalse(app.buttons["graphics.upscaler.fsr4-lite"].exists)
        app.tabBars.buttons["Général"].tap()
        reveal("program.kind").tap(); app.buttons["Jeu"].firstMatch.tap()
        app.tabBars.buttons["Affichage"].tap()
        XCTAssertTrue(app.buttons["graphics.frameGeneration.true"].waitForExistence(timeout: 5))
        XCTAssertTrue(app.buttons["graphics.frameGeneration.true"].isSelected)
        app.terminate()
    }
    @MainActor func testRealStickGestures() throws {
        continueAfterFailure = false
        let app = XCUIApplication(bundleIdentifier: "fr.aniskedidi.mast.layout")
        app.launchEnvironment["MAST_UI_INTERACTIVE"] = "1"
        app.launch()
        XCUIDevice.shared.orientation = .landscapeLeft
        for id in ["leftStick", "rightStick"] {
            let stick = app.descendants(matching: .any).matching(identifier: "touch-" + id).firstMatch
            XCTAssertTrue(stick.waitForExistence(timeout: 10)); XCTAssertTrue(stick.isHittable)
            let center = stick.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5))
            for delta in [CGVector(dx: 0, dy: -22), CGVector(dx: 22, dy: 0)] {
                center.press(forDuration: 0.1, thenDragTo: center.withOffset(delta), withVelocity: .slow, thenHoldForDuration: 0.3)
            }
        }
        let cross = app.descendants(matching: .any).matching(identifier: "touch-cross").firstMatch
        XCTAssertTrue(cross.isHittable)
        cross.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0.5)).press(forDuration: 0.3)
        let toggle = app.buttons["toggleTouchControls"]
        toggle.tap()
        XCTAssertFalse(app.descendants(matching: .any).matching(identifier: "touch-leftStick").firstMatch.exists)
        toggle.tap()
        XCTAssertTrue(app.descendants(matching: .any).matching(identifier: "touch-rightStick").firstMatch.waitForExistence(timeout: 5))
        app.buttons["hideMastChrome"].tap()
        XCTAssertFalse(app.buttons["mastInGameMenu"].exists)
        // An explicit, bounded target avoids XCTest's root-application
        // multi-touch coordinates extending outside a rotated iPhone screen.
        let reveal = app.descendants(matching: .any).matching(identifier: "touch-rightStick").firstMatch
        XCTAssertTrue(reveal.waitForExistence(timeout: 5))
        reveal.tap(withNumberOfTaps: 2, numberOfTouches: 2)
        XCTAssertTrue(app.buttons["mastInGameMenu"].waitForExistence(timeout: 5))
    }
}
