// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI
import UIKit

// A single UIKit surface keeps ownership of each finger until end/cancellation.
// SwiftUI redraws, another finger, or leaving a button's bounds cannot replace
// an in-flight drag recognizer or lose its release event.
struct NativeTouchController: UIViewRepresentable {
    let opacity: Double
    let scale: Double
    func makeUIView(context: Context) -> TouchControllerView { TouchControllerView() }
    func updateUIView(_ view: TouchControllerView, context: Context) { view.configure(scale: scale, opacity: opacity) }
    static func dismantleUIView(_ view: TouchControllerView, coordinator: ()) { view.cancelContacts() }
}

final class TouchControllerView: UIView {
    static let instances = NSHashTable<TouchControllerView>.weakObjects()
    private struct Control {
        let id: String, title: String
        var mask: Int32 = 0
        var axis: Int32? = nil
        var stick: Bool { id == "leftStick" || id == "rightStick" }
        var rectangular: Bool { axis != nil || title.count >= 2 }
    }
    private static let controls: [Control] = [
        .init(id: "L2", title: "L2", axis: 4), .init(id: "L1", title: "L1", mask: 256),
        .init(id: "R1", title: "R1", mask: 512), .init(id: "R2", title: "R2", axis: 5),
        .init(id: "up", title: "↑", mask: 1), .init(id: "left", title: "←", mask: 4),
        .init(id: "right", title: "→", mask: 8), .init(id: "down", title: "↓", mask: 2),
        .init(id: "triangle", title: "△", mask: 32768), .init(id: "square", title: "□", mask: 16384),
        .init(id: "circle", title: "○", mask: 8192), .init(id: "cross", title: "×", mask: 4096),
        .init(id: "leftStick", title: "L"), .init(id: "rightStick", title: "R"),
        .init(id: "L3", title: "L3", mask: 64), .init(id: "R3", title: "R3", mask: 128),
        .init(id: "share", title: "SHARE", mask: 32), .init(id: "options", title: "OPTIONS", mask: 16)
    ]
    private var frames: [String: CGRect] = [:]
    private var contacts: [AnyHashable: String] = [:]
    private var offsets: [String: CGSize] = [:]
    private var highlights: [String: CAShapeLayer] = [:]
    private var knobs: [String: CAShapeLayer] = [:]
    private var requestedScale = 1.0
    private var laidOutSize = CGSize.zero
    var sendAxis: (Int32, Float) -> Void = { MastFrontend.axis($0, value: $1) }
    var sendButton: (Int32, Bool) -> Void = { MastFrontend.button($0, down: $1) }

