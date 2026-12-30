// SPDX-License-Identifier: AGPL-3.0-only
import Foundation

@main struct LocalizationChecks {
    static func main() throws {
        guard CommandLine.arguments.count == 2, let bundle = Bundle(path: CommandLine.arguments[1]) else { fatalError("Pass a packaged app bundle") }
        assert(L10n.resolve("fr-CA") == "fr")
        assert(L10n.resolve("es_MX") == "es")
        assert(L10n.resolve("eng") == "en")
        assert(L10n.resolve("system", preferred: ["de-DE", "es-ES"]) == "es")
        assert(L10n.resolve("invalid", preferred: ["ja-JP"]) == "en")
        let expected = ["fr": "Ajouter un programme", "es": "Añadir un programa", "en": "Add a program"]
        for code in L10n.supported {
            assert(L10n.text("Ajouter un programme", language: code, bundle: bundle) == expected[code])
            assert(L10n.format("Configurer {0}", "Notes.exe", language: code, bundle: bundle).contains("Notes.exe"))
            let original = "{1}/é😀.exe"
            assert(L10n.format("Configurer {0}", original, "must not replace the filename", language: code, bundle: bundle).contains(original))
            assert(!L10n.programCount(2, language: code, bundle: bundle).contains("program.count"))
        }
        assert(L10n.programCount(0, language: "fr", bundle: bundle) == "0 programme")
        assert(L10n.programCount(1, language: "en", bundle: bundle) == "1 program")
        assert(L10n.programCount(2, language: "en", bundle: bundle) == "2 programs")
        assert(L10n.programCount(0, language: "es", bundle: bundle) == "0 programas")
        assert(L10n.programCount(1, language: "es", bundle: bundle) == "1 programa")
        assert(L10n.byteCount(1_500_000, language: "en", bundle: bundle).contains("1.5 MB"))
        assert(L10n.byteCount(1_500_000, language: "es", bundle: bundle).contains("1,5 MB"))
        let suite = "fr.aniskedidi.mast.localization-tests." + UUID().uuidString
        let defaults = UserDefaults(suiteName: suite)!
        defer { defaults.removePersistentDomain(forName: suite) }
        let language = LibraryLanguage(defaults: defaults)
        assert(language.selection == "system")
        for code in L10n.supported {
            language.selection = code
            assert(LibraryLanguage(defaults: defaults).selection == code)
            assert(language.code == code)
        }
        assert(L10n.text("User app name.exe", language: "es", bundle: bundle) == "User app name.exe")
        print("PASS: bundled fr/es/en translations, locale fallback, eng alias, plural counts, Unicode placeholders, number formats, persistence and unchanged app names")
    }
}
