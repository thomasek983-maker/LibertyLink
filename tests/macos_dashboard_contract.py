#!/usr/bin/env python3
"""Source-level dashboard contract: no network requests or real game launch.
Run on Linux or macOS; actual SwiftUI compilation and visual acceptance are separate.
"""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
ui = (root / "desktop/macos/LauncherDashboard.swift").read_text(encoding="utf-8")
installer = (root / "desktop/macos/LibertyLink.swift").read_text(encoding="utf-8")

def section(start, end):
    return ui.split(start, 1)[1].split(end, 1)[0]

assert "activePage: DashboardPage = .servers" in ui
assert "static let primary: [Self] = [.servers, .host, .settings]" in ui
assert "ForEach(DashboardPage.primary)" in ui
assert "DashboardPage.allCases" not in ui
browser = section("private var sessionBrowserPage:", "private var directConnectCard:")
assert "serverBrowserCard" in browser and "directConnectCard" in browser
assert "model.choose(server)" in browser and "model.play(" not in browser
assert "join: true" not in ui and "join:true" not in installer
assert "model.discoveryFailed" in browser and "model.scanBusy" in browser
assert "community.origin == nil" in browser and "community.directoryState" in browser
assert "community.directoryVerified, let count = community.directoryPlayers" in browser
assert "ViewThatFits(in: .horizontal)" in browser
assert "changePage(.community)" in browser and "Community play is not yet available" in browser
assert "model.selectedServer == server.id && model.host == server.ip" in browser
assert ".disabled(full || model.busy || model.gameRunning)" in browser
quick = section("private var directFields:", "private var hostCard:")
assert len(re.findall(r"model\.play\(\)", quick)) == 1
assert "JOIN LAN" in quick and "!model.currentNativeRevision" in quick
assert ".disabled(model.joinBlock != nil)" in quick and "model.confirmManualAddress()" in quick
assert "model.selectionNeedsConfirmation" in quick
assert "model.cancelPlay()" in quick and "changePage(.gameSetup)" in quick
host = section("private var hostCard:", "private var gameSetupPage:")
assert "model.startServer()" in host and "model.stopServer()" in host
assert "$model.hostPort" in host and "$model.port" not in host
assert "model.hostedAddressReady" in host and "model.copyHostedAddress()" in host
assert "model.canHost" in host and "model.retryHostVerification()" in host
settings = section("private var settingsPage:", "private func unavailableNote(")
for page in ("gameSetup", "community", "diagnostics", "keybinds"):
    assert "." + page in settings
assert "model.autoResumeStory" in settings and "reducedMotion" in settings
assert "sharedWorldControl" in settings
# Both launchers must turn on exactly the same shared world.
mac_world = set(re.findall(r'"(LLMP_SYNC_[A-Z_]+)"', re.search(r"static let launcherSharedWorldSwitches = \[(.*?)\]", (root / "desktop/macos/MacSaveProtection.swift").read_text(encoding="utf-8"), re.S).group(1)))
win_world = set(re.findall(r"(LLMP_SYNC_[A-Z_]+)=1", re.search(r'SharedWorldSwitches = "(.*?)";', (root / "desktop/windows/GameInstall.cs").read_text(encoding="utf-8")).group(1)))
assert mac_world == win_world and len(mac_world) == 7
known = (root / "game-adapters/liberty-pro-max/llmp_qa_flags.h").read_text(encoding="utf-8")
assert all(f'"{name}"' in known for name in win_world)
account = ui.split("// BEGIN CommunityEntryV1", 1)[1]
assert "model.play(" not in account and "model.choose(" not in account
# An anonymous directory failure must not invalidate an authenticated account or
# overwrite the account feedback. Online status is independent of admission.
assert 'let authenticatedRoute = ["me","logout","logout-all","password"].contains(route)' in account
assert 'if authenticatedRoute, let token' in account
assert 'if http.statusCode == 401, request.value(forHTTPHeaderField: "Authorization") != nil { token = nil }' in account
assert 'if status == 401 { token = nil }' not in account
assert 'else if row.online {' in account and 'ONLINE · Entry closed' in account
assert 'if route == "servers" {\n            try? await verifyDirectory(origin: origin, cz: cz)\n            return' in account
assert 'health.service == "libertylink-community"' in account and 'directoryVerified = true' in account
assert 'guard route != "accounts" || registrationOpen' in account
assert 'let reply = try await checkedJSON(Revoked.self, request: request)' in account and 'guard reply.signedOut' in account
assert 'case "password":' in account and '"currentPassword":password,"newPassword":newPassword' in account
assert 'profile.id == login.account.id' in account and 'token = login.token' in account
assert 'Password change unconfirmed. Sign in again.' in account
assert 'Button(cz ? "Odhlásit všechna zařízení"' in account

