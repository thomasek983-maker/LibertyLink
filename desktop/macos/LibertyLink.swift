// SPDX-License-Identifier: GPL-3.0-only
import SwiftUI
import AppKit
import Foundation

struct LANServer: Codable, Identifiable, Hashable {
    let ip: String; let port: Int; let players: Int; let cap: Int; let pingMs: Int
    var id: String { "\(ip):\(port)" }
}
struct LocalAddress: Codable, Identifiable, Hashable {
    let name: String; let ip: String
    var id: String { "\(name):\(ip)" }
}

@MainActor final class Installer: ObservableObject {
    @Published var game = UserDefaults.standard.string(forKey: "game") ?? ""
    @Published var host = UserDefaults.standard.string(forKey: "host") ?? "127.0.0.1"
    @Published var port = UserDefaults.standard.string(forKey: "port") ?? "27890"
    @Published var servers: [LANServer] = []
    @Published var interfaces: [LocalAddress] = []
    @Published var scanBusy = false
    @Published var selectedServer: String?
    @Published var bind = ""
    @Published var networkMessage = "Search your local network"
    @Published var busy = false
    @Published var log = "Select your own GTA IV 1.0.8.0 game folder.\n"
    @Published var status = "Not installed"
    private var server: Process?
    private var gameProcess: Process?
    private var serverEndpoint = ""
    private var requestTimer: Timer?
    private var requestFile: URL?
    private var requestToken = ""
    private var requestBind = ""
    private var requestPort = ""
    private let base = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Application Support/LibertyLink")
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
    }
    func append(_ text: String) {
        log += text
        if log.count > 80000 { log = String(log.suffix(60000)) }
    }
    func refresh() { status = installed ? "Local native build present" : "Not installed" }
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
            }
        }
        do { try p.run() } catch {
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
                if !self.interfaces.contains(where: {$0.ip == self.bind}) { self.bind = self.interfaces.first?.ip ?? "127.0.0.1" }
            } catch { self.append("Interface detection failed: \(error)\n") }
        }
    }
    func discover() {
        guard !scanBusy else { return }
        scanBusy = true; networkMessage = "Scanning LAN…"
        let exe = root.appendingPathComponent("bin/LibertyLink-Server")
        let target = host
        Task {
            defer { self.scanBusy = false }
            do {
                let data = try await Task.detached { try Self.query(exe, ["discover", "--target", target]) }.value
                self.servers = try JSONDecoder().decode([LANServer].self, from: data)
                self.networkMessage = self.servers.isEmpty ? "No reachable server found. Check firewall or virtual LAN." : "\(self.servers.count) reachable LAN server(s)"
            } catch { self.networkMessage = "Scan failed — check host address"; self.append("\(error)\n") }
        }
    }
    func choose(_ server: LANServer, join: Bool = false) {
        host = server.ip; port = String(server.port); selectedServer = server.id; save()
        if join { play() }
    }
    func startServer() {
        if !bind.isEmpty { host = bind }
        guard endpoint() else { return }
        save()
        startServerAt(host, port)
    }
    private func startServerAt(_ ip: String, _ port: String) {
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
        do { try p.run(); server = p; serverEndpoint = address; objectWillChange.send(); discover() }
        catch { append("Server failed: \(error)\n") }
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
    func play(offline: Bool = false) {
        guard !busy && !gameRunning, let app = nativeApp, !game.isEmpty else { return }
        if !offline && !endpoint() { return }
        save()
        let p = Process(), pipe = Pipe()
        p.executableURL = app.appendingPathComponent("Contents/MacOS/gtaiv")
        p.arguments = ["--no-launcher", "--game-dir", game]
        var env = ProcessInfo.processInfo.environment
        if offline { env.removeValue(forKey: "LLMP_NATIVE_HOST"); env.removeValue(forKey: "LLMP_NATIVE_PORT"); env.removeValue(forKey: "LLMP_NATIVE_VEHICLES") }
        else {
            env["LLMP_NATIVE_HOST"] = host; env["LLMP_NATIVE_PORT"] = port; env["LLMP_NATIVE_VEHICLES"] = "1"
            clearGameRequest()
            let token = UUID().uuidString.replacingOccurrences(of:"-",with:"").lowercased()
            let file = base.appendingPathComponent("menu-request-\(token).txt")
            requestFile=file;requestToken=token;requestBind=bind.isEmpty ? "127.0.0.1" : bind;requestPort=port
            env["LLMP_LOCAL_BIND"]=requestBind;env["LLMP_MENU_REQUEST"]=file.path;env["LLMP_MENU_TOKEN"]=token
            requestTimer=Timer.scheduledTimer(withTimeInterval:0.5,repeats:true){[weak self] _ in
                Task { @MainActor in self?.pollGameRequest() }
            }
        }
        // Preserve the port defaults instead of forcing a renderer.
        env["GTAIV_SAVE_SYNC"] = "0"
        env["GTAIV_ACHIEVEMENTS"] = "0"
        env["GTAIV_STEAM_ACHIEVEMENTS"] = "0"
        p.environment = env
        p.standardOutput = pipe; p.standardError = pipe
        pipe.fileHandleForReading.readabilityHandler = { handle in
            let data = handle.availableData
            if let text = String(data: data, encoding: .utf8), !text.isEmpty { Task { @MainActor in self.append(text) } }
        }
        p.terminationHandler = { process in
            pipe.fileHandleForReading.readabilityHandler = nil
            let code = process.terminationStatus
            Task { @MainActor in self.gameProcess = nil; self.clearGameRequest(); self.append("Game exited (\(code)).\n"); self.objectWillChange.send() }
        }
        do { try p.run(); gameProcess = p; objectWillChange.send(); append(offline ? "Offline game requested.\n" : "Load into the playable world, then press F10 and select Join for \(host):\(port).\n") }
        catch { clearGameRequest(); append("Game launch failed: \(error)\n") }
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
    private let accent = Color(red: 0.34, green: 0.74, blue: 1.0)
    private let panel = Color(red: 0.09, green: 0.12, blue: 0.16)
    var body: some View {
        HStack(spacing: 0) {
            VStack(alignment: .leading, spacing: 16) {
                Text("LIBERTY").font(.system(size: 24, weight: .black))
                Text("LINK").font(.system(size: 24, weight: .black)).foregroundStyle(accent).padding(.top,-20)
                Text("CROSSPLAY").font(.caption.monospaced()).foregroundStyle(.secondary)
                Divider()
                ForEach(["Servers", "Game setup", "Diagnostics"], id: \.self) { item in
                    Button { page = item } label: {
                        HStack { Image(systemName: item == "Servers" ? "network" : item == "Game setup" ? "gamecontroller" : "terminal"); Text(item); Spacer() }
                            .padding(12).background(page == item ? accent.opacity(0.18) : Color.clear).clipShape(RoundedRectangle(cornerRadius: 8))
                    }.buttonStyle(.plain)
                }
                Spacer()
                HStack { Circle().fill(model.installed ? .green : .orange).frame(width: 8,height: 8); Text(model.installed ? "Game built locally" : "Setup required").font(.caption) }
                Text("0.3.2 • development").font(.caption2).foregroundStyle(.secondary)
            }.padding(24).frame(width: 215).background(Color(red: 0.045, green: 0.065, blue: 0.09))
            VStack(alignment: .leading, spacing: 18) {
                if page == "Servers" { serverPage }
                else if page == "Game setup" { gamePage }
                else { diagnosticsPage }
            }.padding(28).frame(maxWidth: .infinity,maxHeight: .infinity,alignment: .topLeading)
        }.background(Color(red: 0.06, green: 0.08, blue: 0.11))
        .frame(minWidth: 970, minHeight: 610)
        .onAppear { model.refresh(); model.loadInterfaces(); model.discover() }
        .alert("Install local native game?", isPresented: $installConfirm) {
            Button("Install") { model.install() }
            Button("Cancel", role: .cancel) {}
        } message: { Text("Downloads pinned open-source code and builds from your own GTA IV locally. Does not upload game files.") }
    }
    var serverPage: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack {
                VStack(alignment: .leading,spacing:4) {
                    Text("Server browser").font(.system(size: 30, weight: .bold))
                    Text("Discover sessions and double-click to join.").foregroundStyle(.secondary)
                }
                Spacer()
                Button { model.discover() } label: { Label("Refresh", systemImage: "arrow.clockwise") }.disabled(model.scanBusy)
                if model.scanBusy { ProgressView().controlSize(.small) }
            }
            HStack {
                Label("LOCAL / VIRTUAL LAN",systemImage:"wifi").font(.caption.weight(.semibold)).foregroundStyle(accent)
                Spacer()
                Text(model.networkMessage).font(.caption).foregroundStyle(.secondary)
            }
            HStack {
                Text("SERVER").frame(maxWidth:.infinity,alignment:.leading)
                Text("PLAYERS").frame(width:75)
                Text("PING*").frame(width:65)
            }.font(.caption.weight(.medium)).foregroundStyle(.secondary).padding(.horizontal,12)
            ScrollView {
                VStack(spacing:6) {
                    if model.servers.isEmpty {
                        VStack(spacing:12) {
                            Image(systemName:"network.slash").font(.system(size:32)).foregroundStyle(.secondary)
                            Text("No servers found").font(.headline)
                            Text("Host a session or enter a friend's virtual LAN IP below.").font(.caption).foregroundStyle(.secondary)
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
                        }.padding(12).background(model.selectedServer == server.id ? accent.opacity(0.20) : panel).clipShape(RoundedRectangle(cornerRadius:8))
                        .contentShape(Rectangle())
                        .onTapGesture(count:2) { model.choose(server,join:true) }
                        .onTapGesture { model.choose(server) }
                    }
                }
            }.frame(maxHeight:.infinity)
            Text("*Discovery response time; not in-game latency. Global public directory is not connected.").font(.caption2).foregroundStyle(.secondary)
            VStack(alignment:.leading,spacing:10) {
                Text("Direct connect").font(.headline)
                HStack {
                    TextField("Friend's IPv4 address",text:$model.host).textFieldStyle(.roundedBorder)
                    TextField("Port",text:$model.port).frame(width:80).textFieldStyle(.roundedBorder)
                    Button("JOIN") { model.play() }.buttonStyle(.borderedProminent).tint(accent).disabled(!model.installed || model.busy || model.gameRunning)
                }
                Divider()
                HStack {
                    Text("Host on")
                    Picker("Network",selection:$model.bind) {
                        ForEach(model.interfaces) { ip in Text("\(ip.ip) — \(ip.name)").tag(ip.ip) }
                    }.labelsHidden()
                    if model.serverRunning { Button("Stop hosting") {model.stopServer()} }
                    else { Button("Host LAN") {model.startServer()} }
                }
            }.padding(16).background(panel).clipShape(RoundedRectangle(cornerRadius:12))
        }
    }
    var gamePage: some View {
        VStack(alignment:.leading,spacing:16) {
            Text("Game setup").font(.system(size:30,weight:.bold))
            Text("Native Apple Silicon • GTA IV 1.0.8.0").foregroundStyle(.secondary)
            Text("Game folder").font(.headline)
            HStack { TextField("Folder containing GTAIV.exe",text:$model.game).textFieldStyle(.roundedBorder); Button("Browse") {model.select()} }
            Text("Your original Liberty Pro Max application is not replaced. Apple Command Line Tools and Homebrew are required.").font(.caption).foregroundStyle(.secondary)
            HStack {
                Button(model.installed ? "Rebuild native game" : "Install native game") {installConfirm = true}.buttonStyle(.borderedProminent).disabled(model.busy || model.gameRunning || model.game.isEmpty)
                Button("Launch offline (diagnostic)") {model.play(offline:true)}.disabled(!model.installed || model.busy || model.gameRunning)
                if model.busy {ProgressView().controlSize(.small)}
            }
            Text(model.status).foregroundStyle(.secondary)
            Spacer()
        }
    }
    var diagnosticsPage: some View {
        VStack(alignment:.leading,spacing:16) {
            HStack {Text("Diagnostics").font(.system(size:30,weight:.bold));Spacer();Button("Export log"){model.openDiagnostics()}}
            Text("The game must report LLMP native: server acknowledged before crossplay is connected.").font(.caption).foregroundStyle(.secondary)
            ScrollView {
                Text(model.log).font(.system(size:11,design:.monospaced)).textSelection(.enabled).frame(maxWidth:.infinity,alignment:.leading).padding(14)
            }.frame(maxHeight:.infinity).background(panel).clipShape(RoundedRectangle(cornerRadius:10))
        }
    }
}
@main struct LibertyLinkApp: App {
    var body: some Scene {
        WindowGroup { ContentView().preferredColorScheme(.dark) }
            .windowResizability(.contentMinSize)
    }
}
