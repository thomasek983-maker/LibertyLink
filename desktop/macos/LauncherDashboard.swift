// SPDX-License-Identifier: GPL-3.0-only
import SwiftUI
import Foundation

private enum DashboardPage: String, Identifiable {
    case servers, host, settings, community, gameSetup, diagnostics, keybinds
    static let primary: [Self] = [.servers, .host, .settings]
    var id: String { rawValue }
    var section: Self {
        switch self {
        case .servers, .host, .settings: return self
        case .community, .gameSetup, .diagnostics, .keybinds: return .settings
        }
    }
    var symbol: String {
        switch self {
        case .servers: return "server.rack"
        case .host: return "plus.circle"
        case .settings: return "slider.horizontal.3"
        case .community: return "person.crop.circle"
        case .gameSetup: return "folder.fill"
        case .diagnostics: return "waveform.path.ecg"
        case .keybinds: return "keyboard"
        }
    }
    func title(cz: Bool) -> String {
        switch self {
        case .servers: return cz ? "Servery" : "Servers"
        case .host: return cz ? "Hostovat LAN" : "Host LAN"
        case .settings: return cz ? "Nastavení" : "Settings"
        case .community: return cz ? "Účet Community" : "Community account"
        case .gameSetup: return cz ? "Nastavení hry" : "Game setup"
        case .diagnostics: return cz ? "Diagnostika" : "Diagnostics"
        case .keybinds: return cz ? "Klávesy" : "Controls"
        }
    }
}

private struct LibertyCard<Content: View>: View {
    let title: String
    var detail: String? = nil
    let content: Content
    init(title: String, detail: String? = nil, @ViewBuilder content: () -> Content) {
        self.title = title
        self.detail = detail
        self.content = content()
    }
    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            VStack(alignment: .leading, spacing: 4) {
                Text(title.uppercased())
                    .font(.system(size: 11, weight: .bold, design: .rounded))
                    .tracking(1.3)
                    .foregroundStyle(Color.llMuted)
                if let detail {
                    Text(detail).font(.system(size: 13)).foregroundStyle(Color.llMuted)
                }
            }
            content
        }
        .padding(20)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(Color.llPanel, in: RoundedRectangle(cornerRadius: 18, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 18, style: .continuous).stroke(Color.white.opacity(0.055), lineWidth: 1))
    }
}

private struct ActionButtonStyle: ButtonStyle {
    var primary = false
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 12, weight: .bold, design: .rounded))
            .foregroundStyle(primary ? Color.llBackground : Color.llText)
            .padding(.horizontal, 17).padding(.vertical, 11)
            .background(primary ? Color.llGold : Color.llSurface, in: RoundedRectangle(cornerRadius: 11, style: .continuous))
            .overlay(RoundedRectangle(cornerRadius: 11, style: .continuous).stroke(primary ? Color.clear : Color.white.opacity(0.08), lineWidth: 1))
            .scaleEffect(configuration.isPressed ? 0.97 : 1)
            .opacity(configuration.isPressed ? 0.84 : 1)
            .animation(.easeOut(duration: 0.14), value: configuration.isPressed)
    }
}

private extension Color {
    static let llBackground = Color(red: 0.055, green: 0.061, blue: 0.069)
    static let llSidebar = Color(red: 0.043, green: 0.047, blue: 0.054)
    static let llPanel = Color(red: 0.095, green: 0.105, blue: 0.117)
    static let llSurface = Color(red: 0.145, green: 0.157, blue: 0.171)
    static let llGold = Color(red: 0.98, green: 0.73, blue: 0.24)
    static let llText = Color(red: 0.95, green: 0.95, blue: 0.93)
    static let llMuted = Color(red: 0.57, green: 0.60, blue: 0.64)
}

struct LibertyLinkDashboard: View {
    @StateObject private var model = Installer()
    @AppStorage("LLMP_UI_LANGUAGE") private var language = Locale.current.language.languageCode?.identifier == "cs" ? "cs" : "en"
    @AppStorage("LLMP_REDUCED_MOTION") private var reducedMotion = false
    @StateObject private var community = CommunityAccount()
    @State private var activePage: DashboardPage = .servers
    @State private var installConfirm = false
    private var cz: Bool { language == "cs" }

