// SPDX-License-Identifier: AGPL-3.0-only
import Foundation

@main struct StoreIntegrationChecks {
    static func main() throws {
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent("mast-store-tests-" + UUID().uuidString)
        let docs = root.appendingPathComponent("Documents"), legacy = docs.appendingPathComponent("Windows")
        try fm.createDirectory(at: legacy, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: root) }
        var pe = Data(repeating: 0, count: 256)
        pe[0] = 0x4d; pe[1] = 0x5a; pe[60] = 64
        pe.replaceSubrange(64..<70, with: [0x50,0x45,0,0,0x64,0x86])
        @discardableResult func file(_ relative: String, _ data: Data? = nil) throws -> URL {
            let url = legacy.appendingPathComponent(relative)
            try fm.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
            try (data ?? pe).write(to: url); return url
        }
        let save = try file("Users/User/Documents/saves/original.sav", Data("untouched".utf8))
        for launcher in Launcher.allCases { try file(launcher.programs[0]) }
        let steamRoot = Steam.installs[0]
        try file(steamRoot + "/steamapps/common/SteamFixture/Game.exe")
        try file(steamRoot + "/steamapps/appmanifest_123.acf", Data("\"AppState\" { \"appid\" \"123\" \"name\" \"Steam Fixture\" \"installdir\" \"SteamFixture\" \"StateFlags\" \"4\" }".utf8))
        var hive = Hive()
        let software = Hive.machine
        for (launcher, number) in [(Launcher.gog,"gog-1"),(.ea,"ea-1"),(.ubisoft,"42"),(.battlenet,"battle-1"),(.rockstar,"rockstar-1")] {
            let folder = "Games/" + launcher.rawValue
            try file(folder + "/Game.exe")
            let path = "C:\\Games\\" + launcher.rawValue
            switch launcher {
            case .gog:
                let key = software + "\\GOG.com\\Games\\" + number
                hive.text(key,"path",path);hive.text(key,"gameName","GOG Fixture");hive.text(key,"exeFile","Game.exe")
            case .ea:
                let key = software + "\\EA Games\\" + number
                hive.text(key,"Install Dir",path);hive.text(key,"DisplayName","EA Fixture")
            case .ubisoft:
                hive.text(software + "\\Ubisoft\\Launcher\\Installs\\" + number,"InstallDir",path)
                hive.text(software + "\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Uplay Install " + number,"DisplayName","Ubisoft Fixture")
            default:
                let key = software + "\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + number
                hive.text(key,"InstallLocation",path);hive.text(key,"DisplayName",launcher.name + " Fixture")
                hive.text(key,"Publisher",launcher == .battlenet ? "Blizzard Entertainment" : "Rockstar Games")
                if launcher == .battlenet { hive.text(key,"UninstallString","Uninstall.exe --uid=" + number) }
            }
        }
        try file(".mast.registry",hive.data)
        try file("Games/epic/Bin/Game.exe")
        let manifest: [String: Any] = ["AppName":"epic-1","CatalogNamespace":"ns","CatalogItemId":"catalog","DisplayName":"Epic Fixture","InstallLocation":"C:\\Games\\epic","LaunchExecutable":"Bin/Game.exe"]
        let epicFile = try file("ProgramData/Epic/EpicGamesLauncher/Data/Manifests/game.item",JSONSerialization.data(withJSONObject:manifest))
        let before = try Data(contentsOf:save)
        let snapshot = IOSStoreDiscovery.scan(documents:docs)
        assert(snapshot.clients.count == 7, "Missing clients: \(snapshot.clients)")
        assert(Set(snapshot.games.map(\.launcher)) == Set(Launcher.allCases), "Missing stores: \(snapshot.games.map { $0.launcher.rawValue })")
        assert(snapshot.games.count == 7)
        assert(try! Data(contentsOf:save) == before)
        for game in snapshot.games {
            let plan = try IOSStoreLaunch.plan(profile:game.id,game:game,environment:nil,userArguments:[],snapshot:snapshot,documents:docs)
            assert(plan.environment == "legacy")
            if [.steam,.epic,.ubisoft].contains(game.launcher) {
                assert(plan.usesClient)
                assert(plan.arguments == game.launcher.startArguments(game.number))
            } else { assert(!plan.usesClient && plan.executable == game.id) }
            assert(IOSStorePaths.program(plan.executable, documents:docs) != nil)
        }
        // Compare native planning with the original Start selection for every
        // non-Steam store. Steam has a separate route in original Playing.swift.
        let user = ["-windowed", "two words"]
        for game in snapshot.games {
            let planned = try IOSStoreLaunch.plan(profile:game.id,game:game,environment:nil,userArguments:user,snapshot:snapshot,documents:docs)
            if planned.usesClient {
                assert(planned.arguments == game.launcher.startArguments(game.number), "Game arguments leaked into client CLI")
                let raw = #"-windowed "two words""#
                let choices = try IOSStoreLaunch.choices(for:planned,game:game,arguments:raw,documents:docs,legacyDirect3D:true)!
                let read = LineFile(text:try String(contentsOfFile:choices,encoding:.utf8))
                assert(read.first("choices") == "1" && read.first("game") == game.folder.path && read.first("arguments") == raw)
                assert(read.first("bridges") == "DXVK")
                do { _ = try IOSStoreLaunch.choices(for:planned,game:game,arguments:"-x\ngame /other",documents:docs);fatalError("Injected choices section") } catch {}
                do { _ = try IOSStoreLaunch.choices(for:planned,game:game,arguments:String(repeating:"x",count:2001),documents:docs);fatalError("Exceeded original choices limit") } catch {}
                _ = try IOSStoreLaunch.choices(for:planned,game:game,arguments:"",documents:docs)
                assert(LineFile(text:try! String(contentsOfFile:choices,encoding:.utf8)).first("arguments") == "")
            } else { assert(planned.arguments == user) }
            if game.launcher != .steam {
                var without = snapshot; without.clients.removeAll { $0.launcher == game.launcher }
                let direct = try IOSStoreLaunch.plan(profile:game.id,game:game,environment:nil,userArguments:user,snapshot:without,documents:docs)
                assert(!direct.usesClient && direct.arguments == user, "Original direct fallback missing")
                let directChoices = try IOSStoreLaunch.choices(for:direct,game:game,arguments:"-windowed",documents:docs,legacyDirect3D:true)!
                let directRules = LineFile(text:try String(contentsOfFile:directChoices,encoding:.utf8))
                assert(directRules.first("bridges") == "DXVK" && directRules.first("arguments") == nil)
                var manual = game; manual.byLauncher = false
                let own = try IOSStoreLaunch.plan(profile:manual.id,game:manual,environment:nil,userArguments:user,snapshot:snapshot,documents:docs)
                assert(!own.usesClient && own.arguments == user, "Manually added game was routed through a client")
            }
            // Explicit start choice remains inside this game and overrides
            // protocol selection for non-Steam games, just like original Start.
            let alternate=game.folder.appendingPathComponent("Alternate.exe"); try pe.write(to:alternate)
            let chosen=try IOSStoreLaunch.plan(profile:game.id,game:game,environment:nil,userArguments:user,start:"Alternate.exe",snapshot:snapshot,documents:docs)
            if game.launcher == .steam {
                assert(chosen.usesClient)
                let path=try IOSStoreLaunch.choices(for:chosen,game:game,arguments:"",start:"Alternate.exe",documents:docs)!
                assert(LineFile(text:try! String(contentsOfFile:path,encoding:.utf8)).first("start") == "Alternate.exe")
                do { _=try IOSStoreLaunch.choices(for:chosen,game:game,arguments:"",start:"../escape.exe",documents:docs);fatalError("Start choice escaped") } catch {}
            } else {
                assert(!chosen.usesClient && IOSStorePaths.program(chosen.executable,documents:docs).map(Files.real)==Files.real(alternate) && chosen.arguments==user)
                do { _=try IOSStoreLaunch.plan(profile:game.id,game:game,environment:nil,userArguments:[],start:"../escape.exe",snapshot:snapshot,documents:docs);fatalError("Start choice escaped") } catch {}
            }
        }
        // GOG imports live in Programs, outside the legacy C: tree.
        let offline=docs.appendingPathComponent("Programs/OfflineGOG")
        try fm.createDirectory(at:offline,withIntermediateDirectories:true)
        try pe.write(to:offline.appendingPathComponent("Game.exe"))
        try JSONSerialization.data(withJSONObject:["gameId":"offline-1","name":"Offline GOG","playTasks":[["isPrimary":true,"path":"Game.exe"]]]).write(to:offline.appendingPathComponent("goggame-offline-1.info"))
        let offlineSnapshot=IOSStoreDiscovery.scan(documents:docs)
        let offlineGame=offlineSnapshot.games.first { $0.number=="offline-1" }!
        assert(!offlineGame.byLauncher)
        let offlinePlan=try IOSStoreLaunch.plan(profile:offlineGame.id,game:offlineGame,environment:nil,userArguments:user,snapshot:offlineSnapshot,documents:docs)
        assert(!offlinePlan.usesClient && offlinePlan.executable.hasPrefix("OfflineGOG/") && offlinePlan.arguments==user)
        let steamGame = snapshot.games.first { $0.launcher == .steam }!
        let updating = IOSDetectedStoreGame(id:steamGame.id,launcher:.steam,number:steamGame.number,name:steamGame.name,folder:steamGame.folder,environment:steamGame.environment,program:steamGame.program,state:.updating,metadata:steamGame.metadata)
        assert(try! IOSStoreLaunch.plan(profile:updating.id,game:updating,environment:nil,userArguments:[],snapshot:snapshot,documents:docs).usesClient)
        do { _=try IOSStoreLaunch.plan(profile:updating.id,game:updating,environment:nil,userArguments:[],throughClient:false,snapshot:snapshot,documents:docs);fatalError("Started an incomplete game directly") } catch {}
        let env = try IOSStorePaths.create(name:"Isolated Steam",launcher:.steam,documents:docs,id:"isolated-steam")
        let isolatedSteam = env.root(in:docs).appendingPathComponent(steamRoot)
        try fm.createDirectory(at:isolatedSteam,withIntermediateDirectories:true)
        try pe.write(to:isolatedSteam.appendingPathComponent("steam.exe"))
        try fm.createDirectory(at:isolatedSteam.appendingPathComponent("steamapps/common/SteamFixture"),withIntermediateDirectories:true)
        try pe.write(to:isolatedSteam.appendingPathComponent("steamapps/common/SteamFixture/Game.exe"))
        try fm.copyItem(at:legacy.appendingPathComponent(steamRoot + "/steamapps/appmanifest_123.acf"),to:isolatedSteam.appendingPathComponent("steamapps/appmanifest_123.acf"))
        let two = IOSStoreDiscovery.scan(documents:docs)
        let copies = two.games.filter { $0.launcher == .steam }
        assert(copies.count == 2 && Set(copies.map(\.id)).count == 2)
        let isolated = copies.first { $0.environment == env.id }!
        let isolatedPlan = try IOSStoreLaunch.plan(profile:isolated.id,game:isolated,environment:"legacy",userArguments:[],snapshot:two,documents:docs)
        assert(isolatedPlan.environment == env.id && isolatedPlan.executable.hasPrefix("@container/isolated-steam/"))
        assert(try! Data(contentsOf:save) == before)
        // No duplicate ids or silently switched container for the same app id.
        assert(!IOSStorePaths.validEnvironment("../bad"))
        assert(IOSStorePaths.program("@container/../../bad.exe",documents:docs) == nil)
        assert(IOSStorePaths.program("@windows/../bad.exe",documents:docs) == nil)
        let outside = root.appendingPathComponent("outside");try fm.createDirectory(at:outside,withIntermediateDirectories:true)
        try pe.write(to:outside.appendingPathComponent("Game.exe"))
        var malicious = manifest;malicious["InstallLocation"] = outside.path
        try JSONSerialization.data(withJSONObject:malicious).write(to:epicFile)
        assert(!IOSStoreDiscovery.scan(documents:docs).games.contains { $0.launcher == .epic })
        // The x86 client is detected as a client, never reported as executable.
        let steamClient = legacy.appendingPathComponent(steamRoot + "/steam.exe")
        var narrow = pe;narrow[68]=0x4c;narrow[69]=1;try narrow.write(to:steamClient)
        let x86 = IOSStoreDiscovery.scan(documents:docs)
        assert(x86.clients.first { $0.launcher == .steam && $0.environment == "legacy" }?.canExecute == false)
        let game = x86.games.first { $0.launcher == .steam && $0.environment == "legacy" }!
        do { _ = try IOSStoreLaunch.plan(profile:game.id,game:game,environment:nil,userArguments:[],snapshot:x86,documents:docs);fatalError("Ran x86 client") } catch {}
        try pe.write(to:steamClient)
        // MSI remains whole and is staged only in its explicitly selected C:.
        let msi = root.appendingPathComponent("Setup.msi"), compound=Data([0xd0,0xcf,0x11,0xe0,0xa1,0xb1,0x1a,0xe1])
        try compound.write(to:msi)
        let imported = try ProgramImport.run(source:msi,documents:docs) { _ in }
        assert(imported.entries.count == 1 && imported.entries[0].id.hasSuffix(".msi"))
        let resources = root.appendingPathComponent("Resources")
        try fm.createDirectory(at:resources.appendingPathComponent("system/Windows/System32"),withIntermediateDirectories:true)
        try pe.write(to:resources.appendingPathComponent("system/Windows/System32/msiexec.exe"))
        let msiPlan = try IOSStoreLaunch.plan(profile:imported.entries[0].id,game:nil,environment:env.id,userArguments:[],snapshot:two,documents:docs,resources:resources)
        assert(msiPlan.executable == "@system/msiexec.exe" && msiPlan.environment == env.id && msiPlan.arguments.first == "/i")
        let copied = Steam.macFolder(msiPlan.arguments[1],container:env.root(in:docs),drives:[:])!
        assert((try! Data(contentsOf:copied)) == compound && (try! Data(contentsOf:msi)) == compound)
        do { _ = try IOSStoreLaunch.plan(profile:imported.entries[0].id,game:nil,environment:env.id,userArguments:Array(repeating:"x",count:56),snapshot:two,documents:docs,resources:resources);fatalError("Exceeded native argument count") } catch {}
        print("PASS: original launch choices, custom arguments via child choices, direct fallbacks, per-game executable overrides, offline GOG; all seven original store readers and routes; two isolated copies of one Steam app; registry and saves preserved; path escape rejection; x86 rejection; MSI import, staging and argument limits")
    }
}
