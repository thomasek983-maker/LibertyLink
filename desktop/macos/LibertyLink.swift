// SPDX-License-Identifier: GPL-3.0-only
import SwiftUI
import AppKit
import Foundation

// BEGIN MacRelayLifetime (Foundation-only, compiled by the relay fixture)
#if canImport(Darwin)
import Darwin
#else
import Glibc
#endif

// Foundation's Process takes a Pipe as stdin and closes the parent's copy of
// the child's reading end on launch. Only the launcher retains the writer;
// mark it close-on-exec so neither relay nor subsequent game inherits it.
// All calls are serialized by the Installer main actor.
final class MacRelayLifetime {
    private var writer: FileHandle?
    init(process: Process) throws {
        let pipe = Pipe()
        let handle = pipe.fileHandleForWriting
        let fd = handle.fileDescriptor
        let flags = fcntl(fd, F_GETFD)
        guard flags >= 0, fcntl(fd, F_SETFD, flags | FD_CLOEXEC) == 0 else {
            let error = errno
            try? handle.close()
            try? pipe.fileHandleForReading.close()
            throw NSError(domain: NSPOSIXErrorDomain, code: Int(error))
        }
        process.standardInput = pipe
        writer = handle
    }
    func stop() {
        let handle = writer
        writer = nil
        try? handle?.close()
    }
    deinit { stop() }
}
// END MacRelayLifetime

// BEGIN MacLanguagePreference (Foundation-only, compiled by source fixture)
enum MacLanguagePreference {
    static let key = "LLMP_UI_LANGUAGE"
    static func code(stored: String?, systemLanguage: String?) -> String {
        if let stored, stored == "cs" || stored == "en" { return stored }
        return systemLanguage == "cs" ? "cs" : "en"
    }
    static func current(defaults: UserDefaults = .standard,
                        systemLanguage: String? = Locale.current.language.languageCode?.identifier) -> String {
        code(stored: defaults.string(forKey: key), systemLanguage: systemLanguage)
    }
    // The pinned native UI picks this once per game process. Do not depend on
    // inherited env, unrecognized defaults or a later UI change during preflight.
    static func gameEnvironment(_ base: [String:String], language: String) -> [String:String] {
        var result = base
        result[key] = code(stored: language, systemLanguage: nil)
        return result
    }
}
// END MacLanguagePreference

// BEGIN MacNativeManifest (Foundation-only, compiled by source fixture)
enum MacNativeManifest {
    struct FileIdentity: Equatable {
        let volume: UInt64
        let inode: UInt64
        let size: UInt64
        let modified: Date
        static func read(_ url: URL) -> FileIdentity? {
            guard let attrs = try? FileManager.default.attributesOfItem(atPath: url.path),
                  attrs[.type] as? FileAttributeType == .typeRegular,
                  let volume = attrs[.systemNumber] as? NSNumber,
                  let inode = attrs[.systemFileNumber] as? NSNumber,
                  let size = attrs[.size] as? NSNumber,
                  let modified = attrs[.modificationDate] as? Date else { return nil }
            return FileIdentity(volume: volume.uint64Value, inode: inode.uint64Value,
                                size: size.uint64Value, modified: modified)
        }
    }
    struct Evidence: Equatable {
        let app: URL
        let manifest: String
        let binaryDigest: String
        let executable: FileIdentity
    }
    static func matches(marker: String, expected: String) -> Bool {
        let lines = expected.split(whereSeparator: { $0.isNewline }).map(String.init)
        guard lines.count == 4,
              lines[0].range(of: "^LibertyLink=[0-9]+\\.[0-9]+\\.[0-9]+$", options: .regularExpression) != nil,
              lines[1] == "Protocol=LLN3",
              lines[2].range(of: "^AdapterRevision=[A-Za-z0-9._-]{1,80}$", options: .regularExpression) != nil,
              lines[3].range(of: "^MacAdapterSHA256=[a-f0-9]{64}$", options: .regularExpression) != nil else { return false }
        return marker == expected && expected == lines.joined(separator: "\n") + "\n"
    }
    static func readSmall(_ url: URL) -> String? {
        guard let before = FileIdentity.read(url), before.size <= 1024,
              let data = try? Data(contentsOf: url), data.count == Int(before.size),
              FileIdentity.read(url) == before else { return nil }
        return String(data: data, encoding: .utf8)
    }
    struct PointerSpec {
        let root: URL
        let app: URL
        let externalVolumeUUID: String?
        let externalRootInode: UInt64?
    }
    // Legacy internal pointer stays one line. The explicit external pointer is
    // two lines binding the chosen directory and APFS volume UUID to one build.
    static func pointerSpec(_ raw: String, internalRoot: URL) -> PointerSpec? {
        var lines = raw.split(separator: "\n", omittingEmptySubsequences: false).map(String.init)
        if lines.last == "" { lines.removeLast() }
        guard !lines.isEmpty, lines.count <= 2 else { return nil }
        let selectedRoot: URL
        let path: String
        var volumeUUID: String?
        var rootInode: UInt64?
        if lines.count == 1 {
            selectedRoot = internalRoot.standardizedFileURL
            path = lines[0]
        } else if lines.count == 2 && lines[0].hasPrefix("external-root=") {
            let fields = lines[0].dropFirst("external-root=".count).split(separator: "\t", omittingEmptySubsequences: false)
            guard fields.count == 3 else { return nil }
            let rootPath = String(fields[0]), uuid = String(fields[1]), inode = String(fields[2])
            selectedRoot = URL(fileURLWithPath: rootPath).standardizedFileURL
            guard selectedRoot.path == rootPath, rootPath.hasPrefix("/Volumes/"), selectedRoot.pathComponents.count >= 4,
                  rootPath.utf8.count <= 320, !rootPath.contains("\r"), !rootPath.utf8.contains(0),
                  uuid.range(of: "^[A-F0-9]{8}(?:-[A-F0-9]{4}){3}-[A-F0-9]{12}$", options: .regularExpression) != nil,
                  let identity = UInt64(inode), identity > 0, String(identity) == inode else { return nil }
            volumeUUID = uuid
            rootInode = identity
            path = lines[1]
        } else { return nil }
        guard path.hasPrefix("/"), !path.contains("\r"), !path.contains("\t"), !path.utf8.contains(0) else { return nil }
        let app = URL(fileURLWithPath: path).standardizedFileURL
        guard app.path == path, path.hasPrefix(selectedRoot.path + "/") else { return nil }
        if volumeUUID != nil {
            let parts = String(path.dropFirst(selectedRoot.path.count + 1)).split(separator: "/").map(String.init)
            guard parts.count == 5, parts[0].range(of: "^native\\.[A-Za-z0-9]+$", options: .regularExpression) != nil,
                  Array(parts.dropFirst()) == ["out", "build", "release", "Liberty Pro Max.app"] else { return nil }
        }
        return PointerSpec(root: selectedRoot, app: app, externalVolumeUUID: volumeUUID, externalRootInode: rootInode)
    }
    static func resolvePointer(_ raw: String, internalRoot: URL) -> PointerSpec? {
        guard let spec = pointerSpec(raw, internalRoot: internalRoot),
              spec.root.path == spec.root.resolvingSymlinksInPath().path,
              spec.app.path == spec.app.resolvingSymlinksInPath().path,
              FileManager.default.isExecutableFile(atPath: spec.app.appendingPathComponent("Contents/MacOS/gtaiv").path) else { return nil }
        if let uuid = spec.externalVolumeUUID {
            let keys: Set<URLResourceKey> = [.volumeUUIDStringKey, .volumeIsInternalKey, .volumeIsLocalKey, .volumeIsReadOnlyKey]
            guard let attrs = try? FileManager.default.attributesOfItem(atPath: spec.root.path),
                  attrs[.type] as? FileAttributeType == .typeDirectory,
                  (attrs[.systemFileNumber] as? NSNumber)?.uint64Value == spec.externalRootInode,
                  let rootVolume = try? spec.root.resourceValues(forKeys: keys),
                  let appVolume = try? spec.app.resourceValues(forKeys: keys),
                  rootVolume.volumeUUIDString?.uppercased() == uuid,
                  appVolume.volumeUUIDString?.uppercased() == uuid,
                  rootVolume.volumeIsInternal == false, rootVolume.volumeIsLocal == true,
                  rootVolume.volumeIsReadOnly == false else { return nil }
        }
        return spec
    }
    static func evidence(app: URL, root: URL) -> Evidence? {
        let canonical = app.standardizedFileURL.resolvingSymlinksInPath()
        guard canonical.path == app.standardizedFileURL.path,
              let marker = readSmall(app.appendingPathComponent("Contents/Resources/LibertyLink-Version.txt")),
              let expected = readSmall(root.appendingPathComponent("NATIVE-MANIFEST")),
              matches(marker: marker, expected: expected),
              let receipt = readSmall(app.deletingLastPathComponent().appendingPathComponent("LibertyLink-Native-Receipt.txt")),
              receipt.hasPrefix(expected) else { return nil }
        let suffix = String(receipt.dropFirst(expected.count))
        guard suffix.range(of: "^MacBinarySHA256=[a-f0-9]{64}\\n$", options: .regularExpression) != nil,
              suffix.count == "MacBinarySHA256=".count + 65, suffix.last == "\n" else { return nil }
        let exe = app.appendingPathComponent("Contents/MacOS/gtaiv")
        guard exe.path == exe.resolvingSymlinksInPath().path,
              FileManager.default.isExecutableFile(atPath: exe.path),
              let identity = FileIdentity.read(exe) else { return nil }
        return Evidence(app: canonical, manifest: marker,
                        binaryDigest: String(suffix.dropFirst("MacBinarySHA256=".count).dropLast()),
                        executable: identity)
    }
    static func verifiedDigest(_ output: Data, for evidence: Evidence) -> Bool {
        let digest = String(data: output, encoding: .utf8)?.split(separator: " ").first.map(String.init)
        return digest == evidence.binaryDigest
    }
    static func stillCurrent(_ verified: Evidence, pointer: URL?, root: URL) -> Bool {
        guard pointer?.standardizedFileURL.path == verified.app.path else { return false }
        return evidence(app: verified.app, root: root) == verified
    }
}
// END MacNativeManifest

