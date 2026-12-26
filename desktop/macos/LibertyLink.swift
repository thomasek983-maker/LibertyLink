// SPDX-License-Identifier: GPL-3.0-only
import SwiftUI
import AppKit
import Foundation

// BEGIN MacNativeManifest (Foundation-only, compiled by version fixture)
enum MacNativeManifest {
    static func matches(marker: String, expected: String) -> Bool {
        let lines = expected.split(whereSeparator: { $0.isNewline }).map(String.init)
        guard lines.count == 4, lines[0].range(of: "^LibertyLink=[0-9]+\\.[0-9]+\\.[0-9]+$", options: .regularExpression) != nil,
              lines[1] == "Protocol=LLN3", lines[2].range(of: "^AdapterRevision=[A-Za-z0-9._-]{1,80}$", options: .regularExpression) != nil,
              lines[3].range(of: "^MacAdapterSHA256=[a-f0-9]{64}$", options: .regularExpression) != nil else { return false }
        return marker == expected && expected == lines.joined(separator:"\n") + "\n"
    }
}
// END MacNativeManifest

struct LANServer: Codable, Identifiable, Hashable {
    let ip: String; let port: Int; let players: Int; let cap: Int; let pingMs: Int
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
    @Published var host = UserDefaults.standard.string(forKey: "host") ?? "127.0.0.1"
    @Published var port = UserDefaults.standard.string(forKey: "port") ?? "27890"
    @Published var nickname = UserDefaults.standard.string(forKey: "nickname") ?? ""
    var nicknameValid: Bool {
        guard nickname.utf8.count <= 24, nickname.first != " ", nickname.last != " " else { return false }
        return nickname.utf8.allSatisfy { (65...90).contains($0) || (97...122).contains($0) || (48...57).contains($0) || [32,45,95].contains($0) }
    }
    @Published var autoResumeStory = UserDefaults.standard.object(forKey: "autoResumeStory") as? Bool ?? true {
        didSet { UserDefaults.standard.set(autoResumeStory, forKey: "autoResumeStory") }
    }
    @Published var servers: [LANServer] = []
    @Published var interfaces: [LocalAddress] = []
    @Published var scanBusy = false
    @Published private(set) var discoveryFailed = false
    @Published var selectedServer: String?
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
    @Published var status = "Not installed"
    private var server: Process?
    private var gameProcess: Process?
    private var playTask: Task<Void,Never>?
    private var serverEndpoint = ""
    private var requestTimer: Timer?
    private var requestFile: URL?
    private var requestToken = ""
    private var requestBind = ""
    private var requestPort = ""
    private let expectedGameSHA = "3d90e7c516fa450ca002e5031e62c0f66b404590f33e6cc9793b0da4fffbfd0f"
    private let base = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Application Support/LibertyLink")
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
    deinit { structuredReportTimer?.invalidate() }
    private func refreshStructuredReportStatus() {
        structuredReportQueueCount = structuredReports.count
        structuredReportCliAvailable = shareDiagnostics && MacInstalledGhTransport.available
    }
    private func reportError(_ phase: MacReportPhase) {
        structuredReports.reportFailure(phase); refreshStructuredReportStatus()
    }
    private var root: URL { Bundle.main.resourceURL!.appendingPathComponent("project") }
    private var nativeApp: URL? {
        guard let raw = try? String(contentsOf: base.appendingPathComponent("native-app"), encoding: .utf8) else { return nil }
        let path = raw.trimmingCharacters(in: .newlines)
        let url = URL(fileURLWithPath: path).standardizedFileURL
        guard url.path.hasPrefix(base.appendingPathComponent("builds").path + "/"),
              FileManager.default.isExecutableFile(atPath: url.appendingPathComponent("Contents/MacOS/gtaiv").path) else { return nil }
        return url
    }
    var installed: Bool { nativeApp != nil }
    var currentNativeRevision: Bool {
        guard let app = nativeApp, let marker = try? String(contentsOf: app.appendingPathComponent("Contents/Resources/LibertyLink-Version.txt"), encoding: .utf8) else { return false }
        guard let expected = try? String(contentsOf: root.appendingPathComponent("NATIVE-MANIFEST"), encoding: .utf8) else { return false }
        return MacNativeManifest.matches(marker: marker, expected: expected)
    }
    var gameRunning: Bool { gameProcess?.isRunning == true }
    var serverRunning: Bool { server?.isRunning == true }
    func select() {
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
        if nicknameValid { UserDefaults.standard.set(nickname, forKey: "nickname") }
    }
    func append(_ text: String) {
        log += text
        if log.count > 80000 { log = String(log.suffix(60000)) }
    }
    func refresh() { status = installed ? (currentNativeRevision ? "Matching local native build present" : "Older native build: rebuild before LAN play") : "Not installed" }
    func install() {
        guard !busy && !gameRunning && !game.isEmpty else { return }
        save()
        busy = true
        status = "Installing local native build"
        let p = Process(), pipe = Pipe()
        p.executableURL = URL(fileURLWithPath: "/bin/bash")
        p.arguments = [root.appendingPathComponent("tools/install-native-mac.sh").path, game]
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
                if code != 0 { self.reportError(.moduleMaintenance) }
            }
        }
        do { try p.run() } catch {
            reportError(.moduleMaintenance)
            busy = false; refresh(); append("\(error)\n")
        }
    }
    private func endpoint() -> Bool {
        let parts = host.split(separator: ".", omittingEmptySubsequences: false)
        guard parts.count == 4, let n = UInt16(port), n >= 1024 else { append("Invalid IPv4 address or port.\n"); return false }
        let ip = parts.compactMap { UInt8($0) }
        guard ip.count == 4 else { append("Invalid IPv4 address.\n"); return false }
        if ip[0] == 10 || ip[0] == 127 || (ip[0] == 172 && (16...31).contains(ip[1])) ||
            (ip[0] == 192 && ip[1] == 168) || (ip[0] == 169 && ip[1] == 254) ||
            (ip[0] == 100 && (64...127).contains(ip[1])) { return true }
        append("Only trusted LAN/private IPv4 networks are supported.\n")
        return false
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
        let exe = root.appendingPathComponent("bin/LibertyLink-Server")
        Task {
            do {
                let data = try await Task.detached { try Self.query(exe, ["interfaces"]) }.value
                self.interfaces = try JSONDecoder().decode([LocalAddress].self, from: data)
                if !self.interfaces.contains(where: {$0.ip == self.bind}) { self.bind = self.interfaces.first?.ip ?? "" }
                if self.interfaces.isEmpty { self.append("No eligible non-loopback LAN IPv4 interface was found.\n") }
            } catch { self.reportError(.networkDiscovery); self.append("Interface detection failed: \(error)\n") }
        }
    }
    func discover() {
        guard !scanBusy else { return }
        scanBusy = true; discoveryFailed = false; servers = []; selectedServer = nil
        networkMessage = "Scanning LAN…"
        let exe = root.appendingPathComponent("bin/LibertyLink-Server")
        let target = host
        Task {
            defer { self.scanBusy = false }
            do {
                let data = try await Task.detached { try Self.query(exe, ["discover", "--target", target]) }.value
                self.servers = try JSONDecoder().decode([LANServer].self, from: data)
                self.networkMessage = self.servers.isEmpty ? "No reachable server found. Check firewall or virtual LAN." : "\(self.servers.count) reachable LAN server(s)"
            } catch { self.discoveryFailed = true; self.servers = []; self.selectedServer = nil
                self.reportError(.networkDiscovery); self.networkMessage = "Scan failed — check host address"; self.append("\(error)\n") }
        }
    }
    func choose(_ server: LANServer, join: Bool = false) {
        host = server.ip; port = String(server.port); selectedServer = server.id; save()
        if join { play() }
    }
    func startServer() {
        guard interfaces.contains(where: {$0.ip == bind}), bind != "127.0.0.1" else {
            append("Choose an eligible local IPv4 interface before hosting; loopback is not a LAN address.\n")
            return
        }
        host = bind
        guard endpoint() else { return }
        save()
        startServerAt(host, port)
    }
    private func startServerAt(_ ip: String, _ port: String) {
        guard ip != "127.0.0.1", interfaces.contains(where: {$0.ip == ip}) else {
            append("Host LAN requires a selected non-loopback local IPv4 interface.\n")
            return
        }
        let address = "\(ip):\(port)"
        if serverRunning {
            if serverEndpoint != address { append("Another local server is already running at \(serverEndpoint).\n") }
            return
        }
        let p = Process(), pipe = Pipe()
        p.executableURL = root.appendingPathComponent("bin/LibertyLink-Server")
        p.arguments = ["--bind", ip, "--port", port]
        p.standardOutput = pipe; p.standardError = pipe
        pipe.fileHandleForReading.readabilityHandler = { handle in
            let data = handle.availableData
            if let text = String(data: data, encoding: .utf8), !text.isEmpty { Task { @MainActor in self.append(text) } }
        }
        p.terminationHandler = { process in
            pipe.fileHandleForReading.readabilityHandler = nil
            let code = process.terminationStatus
            Task { @MainActor in self.server = nil; self.append("Server stopped (\(code)).\n"); self.objectWillChange.send() }
        }
        do {
            try p.run(); server = p; serverEndpoint = address; objectWillChange.send(); discover()
            networkMessage = "Host started; verifying both UDP ports…"
            Task { await self.verifyServer(ip, port) }
        } catch { reportError(.relayVerification); append("Server failed: \(error)\n") }
    }
    func stopServer() { server?.terminate() }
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
    private func verifyServer(_ ip: String, _ port: String) async {
        for attempt in 1...3 {
            do {
                let report = try await runDiagnostics(ip, port, timeoutMS: 500)
                showDiagnostics(report)
                if report.success && report.protocolName == "LLN3" {
                    networkMessage = "Host verified — LLN3 / both UDP ports reachable"
                    return
                }
            } catch { append("Host verification attempt \(attempt): \(error)\n") }
            if attempt < 3 { try? await Task.sleep(nanoseconds: 300_000_000) }
        }
        reportError(.relayVerification)
        networkMessage = "Host started, but UDP verification failed. Check Diagnostics."
    }
    func play(offline: Bool = false) {
        guard !busy && !gameRunning, let app = nativeApp, !game.isEmpty else { return }
        if !offline && !endpoint() { return }
        guard nicknameValid else { networkMessage = "Nickname: use up to 24 ASCII letters, digits, spaces, - or _."; return }
        busy = true
        launching = true
        networkMessage = offline ? "Launching offline diagnostic…" : "Checking game, mod and both UDP ports…"
        playTask = Task { [self] in
            defer { self.busy = false; self.launching = false; self.playTask = nil }
            var reportPhase: MacReportPhase = offline ? .gameLaunch : .preflight
            do {
                if !offline {
                    let executable = URL(fileURLWithPath: self.game).appendingPathComponent("GTAIV.exe")
                    guard FileManager.default.fileExists(atPath: executable.path) else {
                        throw NSError(domain: "LibertyLink.Install", code: 1, userInfo: [NSLocalizedDescriptionKey: "GTAIV.exe was not found in the selected game folder."])
                    }
                    let digestData = try await Task.detached { try Self.query(URL(fileURLWithPath: "/usr/bin/shasum"), ["-a", "256", executable.path]) }.value
                    try Task.checkCancellation()
                    let digest = String(data: digestData, encoding: .utf8)?.split(separator: " ").first.map(String.init) ?? ""
                    guard digest == self.expectedGameSHA else {
                        throw NSError(domain: "LibertyLink.Install", code: 2, userInfo: [NSLocalizedDescriptionKey: "Unsupported or modified GTA IV executable. This native build requires the verified 1.0.8.0 executable."])
                    }
                    guard self.currentNativeRevision else {
                        throw NSError(domain: "LibertyLink.Install", code: 3, userInfo: [NSLocalizedDescriptionKey: "The installed native build is outdated. Rebuild Liberty Pro Max from Game setup before joining."])
                    }
                    let report = try await self.runDiagnostics(self.host, self.port)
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
                p.arguments = ["--no-launcher", "--game-dir", self.game]
                var env = ProcessInfo.processInfo.environment
                env["LLMP_NICKNAME"] = self.nickname
                env["GTAIV_TRAINER"] = "1"
                // --no-launcher skips Liberty Pro Max's renderer selection.
                // Its native Metal path preserves destination alpha for the round radar.
                env["LLMP_UI_LANGUAGE"] = UserDefaults.standard.string(forKey:"LLMP_UI_LANGUAGE") ?? (Locale.current.language.languageCode?.identifier == "cs" ? "cs" : "en")
                if env["GTAIV_GFX"] == nil { env["GTAIV_GFX"] = "metal" }
                if offline {
                    for key in ["LLMP_NATIVE_HOST","LLMP_NATIVE_PORT","LLMP_NATIVE_VEHICLES","LLMP_AUTO_JOIN","LLMP_LOCAL_BIND","LLMP_MENU_REQUEST","LLMP_MENU_TOKEN"] { env.removeValue(forKey: key) }
                } else {
                    reportPhase = .preflight
                    guard let localBind = self.interfaces.first(where: {$0.ip == self.bind})?.ip else {
                        throw NSError(domain: "LibertyLink.Network", code: 4, userInfo: [NSLocalizedDescriptionKey: "No eligible local IPv4 interface is selected. Refresh interfaces and try again."])
                    }
                    reportPhase = .saveSnapshot
                    // Only the relay launched by this app can opt into the primary profile.
                    // A guest receives an isolated copy of local saves, never the host save.
                    let role: MacSaveProtection.Role = self.serverRunning && self.serverEndpoint == "\(self.host):\(self.port)" ? .host : .guest
                    let sourceDataHome = try MacSaveProtection.dataHome(environment: env, home: FileManager.default.homeDirectoryForCurrentUser)
                    let protectionRoot = self.base
                    let protected = try await Task.detached {
                        try MacSaveProtection.prepare(role: role, sourceDataHome: sourceDataHome, protectionRoot: protectionRoot)
                    }.value
                    try Task.checkCancellation()
                    if let isolated = protected.dataHome {
                        env["XDG_DATA_HOME"] = isolated.path
                        self.append("Guest session: \(protected.slots) local save slots copied; primary profile stays separate. Hosting from the game menu in this session keeps progress in its isolated copy.\n")
                    } else if protected.backup != nil {
                        self.append("Host session: \(protected.slots) save slots backed up and verified locally.\n")
                    } else { self.append("Host session: no existing save slots to back up.\n") }
                    reportPhase = .gameLaunch
                    env["LLMP_NATIVE_HOST"] = self.host
                    env["LLMP_NATIVE_PORT"] = self.port
                    env["LLMP_NATIVE_VEHICLES"] = "1"
                    env["LLMP_AUTO_JOIN"] = "1"
                    // The native --no-launcher path does not otherwise continue the latest save.
                    // If there is no save, the game keeps its normal story chooser.
                    env["GTAIV_CONTINUE"] = self.autoResumeStory ? "1" : "0"
                    if self.autoResumeStory { env["GTAIV_SKIP_INTRO"] = "1" }
                    self.clearGameRequest()
                    let token = UUID().uuidString.replacingOccurrences(of:"-",with:"").lowercased()
                    let file = self.base.appendingPathComponent("menu-request-\(token).txt")
                    self.requestFile=file;self.requestToken=token;self.requestBind=localBind;self.requestPort=self.port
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
                        self.gameProcess = nil; self.clearGameRequest(); self.nativeFaultObserver = nil
                        if let observed { self.structuredReports.enqueue(observed); self.refreshStructuredReportStatus() }
                        self.append("Game exited (\(code)).\n"); self.objectWillChange.send()
                    }
                }
                try Task.checkCancellation()
                try p.run()
                self.gameProcess = p
                self.objectWillChange.send()
                self.append(offline ? "Offline game requested.\n" : "Preflight passed. LibertyLink will auto-join after the playable story world is stable. F10 opens multiplayer; F4 opens the native trainer.\n")
            } catch is CancellationError {
                self.networkMessage = "Join attempt cancelled"
                self.append("Join attempt cancelled before the game started.\n")
            } catch {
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

struct ContentView: View {
    @StateObject private var model = Installer()
    @State private var installConfirm = false
    @State private var page = "Servers"
    @AppStorage("LLMP_UI_LANGUAGE") private var language = Locale.current.language.languageCode?.identifier == "cs" ? "cs" : "en"
    private var cz: Bool { language == "cs" }
    private let accent = Color(red: 0.98, green: 0.74, blue: 0.25)
    private let panel = Color(red: 0.14, green: 0.15, blue: 0.16)
    var body: some View {
        HStack(spacing: 0) {
            VStack(alignment: .leading, spacing: 16) {
                HStack(alignment: .center, spacing: 10) {
                    Text("LL").font(.system(size: 23, weight: .black, design: .monospaced))
                        .foregroundStyle(Color.black).frame(width: 44, height: 44)
                        .background(accent, in: RoundedRectangle(cornerRadius: 2)).accessibilityHidden(true)
                    VStack(alignment: .leading, spacing: 0) {
                        Text("LIBERTY").font(.system(size: 20, weight: .black))
                        Text("LINK").font(.system(size: 20, weight: .black)).foregroundStyle(accent)
                    }
                }.accessibilityLabel("LibertyLink")
                Text("/// LIBERTY CITY / CO-OP").font(.system(size: 10, weight: .semibold, design: .monospaced)).foregroundStyle(.secondary)
                Divider()
                ForEach(["Servers", "Game setup", "Diagnostics"], id: \.self) { item in
                    Button { page = item } label: {
                        sidebarButton(item)
                    }.buttonStyle(.plain)
                }
                Spacer()
                HStack { Circle().fill(model.installed ? .green : .orange).frame(width: 8,height: 8); Text(model.installed ? (cz ? "Hra sestavena" : "Game built locally") : (cz ? "Nastav hru" : "Setup required")).font(.caption) }
                Picker("Language / Jazyk",selection:$language) {
                    Text("CZ").tag("cs")
                    Text("EN").tag("en")
                }.labelsHidden().pickerStyle(.segmented)
                Text("0.4.0 • development").font(.caption2).foregroundStyle(.secondary)
            }.padding(24).frame(width: 215).background(Color(red: 0.055, green: 0.059, blue: 0.063))
            VStack(alignment: .leading, spacing: 18) {
                if page == "Servers" { serverPage }
                else if page == "Game setup" { gamePage }
                else { diagnosticsPage }
            }.padding(28).frame(maxWidth: .infinity,maxHeight: .infinity,alignment: .topLeading)
        }.background(Color(red: 0.086, green: 0.09, blue: 0.098)).tint(accent)
        .frame(minWidth: 970, minHeight: 610)
        .onAppear { model.refresh(); model.loadInterfaces(); model.discover() }
        .alert((cz ? "Nainstalovat nativní hru?" : "Install local native game?"), isPresented: $installConfirm) {
            Button((cz ? "Instalovat" : "Install")) { model.install() }
            Button((cz ? "Zrušit" : "Cancel"), role: .cancel) {}
        } message: { Text((cz ? "Stáhne ověřenou verzi zdrojového kódu a sestaví hru na tomto Macu z vlastní kopie GTA IV. Herní soubory se neodesílají." : "Downloads pinned open-source code and builds from your own GTA IV locally. Does not upload game files.")) }
    }
    private func sidebarButton(_ item: String) -> some View {
        HStack(spacing: 8) {
            Image(systemName: sidebarIcon(for: item))
            Text(sidebarTitle(for: item))
            Spacer()
            if page == item {
                Rectangle().fill(accent).frame(width: 3, height: 16)
            }
        }
        .padding(12)
        .background(page == item ? accent.opacity(0.18) : Color.clear)
        .clipShape(RoundedRectangle(cornerRadius: 3))
    }

    private func sidebarIcon(for item: String) -> String {
        switch item {
        case "Servers": return "network"
        case "Game setup": return "gamecontroller"
        default: return "terminal"
        }
    }

    private func sidebarTitle(for item: String) -> String {
        guard cz else { return item }
        switch item {
        case "Servers": return "Servery"
        case "Game setup": return "Nastavení hry"
        case "Diagnostics": return "Diagnostika"
        default: return item
        }
    }

    var serverPage: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack {
                VStack(alignment: .leading,spacing:4) {
                    Text(cz ? "Servery" : "Server browser").font(.system(size: 30, weight: .bold))
                    Text(cz ? "Vyber server. Po kontrole připojení se spustí GTA IV a připojí tě do příběhu." : "Select a server to run diagnostics, launch GTA IV and auto-join the story world.").foregroundStyle(.secondary)
                }
                Spacer()
                Button { model.discover() } label: { Label(cz ? "Obnovit" : "Refresh", systemImage: "arrow.clockwise") }.disabled(model.scanBusy)
                if model.scanBusy { ProgressView().controlSize(.small) }
            }
            HStack {
                Label("LOCAL / VIRTUAL LAN",systemImage:"wifi").font(.caption.weight(.semibold)).foregroundStyle(accent)
                Spacer()
                Text(model.networkMessage).font(.caption).foregroundStyle(.secondary)
            }
            HStack {
                Text("SERVER").frame(maxWidth:.infinity,alignment:.leading)
                Text(cz ? "HRÁČI" : "PLAYERS").frame(width:75)
                Text("PING*").frame(width:65)
            }.font(.caption.weight(.medium)).foregroundStyle(.secondary).padding(.horizontal,12)
            ScrollView {
                VStack(spacing:6) {
                    if model.servers.isEmpty {
                        VStack(spacing:12) {
                            Image(systemName:"network.slash").font(.system(size:32)).foregroundStyle(.secondary)
                            Text(cz ? "Žádný server nenalezen" : "No servers found").font(.headline)
                            Text(cz ? "Založ hru nebo níže zadej IP adresu spoluhráče." : "Host a session or enter a friend's virtual LAN IP below.").font(.caption).foregroundStyle(.secondary)
                        }.frame(maxWidth:.infinity,minHeight:175)
                    }
                    ForEach(model.servers) { server in
                        HStack {
                            VStack(alignment:.leading,spacing:4) {
                                Text("Liberty City").font(.headline)
                                Text(server.id).font(.caption.monospaced()).foregroundStyle(.secondary)
                            }.frame(maxWidth:.infinity,alignment:.leading)
                            Text("\(server.players)/\(server.cap)").frame(width:75)
                            Text("\(server.pingMs) ms").frame(width:65).foregroundStyle(.green)
                        }.padding(12).background(model.selectedServer == server.id ? accent.opacity(0.20) : panel).clipShape(RoundedRectangle(cornerRadius: 3))
                        .contentShape(Rectangle())
                        .onTapGesture { model.choose(server,join:true) }
                    }
                }
            }.frame(maxHeight:.infinity)
            Text((cz ? "*Odezva při vyhledání serveru. Veřejný seznam není připojen." : "*Discovery response time; not in-game latency. Global public directory is not connected.")).font(.caption2).foregroundStyle(.secondary)
            VStack(alignment:.leading,spacing:10) {
                Text(cz ? "Přímé připojení" : "Direct connect").font(.headline)
                Toggle(cz ? "Při připojení pokračovat z poslední místní pozice" : "Resume latest local save on join", isOn: $model.autoResumeStory)
                    .font(.caption).disabled(model.launching || model.gameRunning)
                TextField(cz ? "Přezdívka (volitelná)" : "Nickname (optional)", text: $model.nickname).textFieldStyle(.roundedBorder)
                    .onChange(of: model.nickname) { if model.nicknameValid { model.save() } }
                if !model.nicknameValid { Text(cz ? "Max. 24 znaků: A–Z, číslice, mezera, - a _." : "Max 24 ASCII letters, digits, interior spaces, - and _.").font(.caption).foregroundStyle(.orange) }
                HStack {
                    TextField((cz ? "IPv4 adresa spoluhráče" : "Friend's IPv4 address"),text:$model.host).textFieldStyle(.roundedBorder)
                    TextField("Port",text:$model.port).frame(width:80).textFieldStyle(.roundedBorder)
                    Button { model.play() } label: {
                        Text(cz ? "PŘIPOJIT" : "JOIN").font(.headline.weight(.bold))
                            .padding(.horizontal, 14).padding(.vertical, 7)
                            .foregroundStyle(Color.black).background(accent, in: RoundedRectangle(cornerRadius: 3))
                    }.buttonStyle(.plain).disabled(!model.installed || model.busy || model.gameRunning || !model.nicknameValid)
                    if model.launching { Button((cz ? "Zrušit" : "Cancel")) { model.cancelPlay() } }
                }
                Divider()
                HStack {
                    Text((cz ? "Hostovat na" : "Host on"))
                    Picker((cz ? "Síť" : "Network"),selection:$model.bind) {
                        ForEach(model.interfaces) { ip in Text("\(ip.ip) — \(ip.name)").tag(ip.ip) }
                    }.labelsHidden()
                    if model.serverRunning { Button((cz ? "Ukončit server" : "Stop hosting")) {model.stopServer()} }
                    else { Button(cz ? "Založit LAN" : "Host LAN") {model.startServer()} }
                }
            }.padding(16).background(panel).clipShape(RoundedRectangle(cornerRadius: 3))
        }
    }
    var gamePage: some View {
        VStack(alignment:.leading,spacing:16) {
            Text(cz ? "Nastavení hry" : "Game setup").font(.system(size:30,weight:.bold))
            Text("Native Apple Silicon • GTA IV 1.0.8.0").foregroundStyle(.secondary)
            Text((cz ? "Složka hry" : "Game folder")).font(.headline)
            HStack { TextField((cz ? "Složka s GTAIV.exe" : "Folder containing GTAIV.exe"),text:$model.game).textFieldStyle(.roundedBorder); Button((cz ? "Vybrat" : "Browse")) {model.select()} }
            Text((cz ? "Původní aplikace Liberty Pro Max zůstane zachována. Vyžaduje Apple Command Line Tools a Homebrew." : "Your original Liberty Pro Max application is not replaced. Apple Command Line Tools and Homebrew are required.")).font(.caption).foregroundStyle(.secondary)
            HStack {
                Button(model.installed ? (cz ? "Znovu sestavit hru" : "Rebuild native game") : (cz ? "Nainstalovat hru" : "Install native game")) {installConfirm = true}.buttonStyle(.borderedProminent).disabled(model.busy || model.gameRunning || model.game.isEmpty)
                Button((cz ? "Spustit offline (diagnostika)" : "Launch offline (diagnostic)")) {model.play(offline:true)}.disabled(!model.installed || model.busy || model.gameRunning)
                if model.busy {ProgressView().controlSize(.small)}
            }
            Text(cz ? "Hostitel spuštěný z launcheru používá běžné savy po vytvoření zálohy. Hosté hrají v oddělené místní kopii. Společný postup misí zatím není synchronizován." : "A host started from this launcher uses the normal saves after backup. Guests use a separate local copy. Shared mission progress is not synchronized yet.")
                .font(.caption).foregroundStyle(.secondary)
            if model.installed && !model.currentNativeRevision {
                Text(cz ? "Je nainstalovaný starší engine. Před hraním v LAN zvol Znovu sestavit hru; předchozí instalace zůstane zachována." : "An older engine is installed. Rebuild the native game before LAN play; the previous installation is retained.").font(.caption).foregroundStyle(.orange)
            }
            Text(model.status).foregroundStyle(.secondary)
            Spacer()
        }
    }
    var diagnosticsPage: some View {
        VStack(alignment:.leading,spacing:16) {
            HStack {Text(cz ? "Diagnostika" : "Diagnostics").font(.system(size:30,weight:.bold));Spacer();Button((cz ? "Exportovat protokol" : "Export log")){model.openDiagnostics()}}
            Toggle((cz ? "Automaticky odesílat strukturované chyby" : "Automatically send structured error reports"), isOn: $model.shareDiagnostics)
            Text(cz ? "Pouze ověřený soukromý repozitář LibertyLink s existujícím přihlášením GitHub CLI. Jen verze, fáze a kategorie chyby; žádné logy, IP, cesty nebo savy. GitHub zaznamená účet a čas issue. Vypnutí vymaže místní frontu." : "Verified private LibertyLink repository only, using existing GitHub CLI authentication. Only build, phase and error category; no logs, IPs, paths or saves. GitHub records the account and issue time. Turning off clears the local queue.").font(.caption).foregroundStyle(.secondary)
            if model.shareDiagnostics {
                Text(model.structuredReportCliAvailable
                     ? (cz ? "Fronta: \(model.structuredReportQueueCount). Odeslání čeká na ověřené přihlášení a soukromý repozitář." : "Queued: \(model.structuredReportQueueCount). Sending requires verified authentication and private destination.")
                     : (cz ? "Fronta: \(model.structuredReportQueueCount). GitHub CLI (gh) chybí, nic se neodesílá." : "Queued: \(model.structuredReportQueueCount). GitHub CLI (gh) missing; nothing is sent."))
                    .font(.caption).foregroundStyle(.secondary)
            }
            Text((cz ? "Připojení vyžaduje úspěšnou kontrolu obou UDP portů a načtení postavy v příběhu." : "Join is gated until both nonce-based UDP handshakes pass and the story player is stable.")).font(.caption).foregroundStyle(.secondary)
            ScrollView {
                Text(model.log).font(.system(size:11,design:.monospaced)).textSelection(.enabled).frame(maxWidth:.infinity,alignment:.leading).padding(14)
            }.frame(maxHeight:.infinity).background(panel).clipShape(RoundedRectangle(cornerRadius: 3))
        }
    }
}
@main struct LibertyLinkApp: App {
    var body: some Scene {
        WindowGroup { LibertyLinkDashboard().preferredColorScheme(.dark) }
            .windowResizability(.contentMinSize)
    }
}

