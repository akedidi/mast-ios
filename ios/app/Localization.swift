// SPDX-License-Identifier: AGPL-3.0-only
import Foundation
import Combine

enum L10n {
    static let preferenceKey = "mast.language"
    static let supported = ["fr", "es", "en"]
    static func normalized(_ value: String) -> String {
        let code = value.lowercased().replacingOccurrences(of: "_", with: "-").split(separator: "-").first.map(String.init) ?? ""
        return code == "eng" ? "en" : code
    }
    static func resolve(_ setting: String, preferred: [String] = Locale.preferredLanguages) -> String {
        let code = normalized(setting)
        if supported.contains(code) { return code }
        return preferred.map(normalized).first(where: supported.contains) ?? "en"
    }
    static var setting: String { UserDefaults.standard.string(forKey: preferenceKey) ?? "system" }
    static var language: String { resolve(setting) }
    static var locale: Locale { Locale(identifier: language) }
    static func text(_ key: String, language: String? = nil, bundle: Bundle = .main) -> String {
        let code = resolve(language ?? setting)
        guard let path = bundle.path(forResource: code, ofType: "lproj"), let localized = Bundle(path: path) else { return key }
        return localized.localizedString(forKey: key, value: key, table: "Localizable")
    }
    static func format(_ key: String, _ values: Any..., language: String? = nil, bundle: Bundle = .main) -> String {
        var result = text(key, language: language, bundle: bundle)
        let pattern = try! NSRegularExpression(pattern: #"\{([0-9]+)\}"#)
        let matches = pattern.matches(in: result, range: NSRange(result.startIndex..., in: result))
        for match in matches.reversed() {
            guard let number = Range(match.range(at: 1), in: result), let index = Int(result[number]), values.indices.contains(index),
                  let range = Range(match.range, in: result) else { continue }
            result.replaceSubrange(range, with: String(describing: values[index]))
        }
        return result
    }
    static func programCount(_ count: Int, language: String? = nil, bundle: Bundle = .main) -> String {
        let code = resolve(language ?? setting)
        let singular = code == "fr" ? count == 0 || count == 1 : count == 1
        return format(singular ? "program.count.one" : "program.count.other", count, language: code, bundle: bundle)
    }
    static func byteCount(_ count: Int64, language: String? = nil, bundle: Bundle = .main) -> String {
        // ByteCountFormatter uses the system language, so format explicitly for
        // the selected library language, including the decimal separator.
        let number = NumberFormatter()
        number.locale = Locale(identifier: resolve(language ?? setting)); number.maximumFractionDigits = 1
        let amount = Double(max(0, count))
        let scale: Double = amount >= 1_000_000_000 ? 1_000_000_000 : amount >= 1_000_000 ? 1_000_000 : amount >= 1_000 ? 1_000 : 1
        let key = scale == 1_000_000_000 ? "unit.GB" : scale == 1_000_000 ? "unit.MB" : scale == 1_000 ? "unit.KB" : "unit.byte"
        return (number.string(from: NSNumber(value: amount / scale)) ?? "0") + " " + text(key, language: language, bundle: bundle)
    }
}

final class LibraryLanguage: ObservableObject {
    static let shared = LibraryLanguage()
    private let defaults: UserDefaults
    @Published var selection: String {
        didSet { defaults.set(selection, forKey: L10n.preferenceKey) }
    }
    var code: String { L10n.resolve(selection) }
    var locale: Locale { Locale(identifier: code) }
    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        let saved = defaults.string(forKey: L10n.preferenceKey) ?? "system"
        selection = L10n.supported.contains(L10n.normalized(saved)) ? L10n.normalized(saved) : "system"
    }
}