// BEGIN MacDashboardPolicy (Foundation-only launcher action policy)
enum MacHostPhase: String { case idle, verifying, verified, unverified, stopping, failed }
enum MacJoinBlock: Equatable { case busy, gameRunning, setupRequired, outdated, invalidEndpoint, invalidNickname, interfaceRequired, staleSelection, hostNotReady }

enum MacDashboardPolicy {
    static func privateIPv4(_ host: String) -> Bool {
        let parts = host.split(separator: ".", omittingEmptySubsequences: false)
        guard parts.count == 4 else { return false }
        let octets = parts.compactMap { part -> UInt8? in
            guard !part.isEmpty, part.utf8.allSatisfy({ (48...57).contains($0) }),
                  let octet = UInt8(part), String(octet) == part else { return nil }
            return octet
        }
        guard octets.count == 4 else { return false }
        let a = octets[0], b = octets[1]
        return a == 10 || a == 127 || (a == 172 && (16...31).contains(b)) ||
            (a == 192 && b == 168) || (a == 169 && b == 254) ||
            (a == 100 && (64...127).contains(b))
    }
    static func port(_ text: String) -> UInt16? {
        guard !text.isEmpty, text.utf8.allSatisfy({ (48...57).contains($0) }),
              let value = UInt16(text), value >= 1024, String(value) == text else { return nil }
        return value
    }
    static func lanName(_ text:String)->Bool {
        let bytes=Array(text.utf8)
        func alnum(_ c:UInt8)->Bool { (65...90).contains(c) || (97...122).contains(c) || (48...57).contains(c) }
        guard (1...32).contains(bytes.count),let first=bytes.first,let last=bytes.last,alnum(first),alnum(last) else{return false}
        return bytes.allSatisfy{alnum($0)||[32,45,95].contains($0)}
    }
    static func hostingPort(_ text: String) -> Bool {
        guard let number = port(text) else { return false }; return number != 27891 // discovery always binds separately
    }
    static func interface(_ ip: String) -> Bool {
        privateIPv4(ip) && !ip.hasPrefix("127.") && !ip.hasPrefix("169.254.")
    }
    static func server(ip: String, port: Int, players: Int, cap: Int, ping: Int) -> Bool {
        privateIPv4(ip) && (1024...65535).contains(port) && cap == 4 &&
            (0...cap).contains(players) && (0...5000).contains(ping)
    }
    static func joinBlock(busy: Bool, gameRunning: Bool, installed: Bool, current: Bool,
                          game: String, host: String, port: String, nicknameValid: Bool,
                          interfaceReady: Bool, stale: Bool, hostedEndpoint: String, phase: MacHostPhase) -> MacJoinBlock? {
        if busy { return .busy }
        if gameRunning { return .gameRunning }
        if !installed || game.isEmpty { return .setupRequired }
        if !current { return .outdated }
        if !privateIPv4(host) || Self.port(port) == nil { return .invalidEndpoint }
        if !nicknameValid { return .invalidNickname }
        if !interfaceReady { return .interfaceRequired }
        if stale { return .staleSelection }
        if hostedEndpoint == "\(host):\(port)" && phase != .verified { return .hostNotReady }
        return nil
    }
    static func canHost(busy: Bool, gameRunning: Bool, running: Bool, interfaceReady: Bool, bind: String, port: String, phase: MacHostPhase) -> Bool {
        !busy && !gameRunning && !running && interfaceReady && interface(bind) && hostingPort(port) && phase != .stopping
    }
}
// END MacDashboardPolicy

