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
assert "join: true" not in ui
assert "model.discoveryFailed" in browser and "model.scanBusy" in browser
assert "Text(community.origin == nil" in browser
assert "changePage(.community)" in browser and "Community play is not yet available" in browser
assert "model.selectedServer == server.id && model.host == server.ip" in browser
assert ".disabled(full || model.busy || model.gameRunning)" in browser
quick = section("private var directFields:", "private var hostCard:")
assert len(re.findall(r"model\.play\(\)", quick)) == 1
assert "JOIN LAN" in quick and "!model.currentNativeRevision" in quick
assert "model.cancelPlay()" in quick and "changePage(.gameSetup)" in quick
host = section("private var hostCard:", "private var gameSetupPage:")
assert "model.startServer()" in host and "model.stopServer()" in host
assert 'model.bind == "127.0.0.1"' in host
assert "UInt16(model.port)" in host
settings = section("private var settingsPage:", "private func unavailableNote(")
for page in ("gameSetup", "community", "diagnostics", "keybinds"):
    assert "." + page in settings
assert "model.autoResumeStory" in settings and "reducedMotion" in settings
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
assert "if join { play() }" in installer
assert "if !offline && !endpoint() { return }" in installer
print("Mac server-first dashboard source contract passed (not SwiftUI build or live gameplay).")
