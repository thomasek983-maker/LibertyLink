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
                    .font(.system(size: 11, weight: .semibold, design: .rounded))
                    .tracking(1.1)
                    .accessibilityAddTraits(.isHeader)
                    .foregroundStyle(Color.llMuted)
                if let detail {
                    Text(detail).font(.system(size: 12)).foregroundStyle(Color.llMuted).fixedSize(horizontal: false, vertical: true)
                }
            }
            content
        }
        .padding(18)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(Color.llPanel, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).stroke(Color.llLine, lineWidth: 1))
    }
}

private struct ActionButtonStyle: ButtonStyle {
    var primary = false
    @Environment(\.isEnabled) private var enabled
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 12, weight: .semibold, design: .rounded))
            .foregroundStyle(primary ? Color.llBackground : Color.llText)
            .padding(.horizontal, 14).frame(minHeight: 36)
            .background(primary ? Color.llGreen : Color.llSurface, in: RoundedRectangle(cornerRadius: 8, style: .continuous))
            .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).stroke(primary ? Color.clear : Color.llLine, lineWidth: 1))
            .opacity(!enabled ? 0.45 : configuration.isPressed ? 0.78 : 1)
            .animation(reduceMotion ? nil : .easeOut(duration: 0.12), value: configuration.isPressed)
    }
}
private extension Color {
    // Match the actual Windows dashboard colors. Gold is brand; green is actions/verified.
    static let llBackground = Color(red: 28/255, green: 30/255, blue: 34/255)
    static let llSidebar = Color(red: 23/255, green: 25/255, blue: 29/255)
    static let llTopBar = Color(red: 32/255, green: 35/255, blue: 41/255)
    static let llPanel = Color(red: 37/255, green: 41/255, blue: 47/255)
    static let llSurface = Color(red: 44/255, green: 48/255, blue: 55/255)
    static let llSelected = Color(red: 41/255, green: 54/255, blue: 47/255)
    static let llLine = Color(red: 56/255, green: 61/255, blue: 69/255)
    static let llGold = Color(red: 244/255, green: 189/255, blue: 78/255)
    static let llText = Color(red: 241/255, green: 243/255, blue: 245/255)
    static let llMuted = Color(red: 164/255, green: 172/255, blue: 181/255)
    static let llGreen = Color(red: 53/255, green: 208/255, blue: 127/255)
}
private struct StatusChip: View {
    let label: String
    let color: Color
    var symbol: String = "circle.fill"
    var body: some View {
        Label(label, systemImage: symbol)
            .font(.system(size: 10, weight: .semibold))
            .foregroundStyle(color)
            .padding(.horizontal, 9).padding(.vertical, 6)
            .background(color.opacity(0.10), in: Capsule())
            .fixedSize(horizontal: true, vertical: false)
    }
}

#if LL_DASHBOARD_PREVIEW
// ImageRenderer cannot rasterize native AppKit TextField editing surfaces.
// Only the synthetic, noninteractive preview shows this read-only value.
// The real launcher continues to create the native TextField and binding.
private struct DashboardStaticFieldReadout: View {
    let placeholder: String
    let value: String
    @Environment(\.isEnabled) private var enabled
    var body: some View {
        Text(value.isEmpty ? placeholder : value)
            .font(.system(size: 12))
            .foregroundStyle(value.isEmpty || !enabled ? Color.llMuted : Color.llText)
            .lineLimit(1).truncationMode(.middle)
            .padding(.horizontal, 8)
            .frame(maxWidth: .infinity, alignment: .leading)
            .frame(height: 24)
            .background(Color.llSidebar, in: RoundedRectangle(cornerRadius: 5))
            .overlay(RoundedRectangle(cornerRadius: 5).stroke(Color.llLine, lineWidth: 1))
            .opacity(enabled ? 1 : 0.7)
            .accessibilityLabel(placeholder)
            .accessibilityValue(value)
    }
}
#endif

@MainActor struct LibertyLinkDashboard: View {
    @StateObject private var model: Installer
    @AppStorage("LLMP_UI_LANGUAGE") private var language = MacLanguagePreference.code(stored:nil, systemLanguage:Locale.current.language.languageCode?.identifier)
    @AppStorage("LLMP_REDUCED_MOTION") private var reducedMotion = false
    @StateObject private var community: CommunityAccount
    @State private var activePage: DashboardPage = .servers
    @State private var installConfirm = false
    @Environment(\.accessibilityReduceMotion) private var systemReduceMotion
    private let previewLanguage: String?
    private let isPreview: Bool
    private var resolvedLanguage: String {
        MacLanguagePreference.code(stored:previewLanguage ?? language, systemLanguage:Locale.current.language.languageCode?.identifier)
    }
    private var cz: Bool { resolvedLanguage == "cs" }
    private var simpleMotion: Bool { reducedMotion || systemReduceMotion || isPreview }
    private var languageSelection: Binding<String> {
        if previewLanguage != nil { return .constant(resolvedLanguage) }
        return Binding(get: { resolvedLanguage }, set: {
            language = MacLanguagePreference.code(stored:$0, systemLanguage:Locale.current.language.languageCode?.identifier)
        })
    }
    init() {
        _model = StateObject(wrappedValue: Installer()); _community = StateObject(wrappedValue: CommunityAccount())
        previewLanguage = nil; isPreview = false
    }
    #if LL_DASHBOARD_PREVIEW
    init(preview: MacDashboardPreviewState, language: String, directory: URL) {
        _model = StateObject(wrappedValue: Installer(preview: preview, temporaryDirectory: directory))
        _community = StateObject(wrappedValue: CommunityAccount(preview: true))
        _activePage = State(initialValue: preview == .host ? .host : .servers)
        previewLanguage = language; isPreview = true
    }
    #endif

