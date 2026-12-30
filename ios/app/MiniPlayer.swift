// SPDX-License-Identifier: AGPL-3.0-only
import SwiftUI
import UIKit

enum MiniPlayerLayout {
    static let header: CGFloat = 48
    static func frame(in bounds: CGRect, aspect: CGFloat, scale: CGFloat, anchor: CGPoint, translation: CGSize = .zero) -> CGRect {
        let ratio = aspect.isFinite && aspect > 0 ? min(4, max(0.25, aspect)) : 16.0 / 9
        let maximum = max(1, min(bounds.width, max(1, bounds.height - header) * ratio))
        let preferred = min(340, max(200, bounds.width * 0.42)) * min(1.6, max(0.75, scale))
        let width = min(maximum, preferred)
        let height = min(bounds.height, header + width / ratio)
        let x = bounds.minX + max(0, bounds.width - width) * min(1, max(0, anchor.x)) + translation.width
        let y = bounds.minY + max(0, bounds.height - height) * min(1, max(0, anchor.y)) + translation.height
        return CGRect(x: min(bounds.maxX - width, max(bounds.minX, x)), y: min(bounds.maxY - height, max(bounds.minY, y)), width: width, height: height)
    }
    static func anchor(for frame: CGRect, in bounds: CGRect) -> CGPoint {
        CGPoint(x: bounds.width > frame.width ? (frame.minX - bounds.minX) / (bounds.width - frame.width) : 1,
                y: bounds.height > frame.height ? (frame.minY - bounds.minY) / (bounds.height - frame.height) : 1)
    }
}

private struct MiniPlayerSurface: UIViewRepresentable {
    func makeUIView(context: Context) -> MiniPlayerSurfaceView { MiniPlayerSurfaceView() }
    func updateUIView(_ view: MiniPlayerSurfaceView, context: Context) { view.attach() }
    static func dismantleUIView(_ view: MiniPlayerSurfaceView, coordinator: ()) { MastFrontend.detachMiniPlayer(from: view) }
}
private final class MiniPlayerSurfaceView: UIView {
    override func didMoveToWindow() { super.didMoveToWindow(); if window != nil { attach() } }
    override func layoutSubviews() { super.layoutSubviews(); attach() }
    func attach() { if window != nil { MastFrontend.attachMiniPlayer(to: self) } }
}

struct MiniPlayer: View {
    @ObservedObject var model: ShellModel
    @State private var anchor = CGPoint(x: 1, y: 1)
    @State private var scale: CGFloat = 1
    @GestureState private var translation = CGSize.zero
    @GestureState private var magnification: CGFloat = 1
    var body: some View {
        GeometryReader { geometry in
            let inset = geometry.safeAreaInsets
            let bounds = CGRect(x: inset.leading + 12, y: inset.top + 12,
                                width: max(1, geometry.size.width - inset.leading - inset.trailing - 24),
                                height: max(1, geometry.size.height - inset.top - inset.bottom - 24))
            let aspect = CGFloat(model.guestWidth) / CGFloat(max(1, model.guestHeight))
            let frame = MiniPlayerLayout.frame(in: bounds, aspect: aspect, scale: scale * magnification, anchor: anchor, translation: translation)
            VStack(spacing: 0) {
                HStack(spacing: 0) {
                    HStack(spacing: 6) {
                        Image(systemName: "line.3.horizontal")
                        Text(model.currentGame?.name ?? L10n.text("Programme en cours")).font(.caption.bold()).lineLimit(1)
                    }.padding(.leading, 10).frame(maxWidth: .infinity, minHeight: MiniPlayerLayout.header, alignment: .leading)
                        .contentShape(Rectangle()).accessibilityElement(children: .combine).accessibilityIdentifier("miniPlayerDragHandle")
                        .gesture(DragGesture(minimumDistance: 4).updating($translation) { value, state, _ in state = value.translation }
                            .onEnded { value in
                                let moved = MiniPlayerLayout.frame(in: bounds, aspect: aspect, scale: scale, anchor: anchor, translation: value.translation)
                                anchor = MiniPlayerLayout.anchor(for: moved, in: bounds)
                            })
                    Button { scale = scale < 0.9 ? 1 : scale < 1.2 ? 1.4 : 0.8 } label: {
                        Image(systemName: "arrow.up.left.and.arrow.down.right").frame(width: 44, height: MiniPlayerLayout.header)
                    }.accessibilityLabel(L10n.text("Redimensionner la mini-fenêtre")).accessibilityIdentifier("resizeMiniPlayer")
                    Button { model.restoreMiniPlayer() } label: {
                        Image(systemName: "pip.exit").frame(width: 44, height: MiniPlayerLayout.header)
                    }.accessibilityLabel(L10n.text("Revenir au programme")).accessibilityIdentifier("expandMiniPlayer")
                }.background(.ultraThinMaterial)
                ZStack {
                    Color.black
                    MiniPlayerSurface().allowsHitTesting(false)
                    Color.clear.contentShape(Rectangle()).onTapGesture(count: 2) { model.restoreMiniPlayer() }
                }.frame(maxWidth: .infinity, maxHeight: .infinity)
            }.frame(width: frame.width, height: frame.height)
                .clipShape(RoundedRectangle(cornerRadius: 16))
                .overlay(RoundedRectangle(cornerRadius: 16).stroke(.white.opacity(0.25)))
                .shadow(color: .black.opacity(0.6), radius: 14, y: 6)
                .position(x: frame.midX, y: frame.midY)
                .simultaneousGesture(MagnifyGesture().updating($magnification) { value, state, _ in state = value.magnification }
                    .onEnded { value in scale = min(1.6, max(0.75, scale * value.magnification)) })
                .accessibilityElement(children: .contain).accessibilityIdentifier("mastMiniPlayer")
        }
    }
}
