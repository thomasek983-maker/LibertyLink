// SPDX-License-Identifier: GPL-3.0-only
import SwiftUI
import Foundation

private enum DashboardPage: String, CaseIterable, Identifiable {
    case home, multiplayer, servers, players, gameSetup, mods, diagnostics, keybinds, settings
    var id: String { rawValue }
    var symbol: String {
        switch self {
        case .home: return "house.fill"
        case .multiplayer: return "gamecontroller.fill"
        case .servers: return "server.rack"
        case .players: return "person.2.fill"
        case .gameSetup: return "folder.fill"
        case .mods: return "puzzlepiece.extension.fill"
        case .diagnostics: return "waveform.path.ecg"
        case .keybinds: return "keyboard"
        case .settings: return "slider.horizontal.3"
        }
    }
    func title(cz: Bool) -> String {
        switch self {
        case .home: return cz ? "Domů" : "Home"
        case .multiplayer: return "Multiplayer"
        case .servers: return cz ? "Servery" : "Servers"
        case .players: return cz ? "Hráči" : "Players"
        case .gameSetup: return cz ? "Nastavení hry" : "Game setup"
        case .mods: return "Mods"
        case .diagnostics: return cz ? "Diagnostika" : "Diagnostics"
        case .keybinds: return cz ? "Klávesy" : "Keybinds"
        case .settings: return cz ? "Nastavení" : "Settings"
        }
    }
    var subtitle: String {
        switch self {
        case .home: return "YOUR CITY. YOUR SESSION."
        case .multiplayer: return "FIND YOUR NEXT SESSION"
        case .servers: return "LOCAL NETWORK DISCOVERY"
        case .players: return "SESSION ROSTER"
        case .gameSetup: return "INSTALLATION & COMPATIBILITY"
        case .mods: return "EXTENSIONS & ADD-ONS"
        case .diagnostics: return "SYSTEM HEALTH"
        case .keybinds: return "CONTROLS"
        case .settings: return "PREFERENCES"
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

private struct MetricTile: View {
    let title: String
    let value: String
    let symbol: String
    var tint: Color = .llGold
    var body: some View {
        HStack(spacing: 13) {
            Image(systemName: symbol).font(.system(size: 17, weight: .semibold)).foregroundStyle(tint)
                .frame(width: 42, height: 42)
                .background(tint.opacity(0.12), in: RoundedRectangle(cornerRadius: 12))
            VStack(alignment: .leading, spacing: 3) {
                Text(value).font(.system(size: 19, weight: .bold, design: .rounded)).foregroundStyle(Color.llText)
                Text(title.uppercased()).font(.system(size: 9, weight: .bold)).tracking(1.1).foregroundStyle(Color.llMuted)
            }
            Spacer(minLength: 0)
        }
        .padding(15)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(Color.llPanel, in: RoundedRectangle(cornerRadius: 16, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 16, style: .continuous).stroke(Color.white.opacity(0.05), lineWidth: 1))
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
        .frame(minWidth: 1160, minHeight: 760)
        .onAppear {
            model.refresh()
            model.loadInterfaces()
            model.discover()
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

            Text(cz ? "HLAVNÍ MENU" : "WORKSPACE")
                .font(.system(size: 9, weight: .bold)).tracking(1.4)
                .foregroundStyle(Color.llMuted).padding(.horizontal, 11).padding(.bottom, 9)

            VStack(spacing: 4) {
                ForEach(DashboardPage.allCases) { item in
                    Button {
                        changePage(item)
                    } label: {
                        HStack(spacing: 12) {
                            Image(systemName: item.symbol).font(.system(size: 14, weight: .semibold)).frame(width: 19)
                            Text(item.title(cz: cz)).font(.system(size: 12, weight: activePage == item ? .semibold : .medium))
                            Spacer()
                            if activePage == item {
                                Capsule().fill(Color.llGold).frame(width: 3, height: 21)
                            }
                        }
                        .foregroundStyle(activePage == item ? Color.llText : Color.llMuted)
                        .padding(.horizontal, 12).padding(.vertical, 11)
                        .background(activePage == item ? Color.llGold.opacity(0.12) : Color.clear,
                                    in: RoundedRectangle(cornerRadius: 11, style: .continuous))
                    }
                    .buttonStyle(.plain)
                    .accessibilityAddTraits(activePage == item ? .isSelected : [])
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
                Text(activePage.subtitle)
                    .font(.system(size: 17, weight: .bold, design: .rounded)).foregroundStyle(Color.llText)
            }
            Spacer()
            HStack(spacing: 8) {
                Circle().fill(model.serverRunning ? Color.green : Color.llMuted).frame(width: 7, height: 7)
                Text(model.serverRunning ? (cz ? "HOSTOVÁNÍ AKTIVNÍ" : "HOST ACTIVE") : "LOCAL / VIRTUAL LAN")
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
        case .home: homePage
        case .multiplayer: multiplayerPage
        case .servers: serversPage
        case .players: unavailablePage(title: cz ? "Hráči" : "Players", detail: cz ? "Aktuální LLN3 protokol neposkytuje samostatný roster hráčů. Tato stránka zůstává vypnutá, dokud nebude podporována synchronizace profilu." : "The current LLN3 protocol does not expose a complete player roster. This page stays unavailable until player identity and roster support are implemented.")
        case .gameSetup: gameSetupPage
        case .mods: unavailablePage(title: "Mods", detail: cz ? "Správa modů zatím není implementována. Launcher nebude zobrazovat falešný seznam modů." : "Mod management is not implemented yet. The launcher will not show a fabricated mod list.")
        case .diagnostics: diagnosticsPage
        case .keybinds: keybindsPage
        case .settings: settingsPage
        }
    }

    private var homePage: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 20) {
                ZStack(alignment: .topTrailing) {
                    RoundedRectangle(cornerRadius: 24, style: .continuous)
                        .fill(LinearGradient(colors: [Color(red: 0.18, green: 0.15, blue: 0.10), Color.llPanel, Color.llPanel], startPoint: .topLeading, endPoint: .bottomTrailing))
                    Circle().stroke(Color.llGold.opacity(0.14), lineWidth: 1).frame(width: 290, height: 290).offset(x: 100, y: -115)
                    Circle().stroke(Color.llGold.opacity(0.09), lineWidth: 1).frame(width: 215, height: 215).offset(x: 60, y: -75)
                    VStack(alignment: .leading, spacing: 17) {
                        HStack(spacing: 8) {
                            Capsule().fill(Color.llGold).frame(width: 22, height: 3)
                            Text("ORIGINAL LIBERTY CITY").font(.system(size: 9, weight: .bold, design: .monospaced)).tracking(1.5).foregroundStyle(Color.llGold)
                        }
                        VStack(alignment: .leading, spacing: 4) {
                            Text(cz ? "Město čeká." : "The city is waiting.")
                                .font(.system(size: 34, weight: .black, design: .rounded)).foregroundStyle(Color.llText)
                            Text(cz ? "Připoj se do původního světa GTA IV." : "Join the original GTA IV world with your crew.")
                                .font(.system(size: 13)).foregroundStyle(Color.llMuted)
                        }
                        HStack(spacing: 12) {
                            Button { model.play() } label: {
                                Label(cz ? "HRÁT" : "PLAY", systemImage: "play.fill")
                                    .frame(minWidth: 128)
                            }.buttonStyle(ActionButtonStyle(primary: true))
                                .disabled(!model.installed || model.busy || model.gameRunning || !model.nicknameValid)
                            if model.launching {
                                Button(cz ? "ZRUŠIT" : "CANCEL") { model.cancelPlay() }
                                    .buttonStyle(ActionButtonStyle())
                            }
                            Button { changePage(.multiplayer) } label: {
                                Label(cz ? "PŘIPOJIT SE" : "JOIN SESSION", systemImage: "arrow.up.right")
                            }.buttonStyle(ActionButtonStyle())
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(30)
                }
                .frame(minHeight: 245)
                HStack(spacing: 12) {
                    MetricTile(title: cz ? "Nativní hra" : "Native game", value: model.installed ? (cz ? "Připravena" : "Ready") : (cz ? "Chybí" : "Missing"), symbol: "gamecontroller", tint: model.installed ? .green : .orange)
                    MetricTile(title: cz ? "LAN servery" : "LAN servers", value: "\(model.servers.count)", symbol: "server.rack")
                    MetricTile(title: cz ? "Server host" : "Host status", value: model.serverRunning ? "ONLINE" : "OFFLINE", symbol: "dot.radiowaves.left.and.right", tint: model.serverRunning ? .green : .llGold)
                }
                HStack(alignment: .top, spacing: 14) {
                    LibertyCard(title: cz ? "RYCHLÉ AKCE" : "QUICK ACTIONS", detail: cz ? "Základní operace launcheru" : "Common launcher actions") {
                        HStack(spacing: 9) {
                            Button { changePage(.servers); model.discover() } label: { Label(cz ? "Najít servery" : "Find servers", systemImage: "antenna.radiowaves.left.and.right") }.buttonStyle(ActionButtonStyle())
                            Button { changePage(.gameSetup) } label: { Label(cz ? "Nastavení hry" : "Game setup", systemImage: "folder") }.buttonStyle(ActionButtonStyle())
                        }
                        HStack(spacing: 9) {
                            Button { model.startServer() } label: { Label(cz ? "Hostovat LAN" : "Host LAN", systemImage: "plus.circle") }.buttonStyle(ActionButtonStyle())
                                .disabled(model.serverRunning || model.interfaces.isEmpty)
                            Button { changePage(.diagnostics) } label: { Label(cz ? "Diagnostika" : "Diagnostics", systemImage: "waveform.path.ecg") }.buttonStyle(ActionButtonStyle())
                        }
                    }
                    LibertyCard(title: cz ? "AKTUÁLNÍ STAV" : "SESSION STATUS") {
                        statusLine(symbol: "network", title: cz ? "Síť" : "Network", value: model.networkMessage)
                        statusLine(symbol: "server.rack", title: cz ? "Server" : "Server", value: model.serverRunning ? "HOSTED" : "Not connected")
                        statusLine(symbol: "person.crop.circle", title: cz ? "Přezdívka" : "Nickname", value: model.nickname.isEmpty ? "—" : model.nickname)
                    }
                }
            }
            .padding(28)
        }
    }

    private var multiplayerPage: some View { sessionBrowserPage }

    private var serversPage: some View { sessionBrowserPage }

    private var sessionBrowserPage: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 18) {
                HStack {
                    VStack(alignment: .leading, spacing: 6) {
                        Text("LIBERTY CITY / ONLINE").font(.system(size: 10, weight: .bold, design: .monospaced)).tracking(1.7).foregroundStyle(Color.llGold)
                        Text(cz ? "Vyber si relaci." : "Find your session.").font(.system(size: 32, weight: .black, design: .rounded)).foregroundStyle(Color.llText)
                        Text(cz ? "Skutečné LAN servery, přímé připojení a lokální hosting." : "Real LAN servers, quick connect and local hosting.").font(.system(size: 13)).foregroundStyle(Color.llMuted)
                    }
                    Spacer()
                    Label(cz ? "DŮVĚRYHODNÁ LAN" : "TRUSTED LAN", systemImage: "lock.shield.fill").font(.system(size: 11, weight: .bold)).foregroundStyle(Color.llGold)
                }.padding(20).frame(maxWidth: .infinity, alignment: .leading)
                    .background(LinearGradient(colors: [Color.llSurface, Color.llPanel, Color.llBackground], startPoint: .topLeading, endPoint: .bottomTrailing), in: RoundedRectangle(cornerRadius: 18))
                HStack(alignment: .top, spacing: 14) {
                    serverBrowserCard.frame(maxWidth: .infinity)
                    VStack(spacing: 14) {
                        directConnectCard
                        CommunityCard(account: community, cz: cz)
                    }.frame(width: 350)
                }
                hostCard
            }.padding(28)
        }
    }

    private var serverBrowserCard: some View {
        LibertyCard(title: cz ? "NALEZENÉ SERVERY" : "DISCOVERED SERVERS", detail: model.networkMessage) {
            HStack {
                Label("LOCAL / VIRTUAL LAN", systemImage: "wifi").font(.system(size: 10, weight: .bold)).foregroundStyle(Color.llGold)
                Spacer()
                Button { model.discover() } label: { Label(cz ? "Obnovit" : "Refresh", systemImage: "arrow.clockwise") }
                    .buttonStyle(ActionButtonStyle()).disabled(model.scanBusy)
            }
            serverList
        }
    }

    @ViewBuilder private var serverList: some View {
        if model.servers.isEmpty {
            VStack(spacing: 9) {
                Image(systemName: "network.slash").font(.system(size: 26)).foregroundStyle(Color.llMuted)
                Text(cz ? "Žádné servery nebyly nalezeny" : "No servers discovered").font(.system(size: 13, weight: .semibold))
                Text(cz ? "Zkontroluj LAN/VPN a firewall nebo použij přímé připojení." : "Check LAN/VPN and firewall, or use direct connect.")
                    .font(.system(size: 11)).foregroundStyle(Color.llMuted)
            }
            .frame(maxWidth: .infinity).padding(.vertical, 24)
        } else {
            ForEach(model.servers) { server in
                Button { model.choose(server) } label: {
                    HStack(spacing: 13) {
                        Image(systemName: "building.2.crop.circle").font(.system(size: 18)).foregroundStyle(Color.llGold)
                            .frame(width: 42, height: 42).background(Color.llGold.opacity(0.10), in: RoundedRectangle(cornerRadius: 11))
                        VStack(alignment: .leading, spacing: 4) {
                            Text("Liberty City").font(.system(size: 13, weight: .semibold)).foregroundStyle(Color.llText)
                            Text(server.id).font(.system(size: 10, design: .monospaced)).foregroundStyle(Color.llMuted)
                        }
                        Spacer()
                        Text("\(server.players)/\(server.cap)").font(.system(size: 11, weight: .semibold, design: .monospaced)).foregroundStyle(Color.llText)
                        Text("\(server.pingMs) ms").font(.system(size: 11, weight: .semibold, design: .monospaced)).foregroundStyle(Color.llGold).frame(width: 65, alignment: .trailing)
                        Image(systemName: model.selectedServer == server.id ? "checkmark.circle.fill" : "circle").font(.system(size: 12, weight: .bold)).foregroundStyle(model.selectedServer == server.id ? Color.llGold : Color.llMuted)
                    }
                    .padding(12)
                    .background(Color.llSurface.opacity(model.selectedServer == server.id ? 0.95 : 0.48), in: RoundedRectangle(cornerRadius: 13))
                }.buttonStyle(.plain)
            }
        }
    }

    private var directConnectCard: some View {
        LibertyCard(title: cz ? "PŘÍMÉ PŘIPOJENÍ" : "DIRECT CONNECT", detail: cz ? "Připojení přes privátní IPv4 adresu." : "Connect using a private IPv4 address.") {
            directFields
        }
    }

    private var directFields: some View {
        VStack(alignment: .leading, spacing: 11) {
            TextField(cz ? "Přezdívka" : "Nickname", text: $model.nickname)
                .textFieldStyle(.roundedBorder)
                .onChange(of: model.nickname) { if model.nicknameValid { model.save() } }
            if !model.nicknameValid {
                Text(cz ? "Max. 24 ASCII znaků: písmena, číslice, mezera, - a _." : "Max 24 ASCII characters: letters, digits, spaces, - and _.")
                    .font(.system(size: 10)).foregroundStyle(.orange)
            }
            HStack(spacing: 10) {
                TextField(cz ? "Privátní IPv4 adresa" : "Private IPv4 address", text: $model.host).textFieldStyle(.roundedBorder)
                TextField("Port", text: $model.port).frame(width: 70).textFieldStyle(.roundedBorder)
            }
            Button { model.play() } label: { Label(cz ? "PŘIPOJIT" : "JOIN", systemImage: "arrow.right").frame(maxWidth: .infinity) }
                .buttonStyle(ActionButtonStyle(primary: true))
                .disabled(!model.installed || model.busy || model.gameRunning || !model.nicknameValid)
            if model.launching {
                Button(cz ? "Zrušit" : "Cancel") { model.cancelPlay() }.buttonStyle(ActionButtonStyle())
            }
            Text(cz ? "Veřejný server browser a globální matchmaking zatím nejsou připojené." : "Public server listing and global matchmaking are not connected yet.")
                .font(.system(size: 10)).foregroundStyle(Color.llMuted)
        }
    }

    private var hostCard: some View {
        LibertyCard(title: cz ? "HOSTOVAT LOKÁLNÍ SERVER" : "HOST A LOCAL SERVER", detail: cz ? "Dostupné pro zařízení ve stejné nebo virtuální LAN síti." : "Available to devices on the same or virtual LAN.") {
            HStack(spacing: 10) {
                Picker(cz ? "Síťové rozhraní" : "Network interface", selection: $model.bind) {
                    ForEach(model.interfaces) { ip in Text("\(ip.ip) — \(ip.name)").tag(ip.ip) }
                }.labelsHidden().frame(maxWidth: .infinity)
                Button { model.loadInterfaces() } label: { Image(systemName: "arrow.clockwise") }.buttonStyle(ActionButtonStyle())
                if model.serverRunning {
                    Button { model.stopServer() } label: { Label(cz ? "ZASTAVIT" : "STOP", systemImage: "stop.fill") }.buttonStyle(ActionButtonStyle())
                } else {
                    Button { model.startServer() } label: { Label(cz ? "HOSTOVAT" : "HOST", systemImage: "play.fill") }.buttonStyle(ActionButtonStyle(primary: true))
                        .disabled(model.interfaces.isEmpty)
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

    private func unavailablePage(title: String, detail: String) -> some View {
        VStack(alignment: .leading, spacing: 18) {
            Text(title).font(.system(size: 25, weight: .bold, design: .rounded))
            LibertyCard(title: cz ? "NEDOSTUPNÉ V TOMTO BUILD" : "NOT AVAILABLE IN THIS BUILD", detail: detail) {
                HStack(spacing: 8) {
                    Image(systemName: "lock.fill").foregroundStyle(Color.llGold)
                    Text(cz ? "Bez falešných dat nebo nefunkčních tlačítek." : "No fabricated data or non-functional controls.")
                        .font(.system(size: 10, weight: .medium)).foregroundStyle(Color.llMuted)
                }
            }
            Spacer()
        }.padding(28)
    }

    private func unavailableNote(_ detail: String) -> some View {
        LibertyCard(title: cz ? "STAV IMPLEMENTACE" : "IMPLEMENTATION STATUS", detail: detail) {
            Label(cz ? "Zatím pouze informační" : "Informational only", systemImage: "info.circle")
                .font(.system(size: 10, weight: .semibold)).foregroundStyle(Color.llGold)
        }
    }

    private func statusLine(symbol: String, title: String, value: String) -> some View {
        HStack(spacing: 9) {
            Image(systemName: symbol).foregroundStyle(Color.llGold).frame(width: 18)
            Text(title).font(.system(size: 10)).foregroundStyle(Color.llMuted)
            Spacer()
            Text(value).font(.system(size: 10, weight: .medium)).foregroundStyle(Color.llText).lineLimit(1)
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
    @Published private var token: String?
    var signedIn: Bool { token != nil }
    let origin: URL? = {
        guard let raw = ProcessInfo.processInfo.environment["LL_COMMUNITY_ORIGIN"],
              let url = URL(string: raw), url.scheme == "https", url.host?.isEmpty == false,
              url.user == nil, url.password == nil, url.path.isEmpty, url.query == nil,
              url.fragment == nil else { return nil }
        return url
    }()
    private static let client: URLSession = {
        let config = URLSessionConfiguration.ephemeral
        config.httpShouldSetCookies = false
        config.urlCache = nil
        config.timeoutIntervalForResource = 8
        return URLSession(configuration: config, delegate: NoCommunityRedirect(), delegateQueue: nil)
    }()
    func requestCommunityEntry(challenge: String, previous: String?) async throws -> String {
        guard !busy, let origin, let session = token else { throw URLError(.userAuthenticationRequired) }
        let ticket = try await CommunityEntryV1.issue(client: Self.client, origin: origin, session: session,
                                                     challenge: challenge, previous: previous)
        guard token == session, !busy else { throw URLError(.cancelled) }
        return ticket
    }
    private struct Login: Decodable {
        struct Identity: Decodable { let username: String }
        let account: Identity
        let token: String
        let preferredMode: String
    }
    private struct Directory: Decodable {
        struct Entry: Decodable { let id, name, mode: String; let online, joinable: Bool }
        let servers: [Entry]
    }
    func send(_ route: String, password: String = "", cz: Bool) async {
        guard !busy, let origin else { return }
        busy = true
        defer {
            busy = false
            if route == "logout" { token = nil }
        }
        var request = URLRequest(url: origin.appendingPathComponent("v1").appendingPathComponent(route))
        request.httpMethod = route == "servers" ? "GET" : route == "me" ? "PATCH" : "POST"
        if let token, route != "servers" {
            request.setValue("Bearer " + token, forHTTPHeaderField: "Authorization")
        }
        do {
            if ["login","accounts","me"].contains(route) {
                let payload = route == "me" ? ["preferredMode":mode] : ["username":username,"password":password]
                request.httpBody = try JSONEncoder().encode(payload)
                request.setValue("application/json", forHTTPHeaderField: "Content-Type")
            }
            let (bytes, response) = try await Self.client.bytes(for: request)
            let status = (response as? HTTPURLResponse)?.statusCode
            if status == 401 { token = nil }
            guard status == 200 || status == 201 else { throw URLError(.badServerResponse) }
            var data = Data()
            for try await byte in bytes {
                guard data.count < 65536 else { throw URLError(.dataLengthExceedsMaximum) }
                data.append(byte)
            }
            switch route {
            case "servers":
                guard let row = try JSONDecoder().decode(Directory.self, from: data).servers.first,
                      row.id == "official-community", row.mode == "Freeroam", !row.joinable || row.online
                    else { throw URLError(.badServerResponse) }
                let state = row.joinable ? (cz ? "Klient nepodporován" : "Client unsupported") : "OFFLINE"
                directory = [row.name, row.mode, state].joined(separator: " · ")
            case "logout": message = cz ? "Odhlášeno" : "Signed out"
            case "me": message = cz ? "Aktivita uložena" : "Activity saved"
            default:
                let login = try JSONDecoder().decode(Login.self, from: data)
                guard login.account.username.lowercased() == username.lowercased(),
                      login.token.utf8.count == 43,
                      login.token.range(of: "^[A-Za-z0-9_-]{43}$", options: .regularExpression) != nil,
                      ["Freeroam","Jobs","Racing","Minigames"].contains(login.preferredMode)
                    else { throw URLError(.badServerResponse) }
                username = login.account.username
                mode = login.preferredMode
                token = login.token
                message = cz ? "Přihlášeno" : "Signed in"
            }
        } catch {
            if route == "servers" { directory = cz ? "Seznam nedostupný" : "Directory unavailable" }
            message = route == "logout" ? (cz ? "Odhlášeno pouze lokálně" : "Signed out locally only")
                : (cz ? "Zkontroluj údaje a připojení." : "Check credentials and connection.")
        }
    }
}

private struct CommunityCard: View {
    @ObservedObject var account: CommunityAccount
    let cz: Bool
    @State private var password = ""
    private func submit(_ route: String) {
        let secret = password
        password = ""
        Task { await account.send(route, password: secret, cz: cz) }
    }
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
            } else {
                TextField(cz ? "Uživatel" : "Username", text: $account.username)
                SecureField(cz ? "Vlastní heslo · min. 12 znaků" : "Unique password · 12+ characters", text: $password)
                HStack {
                    Button(cz ? "Přihlásit" : "Sign in") { submit("login") }
                    Button(cz ? "Vytvořit účet" : "Register") { submit("accounts") }
                }
            }
            Text(account.message.isEmpty ? (cz ? "Nikdy nepoužívej heslo Rockstar." : "Never use your Rockstar password.") : account.message)
                .font(.caption).foregroundStyle(Color.llMuted)
        }
        .disabled(account.origin == nil || account.busy)
    }
}
