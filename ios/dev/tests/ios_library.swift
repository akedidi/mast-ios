// SPDX-License-Identifier: AGPL-3.0-only
import Foundation

@main struct LibraryChecks {
    static func main() async throws {
        assert(try! LaunchArguments.parse("one \"two words\" C:\\Notes\\file.txt \"\"") == ["one", "two words", "C:\\Notes\\file.txt", ""])
        assert(try! LaunchArguments.parse("   \n ") == [])
        for invalid in ["\"unfinished", String(repeating: "x ", count: 58), "a\0b", String(repeating: "a", count: 8193)] {
            do { _ = try LaunchArguments.parse(invalid); fatalError("accepted invalid arguments") } catch {}
        }
        assert(LibraryLayout.columns(width: 320, largeText: false) == 1)
        assert(LibraryLayout.columns(width: 375, largeText: false) == 1)
        assert(LibraryLayout.columns(width: 834, largeText: false) >= 2)
        assert(LibraryLayout.columns(width: 956, largeText: true) == 1)
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent("mast-library-tests-" + UUID().uuidString)
        try fm.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: root) }
        let source = root.appendingPathComponent("Source/Notes")
        let docs = root.appendingPathComponent("Documents")
        try fm.createDirectory(at: source.appendingPathComponent("data"), withIntermediateDirectories: true)
        try fm.createDirectory(at: docs, withIntermediateDirectories: true)
        var pe = Data(repeating: 0, count: 70)
        pe[0] = 0x4d; pe[1] = 0x5a; pe[60] = 64
        pe.replaceSubrange(64..<70, with: [0x50, 0x45, 0, 0, 0x64, 0x86])
        try pe.write(to: source.appendingPathComponent("Notes.exe"))
        try Data("dependency".utf8).write(to: source.appendingPathComponent("data/keep.dll"))
        let imported = try ProgramImport.run(source: source, documents: docs) { _ in }
        assert(!imported.reused && imported.entries.count == 1)
        assert(imported.entries[0].id == "Notes/Notes.exe", "Unexpected ID: \(imported.entries[0].id)")
        let destination = docs.appendingPathComponent("Programs/Notes")
        assert(try! Data(contentsOf: destination.appendingPathComponent("data/keep.dll")) == Data("dependency".utf8))
        assert(try! Data(contentsOf: source.appendingPathComponent("Notes.exe")) == pe)
        let duplicate = try ProgramImport.run(source: source, documents: docs) { _ in }
        assert(duplicate.folderName == "Notes (2)")
        let reused = try ProgramImport.run(source: destination, documents: docs) { _ in }
        assert(reused.reused && reused.entries[0].id == imported.entries[0].id)
        let installed = docs.appendingPathComponent("Windows/Program Files/Notes/Notes.exe")
        try fm.createDirectory(at: installed.deletingLastPathComponent(), withIntermediateDirectories: true)
        try pe.write(to: installed)
        assert(ProgramImport.relativeID(installed, documents: docs) == "@windows/Program Files/Notes/Notes.exe")
        pe[68] = 0x4c; pe[69] = 0x01
        let unsupported = root.appendingPathComponent("32bit.exe")
        try pe.write(to: unsupported)
        assert(!ProgramImport.isX64(unsupported))
        do { _ = try ProgramImport.run(source: unsupported, documents: docs) { _ in }; fatalError("accepted 32-bit executable") } catch {}
        try fm.createSymbolicLink(at: source.appendingPathComponent("linked"), withDestinationURL: root)
        do { _ = try ProgramImport.run(source: source, documents: docs) { _ in }; fatalError("followed a symbolic link") } catch {}
        try fm.removeItem(at: source.appendingPathComponent("linked"))
        let task = Task.detached {
            withUnsafeCurrentTask { $0?.cancel() }
            return try ProgramImport.run(source: source, documents: docs) { _ in }
        }
        do { _ = try await task.value; fatalError("ignored import cancellation") } catch is CancellationError {}
        let large = source.appendingPathComponent("data/large.bin")
        try Data(repeating: 0x5a, count: 12 * 1024 * 1024).write(to: large)
        let before = try fm.contentsOfDirectory(atPath: docs.appendingPathComponent("Programs").path).sorted()
        let partial = Task.detached {
            try ProgramImport.run(source: source, documents: docs) { progress in
                if progress.file == "large.bin" && progress.copied >= 4 * 1024 * 1024 { withUnsafeCurrentTask { $0?.cancel() } }
            }
        }
        do { _ = try await partial.value; fatalError("ignored mid-copy cancellation") } catch is CancellationError {}
        assert(try! fm.contentsOfDirectory(atPath: docs.appendingPathComponent("Programs").path).sorted() == before)
        assert(try! Data(contentsOf: large).count == 12 * 1024 * 1024)
        let staging = docs.appendingPathComponent(".mast-imports")
        assert((try? fm.contentsOfDirectory(atPath: staging.path).isEmpty) ?? true)
        print("PASS: arguments, responsive columns, x64 preflight, complete folder import, collision preservation, existing references, installed paths, 32-bit rejection, symlinks, pre-copy and mid-copy cancellation with staging cleanup")
    }
}