struct LANServer: Codable, Identifiable, Hashable {
    let ip: String; let port: Int; let players: Int; let cap: Int; let pingMs: Int
    var name:String? = nil
    var advertisedName:String? { name.flatMap { MacDashboardPolicy.lanName($0) ? $0 : nil } }
    var id: String { "\(ip):\(port)" }
}
struct LocalAddress: Codable, Identifiable, Hashable {
    let name: String; let ip: String
    var id: String { "\(name):\(ip)" }
}
struct PortDiagnostic: Decodable {
    let ok: Bool
    let latencyMs: Int64
    let error: String?
}
struct NetworkDiagnostic: Decodable {
    let protocolName: String
    let gamePort: PortDiagnostic
    let discoveryPort: PortDiagnostic
    let success: Bool
    let recommendations: [String]?
    enum CodingKeys: String, CodingKey {
        case protocolName = "protocol", gamePort, discoveryPort, success, recommendations
    }
}

@MainActor final class Installer: ObservableObject {
    @Published var game = UserDefaults.standard.string(forKey: "game") ?? ""
    @Published var host = UserDefaults.standard.string(forKey: "host") ?? "127.0.0.1" {
        didSet { if host != oldValue { selectedServer = nil; selectionNeedsConfirmation = false } }
    }
    @Published var port = UserDefaults.standard.string(forKey: "port") ?? "27890" {
        didSet { if port != oldValue { selectedServer = nil; selectionNeedsConfirmation = false } }
    }
    @Published var hostPort = UserDefaults.standard.string(forKey: "hostPort") ?? "27890"
    @Published var hostName = UserDefaults.standard.string(forKey: "hostName").flatMap{MacDashboardPolicy.lanName($0) ? $0 : nil} ?? "LibertyLink Session"
    @Published var nickname = UserDefaults.standard.string(forKey: "nickname") ?? ""
    var nicknameValid: Bool {
        guard nickname.utf8.count <= 24, nickname.first != " ", nickname.last != " " else { return false }
        return nickname.utf8.allSatisfy { (65...90).contains($0) || (97...122).contains($0) || (48...57).contains($0) || [32,45,95].contains($0) }
    }
    // Shared-world test: the fixed list the Windows launcher writes, as environment.
    static let sharedWorldSwitches = ["LLMP_SYNC_ENVIRONMENT","LLMP_SYNC_WEATHER_TEST","LLMP_SYNC_HOST_WORLD","LLMP_SYNC_AMBIENT_PEDS","LLMP_SYNC_AMBIENT_VEHICLES","LLMP_SYNC_MOVING_TRAFFIC","LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST","LLMP_SYNC_THIN_GUEST_POPULATION","LLMP_SYNC_TAKE_HOST_CARS"]
    @Published var sharedWorldTest = UserDefaults.standard.object(forKey: "sharedWorldTest") as? Bool ?? true {
        didSet { UserDefaults.standard.set(sharedWorldTest, forKey: "sharedWorldTest") }
    }
    @Published var autoResumeStory = UserDefaults.standard.object(forKey: "autoResumeStory") as? Bool ?? true {
        didSet { UserDefaults.standard.set(autoResumeStory, forKey: "autoResumeStory") }
    }
    @Published var servers: [LANServer] = []
    @Published var interfaces: [LocalAddress] = []
    @Published var scanBusy = false
    @Published private(set) var discoveryFailed = false
    @Published var selectedServer: String?
    @Published private(set) var selectionNeedsConfirmation = false
    @Published private(set) var interfacesBusy = false
    @Published private(set) var interfacesFailed = false
    @Published private(set) var hostPhase: MacHostPhase = .idle
    @Published var bind = ""
    @Published var networkMessage = "Search your local network"
    @Published var busy = false
    @Published var launching = false
    @Published var shareDiagnostics = false {
        didSet {
            guard !changingReportSetting else { return }
            if !shareDiagnostics { nativeFaultObserver?.disable(); nativeFaultObserver = nil }
            if !structuredReports.setEnabled(shareDiagnostics) {
                changingReportSetting = true; shareDiagnostics = structuredReports.enabled; changingReportSetting = false
                append("Structured report consent could not be safely persisted. Check local folder permissions.\n")
            }
            refreshStructuredReportStatus()
        }
    }
    @Published private(set) var structuredReportQueueCount = 0
    @Published private(set) var structuredReportCliAvailable = false
    private var changingReportSetting = false
    private var nativeFaultObserver: MacNativeFaultObserver?
    private let structuredReports: MacStructuredReportQueue
    private var structuredReportTimer: Timer?
    @Published var log = "Select your own GTA IV 1.0.8.0 game folder.\n"
    // Why the last native rebuild failed, in the installer's own words.
    @Published var installProblem: String?
    var installNeedsSpace: Bool { installProblem?.contains("Not enough build space") == true }
    @Published var status = "Not installed"
    private var server: Process?
    private var serverLifetime: MacRelayLifetime?
    private var gameProcess: Process?
    private var playTask: Task<Void,Never>?
    @Published private(set) var serverEndpoint = ""
    @Published private(set) var serverDisplayName = ""
    private var requestTimer: Timer?
    private var requestFile: URL?
    private var requestToken = ""
    private var requestBind = ""
    private var requestPort = ""
    private let expectedGameSHA = "3d90e7c516fa450ca002e5031e62c0f66b404590f33e6cc9793b0da4fffbfd0f"
    private let base = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Application Support/LibertyLink")
    #if LL_DASHBOARD_PREVIEW
    private var previewState: MacDashboardPreviewState?
    #endif
    init() {
        let queue = MacStructuredReportQueue(directory: FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Application Support/LibertyLink"),
            sink: MacPrivateGitHubSink(transport: MacInstalledGhTransport()))
        self.structuredReports = queue; self.shareDiagnostics = queue.enabled
        refreshStructuredReportStatus()
        // Previous port-only consent does not silently opt any installation into expanded crash telemetry.
        self.structuredReportTimer = Timer.scheduledTimer(withTimeInterval: 15, repeats: true) { [weak self] _ in
            Task { @MainActor in
                guard let self else { return }
                await self.structuredReports.tick()
                if self.shareDiagnostics && !self.structuredReports.enabled {
                    self.changingReportSetting = true; self.shareDiagnostics = false; self.changingReportSetting = false
                    self.nativeFaultObserver?.disable(); self.nativeFaultObserver = nil
                    self.append("Structured report queue disabled because local persistence failed.\n")
                }
                self.refreshStructuredReportStatus()
            }
        }
    }
    #if LL_DASHBOARD_PREVIEW
    init(preview: MacDashboardPreviewState, temporaryDirectory: URL) {
        structuredReports = MacStructuredReportQueue(directory: temporaryDirectory, sink: MacDashboardPreviewSink())
        previewState = preview
        game = preview == .setup ? "" : "/Fixture/GTAIV"
        host = "10.0.0.12"; port = "27890"; hostPort = "27890"; hostName = "Fixture Friends"; nickname = "Player"
        interfaces = [LocalAddress(name: "Virtual LAN", ip: "10.0.0.20")]
        bind = "10.0.0.20"
        servers = preview == .empty ? [] : [
            LANServer(ip: "10.0.0.12", port: 27890, players: 2, cap: 4, pingMs: 28, name:"Broker Friends"),
            LANServer(ip: "100.64.0.14", port: 27890, players: 4, cap: 4, pingMs: 76)
        ]
        if preview != .empty { selectedServer = servers.first?.id }
        status = preview == .setup ? "Native build not found" : "Matching local native build"
        networkMessage = preview == .empty ? "No current LAN servers" : "Latest scan: 2 LAN servers"
        if preview == .host {
            hostPhase = .verified; serverEndpoint = "10.0.0.20:27890"; serverDisplayName=hostName
        }
    }
    #endif
    deinit { structuredReportTimer?.invalidate(); serverLifetime?.stop() }
    private func refreshStructuredReportStatus() {
        structuredReportQueueCount = structuredReports.count
        structuredReportCliAvailable = shareDiagnostics && MacInstalledGhTransport.available
    }
    private func reportError(_ phase: MacReportPhase) {
        structuredReports.reportFailure(phase); refreshStructuredReportStatus()
    }
    private var root: URL { Bundle.main.resourceURL!.appendingPathComponent("project") }
    private var nativeApp: URL? {
        guard let raw = MacNativeManifest.readSmall(base.appendingPathComponent("native-app")),
              let spec = MacNativeManifest.resolvePointer(raw, internalRoot: base.appendingPathComponent("builds")) else { return nil }
        if spec.externalVolumeUUID != nil && MacNativeManifest.evidence(app: spec.app, root: root) == nil { return nil }
        return spec.app
    }
    var installed: Bool {
        #if LL_DASHBOARD_PREVIEW
        if let previewState { return previewState != .setup }
        #endif
        return nativeApp != nil
    }
    var currentNativeRevision: Bool {
        #if LL_DASHBOARD_PREVIEW
        if let previewState { return previewState != .setup }
        #endif
        guard let app = nativeApp else { return false }
        return MacNativeManifest.evidence(app: app, root: root) != nil
    }
    var gameRunning: Bool { gameProcess?.isRunning == true }
    var serverRunning: Bool {
        #if LL_DASHBOARD_PREVIEW
        if let previewState { return previewState == .host }
        #endif
        return server?.isRunning == true
    }
    var version: String {
        Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "0.5.0"
    }
    var interfaceReady: Bool {
        !interfacesBusy && !interfacesFailed && interfaces.contains(where: { $0.ip == bind && MacDashboardPolicy.interface($0.ip) })
    }
    var joinBlock: MacJoinBlock? {
        MacDashboardPolicy.joinBlock(busy: busy, gameRunning: gameRunning, installed: installed,
            current: currentNativeRevision, game: game, host: host, port: port,
            nicknameValid: nicknameValid, interfaceReady: interfaceReady, stale: selectionNeedsConfirmation,
            hostedEndpoint: serverEndpoint, phase: hostPhase)
    }
    var canHost: Bool {
        MacDashboardPolicy.lanName(hostName) && MacDashboardPolicy.canHost(busy: busy, gameRunning: gameRunning, running: serverRunning,
            interfaceReady: interfaceReady, bind: bind, port: hostPort, phase: hostPhase)
    }
    func confirmManualAddress() { selectedServer = nil; selectionNeedsConfirmation = false }
    var hostedAddressReady: Bool { serverRunning && hostPhase == .verified && !serverEndpoint.isEmpty }
    func useHostedAddress() {
        guard hostedAddressReady, !busy, !gameRunning else { return }
        let parts = serverEndpoint.split(separator: ":")
        guard parts.count == 2 else { return }
        host = String(parts[0]); port = String(parts[1]); selectedServer = serverEndpoint; selectionNeedsConfirmation = false; save()
    }
    func copyHostedAddress() {
        guard hostedAddressReady else { return }
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(serverEndpoint, forType: .string)
        networkMessage = "Verified LAN address copied"
    }
    func select() {
        guard !busy, !gameRunning else { return }
        let picker = NSOpenPanel()
        picker.canChooseDirectories = true
        picker.canChooseFiles = false
        picker.allowsMultipleSelection = false
        if picker.runModal() == .OK, let url = picker.url {
            let nested = url.appendingPathComponent("GTAIV")
            game = FileManager.default.fileExists(atPath: nested.appendingPathComponent("GTAIV.exe").path) ? nested.path : url.path
            save()
        }
    }
    func save() {
        UserDefaults.standard.set(game, forKey: "game")
        UserDefaults.standard.set(host, forKey: "host")
        UserDefaults.standard.set(port, forKey: "port")
        if MacDashboardPolicy.hostingPort(hostPort) { UserDefaults.standard.set(hostPort, forKey: "hostPort") }
        if MacDashboardPolicy.lanName(hostName) { UserDefaults.standard.set(hostName, forKey: "hostName") }
        if nicknameValid { UserDefaults.standard.set(nickname, forKey: "nickname") }
    }
    func append(_ text: String) {
        log += text
        if log.count > 80000 { log = String(log.suffix(60000)) }
    }
    func refresh() { status = installed ? (currentNativeRevision ? "Matching native source receipt; executable checked on LAN join" : "Older native build: rebuild before LAN play") : "Not installed" }
    func install(external: Bool = false) {
        guard !busy && !gameRunning && !game.isEmpty else { return }
        var selectedRoot: String? = nil
        if external {
            let picker = NSOpenPanel()
            picker.canChooseDirectories = true
            picker.canChooseFiles = false
            picker.canCreateDirectories = true
            picker.allowsMultipleSelection = false
            let cz = MacLanguagePreference.current() == "cs"
            picker.message = cz ? "Vyber vlastní vyhrazenou složku na externím disku APFS, mimo složku hry. Potřebuješ nejméně 6 GiB volného místa." : "Choose your own dedicated folder on an external APFS disk, separate from the game. At least 6 GiB free is required."
            guard picker.runModal() == .OK, let url = picker.url else { return }
            selectedRoot = url.path
        }
        save()
        busy = true
        installProblem = nil
        status = "Installing local native build"
        let p = Process(), pipe = Pipe()
        p.executableURL = URL(fileURLWithPath: "/bin/bash")
        p.arguments = [root.appendingPathComponent("tools/install-native-mac.sh").path, game] + (selectedRoot.map { ["--build-root", $0] } ?? [])
        p.standardOutput = pipe; p.standardError = pipe
        pipe.fileHandleForReading.readabilityHandler = { handle in
            let data = handle.availableData
            if !data.isEmpty, let text = String(data: data, encoding: .utf8) {
                Task { @MainActor in self.append(text) }
            }
        }
        p.terminationHandler = { process in
            pipe.fileHandleForReading.readabilityHandler = nil
            let code = process.terminationStatus
            Task { @MainActor in
                self.busy = false
                self.refresh()
                self.append("\nInstaller exit code: \(code)\n")
                if code != 0 {
                    let lines = self.log.split(separator: "\n").map { $0.trimmingCharacters(in: .whitespaces) }.filter {
                        !$0.isEmpty && !$0.hasPrefix("BUILD FAILED") && !$0.hasPrefix("Installer exit code") && !$0.hasPrefix("Freed ")
                    }
                    let reason = lines.last(where: { $0.contains("Not enough build space") || $0.contains("error:") || $0.contains("FAILED:") }) ?? lines.last ?? ""
                    self.installProblem = String(reason.prefix(400))
                    self.status = "Native rebuild failed"
                    self.reportError(.moduleMaintenance)
                }
            }
        }
        do { try p.run() } catch {
            reportError(.moduleMaintenance)
            busy = false; refresh(); append("\(error)\n")
        }
    }
    private func endpoint() -> Bool {
        guard MacDashboardPolicy.privateIPv4(host), MacDashboardPolicy.port(port) != nil else {
            append("Only trusted private IPv4 addresses and valid ports (1024–65535) are supported.\n")
            return false
        }
        return true
    }
    nonisolated static func query(_ executable: URL, _ args: [String]) throws -> Data {
        let p = Process(), pipe = Pipe()
        p.executableURL = executable; p.arguments = args; p.standardOutput = pipe
        p.standardError = FileHandle.nullDevice
        try p.run()
        let data = pipe.fileHandleForReading.readDataToEndOfFile()
        p.waitUntilExit()
        guard p.terminationStatus == 0 else { throw NSError(domain: "LibertyLink.Network", code: Int(p.terminationStatus)) }
        return data
    }
    func loadInterfaces() {
        guard !interfacesBusy, !busy, !gameRunning, !serverRunning else { return }
        interfacesBusy = true; interfacesFailed = false
        let exe = root.appendingPathComponent("bin/LibertyLink-Server")
        Task {
            defer { self.interfacesBusy = false }
            do {
                let data = try await Task.detached { try Self.query(exe, ["interfaces"]) }.value
                let decoded = try JSONDecoder().decode([LocalAddress].self, from: data)
                var seen = Set<String>()
                self.interfaces = decoded.filter { MacDashboardPolicy.interface($0.ip) && seen.insert($0.ip).inserted }
                if !self.interfaces.contains(where: {$0.ip == self.bind}) { self.bind = self.interfaces.first?.ip ?? "" }
                if self.interfaces.isEmpty { self.append("No eligible non-loopback LAN IPv4 interface was found.\n") }
            } catch {
                self.interfacesFailed = true; self.interfaces = []; self.bind = ""
                self.reportError(.networkDiscovery); self.append("Interface detection failed: \(error)\n")
            }
        }
    }
    func discover() {
        guard !scanBusy, !busy, !gameRunning else { return }
        scanBusy = true; discoveryFailed = false
        if selectedServer != nil { selectionNeedsConfirmation = true }
        servers = []; selectedServer = nil
        networkMessage = "Scanning LAN…"
        let exe = root.appendingPathComponent("bin/LibertyLink-Server")
        // Invalid direct-entry fields must never prevent a broadcast LAN scan.
        let target = MacDashboardPolicy.privateIPv4(host) ? host : ""
        let args = target.isEmpty ? ["discover"] : ["discover", "--target", target]
        Task {
            defer { self.scanBusy = false }
            do {
                let data = try await Task.detached { try Self.query(exe, args) }.value
                let decoded = try JSONDecoder().decode([LANServer].self, from: data)
                var seen = Set<String>()
                self.servers = decoded.filter { MacDashboardPolicy.server(ip: $0.ip, port: $0.port, players: $0.players, cap: $0.cap, ping: $0.pingMs) && seen.insert($0.id).inserted }
                if !self.busy && !self.gameRunning {
                    self.networkMessage = self.servers.isEmpty ? "No reachable server found. Check firewall or virtual LAN." : "\(self.servers.count) reachable LAN server(s)"
                }
            } catch {
                self.discoveryFailed = true; self.servers = []; self.selectedServer = nil
                self.reportError(.networkDiscovery)
                if !self.busy && !self.gameRunning { self.networkMessage = "LAN scan failed — retry or use direct connect" }
                self.append("\(error)\n")
            }
        }
    }
    func choose(_ server: LANServer) {
        guard !scanBusy, !busy, !gameRunning,
              let current = servers.first(where: { $0.id == server.id }), current == server,
              current.players < current.cap else { return }
        host = current.ip; port = String(current.port); selectedServer = current.id; selectionNeedsConfirmation = false; save()
    }
    func startServer() {
        guard canHost else {
            append("Choose a valid LAN display name, eligible local IPv4 interface and hosting port.\n")
            return
        }
        // Hosting does not overwrite the user's independently chosen remote endpoint.
        save()
        startServerAt(bind, hostPort)
    }
    private func startServerAt(_ ip: String, _ port: String) {
        guard MacDashboardPolicy.lanName(hostName), MacDashboardPolicy.interface(ip), MacDashboardPolicy.hostingPort(port),
              interfaces.contains(where: {$0.ip == ip}), hostPhase != .stopping else {
            append("Host LAN requires an eligible selected non-loopback interface and valid port.\n")
            return
        }
        let address = "\(ip):\(port)"
        let displayName=hostName
        if serverRunning {
            if serverEndpoint != address { append("Another local server is already running at \(serverEndpoint).\n") }
            return
        }
        // A former relay may have exited just before its callback is delivered.
        // Complete its identity-guarded cleanup before publishing a new attempt.
        if let former = server { finishServer(former, code: former.terminationStatus) }
        serverLifetime?.stop(); serverLifetime = nil
        let p = Process(), pipe = Pipe()
        p.executableURL = root.appendingPathComponent("bin/LibertyLink-Server")
        p.arguments = ["--bind", ip, "--port", port, "--parent-pipe", "--name", displayName]
        p.standardOutput = pipe; p.standardError = pipe
        pipe.fileHandleForReading.readabilityHandler = { handle in
            let data = handle.availableData
            if let text = String(data: data, encoding: .utf8), !text.isEmpty { Task { @MainActor [weak self] in self?.append(text) } }
        }
        p.terminationHandler = { [weak self] process in
            pipe.fileHandleForReading.readabilityHandler = nil
            let code = process.terminationStatus
            Task { @MainActor in
                self?.finishServer(process, code: code)
            }
        }
        do {
            let lifetime = try MacRelayLifetime(process: p)
            serverLifetime = lifetime
            try p.run(); server = p; serverEndpoint = address; serverDisplayName=displayName; hostPhase = .verifying
            objectWillChange.send()
            if !busy && !scanBusy && !gameRunning { networkMessage = "Host started; verifying both UDP ports…" }
            Task { await self.verifyServer(ip, port, instance: p) }
        } catch {
            pipe.fileHandleForReading.readabilityHandler = nil
            serverLifetime?.stop(); serverLifetime = nil
            hostPhase = .failed; serverEndpoint = ""; serverDisplayName=""
            reportError(.relayVerification); append("Server failed: \(error)\n")
        }
    }
    private func finishServer(_ process: Process, code: Int32) {
        guard server === process else { return }
        serverLifetime?.stop(); serverLifetime = nil
        let stopped = serverEndpoint
        let deliberate = hostPhase == .stopping
        server = nil; serverEndpoint = ""; serverDisplayName=""
        hostPhase = deliberate || code == 0 ? .idle : .failed
        if selectedServer == stopped { selectedServer = nil; selectionNeedsConfirmation = true }
        servers.removeAll { $0.id == stopped }
        append("Server stopped (\(code)).\n")
        if !busy && !scanBusy && !gameRunning { networkMessage = "Local relay stopped" }
        objectWillChange.send()
    }
    func retryHostVerification() {
        guard !busy, let server, server.isRunning, hostPhase == .unverified else { return }
        let parts = serverEndpoint.split(separator:":")
        guard parts.count == 2 else { return }
        hostPhase = .verifying
        Task { await self.verifyServer(String(parts[0]), String(parts[1]), instance: server) }
    }
    func stopServer() {
        guard let server, server.isRunning, hostPhase != .stopping else { return }
        hostPhase = .stopping
        // Only the relay reads this pipe. Never signal the game process.
        serverLifetime?.stop()
        append("Stopping local relay; releasing both UDP ports…\n")
        if !busy && !scanBusy && !gameRunning { networkMessage = "Stopping local relay…" }
    }
    private func clearGameRequest() {
        requestTimer?.invalidate(); requestTimer = nil
        if let f = requestFile { try? FileManager.default.removeItem(at: f) }
        requestFile = nil; requestToken = ""
    }
    private func pollGameRequest() {
        guard let file = requestFile, FileManager.default.fileExists(atPath:file.path) else { return }
        do {
            let data = try Data(contentsOf:file)
            try FileManager.default.removeItem(at:file)
            guard data.count <= 512, let text = String(data:data,encoding:.utf8) else { return }
            let lines = text.split(separator:"\n",omittingEmptySubsequences:false)
            guard lines.count >= 2, lines[0] == requestToken else { return }
            switch lines[1] {
            case "host": startServerAt(requestBind,requestPort); append("Game menu requested local hosting.\n")
            case "stop": stopServer(); append("Game menu requested stopping the server.\n")
            case "copy":
                guard lines.count >= 3 else { return }
                let ep = lines[2].split(separator:":")
                guard ep.count == 2, let p = UInt16(ep[1]), p >= 1024 else { return }
                let parts = ep[0].split(separator:".",omittingEmptySubsequences:false)
                guard parts.count == 4, parts.allSatisfy({UInt8($0) != nil}) else { return }
                NSPasteboard.general.clearContents()
                NSPasteboard.general.setString(String(lines[2]),forType:.string)
                append("Invite address copied.\n")
            default: break
            }
        } catch { append("Game menu request: \(error)\n") }
    }
    private func runDiagnostics(_ ip: String, _ port: String, timeoutMS: Int = 1200) async throws -> NetworkDiagnostic {
        let exe = root.appendingPathComponent("bin/LibertyLink-Server")
        let args = ["diagnose", "--target", ip, "--port", port, "--discovery-port", "27891", "--timeout-ms", String(timeoutMS)]
        let data = try await Task.detached { try Self.query(exe, args) }.value
        return try JSONDecoder().decode(NetworkDiagnostic.self, from: data)
    }
    private func showDiagnostics(_ report: NetworkDiagnostic) {
        append("Protocol: \(report.protocolName)\n")
        append("UDP 27890: \(report.gamePort.ok ? "PASS" : "FAIL")\(report.gamePort.ok ? " — \(report.gamePort.latencyMs) ms" : " — \(report.gamePort.error ?? "unknown error")")\n")
        append("UDP 27891: \(report.discoveryPort.ok ? "PASS" : "FAIL")\(report.discoveryPort.ok ? " — \(report.discoveryPort.latencyMs) ms" : " — \(report.discoveryPort.error ?? "unknown error")")\n")
        for item in report.recommendations ?? [] { append("Repair: \(item)\n") }
    }
    private func verifyServer(_ ip: String, _ port: String, instance: Process) async {
        for attempt in 1...3 {
            guard server === instance, instance.isRunning, hostPhase == .verifying else { return }
            do {
                let report = try await runDiagnostics(ip, port, timeoutMS: 500)
                guard server === instance, instance.isRunning, hostPhase == .verifying else { return }
                showDiagnostics(report)
                if report.success && report.protocolName == "LLN3" {
                    hostPhase = .verified
                    if !busy && !scanBusy && !gameRunning { networkMessage = "Host verified — LLN3 / both UDP ports reachable" }
                    return
                }
            } catch {
                guard server === instance, instance.isRunning, hostPhase == .verifying else { return }
                append("Host verification attempt \(attempt): \(error)\n")
            }
            if attempt < 3 { try? await Task.sleep(nanoseconds: 300_000_000) }
        }
        guard server === instance, instance.isRunning, hostPhase == .verifying else { return }
        reportError(.relayVerification); hostPhase = .unverified
        if !busy && !scanBusy && !gameRunning { networkMessage = "Host started, but UDP verification failed. Check Diagnostics." }
    }
    func play(offline: Bool = false) {
        guard !busy && !gameRunning, let app = nativeApp, !game.isEmpty else { return }
        if !offline && (!endpoint() || joinBlock != nil) { networkMessage = "LAN join prerequisites not met"; return }
        guard nicknameValid else { networkMessage = "Nickname: use up to 24 ASCII letters, digits, spaces, - or _."; return }
        let launchGame = game, launchHost = host, launchPort = port, launchNickname = nickname
        let launchLanguage = MacLanguagePreference.current()
        let launchBind = bind, launchAutoResume = autoResumeStory, launchSharedWorld = sharedWorldTest
        let externalNative = app.path.hasPrefix("/Volumes/")
        let intendedEndpoint = "\(launchHost):\(launchPort)"
        let intendedHostRelay = !offline && serverEndpoint == intendedEndpoint ? server : nil
        if intendedHostRelay != nil && !hostedAddressReady {
            networkMessage = "Local relay is no longer verified; retry join"; return
        }
        busy = true
        launching = true
        networkMessage = offline ? "Launching offline diagnostic…" : "Checking game, mod and both UDP ports…"
        playTask = Task { [self] in
            defer { self.busy = false; self.launching = false; self.playTask = nil }
            var reportPhase: MacReportPhase = offline ? .gameLaunch : .preflight
            do {
                var verifiedNative: MacNativeManifest.Evidence?
                var preparedSave: MacSaveProtection.Prepared?
                let preparedRole: MacSaveProtection.Role = intendedHostRelay == nil ? .guest : .host
                if !offline || externalNative {
                    let executable = URL(fileURLWithPath: launchGame).appendingPathComponent("GTAIV.exe")
                    guard FileManager.default.fileExists(atPath: executable.path) else {
                        throw NSError(domain: "LibertyLink.Install", code: 1, userInfo: [NSLocalizedDescriptionKey: "GTAIV.exe was not found in the selected game folder."])
                    }
                    let digestData = try await Task.detached { try Self.query(URL(fileURLWithPath: "/usr/bin/shasum"), ["-a", "256", executable.path]) }.value
                    try Task.checkCancellation()
                    let digest = String(data: digestData, encoding: .utf8)?.split(separator: " ").first.map(String.init) ?? ""
                    guard digest == self.expectedGameSHA else {
                        throw NSError(domain: "LibertyLink.Install", code: 2, userInfo: [NSLocalizedDescriptionKey: "Unsupported or modified GTA IV executable. This native build requires the verified 1.0.8.0 executable."])
                    }
                    guard let witness = MacNativeManifest.evidence(app: app, root: self.root),
                          MacNativeManifest.stillCurrent(witness, pointer: self.nativeApp, root: self.root) else {
                        throw NSError(domain: "LibertyLink.Install", code: 3, userInfo: [NSLocalizedDescriptionKey: "The installed native build is outdated. Rebuild Liberty Pro Max from Game setup before joining."])
                    }
                    let nativeDigest = try await Task.detached {
                        try Self.query(URL(fileURLWithPath: "/usr/bin/shasum"), ["-a", "256", app.appendingPathComponent("Contents/MacOS/gtaiv").path])
                    }.value
                    try Task.checkCancellation()
                    guard MacNativeManifest.verifiedDigest(nativeDigest, for: witness),
                          MacNativeManifest.stillCurrent(witness, pointer: self.nativeApp, root: self.root) else {
                        throw NSError(domain: "LibertyLink.Install", code: 5, userInfo: [NSLocalizedDescriptionKey: "The native executable differs from its local build receipt. Rebuild before LAN play."])
                    }
                    verifiedNative = witness
                }
                if !offline {
                    let report = try await self.runDiagnostics(launchHost, launchPort)
                    try Task.checkCancellation()
                    self.showDiagnostics(report)
                    guard report.success && report.protocolName == "LLN3" else {
                        self.reportError(.preflight)
                        self.networkMessage = "Preflight failed — game was not started"
                        self.append("PLAY cancelled. Fix the reported UDP/protocol problem and retry.\n")
                        return
                    }
                    self.networkMessage = "Preflight passed — launching and waiting for the playable story world…"
                }
                if !self.currentNativeRevision { self.append("Older native build: use Game setup → Rebuild native game before LAN play. Offline play remains available.\n") }
                reportPhase = .gameLaunch
                self.save()
                let p = Process(), pipe = Pipe()
                p.executableURL = app.appendingPathComponent("Contents/MacOS/gtaiv")
                p.arguments = ["--no-launcher", "--game-dir", launchGame]
                var env = try MacSaveProtection.ordinaryGameEnvironment(ProcessInfo.processInfo.environment)
                env["LLMP_NICKNAME"] = launchNickname
                env["GTAIV_TRAINER"] = "1"
                // --no-launcher skips Liberty Pro Max's renderer selection.
                // Its native Metal path preserves destination alpha for the round radar.
                env = MacLanguagePreference.gameEnvironment(env, language: launchLanguage)
                if env["GTAIV_GFX"] == nil { env["GTAIV_GFX"] = "metal" }
                if offline {
                    for key in ["LLMP_NATIVE_HOST","LLMP_NATIVE_PORT","LLMP_NATIVE_VEHICLES","LLMP_AUTO_JOIN","LLMP_LOCAL_BIND","LLMP_MENU_REQUEST","LLMP_MENU_TOKEN"] { env.removeValue(forKey: key) }
                } else {
                    reportPhase = .preflight
                    guard let localBind = self.interfaces.first(where: {$0.ip == launchBind})?.ip else {
                        throw NSError(domain: "LibertyLink.Network", code: 4, userInfo: [NSLocalizedDescriptionKey: "No eligible local IPv4 interface is selected. Refresh interfaces and try again."])
                    }
                    guard let witness = verifiedNative,
                          MacNativeManifest.stillCurrent(witness, pointer: self.nativeApp, root: self.root) else {
                        throw NSError(domain: "LibertyLink.Install", code: 6, userInfo: [NSLocalizedDescriptionKey: "The native installation changed during LAN preflight. Retry after rebuilding."])
                    }
                    reportPhase = .saveSnapshot
                    // Only the relay launched by this app can opt into the primary profile.
                    // A guest receives an isolated copy of local saves, never the host save.
                    if let relay = intendedHostRelay {
                        guard self.server === relay, relay.isRunning, self.hostPhase == .verified,
                              self.serverEndpoint == intendedEndpoint else {
                            throw NSError(domain: "LibertyLink.Network", code: 5, userInfo: [NSLocalizedDescriptionKey: "The selected local relay changed; retry join before using the host profile."])
                        }
                    }
                    let sourceDataHome = try MacSaveProtection.dataHome(environment: env, home: FileManager.default.homeDirectoryForCurrentUser)
                    let protectionRoot = self.base
                    let protected = try await Task.detached {
                        try MacSaveProtection.prepare(role: preparedRole, sourceDataHome: sourceDataHome, protectionRoot: protectionRoot)
                    }.value
                    try Task.checkCancellation()
                    preparedSave = protected
                    if let isolated = protected.dataHome {
                        env["XDG_DATA_HOME"] = isolated.path
                        self.append("Guest session: \(protected.slots) local save slots copied; primary profile stays separate. Hosting from the game menu in this session keeps progress in its isolated copy.\n")
                    } else if protected.backup != nil {
                        self.append("Host session: \(protected.slots) save slots backed up and verified locally.\n")
                    } else { self.append("Host session: no existing save slots to back up.\n") }
                    reportPhase = .gameLaunch
                    env["LLMP_NATIVE_HOST"] = launchHost
                    env["LLMP_NATIVE_PORT"] = launchPort
                    env["LLMP_NATIVE_VEHICLES"] = "1"
                    env["LLMP_AUTO_JOIN"] = "1"
                    if launchSharedWorld { for name in Self.sharedWorldSwitches { env[name] = "1" } }
                    // The native --no-launcher path does not otherwise continue the latest save.
                    // If there is no save, the game keeps its normal story chooser.
                    env["GTAIV_CONTINUE"] = launchAutoResume ? "1" : "0"
                    if launchAutoResume { env["GTAIV_SKIP_INTRO"] = "1" }
                    self.clearGameRequest()
                    let token = UUID().uuidString.replacingOccurrences(of:"-",with:"").lowercased()
                    let file = self.base.appendingPathComponent("menu-request-\(token).txt")
                    self.requestFile=file;self.requestToken=token;self.requestBind=localBind;self.requestPort=launchPort
                    env["LLMP_LOCAL_BIND"]=localBind;env["LLMP_MENU_REQUEST"]=file.path;env["LLMP_MENU_TOKEN"]=token
                    self.requestTimer=Timer.scheduledTimer(withTimeInterval:0.5,repeats:true){[weak self] _ in
                        Task { @MainActor in self?.pollGameRequest() }
                    }
                }
                env["GTAIV_SAVE_SYNC"] = "0"
                env["GTAIV_ACHIEVEMENTS"] = "0"
                env["GTAIV_STEAM_ACHIEVEMENTS"] = "0"
                p.environment = env
                p.standardOutput = pipe; p.standardError = pipe
                let faultObserver = self.shareDiagnostics ? MacNativeFaultObserver() : nil
                self.nativeFaultObserver = faultObserver
                pipe.fileHandleForReading.readabilityHandler = { handle in
                    let data = handle.availableData
                    faultObserver?.consume(data)
                    if let text = String(data: data, encoding: .utf8), !text.isEmpty { Task { @MainActor in self.append(text) } }
                }
                p.terminationHandler = { process in
                    pipe.fileHandleForReading.readabilityHandler = nil
                    let code = process.terminationStatus
                    let observed = MacReportEvent.nativeTermination(reason: process.terminationReason, status: code,
                        guestMemorySigbus: faultObserver?.observedGuestMemorySigbus == true)
                    Task { @MainActor in
                        guard self.gameProcess === process else { return }
                        self.gameProcess = nil; self.clearGameRequest(); self.nativeFaultObserver = nil
                        self.networkMessage = "Game process exited"
                        if let observed { self.structuredReports.enqueue(observed); self.refreshStructuredReportStatus() }
                        self.append(process.terminationReason == .uncaughtSignal ? "Game ended by signal \(code).\n" : "Game exited (\(code)).\n"); self.objectWillChange.send()
                    }
                }
                try Task.checkCancellation()
                if !offline || externalNative {
                    guard let witness = verifiedNative,
                          MacNativeManifest.stillCurrent(witness, pointer: self.nativeApp, root: self.root) else {
                        throw NSError(domain: "LibertyLink.Install", code: 6, userInfo: [NSLocalizedDescriptionKey: "The native installation changed during LAN preflight. Retry after rebuilding."])
                    }
                }
                if !offline {
                    guard let preparedSave, let processEnvironment = p.environment else {
                        throw NSError(domain: "LibertyLink.SaveProtection", code: 2, userInfo: [NSLocalizedDescriptionKey: "Save preparation missing; launch refused."])
                    }
                    reportPhase = .saveSnapshot
                    try MacSaveProtection.validateLaunch(preparedSave, role: preparedRole, environment: processEnvironment,
                                                         home: FileManager.default.homeDirectoryForCurrentUser)
                    if let relay = intendedHostRelay {
                        guard self.server === relay, relay.isRunning, self.hostPhase == .verified,
                              self.serverEndpoint == intendedEndpoint else {
                            throw NSError(domain: "LibertyLink.Network", code: 5, userInfo: [NSLocalizedDescriptionKey: "The selected local relay changed; launch cancelled to protect the host profile."])
                        }
                    }
                    reportPhase = .gameLaunch
                }
                try p.run()
                self.gameProcess = p
                self.networkMessage = offline ? "Game process running (offline diagnostic)" : "Game started — in-game join is not yet confirmed"
                self.objectWillChange.send()
                self.append(offline ? "Offline game requested.\n" : "Preflight passed. LibertyLink will auto-join after the playable story world is stable. F10 opens multiplayer; F4 opens the native trainer.\n")
            } catch is CancellationError {
                self.clearGameRequest()
                self.networkMessage = "Join attempt cancelled"
                self.append("Join attempt cancelled before the game started.\n")
            } catch {
                self.clearGameRequest()
                self.nativeFaultObserver?.disable(); self.nativeFaultObserver = nil
                self.reportError(reportPhase)
                self.networkMessage = "Launch/preflight failed"
                self.append("Launch cancelled: \(error.localizedDescription)\n")
            }
        }
    }
    func cancelPlay() {
        guard launching else { return }
        playTask?.cancel()
        clearGameRequest()
        networkMessage = "Cancelling join attempt…"
        append("Cancellation requested; no new game process will be started.\n")
    }
    func openDiagnostics() {
        try? FileManager.default.createDirectory(at: base, withIntermediateDirectories: true)
        let target = base.appendingPathComponent("diagnostics.txt")
        do { try log.write(to: target, atomically: true, encoding: .utf8); NSWorkspace.shared.activateFileViewerSelecting([target]) }
        catch { append("\(error)\n") }
    }
}

#if LL_DASHBOARD_PREVIEW
enum MacDashboardPreviewState: String { case ready, setup, empty, host }
private struct MacDashboardPreviewSink: MacReportSink {
    func send(_ event: MacReportEvent) async -> MacSinkResult { .blocked }
}
#endif
#if !LL_DASHBOARD_PREVIEW
@main struct LibertyLinkApp: App {
    var body: some Scene {
        WindowGroup { LibertyLinkDashboard().preferredColorScheme(.dark) }
            .windowResizability(.contentMinSize)
    }
}

#endif