    var body: some View {
        HStack(spacing: 0) {
            sidebar
            VStack(spacing: 0) {
                topBar
                Rectangle().fill(Color.white.opacity(0.055)).frame(height: 1)
                ZStack {
                    pageContent
                        .id(activePage)
                        .transition(reducedMotion ? .opacity : .asymmetric(
                            insertion: .opacity.combined(with: .move(edge: .trailing)),
                            removal: .opacity
                        ))
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                bottomBar
            }
            .background(Color.llBackground)
        }
        .background(Color.llBackground)
        .preferredColorScheme(.dark)
        .frame(minWidth: 980, minHeight: 650)
        .onAppear {
            model.refresh()
            model.loadInterfaces()
            model.discover()
        }
        .task {
            if community.origin != nil { await community.send("servers", cz: cz) }
        }
        .alert(cz ? "Sestavit nativní hru?" : "Build native game?", isPresented: $installConfirm) {
            Button(cz ? "Pokračovat" : "Continue") { model.install() }
            Button(cz ? "Zrušit" : "Cancel", role: .cancel) {}
        } message: {
            Text(cz
                 ? "Sestavení používá tvoji vlastní kopii GTA IV. Herní soubory se neodesílají."
                 : "The build uses your own GTA IV copy. Game files are never uploaded.")
        }
    }

    private var sidebar: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack(spacing: 12) {
                ZStack {
                    RoundedRectangle(cornerRadius: 13, style: .continuous).fill(Color.llGold)
                    Text("LL").font(.system(size: 22, weight: .black, design: .rounded)).foregroundStyle(Color.llBackground)
                }.frame(width: 46, height: 46)
                VStack(alignment: .leading, spacing: 1) {
                    Text("LIBERTY").font(.system(size: 17, weight: .black, design: .rounded)).tracking(1.1)
                    Text("LINK").font(.system(size: 17, weight: .black, design: .rounded)).tracking(1.1).foregroundStyle(Color.llGold)
                }
            }
            .padding(.bottom, 9)
            Text("LIBERTY CITY / MULTIPLAYER")
                .font(.system(size: 8, weight: .bold, design: .monospaced))
                .tracking(1.15).foregroundStyle(Color.llMuted)
                .padding(.bottom, 25)

            Text(cz ? "MENU" : "MENU")
                .font(.system(size: 9, weight: .bold)).tracking(1.4)
                .foregroundStyle(Color.llMuted).padding(.horizontal, 11).padding(.bottom, 9)

            VStack(spacing: 4) {
                ForEach(DashboardPage.primary) { item in
                    Button {
                        changePage(item)
                    } label: {
                        HStack(spacing: 12) {
                            Image(systemName: item.symbol).font(.system(size: 14, weight: .semibold)).frame(width: 19)
                            Text(item.title(cz: cz)).font(.system(size: 12, weight: activePage.section == item ? .semibold : .medium))
                            Spacer()
                            if activePage.section == item {
                                Capsule().fill(Color.llGold).frame(width: 3, height: 21)
                            }
                        }
                        .foregroundStyle(activePage.section == item ? Color.llText : Color.llMuted)
                        .padding(.horizontal, 12).padding(.vertical, 11)
                        .background(activePage.section == item ? Color.llGold.opacity(0.12) : Color.clear,
                                    in: RoundedRectangle(cornerRadius: 11, style: .continuous))
                    }
                    .buttonStyle(.plain)
                    .accessibilityAddTraits(activePage.section == item ? .isSelected : [])
                }
            }

            Spacer(minLength: 22)
            LibertyCard(title: cz ? "STAV KLIENTA" : "CLIENT STATUS") {
                HStack(spacing: 8) {
                    Circle().fill(model.installed ? Color.green : Color.orange).frame(width: 8, height: 8)
                    Text(model.installed ? (cz ? "Nativní build nalezen" : "Native build detected") : (cz ? "Vyžaduje nastavení" : "Setup required"))
                        .font(.system(size: 10, weight: .medium)).foregroundStyle(Color.llText)
                }
                Text("0.4.0 · DEVELOPMENT").font(.system(size: 8, weight: .bold, design: .monospaced)).tracking(0.8).foregroundStyle(Color.llMuted)
            }
            .padding(.bottom, 14)

            HStack(spacing: 7) {
                Image(systemName: "globe").foregroundStyle(Color.llGold)
                Picker(cz ? "Jazyk" : "Language", selection: $language) {
                    Text("Čeština").tag("cs")
                    Text("English").tag("en")
                }
                .labelsHidden().pickerStyle(.menu).tint(Color.llText)
            }
            .padding(.horizontal, 10)
            .padding(.vertical, 8)
            .background(Color.llSurface, in: RoundedRectangle(cornerRadius: 10))
        }
        .padding(.horizontal, 17).padding(.top, 24).padding(.bottom, 17)
        .frame(width: 236)
        .background(Color.llSidebar)
        .overlay(alignment: .trailing) { Rectangle().fill(Color.white.opacity(0.055)).frame(width: 1) }
    }

    private var topBar: some View {
        HStack {
            VStack(alignment: .leading, spacing: 3) {
                Text(activePage.title(cz: cz).uppercased())
                    .font(.system(size: 11, weight: .bold)).tracking(1.4).foregroundStyle(Color.llMuted)
                Text(activePage == .servers
                     ? (cz ? "Vyber server a připoj se" : "Choose a server and connect")
                     : activePage.title(cz: cz))
                    .font(.system(size: 17, weight: .bold, design: .rounded)).foregroundStyle(Color.llText)
            }
            Spacer()
            HStack(spacing: 8) {
                Circle().fill(model.serverRunning ? Color.green : Color.llMuted).frame(width: 7, height: 7)
                Text(model.serverRunning ? (cz ? "LAN RELAY BĚŽÍ" : "LAN RELAY RUNNING") : "LOCAL / VIRTUAL LAN")
                    .font(.system(size: 9, weight: .bold, design: .monospaced)).tracking(0.7)
                    .foregroundStyle(Color.llMuted)
            }
            .padding(.horizontal, 12).padding(.vertical, 9)
            .background(Color.llPanel, in: Capsule())
        }
        .padding(.horizontal, 28).padding(.vertical, 19)
    }

    private var bottomBar: some View {
        HStack {
            Text("LIBERTYLINK  /  0.4.0")
            Spacer()
            Text(model.networkMessage)
                .lineLimit(1).truncationMode(.tail)
            Image(systemName: model.busy ? "arrow.triangle.2.circlepath" : "checkmark.circle")
                .foregroundStyle(model.busy ? Color.llGold : Color.llMuted)
        }
        .font(.system(size: 9, weight: .medium, design: .monospaced))
        .foregroundStyle(Color.llMuted)
        .padding(.horizontal, 28).padding(.vertical, 12)
        .background(Color.llSidebar)
        .overlay(alignment: .top) { Rectangle().fill(Color.white.opacity(0.055)).frame(height: 1) }
    }

    @ViewBuilder private var pageContent: some View {
        switch activePage {
        case .servers: sessionBrowserPage
        case .host:
            ScrollView {
                VStack(alignment: .leading, spacing: 16) {
                    hostCard
                    Button { changePage(.servers) } label: {
                        Label(cz ? "Zpět na servery" : "Back to servers", systemImage: "arrow.left")
                    }.buttonStyle(ActionButtonStyle())
                }.padding(28)
            }
        case .community:
            ScrollView {
                VStack(alignment: .leading, spacing: 16) {
                    CommunityCard(account: community, cz: cz)
                    Button { changePage(.servers) } label: {
                        Label(cz ? "Zpět na servery" : "Back to servers", systemImage: "arrow.left")
                    }.buttonStyle(ActionButtonStyle())
                }.padding(28)
            }
        case .gameSetup: gameSetupPage
        case .diagnostics: diagnosticsPage
        case .keybinds: keybindsPage
        case .settings: settingsPage
        }
    }

    private var sessionBrowserPage: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 15) {
                HStack(alignment: .center) {
                    VStack(alignment: .leading, spacing: 5) {
                        Text(cz ? "Výběr serveru" : "Server browser")
                            .font(.system(size: 28, weight: .black, design: .rounded))
                            .foregroundStyle(Color.llText)
                        Text(cz ? "Připoj se k přátelům přes důvěryhodnou LAN." : "Play with friends on a trusted LAN.")
                            .font(.system(size: 12)).foregroundStyle(Color.llMuted)
                    }
                    Spacer()
                    Button { changePage(.host) } label: {
                        Label(cz ? "Hostovat LAN" : "Host LAN", systemImage: "plus.circle")
                    }.buttonStyle(ActionButtonStyle())
                }
                HStack(alignment: .top, spacing: 14) {
                    serverBrowserCard.frame(maxWidth: .infinity)
                    directConnectCard.frame(width: 285)
                }
            }.padding(24)
        }
    }

    private var serverBrowserCard: some View {
        LibertyCard(title: cz ? "SERVERY" : "SERVERS") {
            HStack {
                Label(cz ? "COMMUNITY" : "COMMUNITY", systemImage: "globe")
                    .font(.system(size: 10, weight: .bold)).foregroundStyle(Color.llGold)
                Spacer()
                Button {
                    if community.origin != nil {
                        Task { await community.send("servers", cz: cz) }
                    }
                } label: { Image(systemName: "arrow.clockwise") }
                    .buttonStyle(ActionButtonStyle())
                    .disabled(community.origin == nil || community.busy)
                    .accessibilityLabel(cz ? "Obnovit Community" : "Refresh Community")
            }
            HStack(alignment: .center, spacing: 10) {
                Image(systemName: "building.2.fill").font(.system(size: 18))
                    .foregroundStyle(Color.llGold).frame(width: 38, height: 38)
                    .background(Color.llGold.opacity(0.10), in: RoundedRectangle(cornerRadius: 9))
                VStack(alignment: .leading, spacing: 4) {
                    Text("LibertyLink Community").font(.system(size: 13, weight: .semibold))
                    Text(community.origin == nil ? (cz ? "Služba není nastavena" : "Service not configured")
                         : community.directory.isEmpty ? (cz ? "Stav není ověřen" : "Status not verified") : community.directory)
                        .font(.system(size: 10)).foregroundStyle(Color.llMuted).lineLimit(2)
                }
                Spacer(minLength: 4)
                Button { changePage(.community) } label: {
                    Text(cz ? "Účet" : "Account")
                }.buttonStyle(ActionButtonStyle())
            }.padding(10).background(Color.llSurface.opacity(0.45), in: RoundedRectangle(cornerRadius: 11))
            Label(cz ? "Community zatím není možné hrát; účet neznamená přístup do hry."
                  : "Community play is not yet available; an account does not unlock gameplay.",
                  systemImage: "lock.fill")
                .font(.system(size: 10)).foregroundStyle(Color.llMuted)
                .fixedSize(horizontal: false, vertical: true)
            Divider()
            HStack {
                Label("LAN / VPN", systemImage: "wifi")
                    .font(.system(size: 10, weight: .bold)).foregroundStyle(Color.llGold)
                Spacer()
                Button { model.discover() } label: { Label(cz ? "Obnovit" : "Refresh", systemImage: "arrow.clockwise") }
                    .buttonStyle(ActionButtonStyle()).disabled(model.scanBusy)
            }
            serverList
        }
    }

    @ViewBuilder private var serverList: some View {
        if model.scanBusy {
            HStack(spacing: 8) {
                ProgressView().controlSize(.small)
                Text(cz ? "Hledám LAN servery…" : "Scanning for LAN servers…")
                    .font(.system(size: 12)).foregroundStyle(Color.llMuted)
            }.frame(maxWidth: .infinity).padding(.vertical, 16)
        } else if model.discoveryFailed {
            Text(cz ? "Obnovení se nezdařilo. Zkus znovu nebo použij přímé připojení."
                    : "Refresh failed. Retry or use quick connect.")
                .font(.system(size: 12)).foregroundStyle(Color.orange)
                .frame(maxWidth: .infinity, alignment: .leading).padding(.vertical, 12)
        } else if model.servers.isEmpty {
            VStack(spacing: 9) {
                Image(systemName: "network.slash").font(.system(size: 26)).foregroundStyle(Color.llMuted)
                Text(cz ? "Žádné aktuální LAN servery" : "No current LAN servers").font(.system(size: 13, weight: .semibold))
                Text(cz ? "Zkontroluj LAN/VPN a firewall nebo použij přímé připojení." : "Check LAN/VPN and firewall, or use direct connect.")
                    .font(.system(size: 11)).foregroundStyle(Color.llMuted)
            }
            .frame(maxWidth: .infinity).padding(.vertical, 24)
        } else {
            ForEach(model.servers) { server in
                let selected = model.selectedServer == server.id && model.host == server.ip && model.port == String(server.port)
                let full = server.players >= server.cap
                Button { model.choose(server) } label: {
                    HStack(spacing: 13) {
                        Image(systemName: "building.2.crop.circle").font(.system(size: 18)).foregroundStyle(Color.llGold)
                            .frame(width: 42, height: 42).background(Color.llGold.opacity(0.10), in: RoundedRectangle(cornerRadius: 11))
                        VStack(alignment: .leading, spacing: 4) {
                            Text("Liberty City").font(.system(size: 13, weight: .semibold)).foregroundStyle(Color.llText)
                            Text(server.id).font(.system(size: 10, design: .monospaced)).foregroundStyle(Color.llMuted)
                        }
                        Spacer()
                        Text(full ? (cz ? "Plný" : "Full") : "\(server.players)/\(server.cap)")
                            .font(.system(size: 11, weight: .semibold, design: .monospaced))
                            .foregroundStyle(full ? Color.orange : Color.llText)
                        Text("\(server.pingMs) ms").font(.system(size: 11, weight: .semibold, design: .monospaced)).foregroundStyle(Color.llGold).frame(width: 65, alignment: .trailing)
                        Image(systemName: selected ? "checkmark.circle.fill" : "circle").font(.system(size: 12, weight: .bold)).foregroundStyle(selected ? Color.llGold : Color.llMuted)
                    }
                    .padding(12)
                    .background(Color.llSurface.opacity(selected ? 0.95 : 0.48), in: RoundedRectangle(cornerRadius: 13))
                }.buttonStyle(.plain).disabled(full || model.busy || model.gameRunning)
            }
            Text(cz ? "Výsledky posledního hledání; dostupnost ověří připojení."
                 : "Latest scan results; connection checks current availability.")
                .font(.system(size: 10)).foregroundStyle(Color.llMuted)
        }
    }

    private var directConnectCard: some View {
        LibertyCard(title: cz ? "RYCHLÉ PŘIPOJENÍ" : "QUICK CONNECT", detail: cz ? "Pouze LAN / VPN." : "LAN / VPN only.") {
            directFields
        }
    }

    private var directFields: some View {
        VStack(alignment: .leading, spacing: 11) {
            TextField(cz ? "Přezdívka" : "Nickname", text: $model.nickname)
                .textFieldStyle(.roundedBorder)
                .disabled(model.busy || model.gameRunning)
                .onChange(of: model.nickname) { if model.nicknameValid { model.save() } }
            if !model.nicknameValid {
                Text(cz ? "Max. 24 ASCII znaků: písmena, číslice, mezera, - a _." : "Max 24 ASCII characters: letters, digits, spaces, - and _.")
                    .font(.system(size: 10)).foregroundStyle(.orange)
            }
            HStack(spacing: 10) {
                TextField(cz ? "Privátní IPv4 adresa" : "Private IPv4 address", text: $model.host).textFieldStyle(.roundedBorder)
                TextField("Port", text: $model.port).frame(width: 70).textFieldStyle(.roundedBorder)
            }.disabled(model.busy || model.gameRunning)
            Button { model.play() } label: { Label(cz ? "PŘIPOJIT LAN" : "JOIN LAN", systemImage: "arrow.right").frame(maxWidth: .infinity) }
                .buttonStyle(ActionButtonStyle(primary: true))
                .disabled(!model.installed || !model.currentNativeRevision || model.game.isEmpty || model.busy || model.gameRunning || !model.nicknameValid)
            if model.launching {
                Button(cz ? "Zrušit" : "Cancel") { model.cancelPlay() }.buttonStyle(ActionButtonStyle())
            }
            if !model.installed || !model.currentNativeRevision || model.game.isEmpty {
                Button { changePage(.gameSetup) } label: {
                    Label(cz ? "Připravit / aktualizovat hru" : "Set up / update game", systemImage: "hammer")
                }.buttonStyle(ActionButtonStyle()).disabled(model.busy || model.gameRunning)
            }
            Text(cz ? "Připojení nejprve ověří hru, síť i ochranu uložené pozice."
                    : "Joining first verifies the game, network and save protection.")
                .font(.system(size: 10)).foregroundStyle(Color.llMuted)
                .fixedSize(horizontal: false, vertical: true)
        }
    }

    private var hostCard: some View {
        LibertyCard(title: cz ? "HOSTOVAT LOKÁLNÍ SERVER" : "HOST A LOCAL SERVER", detail: cz ? "Dostupné pro zařízení ve stejné nebo virtuální LAN síti." : "Available to devices on the same or virtual LAN.") {
            HStack(spacing: 10) {
                Picker(cz ? "Síťové rozhraní" : "Network interface", selection: $model.bind) {
                    ForEach(model.interfaces) { ip in Text("\(ip.ip) — \(ip.name)").tag(ip.ip) }
                }.labelsHidden().frame(maxWidth: .infinity).disabled(model.busy || model.serverRunning)
                Button { model.loadInterfaces() } label: { Image(systemName: "arrow.clockwise") }.buttonStyle(ActionButtonStyle()).disabled(model.busy)
                TextField("Port", text: $model.port).frame(width: 76).textFieldStyle(.roundedBorder).disabled(model.serverRunning || model.busy)
                if model.serverRunning {
                    Button { model.stopServer() } label: { Label(cz ? "ZASTAVIT" : "STOP", systemImage: "stop.fill") }.buttonStyle(ActionButtonStyle()).disabled(model.busy)
                } else {
                    Button { model.startServer() } label: { Label(cz ? "HOSTOVAT" : "HOST", systemImage: "play.fill") }.buttonStyle(ActionButtonStyle(primary: true))
                        .disabled(model.busy || !model.interfaces.contains(where: { $0.ip == model.bind }) || model.bind == "127.0.0.1" || (UInt16(model.port) ?? 0) < 1024)
                }
            }
        }
    }

    private var gameSetupPage: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 18) {
                LibertyCard(title: cz ? "INSTALACE GTA IV" : "GTA IV INSTALLATION", detail: "Native Apple Silicon · Liberty Pro Max · GTA IV 1.0.8.0") {
                    HStack {
                        Image(systemName: "gamecontroller.fill").font(.system(size: 25)).foregroundStyle(Color.llGold)
                            .frame(width: 54, height: 54).background(Color.llGold.opacity(0.10), in: RoundedRectangle(cornerRadius: 14))
                        VStack(alignment: .leading, spacing: 4) {
                            Text(model.installed ? (cz ? "Nativní build nalezen" : "Native build detected") : (cz ? "Nativní build nenalezen" : "Native build not found"))
                                .font(.system(size: 14, weight: .semibold))
                            Text(model.status).font(.system(size: 11)).foregroundStyle(Color.llMuted)
                        }
                        Spacer()
                        Circle().fill(model.installed ? Color.green : Color.orange).frame(width: 9, height: 9)
                    }
                    Divider().overlay(Color.white.opacity(0.06))
                    TextField(cz ? "Složka obsahující GTAIV.exe" : "Folder containing GTAIV.exe", text: $model.game)
                        .textFieldStyle(.roundedBorder)
                    HStack {
                        Button { model.select() } label: { Label(cz ? "VYBRAT SLOŽKU" : "BROWSE", systemImage: "folder") }.buttonStyle(ActionButtonStyle())
                        Button { installConfirm = true } label: { Label(model.installed ? (cz ? "ZNOVU SESTAVIT" : "REBUILD") : (cz ? "SESTAVIT NATIVNÍ HRU" : "BUILD NATIVE GAME"), systemImage: "hammer") }
                            .buttonStyle(ActionButtonStyle(primary: true)).disabled(model.busy || model.gameRunning || model.game.isEmpty)
                        if model.busy { ProgressView().tint(Color.llGold) }
                    }
                    Text(cz ? "Launcher používá původní hru a ukládá vlastní sestavení odděleně. Originální soubory se nepřepisují." : "The launcher uses your original game and keeps its native build separate. Original game files are not overwritten.")
                        .font(.system(size: 10)).foregroundStyle(Color.llMuted)
                }
                LibertyCard(title: cz ? "TESTOVACÍ SPUŠTĚNÍ" : "DIAGNOSTIC LAUNCH") {
                    HStack {
                        Text(cz ? "Spustí nativní hru bez multiplayer připojení." : "Launches the native game without a multiplayer connection.")
                            .font(.system(size: 11)).foregroundStyle(Color.llMuted)
                        Spacer()
                        Button { model.play(offline: true) } label: { Label(cz ? "SPUSTIT OFFLINE" : "LAUNCH OFFLINE", systemImage: "play") }
                            .buttonStyle(ActionButtonStyle()).disabled(!model.installed || model.busy || model.gameRunning)
                    }
                }
            }.padding(28)
        }
    }

    private var diagnosticsPage: some View {
        VStack(alignment: .leading, spacing: 18) {
            HStack {
                VStack(alignment: .leading, spacing: 4) {
                    Text(cz ? "Diagnostika systému" : "System diagnostics").font(.system(size: 25, weight: .bold, design: .rounded))
                    Text(cz ? "Výpis launcheru a kontroly síťového protokolu." : "Launcher log and network protocol checks.").font(.system(size: 11)).foregroundStyle(Color.llMuted)
                }
                Spacer()
                Button { model.openDiagnostics() } label: { Label(cz ? "EXPORTOVAT" : "EXPORT", systemImage: "square.and.arrow.up") }.buttonStyle(ActionButtonStyle())
            }
            LibertyCard(title: cz ? "SÍŤOVÁ DIAGNOSTIKA" : "NETWORK DIAGNOSTICS") {
                Text(cz ? "Před spuštěním hry se ověřuje LLN3 handshake na UDP 27890 a discovery na UDP 27891." : "Before launch, LibertyLink verifies the LLN3 handshake on UDP 27890 and discovery on UDP 27891.")
                    .font(.system(size: 11)).foregroundStyle(Color.llMuted)
                Toggle(cz ? "Automaticky odesílat strukturované chyby" : "Automatically send structured error reports", isOn: $model.shareDiagnostics)
                    .tint(Color.llGold)
                Text(cz ? "Pouze ověřený soukromý repozitář LibertyLink s existujícím přihlášením GitHub CLI. Jen verze, fáze a kategorie chyby; žádné logy, IP, cesty nebo savy. GitHub zaznamená účet a čas issue. Vypnutí vymaže místní frontu." : "Verified private LibertyLink repository only, using existing GitHub CLI authentication. Only build, phase and error category; no logs, IPs, paths or saves. GitHub records the account and issue time. Turning off clears the local queue.")
                    .font(.system(size: 10)).foregroundStyle(Color.llMuted)
                if model.shareDiagnostics {
                    Text(model.structuredReportCliAvailable
                         ? (cz ? "Fronta: \(model.structuredReportQueueCount). Odeslání čeká na ověřené přihlášení a soukromý repozitář." : "Queued: \(model.structuredReportQueueCount). Sending requires verified authentication and private destination.")
                         : (cz ? "Fronta: \(model.structuredReportQueueCount). GitHub CLI (gh) chybí, nic se neodesílá." : "Queued: \(model.structuredReportQueueCount). GitHub CLI (gh) missing; nothing is sent."))
                        .font(.system(size: 10, weight: .semibold)).foregroundStyle(Color.llGold)
                }
            }
            LibertyCard(title: cz ? "PROTOKOL" : "LOG OUTPUT") {
                ScrollView {
                    Text(model.log.isEmpty ? "No log entries." : model.log)
                        .font(.system(size: 10, design: .monospaced)).foregroundStyle(Color.llText)
                        .textSelection(.enabled).frame(maxWidth: .infinity, alignment: .leading)
                }.frame(maxHeight: .infinity)
            }.frame(maxHeight: .infinity)
        }.padding(28)
    }

    private var keybindsPage: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                LibertyCard(title: cz ? "VÝCHOZÍ KLÁVESY HRY" : "DEFAULT IN-GAME KEYS", detail: cz ? "Aktuální mapování 0.4.0 — zatím není editovatelné." : "Current 0.4.0 mappings — not editable yet.") {
                    keyRow("F10", cz ? "Multiplayer menu" : "Multiplayer menu")
                    keyRow("F11", cz ? "Manuální připojení (Windows)" : "Manual join (Windows)")
                    keyRow("F4", cz ? "Původní Liberty Pro Max trainer" : "Original Liberty Pro Max trainer")
                    keyRow("F12", cz ? "Nastoupit / vystoupit ze síťového vozidla" : "Enter / exit replicated vehicle")
                }
                unavailableNote(cz ? "Editor kláves, konflikty, profily a vlastní kombinace budou doplněny jako samostatná funkce. Tato obrazovka zatím pouze zobrazuje existující klávesy." : "Key capture, conflict detection, profiles and custom combinations are planned as a separate feature. This page currently documents only existing bindings.")
            }.padding(28)
        }
    }

    private var settingsPage: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                LibertyCard(title: cz ? "NASTAVENÍ KLIENTA" : "CLIENT TOOLS") {
                    ForEach([DashboardPage.gameSetup, .community, .diagnostics, .keybinds]) { page in
                        Button { changePage(page) } label: {
                            Label(page.title(cz: cz), systemImage: page.symbol)
                                .frame(maxWidth: .infinity, alignment: .leading)
                        }.buttonStyle(ActionButtonStyle())
                    }
                }
                LibertyCard(title: cz ? "JAZYK" : "LANGUAGE") {
                    Picker(cz ? "Jazyk rozhraní" : "Interface language", selection: $language) {
                        Text("Čeština").tag("cs")
                        Text("English").tag("en")
                    }.pickerStyle(.segmented)
                    Text(cz ? "Jazyk se použije v launcheru a předá se hernímu adaptéru." : "The language is used by the launcher and passed to the game adapter.")
                        .font(.system(size: 10)).foregroundStyle(Color.llMuted)
                }
                LibertyCard(title: cz ? "PŘÍBĚH A ULOŽENÉ POZICE" : "STORY & SAVES") {
                    Toggle(cz ? "Automaticky načíst poslední uloženou pozici" : "Automatically resume the latest story save", isOn: $model.autoResumeStory).tint(Color.llGold)
                    Text(cz ? "Hostitel používá svůj běžný profil a před spuštěním se vytvoří ověřená záloha. Hostující hráč používá oddělenou místní kopii vlastních uložených pozic. Společný postup misí zatím není dokončen." : "The host uses the normal profile with a verified pre-launch backup. A joining player uses a separate local copy of their own saves. Shared mission progression is not complete yet.")
                        .font(.system(size: 10)).foregroundStyle(Color.llMuted)
                }
                LibertyCard(title: cz ? "PŘÍSTUPNOST" : "ACCESSIBILITY") {
                    Toggle(cz ? "Omezit animace" : "Reduce motion", isOn: $reducedMotion).tint(Color.llGold)
                    Text(cz ? "Při zapnutí se přechody stránek omezí na jemné prolínání." : "When enabled, page transitions use a simple fade.")
                        .font(.system(size: 10)).foregroundStyle(Color.llMuted)
                }
                LibertyCard(title: cz ? "SÍŤ" : "NETWORK") {
                    Text(cz ? "Tato vývojová verze podporuje pouze důvěryhodnou LAN nebo virtuální LAN. Veřejný internetový matchmaking není zapojen." : "This development build supports trusted LAN or virtual LAN only. Public internet matchmaking is not connected.")
                        .font(.system(size: 11)).foregroundStyle(Color.llMuted)
                }
            }.padding(28)
        }
    }

    private func unavailableNote(_ detail: String) -> some View {
        LibertyCard(title: cz ? "STAV IMPLEMENTACE" : "IMPLEMENTATION STATUS", detail: detail) {
            Label(cz ? "Zatím pouze informační" : "Informational only", systemImage: "info.circle")
                .font(.system(size: 10, weight: .semibold)).foregroundStyle(Color.llGold)
        }
    }

    private func keyRow(_ key: String, _ description: String) -> some View {
        HStack(spacing: 12) {
            Text(key).font(.system(size: 11, weight: .bold, design: .monospaced))
                .foregroundStyle(Color.llGold).frame(width: 62, height: 32)
                .background(Color.llSurface, in: RoundedRectangle(cornerRadius: 8))
            Text(description).font(.system(size: 11)).foregroundStyle(Color.llText)
            Spacer()
        }
    }

    private func changePage(_ page: DashboardPage) {
        if reducedMotion {
            activePage = page
        } else {
            withAnimation(.spring(response: 0.34, dampingFraction: 0.88)) { activePage = page }
        }
    }
}