discover = installer.split("    func discover() {", 1)[1].split("    func choose(", 1)[0]
assert "servers = []; selectedServer = nil" in discover
assert "self.discoveryFailed = true; self.servers = []; self.selectedServer = nil" in discover
assert "if join { play() }" not in installer and "struct ContentView" not in installer
assert "selectionNeedsConfirmation = true" in discover
assert "MacDashboardPolicy.privateIPv4(host) ? host : \"\"" in discover
assert "current == server" in installer and "current.players < current.cap" in installer
host_model = installer.split("    func startServer() {",1)[1].split("    private func clearGameRequest()",1)[0]
assert "startServerAt(bind, hostPort)" in host_model and "host = bind" not in host_model
assert "self?.finishServer(process, code: code)" in host_model
finish = host_model.split("private func finishServer(",1)[1].split("func retryHostVerification()",1)[0]
assert "guard server === process else { return }" in finish
assert finish.index("guard server === process") < finish.index("serverLifetime?.stop()") < finish.index("server = nil")
assert "if let former = server { finishServer(former, code: former.terminationStatus) }" in host_model
assert "guard server === instance, instance.isRunning, hostPhase == .verifying" in installer
assert "if !offline && (!endpoint() || joinBlock != nil)" in installer
assert "let launchGame = game, launchHost = host, launchPort = port, launchNickname = nickname" in installer
assert "runDiagnostics(launchHost, launchPort)" in installer and 'env["LLMP_NATIVE_HOST"] = launchHost' in installer
assert "guard !isPreview else { return }" in ui
assert "SYNTHETIC PREVIEW" in ui and "#if LL_DASHBOARD_PREVIEW" in ui
assert "#if !LL_DASHBOARD_PREVIEW" in installer
# ImageRenderer cannot render the Mac's AppKit-backed ScrollView. The
# compile-flag-only static viewport must use exactly the shared production
# cards and not invent an alternate screenshot layout or fake labels.
wrapper = section("private func dashboardScroll", "@ViewBuilder private var pageContent:")
assert "#if LL_DASHBOARD_PREVIEW" in wrapper and "if isPreview" in wrapper
assert "let page = content()" in wrapper and "GeometryReader" in wrapper and ".clipped()" in wrapper
assert "#else\n        ScrollView { content() }" in wrapper
assert "dashboardScroll {" in browser
pages = section("private var pageContent:", "private var sessionBrowserPage:")
assert "case .host:\n            dashboardScroll {" in pages and "hostCard" in pages
field_wrapper = section("private func dashboardTextField", "private var directFields:")
assert "#if LL_DASHBOARD_PREVIEW" in field_wrapper and "if isPreview" in field_wrapper
assert "DashboardStaticFieldReadout(placeholder: placeholder, value: text.wrappedValue)" in field_wrapper
assert field_wrapper.count("TextField(placeholder, text: text)") == 2
assert "#else\n        TextField(placeholder, text: text)" in field_wrapper
for value in ("$model.nickname", "$model.host", "$model.port", "$model.hostPort", "$model.hostName", "$model.game"):
    assert any("dashboardTextField(" in line and value in line for line in ui.splitlines())
assert 'Picker(cz ? "Síťové rozhraní" : "Network interface", selection: $model.bind)' in ui
assert "SYNTHETIC PREVIEW · STATIC FIELDS" in ui
fixture = (root / "tests/macos_dashboard_preview.swift").read_text(encoding="utf-8")
assert "LibertyLinkDashboard(preview:state" in fixture and "ImageRenderer(content:view)" in fixture
for state in (".ready", ".setup", ".empty", ".host"): assert "(" + state in fixture
assert "try verifyMainContent(image,name:name)" in fixture
assert fixture.index("try verifyMainContent(image,name:name)") < fixture.index("try data.write(to:output")
assert "populatedBands >= 3" in fixture and "variance >= 0.0008" in fixture
assert "placeholderYellow < 100 || longestPlaceholderRun < 16" in fixture
print("Mac server-first dashboard source contract passed (not SwiftUI build or live gameplay).")

