// SPDX-License-Identifier: GPL-3.0-only
import SwiftUI
import AppKit
import Foundation

@MainActor final class Installer: ObservableObject {
    @Published var game = UserDefaults.standard.string(forKey: "game") ?? ""
    @Published var host = UserDefaults.standard.string(forKey: "host") ?? "127.0.0.1"
    @Published var port = UserDefaults.standard.string(forKey: "port") ?? "27890"
    @Published var busy = false
    @Published var log = "Select your own GTA IV 1.0.8.0 game folder.\n"
    @Published var status = "Not installed"
    private var server: Process?
    private var gameProcess: Process?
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
    func startServer() {
        guard !serverRunning && endpoint() else { return }
        save()
        let p = Process(), pipe = Pipe()
        p.executableURL = root.appendingPathComponent("bin/LibertyLink-Server")
        p.arguments = ["--bind", host, "--port", port]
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
        do { try p.run(); server = p; objectWillChange.send() }
        catch { append("Server failed: \(error)\n") }
    }
    func stopServer() { server?.terminate() }
    func play() {
        guard !busy && !gameRunning && endpoint(), let app = nativeApp, !game.isEmpty else { return }
        save()
        let p = Process(), pipe = Pipe()
        p.executableURL = app.appendingPathComponent("Contents/MacOS/gtaiv")
        p.arguments = ["--no-launcher", "--game-dir", game]
        var env = ProcessInfo.processInfo.environment
        env["LLMP_NATIVE_HOST"] = host; env["LLMP_NATIVE_PORT"] = port
        env["LLMP_NATIVE_VEHICLES"] = "1"
        env["GTAIV_GFX"] = "metal"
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
            Task { @MainActor in self.gameProcess = nil; self.append("Game exited (\(code)).\n"); self.objectWillChange.send() }
        }
        do { try p.run(); gameProcess = p; objectWillChange.send() }
        catch { append("Game launch failed: \(error)\n") }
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
    var body: some View {
        VStack(alignment: .leading, spacing: 18) {
            HStack(alignment: .top) {
                VStack(alignment: .leading, spacing: 4) {
                    Text("LIBERTYLINK").font(.system(size: 30, weight: .heavy, design: .monospaced))
                    Text("NATIVE CROSSPLAY / DEVELOPMENT").font(.caption.monospaced()).foregroundStyle(.secondary)
                }
                Spacer()
                Text(model.status).font(.caption).foregroundStyle(.secondary)
            }
            Divider()
            Text("Game installation").font(.headline)
            HStack { TextField("Folder containing GTAIV.exe", text: $model.game).textFieldStyle(.roundedBorder); Button("Browse") { model.select() } }
            Text("Native installation uses your own original 1.0.8.0 executable. Does not replace Liberty Pro Max. Apple Command Line Tools and Homebrew are required.").font(.caption).foregroundStyle(.secondary)
            HStack {
                Button(model.installed ? "Rebuild native game" : "Install native game") { installConfirm = true }.disabled(model.busy || model.gameRunning || model.game.isEmpty)
                if model.busy { ProgressView().controlSize(.small) }
                Spacer()
                Button("Diagnostics") { model.openDiagnostics() }
            }
            Divider()
            Text("LAN session").font(.headline)
            HStack {
                TextField("Host IPv4", text: $model.host).textFieldStyle(.roundedBorder)
                TextField("Port", text: $model.port).frame(width: 84).textFieldStyle(.roundedBorder)
                if model.serverRunning { Button("Stop LAN") { model.stopServer() } }
                else { Button("Host LAN") { model.startServer() } }
                Button("PLAY") { model.play() }.buttonStyle(.borderedProminent).disabled(!model.installed || model.busy || model.gameRunning)
            }
            Text("Use the host's local IP. Host binds to the specified address on this Mac. Native crossplay is not yet verified in-game.").font(.caption).foregroundStyle(.secondary)
            ScrollView {
                Text(model.log).font(.system(size: 11, design: .monospaced)).textSelection(.enabled).frame(maxWidth: .infinity, alignment: .leading).padding(10)
            }.frame(maxHeight: .infinity).background(.black.opacity(0.35)).clipShape(RoundedRectangle(cornerRadius: 8))
        }.padding(24).frame(minWidth: 720, minHeight: 540)
        .onAppear { model.refresh() }
        .alert("Install local native game?", isPresented: $installConfirm) {
            Button("Install", role: .none) { model.install() }
            Button("Cancel", role: .cancel) {}
        } message: { Text("This downloads pinned open-source code and installs build dependencies through Homebrew. It compiles your own GTA IV locally. It does not upload game files.") }
    }
}

@main struct LibertyLinkApp: App {
    var body: some Scene {
        WindowGroup { ContentView().preferredColorScheme(.dark) }
            .windowResizability(.contentMinSize)
    }
}