// BEGIN CommunityEntryV1 (Foundation-only, also compiled by the staging probe)
enum CommunityEntryV1 {
    private static func valid(_ value: String) -> Bool {
        value.utf8.count == 43 && value.utf8.allSatisfy {
            (65...90).contains($0) || (97...122).contains($0) ||
            (48...57).contains($0) || $0 == 45 || $0 == 95
        }
    }

    static func issue(client: URLSession, origin: URL, session: String,
                      challenge: String, previous: String?) async throws -> String {
        guard origin.scheme == "https", origin.host?.isEmpty == false, origin.user == nil,
              origin.password == nil, origin.path.isEmpty, origin.query == nil, origin.fragment == nil,
              valid(session), valid(challenge), previous.map(valid) ?? true else {
            throw URLError(.badURL)
        }
        let fields: [String:Any] = ["version":1, "server":"official-community",
            "context":"Community", "mode":"Freeroam", "challenge":challenge,
            "previous":previous as Any? ?? NSNull()]
        var request = URLRequest(url: origin.appendingPathComponent("v1/entry"))
        request.httpMethod = "POST"
        request.setValue("Bearer " + session, forHTTPHeaderField:"Authorization")
        request.setValue("application/json", forHTTPHeaderField:"Content-Type")
        request.httpBody = try JSONSerialization.data(withJSONObject:fields)
        let (data,response) = try await client.data(for:request)
        struct Reply: Decodable {
            let version, expiresInMs: Int
            let server, context, mode, challenge, ticket: String
            let previous: String?
        }
        guard (response as? HTTPURLResponse)?.statusCode == 200, data.count <= 4096,
              let object = try JSONSerialization.jsonObject(with:data) as? [String:Any],
              Set(object.keys) == Set(fields.keys).union(["ticket","expiresInMs"]) else {
            throw URLError(.badServerResponse)
        }
        let reply = try JSONDecoder().decode(Reply.self,from:data)
        guard reply.version == 1, reply.expiresInMs == 30000, reply.server == "official-community",
              reply.context == "Community", reply.mode == "Freeroam", reply.challenge == challenge,
              reply.previous == previous, valid(reply.ticket) else { throw URLError(.badServerResponse) }
        return reply.ticket
    }
}
// END CommunityEntryV1