# Source gate: all normal launches exclude Community-only env; a LAN guest
# must pass prepared profile validation immediately before process spawn.
play = installer.split("    func play(offline:",1)[1].split("    func cancelPlay()",1)[0]
assert "try MacSaveProtection.ordinaryGameEnvironment(ProcessInfo.processInfo.environment)" in play
assert "let intendedHostRelay" in play and "let preparedRole: MacSaveProtection.Role = intendedHostRelay == nil ? .guest : .host" in play
assert play.count("self.server === relay, relay.isRunning, self.hostPhase == .verified") == 2
assert play.index("guard let preparedSave, let processEnvironment = p.environment") < play.index("MacSaveProtection.validateLaunch(preparedSave") < play.rindex("self.server === relay, relay.isRunning, self.hostPhase == .verified") < play.index("try p.run()")
assert "Community play is not yet available" in browser

# External build folder is an explicit dashboard choice, not auto relocation.
assert 'Button(cz ? "Vybrat externí APFS složku" : "Choose external APFS folder") { model.install(external: true) }' in ui
assert 'picker.canCreateDirectories = true' in installer and 'picker.runModal() == .OK' in installer
assert 'selectedRoot.map { ["--build-root", $0] }' in installer
assert 'if !offline || externalNative {' in play and play.count('if !offline || externalNative {') == 2
assert 'MacNativeManifest.resolvePointer(raw, internalRoot:' in installer and 'rootVolume.volumeUUIDString?.uppercased() == uuid' in installer

# Both Mac selectors persist one normalized cs/en choice; capture that choice
# before asynchronous launch preflight and explicitly override child env.
assert '@AppStorage("LLMP_UI_LANGUAGE")' in ui
assert ui.count('selection: languageSelection') == 2
assert 'return Binding(get: { resolvedLanguage }, set:' in ui
assert 'language = MacLanguagePreference.code(stored:$0' in ui
assert 'on the next game launch' in ui and 'ASCII transliteration' in ui
assert play.index('let launchLanguage = MacLanguagePreference.current()') < play.index('playTask = Task')
assert play.index('env = MacLanguagePreference.gameEnvironment(env, language: launchLanguage)') < play.index('p.environment = env') < play.index('try p.run()')
assert 'env["LLMP_UI_LANGUAGE"] = UserDefaults.standard.string' not in installer

# Shared-world QA choice appears before LAN Join and in Settings, using the
# same persisted preference and snapshot as the existing launch path.
world_control = section("private var sharedWorldControl:", "private var directFields:")
assert "$model.sharedWorldTest" in world_control and "F10" in world_control
assert ".disabled(model.busy || model.gameRunning)" in world_control
assert "Local people and traffic may remain" in world_control
quick_connect = section("private var directFields:", "private var hostCard:")
assert quick_connect.index("sharedWorldControl") < quick_connect.index("Button { model.play() }")
settings = section("private var settingsPage:", "private func unavailableNote")
assert "sharedWorldControl" in settings
assert 'UserDefaults.standard.object(forKey: "sharedWorldTest") as? Bool ?? true' in installer
assert "launchSharedWorld = sharedWorldTest" in play
assert "launcherSharedWorldEnvironment(env, offline: offline, enabled: launchSharedWorld)" in play

# Modern Windows dashboard uses the exact same control on both pages;
# launch IPC carries the stored preference unchanged.
windows_ui = (root / "desktop/launcher/src/App.tsx").read_text(encoding="utf-8")
windows_world = windows_ui.split("const sharedWorldControl =",1)[1].split("const canLaunchLan",1)[0]
assert 'value={settings.sharedWorldTest !== false}' in windows_world
assert 'patch({ sharedWorldTest: value })' in windows_world
assert 'disabled={!!busy || nativeGameActive}' in windows_world
assert 'Local people and traffic may remain' in windows_world
windows_quick = windows_ui.split('title={tr("QUICK CONNECT","RYCHLÉ PŘIPOJENÍ")}',1)[1].split('serverStatus.running &&',1)[0]
assert windows_quick.index('{sharedWorldControl}') < windows_quick.index('onClick={() => void launchLan()}')
windows_settings = windows_ui.split('{page === "settings"',1)[1]
assert '{sharedWorldControl}' in windows_settings
assert 'sharedWorldTest: true' in windows_ui
assert 'sharedWorld: settings.sharedWorldTest !== false' in windows_ui
