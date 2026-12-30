// SPDX-License-Identifier: AGPL-3.0-only
import Foundation
import CoreGraphics

enum MiniPlayerChecks {
    @MainActor static func run() -> [String: Any] {
        var settings = GameSettings()
        precondition(settings.fpsLimit == 0)
        for engine in ["fsr4-lite", "metalfx-temporal", "metalfx-spatial"] {
            for fps in [0, 30, 40, 60, 120] {
                settings.upscaler = engine; settings.fpsLimit = fps
                for preset in UpscalingProfile.allCases {
                    settings.applyUpscalingProfile(preset)
                    precondition(settings.upscaler == engine && settings.fpsLimit == fps)
                    precondition(settings.upscalingProfile == preset && settings.upscaleQuality == preset.rawValue)
                    precondition(settings.upscaleFactor == preset.ratio)
                    precondition(settings.renderWidth > 0 && settings.renderHeight > 0 && settings.renderWidth % 2 == 0 && settings.renderHeight % 2 == 0)
                }
            }
        }
        settings.width = 960; settings.height = 540; settings.applyUpscalingProfile(.balanced)
        precondition(settings.renderWidth == 564 && settings.renderHeight == 318)
        settings.applyUpscalingProfile(.performance)
        precondition(settings.renderWidth == 480 && settings.renderHeight == 270)
        settings.applyUpscalingProfile(.quality)
        precondition(settings.renderWidth == 640 && settings.renderHeight == 360)
        var checks = 0
        for size in [CGSize(width: 296, height: 544), CGSize(width: 820, height: 285), CGSize(width: 932, height: 649), CGSize(width: 369, height: 780)] {
            let bounds = CGRect(origin: CGPoint(x: 12, y: 24), size: size)
            for aspect: CGFloat in [0, 0.5, 4.0 / 3, 16.0 / 9, 3] {
                for scale: CGFloat in [0.1, 0.75, 1, 1.4, 5] {
                    for delta in [CGSize.zero, CGSize(width: -9000, height: 7000), CGSize(width: 8000, height: -4000)] {
                        let frame = MiniPlayerLayout.frame(in: bounds, aspect: aspect, scale: scale, anchor: CGPoint(x: 1, y: 1), translation: delta)
                        precondition(frame.width > 0 && frame.height > MiniPlayerLayout.header)
                        precondition(frame.minX >= bounds.minX - 0.01 && frame.maxX <= bounds.maxX + 0.01)
                        precondition(frame.minY >= bounds.minY - 0.01 && frame.maxY <= bounds.maxY + 0.01)
                        let anchor = MiniPlayerLayout.anchor(for: frame, in: bounds)
                        let restored = MiniPlayerLayout.frame(in: bounds, aspect: aspect, scale: scale, anchor: anchor)
                        precondition(abs(restored.minX - frame.minX) < 0.01 && abs(restored.minY - frame.minY) < 0.01)
                        checks += 1
                    }
                }
            }
        }
        let native = MastMiniPlayerHostChecks()
        precondition(native["passed"] as? Bool == true)
        MastMockGameSession(true)
        let model = ShellModel()
        model.enterMiniPlayer()
        precondition(model.miniPlayer && !model.menuVisible)
        let activeID = model.activeID
        model.launch(model.games[0])
        precondition(model.miniPlayer && model.activeID == activeID && model.message != nil)
        model.launch(model.games[1])
        precondition(!model.miniPlayer && model.activeID == activeID)
        MastMockSession(false)
        return ["passed": true, "geometryCases": checks, "native": native,
                "scope": "Bounded floating viewport on compact, landscape, Duo and portrait layouts, drag extremes, aspect ratios, resize and normalized position; real UIKit host lifecycle"]
    }
}