private final class NoCommunityRedirect: NSObject, URLSessionTaskDelegate {
    func urlSession(_ session: URLSession, task: URLSessionTask,
                    willPerformHTTPRedirection response: HTTPURLResponse,
                    newRequest request: URLRequest,
                    completionHandler: @escaping (URLRequest?) -> Void) {
        completionHandler(nil)
    }
}

@MainActor final class CommunityAccount: ObservableObject {
    @Published var username = ""
    @Published var mode = "Freeroam"
    @Published var directory = ""
    @Published var message = ""
    @Published var busy = false
    @Published private(set) var registrationOpen = false
    @Published private(set) var directoryVerified = false
    @Published private var token: String?
    var signedIn: Bool { token != nil }
    let origin: URL? = {
        guard let raw = ProcessInfo.processInfo.environment["LL_COMMUNITY_ORIGIN"],
              let url = URL(string: raw), url.scheme == "https", url.host?.isEmpty == false,
              url.user == nil, url.password == nil, url.path.isEmpty, url.query == nil,
              url.fragment == nil, url.absoluteString == raw else { return nil }
        return url
    }()
    private static let client: URLSession = {
        let config = URLSessionConfiguration.ephemeral
        config.httpShouldSetCookies = false
        config.urlCache = nil
        config.timeoutIntervalForResource = 8
        return URLSession(configuration: config, delegate: NoCommunityRedirect(), delegateQueue: nil)
    }()
    private let accountClient: URLSession
    init() { accountClient = Self.client }
    #if LL_COMMUNITY_ACCOUNT_TEST
    // Compile-only fixture injection; not present in the shipped application.
    init(testClient: URLSession) { accountClient = testClient }
    #endif
    func requestCommunityEntry(challenge: String, previous: String?) async throws -> String {
        guard !busy, let origin, let session = token else { throw URLError(.userAuthenticationRequired) }
        let ticket = try await CommunityEntryV1.issue(client: accountClient, origin: origin, session: session,
                                                     challenge: challenge, previous: previous)
        guard token == session, !busy else { throw URLError(.cancelled) }
        return ticket
    }
    private struct Login: Decodable {
        struct Identity: Decodable { let id: String; let username: String }
        let account: Identity
        let token: String
        let preferredMode: String
        let expiresIn: Int
    }
    private struct Health: Decodable { let status, service: String; let version: Int; let registrationOpen: Bool }
    private struct Directory: Decodable {
        struct Entry: Decodable {
            let id, name, mode, description, reason: String
            let online, joinable, persistent, campaign, equalPlayerAccess, playerOperators, privilegedTrainer: Bool
            let maxPlayers: Int
            let players: Int?
            let plannedActivities: [String]
        }
        let servers: [Entry]
    }
    private struct Preferred: Decodable { let preferredMode: String }
    private struct Profile: Decodable { let id, username, preferredMode: String }
    private struct Logout: Decodable { let ok: Bool }
    private struct Revoked: Decodable { let signedOut: Bool }
    private struct RequestFailure: Error { let status: Int }
    private static let modes = ["Freeroam","Jobs","Racing","Minigames"]
    private func checkedJSON<T: Decodable>(_ type: T.Type, request: URLRequest, expected: Int = 200) async throws -> T {
        let (bytes, response) = try await accountClient.bytes(for: request)
        guard let http = response as? HTTPURLResponse else { throw URLError(.badServerResponse) }
        if http.statusCode == 401, request.value(forHTTPHeaderField: "Authorization") != nil { token = nil }
        guard http.statusCode == expected else { throw RequestFailure(status: http.statusCode) }
        guard http.mimeType?.lowercased() == "application/json", http.expectedContentLength <= 65536 else {
            throw URLError(.badServerResponse)
        }
        var data = Data()
        for try await byte in bytes {
            guard data.count < 65536 else { throw URLError(.dataLengthExceedsMaximum) }
            data.append(byte)
        }
        return try JSONDecoder().decode(type, from: data)
    }
    private func verifyDirectory(origin: URL, cz: Bool) async throws {
        directoryVerified = false; registrationOpen = false
        do {
            let health = try await checkedJSON(Health.self, request: URLRequest(url: origin.appendingPathComponent("health")))
            guard health.status == "ok", health.service == "libertylink-community", health.version == 1 else {
                throw URLError(.badServerResponse)
            }
            let listing = try await checkedJSON(Directory.self, request: URLRequest(url: origin.appendingPathComponent("v1").appendingPathComponent("servers")))
            guard listing.servers.count == 1, let row = listing.servers.first,
                  row.id == "official-community", row.mode == "Freeroam", row.persistent, !row.campaign,
                  row.equalPlayerAccess, !row.playerOperators, !row.privilegedTrainer,
                  (1...4).contains(row.maxPlayers),
                  row.players.map({ (0...row.maxPlayers).contains($0) }) ?? true,
                  row.online || (row.players == nil && !row.joinable), !row.joinable || row.players != nil,
                  !row.name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty,
                  row.name.count <= 64, row.description.count <= 280, row.reason.count <= 280,
                  row.plannedActivities.count == 5,
                  Set(row.plannedActivities) == Set(["Jobs","Apartments","Garages","Racing","Minigames"]) else {
                throw URLError(.badServerResponse)
            }
            let state: String
            if row.joinable {
                state = cz ? "ONLINE · Klient nepodporován" : "ONLINE · Client unsupported"
            } else if row.online {
                state = cz ? "ONLINE · Vstup uzavřen" : "ONLINE · Entry closed"
            } else { state = "OFFLINE" }
            directory = [row.name, row.mode, state].joined(separator: " · ")
            registrationOpen = health.registrationOpen
            directoryVerified = true
        } catch {
            directory = cz ? "Seznam nedostupný" : "Directory unavailable"
            throw error
        }
    }
    func send(_ route: String, password: String = "", newPassword: String = "", cz: Bool) async {
        guard !busy, let origin else { return }
        let authenticatedRoute = ["me","logout","logout-all","password"].contains(route)
        guard authenticatedRoute || ["servers","login","accounts"].contains(route),
              !authenticatedRoute || token != nil,
              !["login","accounts"].contains(route) || token == nil else { return }
        busy = true
        defer {
            busy = false
            if route == "logout" { token = nil }
        }
        // Directory traffic is anonymous. Its failure only changes directory state.
        if route == "servers" {
            try? await verifyDirectory(origin: origin, cz: cz)
            return
        }
        let submittedUsername = username
        let selectedMode = mode
        do {
            if ["login","accounts"].contains(route) {
                try await verifyDirectory(origin: origin, cz: cz)
                guard route != "accounts" || registrationOpen else { throw RequestFailure(status: 403) }
                guard submittedUsername.range(of: "^[A-Za-z0-9_-]{3,24}$", options: .regularExpression) != nil,
                      password.count >= 12, password.utf8.count <= 128 else { throw URLError(.badURL) }
            }
            var request = URLRequest(url: origin.appendingPathComponent("v1").appendingPathComponent(route))
            request.httpMethod = route == "me" ? "PATCH" : "POST"
            if authenticatedRoute, let token {
                request.setValue("Bearer " + token, forHTTPHeaderField: "Authorization")
            }
            var payload: [String:String]?
            switch route {
            case "login", "accounts": payload = ["username":submittedUsername,"password":password]
            case "me":
                guard Self.modes.contains(selectedMode) else { throw URLError(.badURL) }
                payload = ["preferredMode":selectedMode]
            case "password":
                guard !password.isEmpty, password.utf8.count <= 128, newPassword.count >= 12,
                      newPassword.utf8.count <= 128, password != newPassword else { throw URLError(.badURL) }
                payload = ["currentPassword":password,"newPassword":newPassword]
            default: break
            }
            if let payload {
                request.httpBody = try JSONEncoder().encode(payload)
                request.setValue("application/json", forHTTPHeaderField: "Content-Type")
            }
            switch route {
            case "logout":
                let reply = try await checkedJSON(Logout.self, request: request)
                guard reply.ok else { throw URLError(.badServerResponse) }
                message = cz ? "Odhlášeno" : "Signed out"
            case "logout-all", "password":
                let reply = try await checkedJSON(Revoked.self, request: request)
                guard reply.signedOut else { throw URLError(.badServerResponse) }
                token = nil
                message = route == "password" ? (cz ? "Heslo změněno. Přihlas se znovu." : "Password changed. Sign in again.")
                    : (cz ? "Odhlášeno na všech zařízeních" : "Signed out on all devices")
            case "me":
                let result = try await checkedJSON(Preferred.self, request: request)
                guard result.preferredMode == selectedMode else { throw URLError(.badServerResponse) }
                message = cz ? "Aktivita uložena" : "Activity saved"
            case "login", "accounts":
                let login = try await checkedJSON(Login.self, request: request, expected: route == "accounts" ? 201 : 200)
                guard login.account.username.lowercased() == submittedUsername.lowercased(),
                      login.account.id.range(of: "^[a-f0-9]{32}$", options: .regularExpression) != nil,
                      login.token.utf8.count == 43,
                      login.token.range(of: "^[A-Za-z0-9_-]{43}$", options: .regularExpression) != nil,
                      login.expiresIn == 604800, Self.modes.contains(login.preferredMode) else {
                    throw URLError(.badServerResponse)
                }
                // Confirm the same immutable identity through the new bearer before storing it.
                var profileRequest = URLRequest(url: origin.appendingPathComponent("v1").appendingPathComponent("me"))
                profileRequest.setValue("Bearer " + login.token, forHTTPHeaderField: "Authorization")
                let profile = try await checkedJSON(Profile.self, request: profileRequest)
                guard profile.id == login.account.id, profile.username == login.account.username,
                      Self.modes.contains(profile.preferredMode) else { throw URLError(.badServerResponse) }
                username = profile.username; mode = profile.preferredMode; token = login.token
                message = cz ? "Přihlášeno" : "Signed in"
            default: throw URLError(.badURL)
            }
        } catch {
            let status = (error as? RequestFailure)?.status
            if route == "logout" { message = cz ? "Odhlášeno pouze lokálně" : "Signed out locally only" }
            else if route == "logout-all" {
                token = nil
                message = cz ? "Místní odhlášení. Ostatní zařízení nepotvrzena." : "Signed out locally. All-device revocation unconfirmed."
            } else if route == "password" && (status == nil || (status ?? 0) >= 500) {
                token = nil
                message = cz ? "Změna hesla nepotvrzena. Přihlas se znovu." : "Password change unconfirmed. Sign in again."
            }
            else if route == "accounts" && status == 403 { message = cz ? "Registrace je uzavřená." : "Registration is closed." }
            else if authenticatedRoute && status == 401 { message = cz ? "Relace vypršela. Přihlas se znovu." : "Session expired. Sign in again." }
            else { message = cz ? "Požadavek selhal. Zkontroluj údaje a připojení." : "Request failed. Check credentials and connection." }
        }
    }
}