    override init(frame: CGRect) {
        super.init(frame: frame)
        isOpaque = false; backgroundColor = .clear
        // Apply transparency per element instead of compositing a full-screen
        // offscreen group whenever a thumb moves.
        layer.allowsGroupOpacity = false
        isMultipleTouchEnabled = true; isExclusiveTouch = false
        accessibilityIdentifier = "touchControllerOverlay"
        Self.instances.add(self)
        NotificationCenter.default.addObserver(self, selector: #selector(cancelContacts), name: UIApplication.willResignActiveNotification, object: nil)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is not used") }
    deinit { NotificationCenter.default.removeObserver(self) }
    func configure(scale: Double, opacity: Double) {
        let next = scale.isFinite ? min(1.25, max(0.7, scale)) : 1
        if requestedScale != next { cancelContacts(); requestedScale = next; laidOutSize = .zero; setNeedsLayout() }
        alpha = opacity.isFinite ? min(1, max(0.15, opacity)) : 0.5
    }
    override func layoutSubviews() {
        super.layoutSubviews()
        guard laidOutSize != bounds.size else { return }
        cancelContacts(); laidOutSize = bounds.size
        frames = TouchControllerLayout(size: bounds.size, requestedScale: requestedScale).frames
        accessibilityElements = Self.controls.compactMap { control -> UIAccessibilityElement? in
            guard let rect = frames[control.id] else { return nil }
            let element = UIAccessibilityElement(accessibilityContainer: self)
            element.accessibilityIdentifier = "touch-" + control.id
            element.accessibilityLabel = control.stick ? control.title + " stick" : L10n.format("Commande {0}", control.title)
            element.accessibilityTraits = control.stick ? .allowsDirectInteraction : .button
            element.accessibilityFrameInContainerSpace = rect
            return element
        }
        rebuildFeedbackLayers()
        setNeedsDisplay()
    }
    private func rebuildFeedbackLayers() {
        highlights.values.forEach { $0.removeFromSuperlayer() }
        knobs.values.forEach { $0.removeFromSuperlayer() }
        highlights.removeAll(); knobs.removeAll()
        CATransaction.begin(); CATransaction.setDisableActions(true)
        for control in Self.controls {
            guard let frame = frames[control.id] else { continue }
            let s = frame.width / (control.stick ? 112 : control.rectangular ? 62 : 48)
            let held = CAShapeLayer(); held.frame = frame; held.opacity = 0; held.contentsScale = contentScaleFactor
            held.path = UIBezierPath(roundedRect: CGRect(origin: .zero, size: frame.size).insetBy(dx: 1.5 * s, dy: 1.5 * s),
                                    cornerRadius: control.stick ? frame.width / 2 : (control.rectangular ? 11 : 24) * s).cgPath
            held.fillColor = UIColor.white.withAlphaComponent(0.36).cgColor
            layer.addSublayer(held); highlights[control.id] = held
            if control.stick {
                let knob = CAShapeLayer(); knob.contentsScale = contentScaleFactor
                knob.bounds = CGRect(x: 0, y: 0, width: 44 * s, height: 44 * s)
                knob.position = CGPoint(x: frame.midX, y: frame.midY)
                knob.path = UIBezierPath(ovalIn: knob.bounds).cgPath
                knob.fillColor = UIColor.white.withAlphaComponent(0.18).cgColor
                knob.strokeColor = UIColor.white.withAlphaComponent(0.8).cgColor; knob.lineWidth = 1.5 * s
                layer.addSublayer(knob); knobs[control.id] = knob
            }
        }
        CATransaction.commit()
    }
    private func updateFeedback(_ id: String) {
        guard let frame = frames[id] else { return }
        // The static artwork stays cached. Finger motion only moves a small
        // compositor layer; do not rasterize the full Duo overlay each event.
        CATransaction.begin(); CATransaction.setDisableActions(true)
        highlights[id]?.opacity = contacts.values.contains(id) ? 1 : 0
        let offset = offsets[id] ?? .zero
        knobs[id]?.position = CGPoint(x: frame.midX + offset.width, y: frame.midY + offset.height)
        CATransaction.commit()
    }
    override func point(inside point: CGPoint, with event: UIEvent?) -> Bool {
        !isHidden && alpha > 0.01 && frames.values.contains { $0.contains(point) }
    }
    override func willMove(toWindow newWindow: UIWindow?) { if newWindow == nil { cancelContacts() }; super.willMove(toWindow: newWindow) }
    override var isHidden: Bool { didSet { if isHidden { cancelContacts() } } }

    // Shared by UIKit touch delivery and the contact-lifecycle regression tests.
    @discardableResult func beginContact(_ identity: AnyHashable, at point: CGPoint) -> Bool {
        guard contacts[identity] == nil, let control = Self.controls.first(where: { frames[$0.id]?.contains(point) == true }),
              !contacts.values.contains(control.id) else { return false }
        contacts[identity] = control.id
        MastFrontend.touchHaptic()
        if control.stick { moveContact(identity, to: point) }
        else if let axis = control.axis { sendAxis(axis, 1) }
        else { sendButton(control.mask, true) }
        updateFeedback(control.id); return true
    }
    func moveContact(_ identity: AnyHashable, to point: CGPoint) {
        guard let id = contacts[identity], id == "leftStick" || id == "rightStick", let frame = frames[id] else { return }
        let radius = max(1, frame.width * 36 / 112)
        var x = (point.x - frame.midX) / radius, y = (frame.midY - point.y) / radius
        let length = max(1, hypot(x, y)); x /= length; y /= length
        offsets[id] = CGSize(width: x * radius, height: -y * radius)
        let axis: Int32 = id == "rightStick" ? 2 : 0
        sendAxis(axis, Float(x)); sendAxis(axis + 1, Float(y)); updateFeedback(id)
    }
    func endContact(_ identity: AnyHashable) {
        guard let id = contacts.removeValue(forKey: identity), let control = Self.controls.first(where: { $0.id == id }) else { return }
        if control.stick {
            let axis: Int32 = id == "rightStick" ? 2 : 0
            sendAxis(axis, 0); sendAxis(axis + 1, 0); offsets[id] = nil
        } else if let axis = control.axis { sendAxis(axis, 0) }
        else { sendButton(control.mask, false) }
        updateFeedback(id)
    }
    @objc func cancelContacts() { for identity in Array(contacts.keys) { endContact(identity) } }
    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) { for touch in touches { beginContact(ObjectIdentifier(touch), at: touch.location(in: self)) } }
    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) { for touch in touches { moveContact(ObjectIdentifier(touch), to: touch.location(in: self)) } }
    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { for touch in touches { endContact(ObjectIdentifier(touch)) } }
    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) { for touch in touches { endContact(ObjectIdentifier(touch)) } }

    override func draw(_ rect: CGRect) {
        for control in Self.controls {
            guard let frame = frames[control.id] else { continue }
            let s = frame.width / (control.stick ? 112 : control.rectangular ? 62 : 48)
            let shape = UIBezierPath(roundedRect: frame, cornerRadius: control.stick ? frame.width / 2 : (control.rectangular ? 11 : 24) * s)
            UIColor.black.withAlphaComponent(0.14).setFill(); shape.fill()
            UIColor.white.withAlphaComponent(control.stick ? 0.65 : 0.85).setStroke(); shape.lineWidth = 1.5 * s; shape.stroke()
            if control.stick {
                let inner = UIBezierPath(ovalIn: frame.insetBy(dx: 14 * s, dy: 14 * s))
                UIColor.white.withAlphaComponent(0.15).setStroke(); inner.lineWidth = s; inner.stroke()
            }
            let font = UIFont.systemFont(ofSize: (control.stick ? 10 : control.title.count == 1 ? 27 : control.title.count > 5 ? 10 : 14) * s, weight: .semibold)
            let attributes: [NSAttributedString.Key: Any] = [.font: font, .foregroundColor: UIColor.white]
            let size = (control.title as NSString).size(withAttributes: attributes)
            (control.title as NSString).draw(at: CGPoint(x: frame.midX - size.width / 2, y: (control.stick ? frame.midY + 42 * s : frame.midY) - size.height / 2), withAttributes: attributes)
        }
    }
}

@_cdecl("MastObserveTouchEvent")
public func observeMastTouchEvent(_ pointer: UnsafeMutableRawPointer) {
    let event = Unmanaged<UIEvent>.fromOpaque(pointer).takeUnretainedValue()
    for touch in event.allTouches ?? [] where touch.phase == .ended || touch.phase == .cancelled {
        for view in TouchControllerView.instances.allObjects { view.endContact(ObjectIdentifier(touch)) }
    }
}

@_cdecl("MastCancelTouchContacts")
public func cancelMastTouchContacts() {
    for view in TouchControllerView.instances.allObjects { view.cancelContacts() }
}
