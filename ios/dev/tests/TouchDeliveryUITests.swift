// SPDX-License-Identifier: AGPL-3.0-only
import XCTest

final class TouchDeliveryUITests: XCTestCase {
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
        let generation = app.switches["graphics.frameGeneration"].firstMatch
        for _ in 0..<4 { if generation.isHittable { break }; app.swipeUp() }
        XCTAssertTrue(generation.isHittable)
        let previous = generation.value as? String
        // A Form switch's accessibility element spans its label and knob.
        // Tap the native knob, rather than the non-interactive label's midpoint.
        generation.coordinate(withNormalizedOffset: CGVector(dx: 0.9, dy: 0.5)).tap()
        XCTAssertNotEqual(previous, generation.value as? String)
        let selectedGeneration = generation.value as? String
        app.buttons["Terminé"].tap()
        XCTAssertTrue(display.waitForExistence(timeout: 5))
        display.tap()
        XCTAssertTrue(displayTab.waitForExistence(timeout: 5))
        XCTAssertTrue(displayTab.isSelected)
        XCTAssertTrue(fsr.isSelected)
        XCTAssertEqual(selectedGeneration, generation.value as? String)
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
