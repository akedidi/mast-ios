// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI
import Foundation
import UIKit

enum TouchControlChecks {
    struct Failure: Error { let message: String }
    @MainActor static func run() throws -> [String: Any] {
        func require(_ value: Bool, _ message: String) throws { if !value { throw Failure(message: message) } }
        let sizes: [(CGFloat, CGFloat)] = [(296, 424), (369, 708), (520, 176), (600, 210), (680, 260), (804, 250), (932, 525), (649, 810)]
        var layouts: [[String: Any]] = []
        for (width, height) in sizes {
            for scale in [0.7, 1, 1.25] {
                let layout = TouchControllerLayout(size: CGSize(width: width, height: height), requestedScale: scale)
                let entries = layout.frames.sorted { $0.key < $1.key }
                try require(entries.count == 18, "Every control must be placed")
                for (id, frame) in entries {
                    try require(frame.minX >= -0.01 && frame.minY >= -0.01 && frame.maxX <= width + 0.01 && frame.maxY <= height + 0.01, "Out of bounds: \(id), \(width)x\(height), \(frame)")
                }
                for a in entries.indices {
                    for b in entries.indices where b > a {
                        let overlap = entries[a].value.intersection(entries[b].value)
                        try require(overlap.isNull || overlap.width < 0.01 || overlap.height < 0.01,
                                    "Overlapping controls: \(entries[a].key) / \(entries[b].key), \(width)x\(height), scale \(scale)")
                    }
                }
                let gap = layout.frames["triangle"]!.minY - layout.frames["R1"]!.maxY
                try require(gap >= 12, "Triangle / R1 gap must be at least 12 points")
                layouts.append(["width": width, "height": height, "requestedScale": scale, "effectiveScale": layout.scale, "triangleR1Gap": gap, "controls": entries.count])
            }
        }
        let surface = TouchControllerView(frame: CGRect(x: 0, y: 0, width: 932, height: 525))
        surface.layoutIfNeeded()
        let native = TouchControllerLayout(size: surface.bounds.size, requestedScale: 1)
        var axes: [Int32: Float] = [:], buttons: [Int32: Bool] = [:]
        surface.sendAxis = { axes[$0] = $1 }; surface.sendButton = { buttons[$0] = $1 }
        func center(_ id: String) -> CGPoint { let f = native.frames[id]!; return CGPoint(x: f.midX, y: f.midY) }
        try require(surface.hitTest(center("leftStick"), with: nil) === surface, "The actual native surface must receive left-stick touches")
        try require(surface.hitTest(center("rightStick"), with: nil) === surface, "The actual native surface must receive right-stick touches")
        try require(surface.hitTest(CGPoint(x: 466, y: 220), with: nil) == nil, "Free screen area must pass through to the Windows pointer")
        try require(surface.isMultipleTouchEnabled, "Both sticks and buttons require simultaneous touches")
        for iteration in 0..<100 {
            try require(surface.beginContact("left", at: center("leftStick")), "Left stick must start, iteration \(iteration)")
            try require(surface.beginContact("right", at: center("rightStick")), "Right stick must start while left is held")
            try require(surface.beginContact("fire", at: center("R2")), "A trigger must work while both sticks are held")
            try require(surface.beginContact("jump", at: center("cross")), "A face button must work while both sticks are held")
            try require(!surface.beginContact("duplicate", at: center("rightStick")), "One finger must own each stick")
            surface.moveContact("left", to: center("leftStick").applying(CGAffineTransform(translationX: 0, y: -36)))
            surface.moveContact("right", to: center("rightStick").applying(CGAffineTransform(translationX: 1000, y: 0)))
            try require((axes[1] ?? 0) > 0.9 && axes[2] == 1 && axes[5] == 1 && buttons[4096] == true, "All simultaneous inputs must reach the frontend")
            surface.endContact("left")
            try require(axes[0] == 0 && axes[1] == 0 && axes[2] == 1 && axes[5] == 1, "Releasing left must preserve right and trigger")
            if iteration % 2 == 0 { surface.cancelContacts() }
            else { NotificationCenter.default.post(name: UIApplication.willResignActiveNotification, object: nil) }
            try require(axes.values.allSatisfy { $0 == 0 } && buttons.values.allSatisfy { !$0 }, "Cancellation and suspension must neutralize every owned input")
        }
        surface.beginContact("rotation", at: center("rightStick")); surface.moveContact("rotation", to: CGPoint(x: 2000, y: 2000))
        surface.frame.size = CGSize(width: 804, height: 250); surface.setNeedsLayout(); surface.layoutIfNeeded()
        try require(axes.values.allSatisfy { $0 == 0 }, "Rotation must release the previous coordinate system")
        MastMockGameSession(true); MastMockControllers(false)
        let id = "CONTROLResonant/CONTROLResonant.exe"
        let original = GameSettings.load(id)
        defer { original.save(id); MastMockSession(false); MastMockControllers(false) }
        let model = ShellModel()
        model.setTouchControls(true)
        try require(model.touchVisible, "Automatic mode must show controls without a physical controller")
        let releases = MastMockReleaseCount()
        model.toggleTouchControls()
        try require(!model.touchVisible && !GameSettings.load(id).touchControls, "Hide must apply and persist immediately")
        try require(MastMockReleaseCount() > releases, "Hide must release any held virtual input")
        try require(!ShellModel().touchVisible, "Controller mode must survive reopening the model")
        model.toggleTouchControls()
        try require(model.touchVisible, "Show must restore touch controls")
        MastMockControllers(true); model.refresh()
        try require(!model.touchVisible, "Connecting a controller must hide controls")
        model.profile.hideTouchWithController = false
        try require(!model.touchVisible, "An old preference must not leave controls visible in physical controller mode")
        MastMockControllers(false); model.refresh()
        try require(model.touchVisible, "Automatic mode must restore controls after disconnect")
        model.setTouchControls(false)
        MastMockControllers(true); model.refresh(); MastMockControllers(false); model.refresh()
        try require(!model.touchVisible, "Manual hide must survive controller connect/disconnect")
        return ["passed": true, "layouts": layouts, "nativeContactCycles": 100, "scope": "24 layouts, 18 non-overlapping controls; native UIKit hit testing and 100 simultaneous dual-stick/trigger/button contact cycles, per-finger release, cancellation, suspension, rotation; shell persistence and simulated controller reconnect. No physical controller or injected UIKit touch events in these checks."]
    }
}
