// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI
import UIKit

struct ChromeRevealGesture: UIViewRepresentable {
    var reveal: () -> Void
    func makeUIView(context: Context) -> ChromeRevealView { ChromeRevealView() }
    func updateUIView(_ view: ChromeRevealView, context: Context) { view.reveal = reveal }
    static func dismantleUIView(_ view: ChromeRevealView, coordinator: ()) { view.detach() }
}
final class ChromeRevealView: UIView, UIGestureRecognizerDelegate {
    var reveal: () -> Void = {}
    private weak var attached: UIWindow?
    private lazy var gesture: UITapGestureRecognizer = {
        let gesture = UITapGestureRecognizer(target: self, action: #selector(restore))
        gesture.numberOfTapsRequired = 2; gesture.numberOfTouchesRequired = 2
        gesture.cancelsTouchesInView = false; gesture.delaysTouchesBegan = false; gesture.delaysTouchesEnded = false
        gesture.delegate = self; return gesture
    }()
    override func didMoveToWindow() {
        super.didMoveToWindow(); detach()
        if let window { window.addGestureRecognizer(gesture); attached = window }
    }
    func detach() { attached?.removeGestureRecognizer(gesture); attached = nil }
    @objc private func restore() { if gesture.state == .ended { reveal() } }
    func gestureRecognizer(_ gestureRecognizer: UIGestureRecognizer, shouldRecognizeSimultaneouslyWith otherGestureRecognizer: UIGestureRecognizer) -> Bool { true }
}