    var body: some View {
        HStack(spacing: 0) {
            sidebar
            VStack(spacing: 0) {
                topBar
                Rectangle().fill(Color.white.opacity(0.055)).frame(height: 1)
                ZStack {
                    pageContent
                        .id(activePage)
                        .transition(simpleMotion ? .opacity : .asymmetric(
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
        .frame(minWidth: 880, minHeight: 620)
        .allowsHitTesting(!isPreview)
        .onAppear {
            guard !isPreview else { return }
            model.refresh()
            model.loadInterfaces()
            model.discover()
        }
        .task {
            guard !isPreview else { return }
            if community.origin != nil { await community.send("servers", cz: cz) }
        }
        .overlay(alignment: .topTrailing) {
            if isPreview {
                Text("SYNTHETIC PREVIEW · STATIC FIELDS").font(.system(size: 9, weight: .bold, design: .monospaced))
                    .padding(5).background(Color.llGold).foregroundStyle(Color.llBackground)
                    .accessibilityLabel("Synthetic preview; read-only field representations, no live server data")
            }
        }
        .alert(cz ? "Sestavit nativní hru?" : "Build native game?", isPresented: $installConfirm) {
            Button(cz ? "Pokračovat" : "Continue") { model.install() }
            Button(cz ? "Vybrat externí APFS složku" : "Choose external APFS folder") { model.install(external: true) }
            Button(cz ? "Zrušit" : "Cancel", role: .cancel) {}
        } message: {
            Text(cz
                 ? "Sestavení používá tvoji vlastní kopii GTA IV. Herní soubory se neodesílají."
                 : "The build uses your own GTA IV copy. Game files are never uploaded.")
        }
        .alert(cz ? "Sestavení hry se nepovedlo" : "The game build failed",
               isPresented: Binding(get: { model.installProblem != nil }, set: { if !$0 { model.installProblem = nil } })) {
            if model.installNeedsSpace {
                Button(cz ? "Vybrat externí APFS složku" : "Choose external APFS folder") { model.install(external: true) }
            }
            Button(cz ? "Zobrazit záznam" : "Show log") {
                NSWorkspace.shared.activateFileViewerSelecting([FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Logs/LibertyLink/native-build.log")])
            }
            Button("OK", role: .cancel) {}
        } message: {
            Text((model.installProblem ?? "") + (cz ? "\n\nPůvodní hra zůstala beze změny." : "\n\nThe previous game was not changed."))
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
                                Capsule().fill(Color.llGreen).frame(width: 3, height: 21)
                            }
                        }
                        .foregroundStyle(activePage.section == item ? Color.llText : Color.llMuted)
                        .padding(.horizontal, 12).padding(.vertical, 11)
                        .background(activePage.section == item ? Color.llSelected : Color.clear,
                                    in: RoundedRectangle(cornerRadius: 11, style: .continuous))
                    }
                    .buttonStyle(.plain)
                    .accessibilityAddTraits(activePage.section == item ? .isSelected : [])
                }
            }

            Spacer(minLength: 22)
            LibertyCard(title: cz ? "STAV KLIENTA" : "CLIENT STATUS") {
                HStack(spacing: 8) {
                    Circle().fill(model.installed && model.currentNativeRevision ? Color.llGreen : Color.orange).frame(width: 8, height: 8)
                    Text(model.installed ? (model.currentNativeRevision ? (cz ? "Nativní build připraven" : "Native build ready") : (cz ? "Vyžaduje aktualizaci" : "Update required")) : (cz ? "Vyžaduje nastavení" : "Setup required"))
                        .font(.system(size: 10, weight: .medium)).foregroundStyle(Color.llText)
                }
                Text("\(model.version) · LAN").font(.system(size: 8, weight: .bold, design: .monospaced)).tracking(0.8).foregroundStyle(Color.llMuted)
            }
            .padding(.bottom, 14)

            HStack(spacing: 7) {
                Image(systemName: "globe").foregroundStyle(Color.llGold)
                Picker(cz ? "Jazyk" : "Language", selection: languageSelection) {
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
        .frame(width: 212)
        .background(Color.llSidebar)
        .overlay(alignment: .trailing) { Rectangle().fill(Color.white.opacity(0.055)).frame(width: 1) }
    }

    private var hostChip: StatusChip {
        switch model.hostPhase {
        case .idle: return StatusChip(label: cz ? "LAN / VPN" : "LAN / VPN", color: .llMuted, symbol: "network")
        case .verifying: return StatusChip(label: cz ? "OVĚŘUJI LAN" : "VERIFYING LAN", color: .llGold, symbol: "clock")
        case .verified: return StatusChip(label: cz ? "LAN OVĚŘENA" : "LAN VERIFIED", color: .llGreen, symbol: "checkmark.circle.fill")
        case .unverified: return StatusChip(label: cz ? "LAN NEOVĚŘENA" : "LAN UNVERIFIED", color: .orange, symbol: "exclamationmark.triangle.fill")
        case .stopping: return StatusChip(label: cz ? "ZASTAVUJI" : "STOPPING", color: .llGold, symbol: "clock")
        case .failed: return StatusChip(label: cz ? "HOST SELHAL" : "HOST FAILED", color: .orange, symbol: "exclamationmark.triangle.fill")
        }
    }

    private var topBar: some View {
        HStack(spacing: 16) {
            VStack(alignment: .leading, spacing: 3) {
                Text(activePage.title(cz: cz).uppercased())
                    .font(.system(size: 10, weight: .semibold)).tracking(1.1).foregroundStyle(Color.llMuted)
                Text(activePage == .servers
                     ? (cz ? "Multiplayer / výběr serveru" : "Multiplayer / choose a server")
                     : activePage.title(cz: cz))
                    .font(.system(size: 17, weight: .bold, design: .rounded)).foregroundStyle(Color.llText)
            }
            Spacer()
            hostChip
        }
        .padding(.horizontal, 24).padding(.vertical, 15)
        .background(Color.llTopBar)
    }

    private var bottomBar: some View {
        HStack {
            Text("LIBERTYLINK / \(model.version)")
            Spacer()
            Text(model.networkMessage)
                .lineLimit(1).truncationMode(.tail).help(model.networkMessage)
            Image(systemName: model.busy ? "arrow.triangle.2.circlepath" : "info.circle")
                .foregroundStyle(model.busy ? Color.llGold : Color.llMuted)
                .accessibilityHidden(true)
        }
        .font(.system(size: 9, weight: .medium, design: .monospaced))
        .foregroundStyle(Color.llMuted)
        .padding(.horizontal, 28).padding(.vertical, 12)
        .background(Color.llSidebar)
        .overlay(alignment: .top) { Rectangle().fill(Color.white.opacity(0.055)).frame(height: 1) }
    }

    // ImageRenderer does not render macOS AppKit-backed ScrollView subtrees.
    // The preview builds the exact same page content in a clipped static viewport;
    // production keeps the actual interactive native ScrollView and its layout.
    @ViewBuilder private func dashboardScroll<Content: View>(@ViewBuilder content: () -> Content) -> some View {
        #if LL_DASHBOARD_PREVIEW
        if isPreview {
            let page = content()
            GeometryReader { geometry in
                page
                    .frame(width: geometry.size.width, alignment: .topLeading)
                    .fixedSize(horizontal: false, vertical: true)
                    .frame(width: geometry.size.width, height: geometry.size.height, alignment: .topLeading)
                    .clipped()
            }
        } else {
            ScrollView { content() }
        }
        #else
        ScrollView { content() }
        #endif
    }

    @ViewBuilder private var pageContent: some View {
        switch activePage {
        case .servers: sessionBrowserPage
        case .host:
            dashboardScroll {
                VStack(alignment: .leading, spacing: 16) {
                    hostCard
                    Button { changePage(.servers) } label: {
                        Label(cz ? "Zpět na servery" : "Back to servers", systemImage: "arrow.left")
                    }.buttonStyle(ActionButtonStyle())
                }.padding(28)
            }
        case .community:
            dashboardScroll {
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
        dashboardScroll {
            VStack(alignment: .leading, spacing: 16) {
                HStack(alignment: .center, spacing: 12) {
                    VStack(alignment: .leading, spacing: 5) {
                        Text(cz ? "Výběr serveru" : "Server browser")
                            .font(.system(size: 31, weight: .bold, design: .rounded))
                            .foregroundStyle(Color.llText).accessibilityAddTraits(.isHeader)
                        Text(cz ? "Soukromé kooperativní hraní s přáteli přes LAN nebo VPN." : "Private co-op with friends on a trusted LAN or VPN.")
                            .font(.system(size: 13)).foregroundStyle(Color.llMuted).fixedSize(horizontal: false, vertical: true)
                    }
                    Spacer(minLength: 0)
                    Button { changePage(.host) } label: {
                        Label(cz ? "Hostovat LAN" : "Host LAN", systemImage: "plus.circle")
                    }.buttonStyle(ActionButtonStyle())
                }
                // A narrower window stacks the same content instead of clipping rows or controls.
                ViewThatFits(in: .horizontal) {
                    HStack(alignment: .top, spacing: 14) {
                        serverBrowserCard.frame(minWidth: 420, maxWidth: .infinity)
                        directConnectCard.frame(width: 294)
                    }
                    VStack(alignment: .leading, spacing: 14) {
                        serverBrowserCard
                        directConnectCard
                    }
                }
            }.padding(22)
        }
    }

    private var communityChip: StatusChip {
        if community.origin == nil { return StatusChip(label: cz ? "NENASTAVENO" : "NOT CONFIGURED", color: .llMuted, symbol: "minus.circle") }
        switch community.directoryState {
        case .unknown: return StatusChip(label: cz ? "NEOVĚŘENO" : "UNVERIFIED", color: .llMuted, symbol: "questionmark.circle")
        case .checking: return StatusChip(label: cz ? "OVĚŘUJI" : "CHECKING", color: .llGold, symbol: "clock")
        case .offline: return StatusChip(label: "OFFLINE", color: .llMuted, symbol: "lock.fill")
        case .entryClosed: return StatusChip(label: cz ? "ONLINE · VSTUP UZAVŘEN" : "ONLINE · ENTRY CLOSED", color: .llGold, symbol: "lock.fill")
        case .unsupportedClient: return StatusChip(label: cz ? "ONLINE · KLIENT NEPODPOROVÁN" : "ONLINE · CLIENT UNSUPPORTED", color: .llGold, symbol: "lock.fill")
        case .unavailable: return StatusChip(label: cz ? "NEDOSTUPNÉ" : "UNAVAILABLE", color: .orange, symbol: "exclamationmark.triangle.fill")
        }
    }

    private var serverBrowserCard: some View {
        LibertyCard(title: cz ? "SERVERY" : "SERVERS") {
            HStack {
                Label("COMMUNITY", systemImage: "globe")
                    .font(.system(size: 11, weight: .semibold)).foregroundStyle(Color.llGold)
                Spacer()
                Button { Task { await community.send("servers", cz: cz) } } label: { Image(systemName: "arrow.clockwise") }
                    .buttonStyle(ActionButtonStyle())
                    .disabled(community.origin == nil || community.busy)
                    .accessibilityLabel(cz ? "Obnovit Community" : "Refresh Community")
            }
            VStack(alignment: .leading, spacing: 10) {
                HStack(alignment: .center, spacing: 10) {
                    Image(systemName: "building.2.fill").font(.system(size: 19))
                        .foregroundStyle(Color.llGold).frame(width: 40, height: 40)
                        .background(Color.llGold.opacity(0.10), in: RoundedRectangle(cornerRadius: 8))
                        .accessibilityHidden(true)
                    VStack(alignment: .leading, spacing: 4) {
                        Text(community.directoryName ?? "LibertyLink Community").font(.system(size: 14, weight: .semibold)).foregroundStyle(Color.llText).lineLimit(1)
                        Text(cz ? "Oficiální freeroam · bez kampaně" : "Official freeroam · no campaign")
                            .font(.system(size: 11)).foregroundStyle(Color.llMuted)
                    }
                    Spacer(minLength: 4)
                    Button { changePage(.community) } label: { Label(cz ? "Účet" : "Account", systemImage: "person.crop.circle") }
                        .buttonStyle(ActionButtonStyle())
                }
                communityChip
                if community.directoryVerified, let count = community.directoryPlayers, let maximum = community.directoryCapacity {
                    Text(cz ? "\(count)/\(maximum) v ověřeném seznamu" : "\(count)/\(maximum) in verified listing")
                        .font(.system(size: 11, design: .monospaced)).foregroundStyle(Color.llMuted)
                }
                Label(cz ? "Community zatím není možné hrát. Účet neznamená přístup do hry."
                      : "Community play is not yet available. An account does not unlock gameplay.",
                      systemImage: "lock.fill")
                    .font(.system(size: 11)).foregroundStyle(Color.llMuted)
                    .fixedSize(horizontal: false, vertical: true)
            }
            .padding(12).background(Color.llSurface, in: RoundedRectangle(cornerRadius: 10))
            Divider().overlay(Color.llLine)
            HStack {
                Label("LAN / VPN", systemImage: "wifi")
                    .font(.system(size: 11, weight: .semibold)).foregroundStyle(Color.llGreen)
                if !model.scanBusy && !model.discoveryFailed {
                    StatusChip(label: "\(model.servers.count)", color: .llMuted, symbol: "server.rack")
                }
                Spacer()
                Button { model.discover() } label: { Label(cz ? "Obnovit" : "Refresh", systemImage: "arrow.clockwise") }
                    .buttonStyle(ActionButtonStyle()).disabled(model.scanBusy || model.busy || model.gameRunning)
            }
            serverList
        }
    }

    @ViewBuilder private var serverList: some View {
        if model.scanBusy {
            HStack(spacing: 10) {
                ProgressView().controlSize(.small)
                Text(cz ? "Hledám LAN servery…" : "Scanning for LAN servers…")
                    .font(.system(size: 12)).foregroundStyle(Color.llMuted)
            }.frame(maxWidth: .infinity, minHeight: 86)
        } else if model.discoveryFailed {
            Label(cz ? "Obnovení se nezdařilo. Opakuj hledání nebo zadej adresu přímo."
                  : "Refresh failed. Retry or enter an address directly.", systemImage: "exclamationmark.triangle")
                .font(.system(size: 12)).foregroundStyle(Color.orange).fixedSize(horizontal: false, vertical: true)
                .frame(maxWidth: .infinity, alignment: .leading).padding(.vertical, 12)
        } else if model.servers.isEmpty {
            VStack(spacing: 8) {
                Image(systemName: "network.slash").font(.system(size: 28)).foregroundStyle(Color.llMuted)
                Text(cz ? "Žádné aktuální LAN servery" : "No current LAN servers").font(.system(size: 14, weight: .semibold))
                Text(cz ? "Použij přímé připojení, zkontroluj VPN a firewall nebo založ vlastní server."
                     : "Use direct connect, check VPN and firewall, or host your own server.")
                    .font(.system(size: 12)).foregroundStyle(Color.llMuted).multilineTextAlignment(.center)
            }.frame(maxWidth: .infinity).padding(.vertical, 20)
        } else {
            HStack(spacing: 10) {
                Text(cz ? "SERVER" : "SERVER").frame(maxWidth: .infinity, alignment: .leading)
                Text(cz ? "HRÁČI" : "PLAYERS").frame(width: 58, alignment: .trailing)
                Text("PING").frame(width: 58, alignment: .trailing)
                Spacer().frame(width: 14)
            }.font(.system(size: 9, weight: .semibold, design: .monospaced)).foregroundStyle(Color.llMuted).padding(.horizontal, 10)
            ForEach(model.servers) { server in
                let selected = model.selectedServer == server.id && model.host == server.ip && model.port == String(server.port)
                let full = server.players >= server.cap
                Button { model.choose(server) } label: {
                    HStack(spacing: 10) {
                        Image(systemName: "building.2.crop.circle").font(.system(size: 18)).foregroundStyle(selected ? Color.llGreen : Color.llGold)
                            .frame(width: 36, height: 36).background(Color.llSidebar, in: RoundedRectangle(cornerRadius: 8))
                            .accessibilityHidden(true)
                        VStack(alignment: .leading, spacing: 4) {
                            Text(server.advertisedName ?? (cz ? "LAN relace" : "LAN session")).font(.system(size: 13, weight: .semibold)).foregroundStyle(Color.llText).lineLimit(1).help(server.advertisedName ?? server.id)
                            Text(server.id).font(.system(size: 11, design: .monospaced)).foregroundStyle(Color.llMuted).lineLimit(1).truncationMode(.middle)
                                .help(server.id)
                        }.frame(maxWidth: .infinity, alignment: .leading)
                        Text(full ? (cz ? "Plný" : "Full") : "\(server.players)/\(server.cap)")
                            .font(.system(size: 11, weight: .semibold, design: .monospaced))
                            .foregroundStyle(full ? Color.orange : Color.llText).frame(width: 58, alignment: .trailing)
                        Text("\(server.pingMs) ms").font(.system(size: 11, weight: .semibold, design: .monospaced))
                            .foregroundStyle(Color.llMuted).frame(width: 58, alignment: .trailing)
                        Image(systemName: selected ? "checkmark.circle.fill" : "circle").font(.system(size: 13, weight: .semibold))
                            .foregroundStyle(selected ? Color.llGreen : Color.llMuted).frame(width: 14)
                    }
                    .padding(10)
                    .background(selected ? Color.llSelected : Color.llSurface, in: RoundedRectangle(cornerRadius: 8))
                    .overlay(RoundedRectangle(cornerRadius: 8).stroke(selected ? Color.llGreen.opacity(0.65) : Color.llLine, lineWidth: 1))
                    .contentShape(Rectangle())
                }.buttonStyle(.plain).disabled(full || model.busy || model.gameRunning)
                    .opacity(full ? 0.70 : 1)
                    .accessibilityLabel("\(server.advertisedName ?? (cz ? "LAN relace" : "LAN session")), \(server.id), \(server.players)/\(server.cap), \(server.pingMs) ms")
                    .accessibilityHint(Text(cz ? "Vybere server; hru spustíš tlačítkem Připojit." : "Selects the server; use Join to launch."))
                    .accessibilityAddTraits(selected ? .isSelected : [])
            }
            Text(cz ? "Výsledky posledního hledání. Ping je odezva discovery, ne latence ve hře."
                 : "Latest scan. Ping is discovery response time, not in-game latency.")
                .font(.system(size: 10)).foregroundStyle(Color.llMuted)
        }
    }

    private var directConnectCard: some View {
        LibertyCard(title: cz ? "RYCHLÉ PŘIPOJENÍ" : "QUICK CONNECT", detail: cz ? "Pouze důvěryhodná LAN / VPN." : "Trusted LAN / VPN only.") {
            directFields
        }
    }
    private var joinExplanation: String {
        switch model.joinBlock {
        case nil: return cz ? "Připraveno. Připojení ověří oba UDP porty i hru." : "Ready. Join checks both UDP ports and your game."
        case .busy: return cz ? "Probíhá příprava nebo spuštění." : "A setup or launch operation is in progress."
        case .gameRunning: return cz ? "Nejdřív ukonči běžící hru." : "Close the current game before joining again."
        case .setupRequired: return cz ? "Nejdřív vyber GTA IV a sestav nativní hru." : "Select GTA IV and build the native game first."
        case .outdated: return cz ? "Nativní build vyžaduje aktualizaci." : "The native build needs an update."
        case .invalidEndpoint: return cz ? "Zadej privátní IPv4 a port 1024–65535." : "Enter a private IPv4 address and port 1024–65535."
        case .invalidNickname: return cz ? "Přezdívka může mít max. 24 ASCII znaků." : "Nickname must use at most 24 ASCII characters."
        case .interfaceRequired: return cz ? "Vyber dostupné síťové rozhraní v Hostovat LAN." : "Choose an available network interface in Host LAN."
        case .staleSelection: return cz ? "Seznam byl obnoven. Vyber server znovu nebo potvrď adresu." : "The listing changed. Reselect a server or confirm the address."
        case .hostNotReady: return cz ? "Vlastní LAN zatím neprošla kontrolou." : "Your local LAN relay has not passed verification."
        }
    }
    // Keep the same bindings, placeholders and native field style in the shipped UI.
    // Preview-only readouts share the actual model values and parent field labels.
    @ViewBuilder private func dashboardTextField(_ placeholder: String, text: Binding<String>) -> some View {
        #if LL_DASHBOARD_PREVIEW
        if isPreview {
            DashboardStaticFieldReadout(placeholder: placeholder, value: text.wrappedValue)
        } else {
            TextField(placeholder, text: text)
        }
        #else
        TextField(placeholder, text: text)
        #endif
    }
    private var sharedWorldControl: some View {
        VStack(alignment: .leading, spacing: 5) {
            Toggle(cz ? "Sdílený svět (test)" : "Shared world (test)", isOn: $model.sharedWorldTest).tint(Color.llGold)
            Text(cz ? "Test sdílení prostředí, lidí a aut hostitele. Zapněte u obou hráčů před spuštěním. Vlastní lidé a provoz mohou zůstat; skutečný stav ověřte v F10." : "Tests host environment, people and vehicle sharing. Enable on both launchers before starting. Local people and traffic may remain; check actual status in F10.")
                .font(.system(size: 10)).foregroundStyle(Color.llMuted).fixedSize(horizontal: false, vertical: true)
        }.disabled(model.busy || model.gameRunning)
    }
    private var directFields: some View {
        VStack(alignment: .leading, spacing: 12) {
            VStack(alignment: .leading, spacing: 5) {
                Text(cz ? "Přezdívka (volitelná)" : "Nickname (optional)").font(.system(size: 11, weight: .semibold)).foregroundStyle(Color.llMuted)
                dashboardTextField(cz ? "Přezdívka" : "Nickname", text: $model.nickname)
                    .textFieldStyle(.roundedBorder)
                    .onChange(of: model.nickname) { if model.nicknameValid { model.save() } }
            }.disabled(model.busy || model.gameRunning)
            if !model.nicknameValid {
                Text(cz ? "24 ASCII znaků: písmena, číslice, mezera, - a _." : "24 ASCII characters: letters, digits, spaces, - and _.")
                    .font(.system(size: 11)).foregroundStyle(.orange).fixedSize(horizontal: false, vertical: true)
            }
            VStack(alignment: .leading, spacing: 5) {
                Text(cz ? "IP adresa serveru" : "Server IP address").font(.system(size: 11, weight: .semibold)).foregroundStyle(Color.llMuted)
                dashboardTextField("192.168.1.10", text: $model.host).textFieldStyle(.roundedBorder)
                    .accessibilityLabel(cz ? "Privátní IPv4 adresa serveru" : "Private IPv4 server address")
            }.disabled(model.busy || model.gameRunning)
            HStack(alignment: .center, spacing: 10) {
                VStack(alignment: .leading, spacing: 5) {
                    Text("Port").font(.system(size: 11, weight: .semibold)).foregroundStyle(Color.llMuted)
                    dashboardTextField("27890", text: $model.port).textFieldStyle(.roundedBorder).frame(width: 92).accessibilityLabel("Port")
                }.disabled(model.busy || model.gameRunning)
                Spacer(minLength: 0)
                if model.selectedServer != nil {
                    StatusChip(label: cz ? "VYBRÁNO" : "SELECTED", color: .llGreen, symbol: "checkmark")
                } else {
                    StatusChip(label: cz ? "PŘÍMÉ IP" : "DIRECT IP", color: .llMuted, symbol: "network")
                }
            }
            if model.selectionNeedsConfirmation {
                Button { model.confirmManualAddress() } label: {
                    Label(cz ? "Potvrdit zadanou adresu" : "Confirm direct address", systemImage: "checkmark")
                }.buttonStyle(ActionButtonStyle()).disabled(model.busy || model.gameRunning)
            }
            sharedWorldControl
            Button { model.play() } label: { Label(cz ? "PŘIPOJIT LAN" : "JOIN LAN", systemImage: "arrow.right").frame(maxWidth: .infinity) }
                .buttonStyle(ActionButtonStyle(primary: true))
                .disabled(model.joinBlock != nil)
                .help(joinExplanation)
            if model.launching {
                Button { model.cancelPlay() } label: { Label(cz ? "Zrušit připojení" : "Cancel join", systemImage: "xmark").frame(maxWidth: .infinity) }
                    .buttonStyle(ActionButtonStyle())
            }
            if !model.installed || !model.currentNativeRevision || model.game.isEmpty {
                Button { changePage(.gameSetup) } label: {
                    Label(cz ? "Připravit / aktualizovat hru" : "Set up / update game", systemImage: "hammer").frame(maxWidth: .infinity)
                }.buttonStyle(ActionButtonStyle()).disabled(model.busy || model.gameRunning)
            } else if model.joinBlock == .interfaceRequired || model.joinBlock == .hostNotReady {
                Button { changePage(.host) } label: {
                    Label(cz ? "Otevřít síťové nastavení" : "Open network setup", systemImage: "slider.horizontal.3").frame(maxWidth: .infinity)
                }.buttonStyle(ActionButtonStyle())
            }
            Label(joinExplanation, systemImage: model.joinBlock == nil ? "checkmark.circle" : "info.circle")
                .font(.system(size: 11)).foregroundStyle(model.joinBlock == nil ? Color.llGreen : Color.llMuted)
                .fixedSize(horizontal: false, vertical: true)
        }
    }

    private var hostCard: some View {
        LibertyCard(title: cz ? "HOSTOVAT LOKÁLNÍ SERVER" : "HOST A LOCAL SERVER", detail: cz ? "Samostatný LAN relay. Pouze pro přátele ve stejné nebo virtuální síti." : "Independent LAN relay. Only for friends on the same or virtual LAN.") {
            hostChip
            if !model.serverEndpoint.isEmpty {
                VStack(alignment: .leading, spacing: 7) {
                    if MacDashboardPolicy.lanName(model.serverDisplayName) { Text(model.serverDisplayName).font(.system(size: 15, weight: .semibold)).foregroundStyle(Color.llText).lineLimit(1) }
                    Text(cz ? "Aktuální adresa relay" : "Current relay address").font(.system(size: 11, weight: .semibold)).foregroundStyle(Color.llMuted)
                    Text(model.serverEndpoint).font(.system(size: 22, weight: .semibold, design: .monospaced)).foregroundStyle(Color.llText).textSelection(.enabled)
                    HStack(spacing: 10) {
                        Button { model.copyHostedAddress() } label: { Label(cz ? "Zkopírovat pozvánku" : "Copy invite", systemImage: "doc.on.doc") }
                            .buttonStyle(ActionButtonStyle()).disabled(!model.hostedAddressReady)
                        Button { model.useHostedAddress(); changePage(.servers) } label: { Label(cz ? "Použít adresu" : "Use hosted address", systemImage: "arrow.right") }
                            .buttonStyle(ActionButtonStyle(primary: true)).disabled(!model.hostedAddressReady || model.busy || model.gameRunning)
                    }
                }.padding(14).frame(maxWidth: .infinity, alignment: .leading)
                    .background(Color.llSurface, in: RoundedRectangle(cornerRadius: 9))
            }
            VStack(alignment: .leading, spacing: 8) {
                Text(cz ? "Název LAN serveru" : "LAN display name").font(.system(size: 11, weight: .semibold)).foregroundStyle(Color.llMuted)
                dashboardTextField("LibertyLink Session", text: $model.hostName).textFieldStyle(.roundedBorder)
                    .disabled(model.busy || model.gameRunning || model.serverRunning)
                    .onChange(of: model.hostName) { if MacDashboardPolicy.lanName(model.hostName) { model.save() } }
                Text(cz ? "1–32 ASCII znaků: písmena, číslice, mezera, - a _. Začni a skonči písmenem nebo číslicí; bez osobních údajů."
                     : "1–32 ASCII letters, numbers, spaces, - or _. Start and end with a letter/number; avoid personal details.")
                    .font(.system(size: 11)).foregroundStyle(MacDashboardPolicy.lanName(model.hostName) ? Color.llMuted : Color.orange).fixedSize(horizontal:false,vertical:true)
                Text(cz ? "Síťové rozhraní (LAN / VPN)" : "Network interface (LAN / VPN)").font(.system(size: 11, weight: .semibold)).foregroundStyle(Color.llMuted)
                HStack(spacing: 10) {
                    Picker(cz ? "Síťové rozhraní" : "Network interface", selection: $model.bind) {
                        if model.interfaces.isEmpty { Text(cz ? "Žádná dostupná rozhraní" : "No eligible interfaces").tag("") }
                        ForEach(model.interfaces) { ip in Text("\(ip.ip) — \(ip.name)").tag(ip.ip) }
                    }.labelsHidden().frame(maxWidth: .infinity).disabled(model.busy || model.gameRunning || model.serverRunning || model.interfacesBusy)
                    Button { model.loadInterfaces() } label: { Image(systemName: "arrow.clockwise") }
                        .buttonStyle(ActionButtonStyle()).disabled(model.busy || model.gameRunning || model.serverRunning || model.interfacesBusy)
                        .accessibilityLabel(cz ? "Obnovit rozhraní" : "Refresh network interfaces")
                    if model.interfacesBusy { ProgressView().controlSize(.small) }
                }
                if model.interfacesFailed || (model.interfaces.isEmpty && !model.interfacesBusy) {
                    Text(cz ? "Není dostupné vhodné rozhraní. Připoj LAN/VPN a obnov seznam." : "No eligible interface. Connect to LAN/VPN and refresh.")
                        .font(.system(size: 11)).foregroundStyle(.orange)
                }
                Text(cz ? "Port hostovaného serveru" : "Hosting port").font(.system(size: 11, weight: .semibold)).foregroundStyle(Color.llMuted)
                dashboardTextField("27890", text: $model.hostPort).frame(width: 112).textFieldStyle(.roundedBorder)
                    .accessibilityLabel(cz ? "Port hostovaného serveru" : "Hosting port")
                    .disabled(model.serverRunning || model.busy || model.gameRunning)
                if !MacDashboardPolicy.hostingPort(model.hostPort) {
                    Text(cz ? "Port musí být 1024–65535, kromě 27891 (discovery)." : "Port must be 1024–65535, except 27891 (discovery).").font(.system(size: 11)).foregroundStyle(.orange)
                }
            }
            HStack(spacing: 10) {
                if model.serverRunning || model.hostPhase == .stopping {
                    Button { model.stopServer() } label: { Label(cz ? "ZASTAVIT" : "STOP", systemImage: "stop.fill") }
                        .buttonStyle(ActionButtonStyle()).disabled(model.busy || model.hostPhase == .stopping)
                    if model.hostPhase == .unverified {
                        Button { model.retryHostVerification() } label: { Label(cz ? "Ověřit znovu" : "Retry verification", systemImage: "arrow.clockwise") }
                            .buttonStyle(ActionButtonStyle()).disabled(model.busy)
                    }
                } else {
                    Button { model.startServer() } label: { Label(cz ? "HOSTOVAT LAN" : "HOST LAN", systemImage: "play.fill") }
                        .buttonStyle(ActionButtonStyle(primary: true)).disabled(!model.canHost)
                }
            }
            Text(cz ? "Pozvánka je dostupná po ověření LLN3 a obou UDP portů. Hostování nemění IP ani port v Rychlém připojení. Ukončení launcheru zastaví místní relay."
                 : "The invite is enabled after LLN3 and both UDP ports pass verification. Hosting does not change Quick Connect’s IP or port. Quitting the launcher stops its local relay.")
                .font(.system(size: 11)).foregroundStyle(Color.llMuted).fixedSize(horizontal: false, vertical: true)
        }
    }

    private var gameSetupPage: some View {
        dashboardScroll {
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
                    dashboardTextField(cz ? "Složka obsahující GTAIV.exe" : "Folder containing GTAIV.exe", text: $model.game)
                        .textFieldStyle(.roundedBorder).disabled(model.busy || model.gameRunning)
                    HStack {
                        Button { model.select() } label: { Label(cz ? "VYBRAT SLOŽKU" : "BROWSE", systemImage: "folder") }.buttonStyle(ActionButtonStyle()).disabled(model.busy || model.gameRunning)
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
                Toggle(cz ? "Ukládat strukturované chyby pouze místně" : "Keep structured error reports locally", isOn: $model.shareDiagnostics)
                    .tint(Color.llGold)
                Text(cz ? "Vzdálené odesílání je pozastavené. Místní fronta obsahuje jen verzi, fázi a kategorii chyby; žádné logy, IP, cesty ani savy. Vypnutí vymaže frontu." : "Remote sending is paused. The local queue contains only build, phase and error category; no logs, IPs, paths or saves. Turning off clears the queue.")
                    .font(.system(size: 10)).foregroundStyle(Color.llMuted)
                if model.shareDiagnostics {
                    Text(model.structuredReportCliAvailable
                         ? (cz ? "Fronta: \(model.structuredReportQueueCount). Nic se neodesílá; zůstává pouze místně." : "Queued: \(model.structuredReportQueueCount). Nothing is sent; reports stay on this device.")
                         : (cz ? "Fronta: \(model.structuredReportQueueCount). Odesílání pozastaveno; nic se neodesílá." : "Queued: \(model.structuredReportQueueCount). Remote sending is paused; nothing is sent."))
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
        dashboardScroll {
            VStack(alignment: .leading, spacing: 16) {
                LibertyCard(title: cz ? "VÝCHOZÍ KLÁVESY HRY" : "DEFAULT IN-GAME KEYS", detail: cz ? "Aktuální mapování 0.5.0 — zatím není editovatelné." : "Current 0.5.0 mappings — not editable yet.") {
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
        dashboardScroll {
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
                    Picker(cz ? "Jazyk rozhraní" : "Interface language", selection: languageSelection) {
                        Text("Čeština").tag("cs")
                        Text("English").tag("en")
                    }.pickerStyle(.segmented)
                    Text(cz ? "Jazyk launcheru se automaticky předá hernímu menu F3/F4/F10 při příštím spuštění hry. Čeština v herním menu je bez diakritiky." : "Launcher language is automatically passed to the F3/F4/F10 in-game menus on the next game launch. Czech in-game labels use ASCII transliteration.")
                        .font(.system(size: 10)).foregroundStyle(Color.llMuted)
                }
                LibertyCard(title: cz ? "SDÍLENÝ SVĚT (TEST)" : "SHARED WORLD (TEST)") {
                    sharedWorldControl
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
        if simpleMotion {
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

enum CommunityDirectoryState { case unknown, checking, offline, entryClosed, unsupportedClient, unavailable }

@MainActor final class CommunityAccount: ObservableObject {
    @Published var username = ""
    @Published var mode = "Freeroam"
    @Published var directory = ""
    @Published private(set) var directoryState: CommunityDirectoryState = .unknown
    @Published private(set) var directoryName: String?
    @Published private(set) var directoryPlayers: Int?
    @Published private(set) var directoryCapacity: Int?
    @Published var message = ""
    @Published var busy = false
    @Published private(set) var registrationOpen = false
    @Published private(set) var directoryVerified = false
    @Published private var token: String? {
        didSet {
            #if LL_OFFICIAL_BETA
            if token != oldValue { officialBetaAccount?.invalidate(); officialBetaAccount=nil; verifiedBetaAccountID=nil }
            #endif
        }
    }
    #if LL_OFFICIAL_BETA
    private var verifiedBetaAccountID: String?
    private var officialBetaAccount: LLOfficialBetaAccount?
    // Called by the dedicated native launch coordinator, not the LAN Play
    // path. Logout/rotation invalidates the exact previously captured account.
    func makeOfficialBetaTransport() throws -> LLFixtureTransport {
        guard !previewOnly,!busy,let origin,let token,let accountID=verifiedBetaAccountID else{throw LLFixtureFailure.refused}
        officialBetaAccount?.invalidate()
        let account=try LLOfficialBetaAccount(accountID:accountID,bearer:token,origin:origin)
        officialBetaAccount=account
        return account.makeTransport()
    }
    #endif
    var signedIn: Bool { token != nil }
    let origin: URL?
    private static func configuredOrigin() -> URL? {
        let raw = ProcessInfo.processInfo.environment["LL_COMMUNITY_ORIGIN"] ?? "https://144.24.204.196"
        guard let url = URL(string: raw), url.scheme == "https", url.host?.isEmpty == false,
              url.user == nil, url.password == nil, url.path.isEmpty, url.query == nil,
              url.fragment == nil, url.absoluteString == raw else { return nil }
        return url
    }
    private static let client: URLSession = {
        let config = URLSessionConfiguration.ephemeral
        config.httpShouldSetCookies = false
        config.urlCache = nil
        config.timeoutIntervalForResource = 8
        return URLSession(configuration: config, delegate: NoCommunityRedirect(), delegateQueue: nil)
    }()
    private let accountClient: URLSession
    private var previewOnly = false
    init() { accountClient = Self.client; origin = Self.configuredOrigin() }
    #if LL_DASHBOARD_PREVIEW
    init(preview: Bool) {
        accountClient = Self.client; origin = URL(string: "https://preview.invalid")
        previewOnly = true; directoryState = .offline; directoryName = "LibertyLink Community"
        directoryVerified = true; registrationOpen = false
        directory = "LibertyLink Community · Freeroam · OFFLINE"
    }
    #endif
    #if LL_COMMUNITY_ACCOUNT_TEST
    // Compile-only fixture injection; not present in the shipped application.
    init(testClient: URLSession) { accountClient = testClient; origin = Self.configuredOrigin() }
    #endif
    func requestCommunityEntry(challenge: String, previous: String?) async throws -> String {
        guard !previewOnly, !busy, let origin, let session = token else { throw URLError(.userAuthenticationRequired) }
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
        directoryVerified = false; registrationOpen = false; directoryState = .checking
        directoryName = nil; directoryPlayers = nil; directoryCapacity = nil; directory = ""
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
                directoryState = .unsupportedClient
                state = cz ? "ONLINE · Klient nepodporován" : "ONLINE · Client unsupported"
            } else if row.online {
                directoryState = .entryClosed
                state = cz ? "ONLINE · Vstup uzavřen" : "ONLINE · Entry closed"
            } else { directoryState = .offline; state = "OFFLINE" }
            directoryName = row.name; directoryPlayers = row.players; directoryCapacity = row.maxPlayers
            directory = [row.name, row.mode, state].joined(separator: " · ")
            registrationOpen = health.registrationOpen
            directoryVerified = true
        } catch {
            directoryState = .unavailable
            directory = cz ? "Seznam nedostupný" : "Directory unavailable"
            throw error
        }
    }
    func send(_ route: String, password: String = "", newPassword: String = "", cz: Bool) async {
        guard !previewOnly, !busy, let origin else { return }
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
                #if LL_OFFICIAL_BETA
                verifiedBetaAccountID=profile.id
                #endif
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
            if account.directoryVerified {
                Label(account.registrationOpen ? (cz ? "Registrace je otevřená" : "Registration open") : (cz ? "Registrace je uzavřená" : "Registration closed"),
                    systemImage: account.registrationOpen ? "person.badge.plus" : "lock.fill")
                    .font(.caption).foregroundStyle(account.registrationOpen ? Color.llGreen : Color.llMuted)
            } else if account.origin != nil {
                Text(cz ? "Nejdřív ověř službu tlačítkem Obnovit." : "Refresh to verify the account service first.")
                    .font(.caption).foregroundStyle(Color.llMuted)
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