private struct CommunityCard: View {
    @ObservedObject var account: CommunityAccount
    let cz: Bool
    @State private var password = ""
    @State private var currentPassword = ""
    @State private var newPassword = ""
    private func submit(_ route: String) {
        let secret = route == "password" ? currentPassword : ["login","accounts"].contains(route) ? password : ""
        let replacement = route == "password" ? newPassword : ""
        if ["login","accounts"].contains(route) { password = "" }
        if ["password","logout","logout-all"].contains(route) { currentPassword = ""; newPassword = "" }
        Task { await account.send(route, password: secret, newPassword: replacement, cz: cz) }
    }
    private var usernameInvalid: Bool { account.username.range(of: "^[A-Za-z0-9_-]{3,24}$", options: .regularExpression) == nil }
    var body: some View {
        LibertyCard(title: cz ? "ÚČET LIBERTYLINK" : "LIBERTYLINK ACCOUNT",
                    detail: account.origin?.host ?? (cz ? "Komunitní služba není nastavena." : "Community service is not configured.")) {
            HStack {
                Text(account.directory.isEmpty ? (cz ? "Veřejná hra nedostupná" : "Public play unavailable") : account.directory)
                    .font(.caption).foregroundStyle(Color.llGold)
                Spacer()
                Button(cz ? "Obnovit" : "Refresh") { submit("servers") }
            }
            Text(cz ? "Plánovaný trvalý svět bez kampaně. Práce, byty, garáže a závody. Stejná práva pro všechny, bez OP a výhod z traineru. Příběh patří do soukromého co-opu."
                    : "Planned persistent world with jobs, apartments, garages and races. Equal access, no OP or trainer perks. Story co-op is private only.")
                .font(.caption).foregroundStyle(Color.llMuted).fixedSize(horizontal: false, vertical: true)
            if account.signedIn {
                Text(account.username).bold()
                Picker(cz ? "Aktivita" : "Activity", selection: $account.mode) {
                    ForEach(["Freeroam","Jobs","Racing","Minigames"], id: \.self) { Text($0) }
                }
                HStack {
                    Button(cz ? "Uložit aktivitu" : "Save activity") { submit("me") }
                    Button(cz ? "Odhlásit" : "Sign out") { submit("logout") }
                }
                DisclosureGroup(cz ? "Zabezpečení účtu" : "Account security") {
                    SecureField(cz ? "Současné heslo" : "Current password", text: $currentPassword)
                    SecureField(cz ? "Nové heslo · min. 12 znaků" : "New password · 12+ characters", text: $newPassword)
                    Button(cz ? "Změnit heslo" : "Change password") { submit("password") }
                        .disabled(currentPassword.isEmpty || newPassword.count < 12 || newPassword == currentPassword)
                    Button(cz ? "Odhlásit všechna zařízení" : "Sign out all devices") { submit("logout-all") }
                }
            } else {
                TextField(cz ? "Uživatel" : "Username", text: $account.username)
                SecureField(cz ? "Vlastní heslo · min. 12 znaků" : "Unique password · 12+ characters", text: $password)
                HStack {
                    Button(cz ? "Přihlásit" : "Sign in") { submit("login") }
                        .disabled(!account.directoryVerified || usernameInvalid || password.count < 12)
                    Button(cz ? "Vytvořit účet" : "Register") { submit("accounts") }
                        .disabled(!account.directoryVerified || !account.registrationOpen || usernameInvalid || password.count < 12)
                }
            }
            Text(account.message.isEmpty ? (cz ? "Nikdy nepoužívej heslo Rockstar." : "Never use your Rockstar password.") : account.message)
                .font(.caption).foregroundStyle(Color.llMuted)
        }
        .disabled(account.origin == nil || account.busy)
    }
}
