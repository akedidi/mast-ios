// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only

import MastKit
import SwiftUI

/// The pictures that were shown last, in the size that they are shown in: at most 12 MB, whatever the library has.
@MainActor
final class PictureStore {
    static let shared = PictureStore()
    static let room = 12 << 20
    private var images: [String: CGImage] = [:]
    /// The longest unused first.
    private var order: [String] = []
    private(set) var bytes = 0

    func image(_ key: String) -> CGImage? {
        guard let image = images[key] else { return nil }
        order.removeAll { $0 == key }
        order.append(key)
        return image
    }

    func keep(_ image: CGImage, _ key: String) {
        guard images[key] == nil else { return }
        images[key] = image
        order.append(key)
        bytes += image.bytesPerRow * image.height
        while bytes > Self.room, order.count > 1, let old = images.removeValue(forKey: order.removeFirst()) { bytes -= old.bytesPerRow * old.height }
    }

    func empty() { (images, order, bytes) = ([:], [], 0) }
}

/// A game's picture in a thin frame, or the icon of its program, or its first letter until one of them is there. It is read when it comes
/// into view.
struct ArtView: View {
    @Environment(\.paint) private var paint
    @Environment(Model.self) private var model
    let game: Game
    let width: CGFloat
    let height: CGFloat
    @Held private var image: CGImage?
    /// The program's own, for a game without a picture.
    @Held private var icon: CGImage?
    @Environment(\.accessibilityReduceMotion) private var still

    private var side: Int { Int(max(width, height) * 2) }
    var body: some View {
        ZStack {
            paint.shade
            if let image {
                Image(decorative: image, scale: 2).resizable().aspectRatio(contentMode: .fill).frame(width: width, height: height).clipped().transition(.opacity)
            } else if let icon {
                // Whole, and an old one with few pixels stays small.
                let size = min(width * 0.75, CGFloat(icon.width))
                Image(decorative: icon, scale: 2).resizable().interpolation(.high).aspectRatio(contentMode: .fit).frame(width: size, height: size).transition(.opacity)
            } else {
                Text(verbatim: String(game.name.prefix(1))).font(.system(size: height / 3, weight: .light)).foregroundStyle(paint.line)
            }
        }
        .frame(width: width, height: height)
        .framed(paint.line)
        .neverMirrored()
        .accessibilityHidden(true)
        .task(id: "\(model.pictureChanges) \(model.settings.loadPictures) \(model.steams.count)") {
            let key = "\(game.app) \(side)"
            if let kept = PictureStore.shared.image(key) { image = kept; return }
            let pictures = model.pictures, app = game.app, side = side
            var url = (try? await Command.aside { pictures.local(app) }) ?? nil
            if url == nil, !Task.isCancelled {
                image = nil
                await showIcon(pictures)
                if !Task.isCancelled { url = await pictures.load(app) }
            }
            guard let url, !Task.isCancelled, let read = (try? await Command.aside { Pictures.image(url, side: side) }) ?? nil else { if !Task.isCancelled { image = nil }; return }
            PictureStore.shared.keep(read, key)
            withAnimation(still ? nil : .easeOut(duration: 0.25)) { image = read }
        }
    }

    private func showIcon(_ pictures: Pictures) async {
        let key = "\(game.app) icon \(side)", game = game, side = side
        if let kept = PictureStore.shared.image(key) { icon = kept; return }
        guard let read = (try? await Command.aside({ pictures.icon(of: game).flatMap { Pictures.image($0, side: side) } })) ?? nil, !Task.isCancelled else { return }
        PictureStore.shared.keep(read, key)
        withAnimation(still ? nil : .easeOut(duration: 0.25)) { icon = read }
    }
}
