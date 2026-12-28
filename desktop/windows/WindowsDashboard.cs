// SPDX-License-Identifier: GPL-3.0-only
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

namespace LibertyLink;

internal sealed partial class Launcher
{
    private bool dashboardCzech;
    private Label dashboardStatus = new();
    private Label pageTitleLabel = new();
    private Label pageSubtitleLabel = new();
    private Label? overviewStatus;
    private Label? libraryStatus;
    private DashboardMetricTile? gameMetric;
    private DashboardMetricTile? serverMetric;
    private DashboardMetricTile? hostMetric;
    private DashboardStatusPill? dashboardTopStatus;
    private ListBox? jumpInServers;
    private Label? jumpInEmpty;
    private DashboardButton? jumpInJoin;
    private DashboardButton? joinSelectedButton,homePlayButton,homeRefreshButton,homeFindButton,guestCopyButton,exitButton;
    private Label? directReady,homeReady;
    private Action<string>? navigateDashboard;

    private void BuildDashboard(bool cz)
    {
        dashboardCzech = cz;
        Environment.SetEnvironmentVariable("LLMP_UI_LANGUAGE", cz ? "cs" : "en");

        DashboardButton MakeButton(string text, System.Action action, DashboardButtonKind kind = DashboardButtonKind.Secondary, int width = 148)
        {
            var button = new DashboardButton
            {
                Text = text,
                AccessibleName = text,
                Kind = kind,
                Width = width,
                Height = 36,
                MinimumSize = new Size(width, 36),
                Margin = new Padding(2),
                Cursor = Cursors.Hand
            };
            button.Click += (_, _) => { try { action(); } catch (Exception e) { Append(e.Message); } };
            return button;
        }

        void StyleField(TextBox field, string placeholder, int width = 0)
        {
            field.Dock = DockStyle.Fill;
            field.BackColor = DashboardTheme.Surface;
            field.ForeColor = DashboardTheme.Text;
            field.BorderStyle = BorderStyle.FixedSingle;
            field.Font = new Font("Segoe UI", 10);
            field.Margin = new Padding(4, 6, 4, 6);
            field.Height = 40;
            field.PlaceholderText = placeholder;
            if (width > 0) { field.Width = width; field.MinimumSize = new Size(width,0); }
        }

        Text = "LibertyLink";
        AutoScaleDimensions = new SizeF(96,96);
        AutoScaleMode = AutoScaleMode.Dpi;
        Width = 1360;
        Height = 900;
        MinimumSize = new Size(1120, 720);
        StartPosition = FormStartPosition.CenterScreen;
        BackColor = DashboardTheme.Background;
        ForeColor = DashboardTheme.Text;
        Font = new Font("Segoe UI", 10);

        var nicknameFilePath = nicknameFile;
        StyleField(nickname, cz ? "Přezdívka" : "Nickname");
        nickname.MaxLength = 24;
        try
        {
            if (File.Exists(nicknameFilePath))
            {
                var value = File.ReadAllText(nicknameFilePath);
                if (GameInstall.ValidNickname(value)) nickname.Text = value;
            }
        }
        catch (IOException) { }

        StyleField(game, cz ? "Složka GTA IV" : "GTA IV game folder");
        StyleField(host, cz ? "IP adresa hostitele" : "Host IPv4 address");
        StyleField(port, "27890", 96);
        host.Text = "127.0.0.1";
        port.Text = "27890";

        bind.DropDownStyle = ComboBoxStyle.DropDownList;
        bind.Dock = DockStyle.Fill;
        bind.BackColor = DashboardTheme.Surface;
        bind.ForeColor = DashboardTheme.Text;
        bind.Font = new Font("Segoe UI", 10);
        bind.Margin = new Padding(4, 6, 4, 6);

        browse = MakeButton(cz ? "Vybrat složku" : "Browse folder", BrowseGame, DashboardButtonKind.Secondary, 142);
        detect = MakeButton(cz ? "Najít hru" : "Detect game", DetectGame, DashboardButtonKind.Secondary, 126);
        install = MakeButton(cz ? "Instalovat / opravit" : "Install / Repair", InstallMod, DashboardButtonKind.Primary, 174);
        remove = MakeButton(cz ? "Odebrat mod" : "Uninstall mod", RemoveMod, DashboardButtonKind.Secondary, 138);

        state.Dock = DockStyle.Fill;
        state.TextAlign = ContentAlignment.MiddleLeft;
        state.ForeColor = DashboardTheme.Accent;
        state.Font = new Font("Segoe UI", 9.5f, FontStyle.Regular);
        state.Padding = new Padding(8, 0, 0, 0);

        start = MakeButton(cz ? "Hostovat LAN" : "Host LAN", StartServer, DashboardButtonKind.Primary, 148);
        stop = MakeButton(cz ? "Zastavit server" : "Stop server", StopServer, DashboardButtonKind.Secondary, 148);
        play = MakeButton(cz ? "HRÁT / PŘIPOJIT SE" : "PLAY / JOIN", Play, DashboardButtonKind.Primary, 148);
        cancel = MakeButton(cz ? "Zrušit" : "Cancel", CancelPlay, DashboardButtonKind.Secondary, 110);
        cancel.Enabled = false;

        scan = MakeButton(cz ? "Obnovit servery" : "Refresh servers", () => _ = Discover(), DashboardButtonKind.Secondary, 168);
        // A single click only selects. Join button, double-click or Enter starts an explicit join.
        // Discovery refresh and selection changes never launch.
        long lastUserJoin = -1000;
        void JoinServer(Server? selected)
        {
            if (!Availability.CanLaunch || !Availability.SelectServer) return;
            if (selected is null)
            {
                Append(cz ? "Nejdřív vyber LAN server." : "Select a LAN server first.");
                return;
            }
            long now = Environment.TickCount64;
            if (now - lastUserJoin < 1000) return;
            lastUserJoin = now;
            host.Text = selected.Ip;
            port.Text = selected.Port.ToString();
            navigateDashboard?.Invoke("Multiplayer");
            Play();
        }
        void JoinSelected() => JoinServer(servers.SelectedItem as Server);
        joinSelectedButton = MakeButton(cz ? "Připojit vybraný" : "Join selected", JoinSelected, DashboardButtonKind.Primary, 156);

        servers.Dock = DockStyle.Fill;
        servers.BackColor = DashboardTheme.Surface;
        servers.ForeColor = DashboardTheme.Text;
        servers.BorderStyle = BorderStyle.None;
        servers.Font = new Font("Segoe UI", 10);
        servers.IntegralHeight = false;
        StyleServerList(servers,cz);
        servers.SelectedIndexChanged += (_, _) =>
        {
            RefreshControls();
        };
        servers.MouseDoubleClick += (_, e) =>
        {
            if (e.Button == MouseButtons.Left && servers.IndexFromPoint(e.Location) != ListBox.NoMatches)
                JoinSelected();
        };
        servers.KeyDown += (_, e) =>
        {
            if (e.KeyCode == Keys.Enter)
            {
                e.Handled = true;
                e.SuppressKeyPress = true;
                JoinSelected();
            }
        };

        log.Multiline = true;
        log.ReadOnly = true;
        log.ScrollBars = ScrollBars.Vertical;
        log.Dock = DockStyle.Fill;
        log.BackColor = Color.FromArgb(12, 14, 17);
        log.ForeColor = Color.FromArgb(202, 209, 216);
        log.BorderStyle = BorderStyle.None;
        log.Font = new Font("Cascadia Mono", 9);
        log.Margin = new Padding(4);

        diag = MakeButton(cz ? "Exportovat diagnostiku" : "Export diagnostics", ExportDiagnostics, DashboardButtonKind.Secondary, 190);

        ComboBox? languageSidebar = null;
        ComboBox? languageSettingsPicker = null;
        bool syncingLanguage = false;
        ComboBox CreateLanguagePicker()
        {
            var picker = new ComboBox
        {
            DropDownStyle = ComboBoxStyle.DropDownList,
            Width = 150,
            Height = 34,
            BackColor = DashboardTheme.Surface,
            ForeColor = DashboardTheme.Text,
            Font = new Font("Segoe UI", 9.5f),
            FlatStyle = FlatStyle.Flat,
            Margin = new Padding(4)
        };
            picker.Items.AddRange(new object[] { "Čeština", "English" });
            picker.SelectedIndex = cz ? 0 : 1;
            picker.SelectedIndexChanged += (_, _) =>
            {
                if (syncingLanguage) return;
                syncingLanguage = true;
                try
                {
                    if (languageSidebar != null && !ReferenceEquals(languageSidebar, picker))
                        languageSidebar.SelectedIndex = picker.SelectedIndex;
                    if (languageSettingsPicker != null && !ReferenceEquals(languageSettingsPicker, picker))
                        languageSettingsPicker.SelectedIndex = picker.SelectedIndex;
                }
                finally { syncingLanguage = false; }
                SaveLanguagePreference(picker.SelectedIndex==0);
            };
            return picker;
        }
        var language = CreateLanguagePicker();
        var languageSettings = CreateLanguagePicker();
        languageSidebar = language;
        languageSettingsPicker = languageSettings;

        var shell = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            ColumnCount = 2,
            RowCount = 1,
            Margin = new Padding(0),
            Padding = new Padding(0),
            BackColor = DashboardTheme.Background
        };
        shell.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 82));
        shell.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        Controls.Add(shell);

        var sidebar = new Panel
        {
            Dock = DockStyle.Fill,
            BackColor = DashboardTheme.Sidebar,
            Padding = new Padding(10, 14, 10, 14)
        };
        shell.Controls.Add(sidebar, 0, 0);

        var sideLayout = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            ColumnCount = 1,
            RowCount = 3,
            Margin = new Padding(0),
            Padding = new Padding(0),
            BackColor = DashboardTheme.Sidebar
        };
        sideLayout.RowStyles.Add(new RowStyle(SizeType.Absolute, 70));
        sideLayout.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        sideLayout.RowStyles.Add(new RowStyle(SizeType.Absolute, 38));
        sidebar.Controls.Add(sideLayout);

        var brand = new DashboardBrandMark { Dock = DockStyle.Fill, Margin = new Padding(4, 3, 4, 15) };
        sideLayout.Controls.Add(brand, 0, 0);
        var nav = new FlowLayoutPanel
        {
            Dock = DockStyle.Fill,
            FlowDirection = FlowDirection.TopDown,
            WrapContents = false,
            AutoScroll = true,
            BackColor = DashboardTheme.Sidebar,
            Padding = new Padding(0, 3, 0, 0),
            Margin = new Padding(0)
        };
        sideLayout.Controls.Add(nav, 0, 1);
        var railVersion = new Label
        {
            Text = LauncherRelease.Version, Dock = DockStyle.Fill,
            ForeColor = DashboardTheme.Muted, Font = new Font("Cascadia Mono", 7.5f),
            TextAlign = ContentAlignment.MiddleCenter
        };
        sideLayout.Controls.Add(railVersion, 0, 2);

        var main = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            ColumnCount = 1,
            RowCount = 3,
            BackColor = DashboardTheme.Background,
            Margin = new Padding(0),
            Padding = new Padding(0)
        };
        main.RowStyles.Add(new RowStyle(SizeType.Absolute, 72));
        main.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        main.RowStyles.Add(new RowStyle(SizeType.Absolute, 42));
        shell.Controls.Add(main, 1, 0);

        var topbar = new Panel
        {
            Dock = DockStyle.Fill,
            BackColor = DashboardTheme.Topbar,
            Padding = new Padding(22, 10, 22, 6)
        };
        pageTitleLabel = new Label
        {
            Text = cz ? "DOMŮ" : "HOME",
            ForeColor = DashboardTheme.Muted,
            Font = new Font("Segoe UI", 8.5f, FontStyle.Bold),
            Dock = DockStyle.Top,
            Height = 18
        };
        pageSubtitleLabel = new Label
        {
            Text = cz ? "Město. Tvoje session." : "YOUR CITY. YOUR SESSION.",
            ForeColor = DashboardTheme.Text,
            Font = new Font("Segoe UI", 16, FontStyle.Bold),
            Dock = DockStyle.Top,
            Height = 32
        };
        var heading = new Panel { Dock = DockStyle.Fill, BackColor = DashboardTheme.Topbar };
        heading.Controls.Add(pageSubtitleLabel);
        heading.Controls.Add(pageTitleLabel);
        dashboardTopStatus = new DashboardStatusPill
        {
            Text = "LOCAL / VIRTUAL LAN",
            Online = false,
            Dock = DockStyle.Right,
            Width = 198,
            Height = 34,
            Margin = new Padding(0, 8, 0, 0)
        };
        var topActions = new TableLayoutPanel { Dock = DockStyle.Right, ColumnCount = 4, RowCount = 1, Width = 550, Padding = new Padding(0), Margin = new Padding(0), BackColor = DashboardTheme.Topbar };
        topActions.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 204));
        topActions.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 76));
        topActions.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 125));
        topActions.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        topActions.Controls.Add(dashboardTopStatus, 0, 0);
        var platform = new Label { Text = "WIN · x64", Dock = DockStyle.Fill, Font = new Font("Cascadia Mono", 8), ForeColor = DashboardTheme.Muted, TextAlign = ContentAlignment.MiddleCenter };
        topActions.Controls.Add(platform, 1, 0);
        language.Dock = DockStyle.Fill;
        language.Margin = new Padding(5, 6, 0, 6);
        topActions.Controls.Add(language, 2, 0);
        topbar.Controls.Add(heading);
        topbar.Controls.Add(topActions);
        main.Controls.Add(topbar, 0, 0);

        var pageHost = new Panel { Dock = DockStyle.Fill, BackColor = DashboardTheme.Background, Padding = new Padding(0) };
        main.Controls.Add(pageHost, 0, 1);

        var statusbar = new Panel
        {
            Dock = DockStyle.Fill,
            BackColor = DashboardTheme.Sidebar,
            Padding = new Padding(28, 8, 28, 7)
        };
        var footerBrand = new Label
        {
            Text = "LIBERTYLINK  /  "+LauncherRelease.Version,
            ForeColor = DashboardTheme.Muted,
            Font = new Font("Cascadia Mono", 8, FontStyle.Bold),
            Dock = DockStyle.Left,
            Width = 180,
            TextAlign = ContentAlignment.MiddleLeft
        };
        dashboardStatus = new Label
        {
            Text = cz ? "Připraveno" : "Ready",
            ForeColor = DashboardTheme.Muted,
            Font = new Font("Segoe UI", 8.5f),
            Dock = DockStyle.Fill,
            TextAlign = ContentAlignment.MiddleRight,
            AutoEllipsis = true
        };
        statusbar.Controls.Add(dashboardStatus);
        statusbar.Controls.Add(footerBrand);
        main.Controls.Add(statusbar, 0, 2);

        var pages = new Dictionary<string, Panel>(StringComparer.OrdinalIgnoreCase);
        var navButtons = new Dictionary<string, DashboardNavButton>(StringComparer.OrdinalIgnoreCase);
        var pageNames = new (string Key, string En, string Cz, string Icon, string SubtitleEn, string SubtitleCz)[]
        {
            ("Home", "Home", "Domů", "⌂", "YOUR CITY. YOUR SESSION.", "MĚSTO. TVOJE SESSION."),
            ("Multiplayer", "Multiplayer", "Multiplayer", "◎", "FIND YOUR NEXT SESSION", "NAJDI SI HRU"),
            ("Servers", "Servers", "Servery", "▤", "LOCAL NETWORK DISCOVERY", "HLEDÁNÍ SERVERŮ V LAN"),
            ("Players", "Players", "Hráči", "♙", "SESSION ROSTER", "SEZNAM HRÁČŮ"),
            ("Game setup", "Game setup", "Nastavení hry", "▣", "INSTALLATION & COMPATIBILITY", "INSTALACE A KOMPATIBILITA"),
            ("Mods", "Mods", "Mody", "◇", "EXTENSIONS & ADD-ONS", "ROZŠÍŘENÍ A DOPLŇKY"),
            ("Diagnostics", "Diagnostics", "Diagnostika", "≋", "SYSTEM HEALTH", "STAV SYSTÉMU"),
            ("Keybinds", "Keybinds", "Klávesy", "⌨", "CONTROLS", "OVLÁDÁNÍ"),
            ("Settings", "Settings", "Nastavení", "⚙", "PREFERENCES", "PŘEDVOLBY")
        };

        var railTips = new ToolTip { InitialDelay = 250, ReshowDelay = 100, AutoPopDelay = 4000, ShowAlways = true };
        FormClosed += (_, _) => railTips.Dispose();
        foreach (var item in pageNames)
        {
            var button = new DashboardNavButton
            {
                Text = cz ? item.Cz : item.En,
                IconText = item.Icon,
                Width = 54,
                Height = 49,
                IconOnly = true,
                AccessibleName = cz ? item.Cz : item.En,
                Name = "Nav-" + item.Key,
                Margin = new Padding(1, 2, 1, 2),
                Cursor = Cursors.Hand
            };
            button.Click += (_, _) => ShowPage(item.Key);
            navButtons[item.Key] = button;
            railTips.SetToolTip(button, cz ? item.Cz : item.En);
            nav.Controls.Add(button);
        }

        var profile = MakeButton("", () => ShowPage("Multiplayer"), DashboardButtonKind.Secondary, 120);
        profile.Dock = DockStyle.Fill;
        profile.AccessibleName = cz ? "Upravit přezdívku" : "Edit nickname";
        void UpdateProfile() { profile.Text = "♙  " + (string.IsNullOrWhiteSpace(nickname.Text) ? (cz ? "Hráč" : "Player") : nickname.Text); }
        nickname.TextChanged += (_, _) => UpdateProfile();
        UpdateProfile();
        topActions.Controls.Add(profile, 3, 0);

        FlowLayoutPanel CreatePage(string key)
        {
            var panel = new Panel {Name="Page-"+key, Dock = DockStyle.Fill, BackColor = DashboardTheme.Background, Visible = false };
            var flow = new FlowLayoutPanel
            {
                Dock = DockStyle.Fill,
                FlowDirection = FlowDirection.TopDown,
                WrapContents = false,
                AutoScroll = true,
                Padding = new Padding(24, 18, 24, 24),
                BackColor = DashboardTheme.Background,
                Margin = new Padding(0)
            };
            panel.Controls.Add(flow);
            pageHost.Controls.Add(panel);
            pages[key] = panel;
            flow.SizeChanged += (_, _) =>
            {
                foreach (Control child in flow.Controls)
                    child.Width = Math.Max(640, flow.ClientSize.Width - flow.Padding.Horizontal - 18);
            };
            flow.ControlAdded += (_, args) =>
            {
                if (args.Control is Control child)
                    child.Width = Math.Max(640, flow.ClientSize.Width - flow.Padding.Horizontal - 18);
            };
            return flow;
        }

        TableLayoutPanel Card(FlowLayoutPanel page, string title, string detail, int height)
        {
            var card = new DashboardCard
            {
                BackColor = DashboardTheme.Panel,
                Width = 860,
                Height = height,
                Margin = new Padding(0, 0, 0, 15),
                Padding = new Padding(18)
            };
            var layout = new TableLayoutPanel
            {
                Dock = DockStyle.Fill,
                ColumnCount = 1,
                RowCount = 2,
                Margin = new Padding(0),
                Padding = new Padding(0),
                BackColor = DashboardTheme.Panel
            };
            layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 48));
            layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            var header = new Panel { Dock = DockStyle.Fill, BackColor = DashboardTheme.Panel };
            var titleLabel = new Label
            {
                Text = title,
                ForeColor = DashboardTheme.Text,
                Font = new Font("Segoe UI", 13f, FontStyle.Bold),
                Dock = DockStyle.Top,
                Height = 25
            };
            var detailLabel = new Label
            {
                Text = detail,
                ForeColor = DashboardTheme.Muted,
                Font = new Font("Segoe UI", 8.5f),
                Dock = DockStyle.Top,
                Height = 22,
                AutoEllipsis = true
            };
            header.Controls.Add(detailLabel);
            header.Controls.Add(titleLabel);
            var body = new TableLayoutPanel
            {
                Dock = DockStyle.Fill,
                ColumnCount = 1,
                RowCount = 0,
                Margin = new Padding(0),
                Padding = new Padding(0),
                BackColor = DashboardTheme.Panel
            };
            layout.Controls.Add(header, 0, 0);
            layout.Controls.Add(body, 0, 1);
            card.Controls.Add(layout);
            page.Controls.Add(card);
            return body;
        }

        void Add(TableLayoutPanel body, Control control, int height = 42)
        {
            int row = body.RowCount++;
            body.RowStyles.Add(new RowStyle(SizeType.Absolute, height));
            control.Dock = DockStyle.Fill;
            control.Margin = new Padding(0, 2, 0, 2);
            body.Controls.Add(control, 0, row);
        }

        void ShowPage(string key)
        {
            string visualKey = key == "Servers" ? "Multiplayer" : key;
            foreach (var pair in pages) pair.Value.Visible = pair.Key == visualKey;
            foreach (var pair in navButtons) pair.Value.Selected = pair.Key == key;
            var page = pageNames.First(item => item.Key == key);
            pageTitleLabel.Text = (cz ? page.Cz : page.En).ToUpperInvariant();
            pageSubtitleLabel.Text = cz ? page.SubtitleCz : page.SubtitleEn;
            if (pages.TryGetValue(visualKey, out var selectedPage)) selectedPage.BringToFront();
        }

        navigateDashboard=ShowPage;
        var home = CreatePage("Home");
        var jumpIn = Card(home, cz ? "Připojit se" : "Jump in",
            cz ? "Živé relace v důvěryhodné lokální síti." : "Live sessions on your trusted local network.", 270);
        homeRefreshButton = MakeButton(cz ? "Obnovit" : "Refresh", () => _ = Discover(), DashboardButtonKind.Secondary, 126);
        jumpInJoin = MakeButton(cz ? "Připojit se" : "Join session",
            () => JoinServer(jumpInServers?.SelectedItem as Server), DashboardButtonKind.Primary, 145);
        jumpInJoin.Enabled = false;
        Add(jumpIn, Row(homeRefreshButton, jumpInJoin,
            MakeButton(cz ? "Všechny servery" : "All servers", () => ShowPage("Servers"), DashboardButtonKind.Secondary, 152)), 44);
        var joinListHost = new Panel { Dock = DockStyle.Fill, BackColor = DashboardTheme.Panel };
        jumpInServers = new ListBox { Dock = DockStyle.Fill, BackColor = DashboardTheme.Panel, ForeColor = DashboardTheme.Text,
            BorderStyle = BorderStyle.None, IntegralHeight = false, Visible = false, AccessibleName = cz ? "Dostupné LAN relace" : "Available LAN sessions" };
        StyleServerList(jumpInServers,cz);
        jumpInServers.SelectedIndexChanged += (_, _) => RefreshControls();
        jumpInServers.MouseDoubleClick += (_, e) =>
        {
            if (e.Button == MouseButtons.Left && jumpInServers.IndexFromPoint(e.Location) != ListBox.NoMatches)
                JoinServer(jumpInServers.SelectedItem as Server);
        };
        jumpInServers.KeyDown += (_, e) =>
        {
            if(e.KeyCode == Keys.Enter) { e.Handled = true; e.SuppressKeyPress = true; JoinServer(jumpInServers.SelectedItem as Server); }
        };
        jumpInEmpty = new Label { Dock = DockStyle.Fill, Text = cz ? "Zatím žádná relace. Spusť LAN relay na druhém PC nebo obnov vyhledávání." : "No sessions found. Start a LAN relay on another PC or refresh discovery.",
            TextAlign = ContentAlignment.MiddleCenter, ForeColor = DashboardTheme.Muted, Font = new Font("Segoe UI", 9.5f) };
        joinListHost.Controls.Add(jumpInServers); joinListHost.Controls.Add(jumpInEmpty);
        Add(jumpIn, joinListHost, 132);

        var hero = new DashboardHeroPanel
        {
            Width = 860,
            Height = 270,
            Margin = new Padding(0, 0, 0, 16),
            Padding = new Padding(28)
        };
        var heroContent = new FlowLayoutPanel
        {
            Dock = DockStyle.Fill,
            FlowDirection = FlowDirection.TopDown,
            WrapContents = false,
            BackColor = Color.Transparent,
            Padding = new Padding(0),
            Margin = new Padding(0)
        };
        var heroKicker = new Label
        {
            Text = cz ? "KNIHOVNA  /  LIBERTY CITY" : "LIBRARY  /  LIBERTY CITY",
            ForeColor = DashboardTheme.Accent,
            Font = new Font("Cascadia Mono", 8.5f, FontStyle.Bold),
            AutoSize = true,
            Margin = new Padding(0, 0, 0, 14)
        };
        var heroTitle = new Label
        {
            Text = "Grand Theft Auto IV",
            ForeColor = DashboardTheme.Text,
            Font = new Font("Segoe UI", 27, FontStyle.Bold),
            AutoSize = true,
            Margin = new Padding(0, 0, 0, 4)
        };
        var heroSubtitle = new Label
        {
            Text = cz ? "Vlastní herní instalace • Ověření a lokální záloha před spuštěním" : "Your own game installation • Verified preflight and local save snapshot",
            ForeColor = DashboardTheme.Muted,
            Font = new Font("Segoe UI", 10),
            AutoSize = true,
            Margin = new Padding(0, 0, 0, 15)
        };
        var heroActions = new FlowLayoutPanel
        {
            AutoSize = true,
            FlowDirection = FlowDirection.LeftToRight,
            WrapContents = false,
            BackColor = Color.Transparent,
            Margin = new Padding(-4, 0, 0, 0)
        };
        homePlayButton = MakeButton(cz ? "▶  HRÁT / PŘIPOJIT" : "▶  PLAY / JOIN", () => { ShowPage("Multiplayer"); Play(); }, DashboardButtonKind.Primary, 180);
        var homeJoin = MakeButton(cz ? "Spravovat hru" : "Manage game", () => ShowPage("Game setup"), DashboardButtonKind.Secondary, 166);
        heroActions.Controls.Add(homePlayButton);
        heroActions.Controls.Add(homeJoin);
        heroContent.Controls.Add(heroKicker);
        heroContent.Controls.Add(heroTitle);
        heroContent.Controls.Add(heroSubtitle);
        libraryStatus = new Label { Text = cz ? "Kontrola instalace…" : "Checking installation…", ForeColor = DashboardTheme.Muted,
            Font = new Font("Cascadia Mono", 8.5f, FontStyle.Bold), AutoSize = true, Margin = new Padding(0, 0, 0, 4) };
        heroContent.Controls.Add(libraryStatus);
        homeReady=new Label{AutoSize=true,ForeColor=DashboardTheme.Muted,Font=new Font("Segoe UI",8.5f),
            Margin=new Padding(0,0,0,4)};
        heroContent.Controls.Add(homeReady);
        heroContent.Controls.Add(heroActions);
        hero.Controls.Add(heroContent);
        home.Controls.Add(hero);

        var metrics = new TableLayoutPanel
        {
            Width = 860,
            Height = 104,
            ColumnCount = 3,
            RowCount = 1,
            Margin = new Padding(0, 0, 0, 16),
            Padding = new Padding(0),
            BackColor = DashboardTheme.Background
        };
        metrics.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 33.333f));
        metrics.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 33.333f));
        metrics.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 33.334f));
        gameMetric = new DashboardMetricTile("▣", cz ? "Nativní hra" : "Native game", "CHECKING") { Dock = DockStyle.Fill, Margin = new Padding(0, 0, 10, 0) };
        serverMetric = new DashboardMetricTile("▤", cz ? "LAN servery" : "LAN servers", "0") { Dock = DockStyle.Fill, Margin = new Padding(0, 0, 10, 0) };
        hostMetric = new DashboardMetricTile("◎", cz ? "Stav hostitele" : "Host status", "OFFLINE") { Dock = DockStyle.Fill, Margin = new Padding(0) };
        metrics.Controls.Add(gameMetric, 0, 0);
        metrics.Controls.Add(serverMetric, 1, 0);
        metrics.Controls.Add(hostMetric, 2, 0);
        home.Controls.Add(metrics);

        var overview = Card(home, cz ? "Začínáme · Stav instalace" : "Getting started · Installation status",
            cz ? "Aktuální kontrola kompatibility a herního modulu." : "Live compatibility and game-module validation.", 130);
        overviewStatus = new Label
        {
            Text = cz ? "Probíhá kontrola…" : "Checking…",
            ForeColor = DashboardTheme.Text,
            Font = new Font("Segoe UI", 9.5f),
            TextAlign = ContentAlignment.MiddleLeft,
            Padding = new Padding(4, 0, 0, 0)
        };
        Add(overview, overviewStatus, 38);

        var quick = Card(home, cz ? "RYCHLÉ AKCE" : "QUICK ACTIONS",
            cz ? "Přímý přístup k hlavním funkcím launcheru." : "Jump straight into the launcher essentials.", 140);
        homeFindButton=MakeButton(cz ? "Najít servery" : "Find servers", () => { ShowPage("Servers"); _ = Discover(); }, DashboardButtonKind.Secondary, 150);
        Add(quick, Row(
            MakeButton(cz ? "Nastavení hry" : "Game setup", () => ShowPage("Game setup"), DashboardButtonKind.Secondary, 150),
            homeFindButton,
            MakeButton(cz ? "Diagnostika" : "Diagnostics", () => ShowPage("Diagnostics"), DashboardButtonKind.Secondary, 150)), 48);

        var multiplayer = CreatePage("Multiplayer");
        var sessionBrowser = Card(multiplayer, cz ? "LIBERTY CITY · SERVERY" : "LIBERTY CITY · SERVERS",
            cz ? "Vyber skutečný LAN server nebo zadej privátní adresu. Veřejný matchmaking zatím není aktivní." : "Select a discovered LAN session or enter a private address. Public matchmaking is not active yet.", 473);
        var browserSplit = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 2, RowCount = 1,
            BackColor = DashboardTheme.Panel, Margin = new Padding(0), Padding = new Padding(0) };
        browserSplit.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 60));
        browserSplit.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 40));
        var serverColumn = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 0,
            BackColor = DashboardTheme.Panel, Margin = new Padding(0, 0, 12, 0) };
        var connectColumn = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 0,
            BackColor = DashboardTheme.Panel, Margin = new Padding(12, 0, 0, 0) };
        Label SectionLabel(string text) => new Label { Text = text, ForeColor = DashboardTheme.Accent,
            Font = new Font("Segoe UI", 10, FontStyle.Bold), TextAlign = ContentAlignment.MiddleLeft, AutoEllipsis = true };
        Add(serverColumn, SectionLabel(cz ? "NALEZENÉ LAN RELACE" : "DISCOVERED LAN SESSIONS"), 28);
        Add(serverColumn, Row(scan, joinSelectedButton), 44);
        Add(serverColumn, servers, 300);
        Add(connectColumn, SectionLabel(cz ? "RYCHLÉ PŘIPOJENÍ" : "QUICK CONNECT"), 28);
        Add(connectColumn, nickname, 42);
        Add(connectColumn, Row(host, port), 42);
        Add(connectColumn, play, 42);
        Add(connectColumn, cancel, 42);
        directReady = new Label { ForeColor = DashboardTheme.Muted, Font = new Font("Segoe UI", 9),
            TextAlign = ContentAlignment.MiddleLeft, AutoEllipsis = true };
        Add(connectColumn, directReady, 42);
        Add(connectColumn, new Label { Text = cz ? "Pouze důvěryhodná LAN / VPN. Veřejná komunitní hra zatím není dostupná." : "Trusted LAN / VPN only. Public community play is not available yet.",
            ForeColor = DashboardTheme.Muted, Font = new Font("Segoe UI", 9), TextAlign = ContentAlignment.MiddleLeft }, 64);
        browserSplit.Controls.Add(serverColumn, 0, 0);
        browserSplit.Controls.Add(connectColumn, 1, 0);
        Add(sessionBrowser, browserSplit, 382);

        var origin = CommunityOrigin();
        var community = Card(multiplayer, cz ? "ÚČET LIBERTYLINK" : "LIBERTYLINK ACCOUNT",
            origin?.Authority ?? (cz ? "Komunitní služba není nastavena." : "Community service is not configured."), 345);
        communitySession = null;
        communityEndpoint = origin;
        var user = new TextBox { MaxLength = 24 };
        var password = new TextBox { MaxLength = 128, UseSystemPasswordChar = true };
        StyleField(user, cz ? "Uživatel" : "Username");
        StyleField(password, cz ? "Vlastní heslo · min. 12 znaků" : "Unique password · 12+ characters", 278);
        var mode = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Width = 130,
            AccessibleName = cz ? "Oblíbená aktivita" : "Preferred activity" };
        mode.Items.AddRange(new object[] { "Freeroam", "Jobs", "Racing", "Minigames" });
        mode.SelectedIndex = 0;
        var message = SectionLabel(cz ? "Nikdy nepoužívej heslo Rockstar." : "Never use your Rockstar password.");
        var directory = SectionLabel(cz ? "Veřejná hra nedostupná" : "Public play unavailable");
        Action<string>? submit = null;
        bool directoryVerified = false, registrationOpen = false;
        var login = MakeButton(cz ? "Přihlásit" : "Sign in", () => submit?.Invoke("login"), width: 110);
        var register = MakeButton(cz ? "Vytvořit účet" : "Register", () => submit?.Invoke("accounts"), width: 130);
        var logout = MakeButton(cz ? "Odhlásit" : "Sign out", () => submit?.Invoke("logout"), width: 110);
        var save = MakeButton(cz ? "Uložit aktivitu" : "Save activity", () => submit?.Invoke("me"), width: 135);
        var refresh = MakeButton(cz ? "Obnovit" : "Refresh", () => submit?.Invoke("servers"), width: 110);
        Add(community, new Label { ForeColor = DashboardTheme.Muted, Text = cz
            ? "Plánovaný trvalý svět bez kampaně. Práce, byty, garáže a závody. Stejná práva pro všechny, bez OP a výhod z traineru. Příběh patří do soukromého co-opu."
            : "Planned persistent world with jobs, apartments, garages and races. Equal access, no OP or trainer perks. Story co-op is private only." }, 50);
        Add(community, Row(directory, refresh), 42);
        Add(community, Row(user, password), 36);
        var authControls = Row(login, register);
        var profileControls = Row(mode, save, logout);
        var actions = new Panel();
        actions.Controls.Add(authControls);
        actions.Controls.Add(profileControls);
        Add(community, actions, 44);
        Add(community, message, 30);
        var joinPreview = MakeButton(cz ? "Připojit Community beta (značky)" : "Join Community beta (markers)",
            () => _ = RunOfficialCommunityPreviewAsync(cz,message), width: 290);
        Add(community, Row(joinPreview), 42);
        void SyncCommunity()
        {
            community.Enabled = origin != null;
            authControls.Visible = password.Visible = communitySession == null;
            profileControls.Visible = communitySession != null;
            user.ReadOnly = communitySession != null;
            joinPreview.Enabled = directoryVerified && communitySession!=null && origin?.AbsoluteUri=="https://144.24.204.196/";
            login.Enabled = directoryVerified;
            register.Enabled = directoryVerified && registrationOpen;
        }
        async Task VerifyDirectory()
        {
            directoryVerified = false; registrationOpen = false;
            if (origin == null) return;
            directory.Text = cz ? "Ověřuji HTTPS…" : "Checking HTTPS…";
            var verified = await ReadCommunityDirectory(origin);
            if (community.IsDisposed || origin != communityEndpoint) throw new InvalidOperationException("Community selection changed");
            var item = verified.Row;
            var stateLabel = item.GetProperty("joinable").GetBoolean()
                ? (cz ? "ONLINE · Klient nepodporován" : "ONLINE · Client unsupported")
                : item.GetProperty("online").GetBoolean()
                    ? (cz ? "ONLINE · Vstup uzavřen" : "ONLINE · Entry closed") : "OFFLINE";
            registrationOpen = verified.RegistrationOpen;
            directoryVerified = true;
            directory.Text = $"{item.GetProperty("name").GetString()} · {stateLabel} · " + (registrationOpen ? (cz ? "Registrace otevřená" : "Registration open") : (cz ? "Registrace uzavřená" : "Registration closed"));
        }
        submit = route => _ = Send(route);
        SyncCommunity();
        async Task Send(string route)
        {
            if (origin == null || !community.Enabled) return;
            if ((route is "login" or "accounts") && (!directoryVerified || (route == "accounts" && !registrationOpen))) return;
            community.Enabled = false;
            try
            {
                if (route == "servers") { await VerifyDirectory(); return; }
                if (route is "login" or "accounts")
                {
                    await VerifyDirectory();
                    if (community.IsDisposed || origin != communityEndpoint) return;
                    if (route == "accounts" && !registrationOpen)
                    {
                        password.Clear();
                        message.Text = cz ? "Registrace je uzavřená." : "Registration is closed.";
                        return;
                    }
                }
                object? payload = route switch {
                    "login" or "accounts" => new { username = user.Text, password = password.Text },
                    "me" => new { preferredMode = mode.Text },
                    _ => null
                };
                password.Clear();
                var result = await CommunityRequest(origin, route, communitySession, payload);
                if (community.IsDisposed) return;
                if (route is "login" or "accounts")
                {
                    var validated = CheckedSession(result, user.Text);
                    user.Text = result.GetProperty("account").GetProperty("username").GetString();
                    mode.SelectedItem = result.GetProperty("preferredMode").GetString();
                    communitySession = validated;
                }
                message.Text = route switch {
                    "logout" => cz ? "Odhlášeno" : "Signed out",
                    "me" => cz ? "Aktivita uložena" : "Activity saved",
                    _ => cz ? "Přihlášeno" : "Signed in"
                };
            }
            catch (Exception error)
            {
                if (community.IsDisposed) return;
                if (route == "servers" || !directoryVerified)
                {
                    directoryVerified = false; registrationOpen = false; password.Clear();
                    directory.Text = cz ? "Seznam nedostupný" : "Directory unavailable";
                    return; // Directory refresh must not revoke the independent account session.
                }
                if (CommunityAuthenticatedRoute(route) && error is System.Net.Http.HttpRequestException { StatusCode: System.Net.HttpStatusCode.Unauthorized }) communitySession = null;
                message.Text = route == "logout" ? (cz ? "Odhlášeno pouze lokálně" : "Signed out locally only")
                    : (cz ? "Požadavek selhal. Zkontroluj údaje a připojení." : "Request failed. Check credentials and connection.");
            }
            finally
            {
                if (route == "logout") communitySession = null;
                if (!community.IsDisposed) SyncCommunity();
            }
        }

        multiplayer.VisibleChanged += (_, _) => {
            if (multiplayer.Visible && origin != null && !directoryVerified && community.Enabled) submit?.Invoke("servers");
        };

        var hostCard = Card(multiplayer, cz ? "HOSTOVAT LAN" : "HOST A LAN SESSION",
            cz ? "Vyber síťové rozhraní a bezpečný název pro místní LAN." : "Choose the interface and a display name for the private relay.", 206);
        StyleField(serverName, cz ? "Název LAN serveru" : "LAN display name");
        serverName.AccessibleName=cz ? "Název LAN serveru" : "LAN display name";
        Add(hostCard, Row(serverName), 44);
        Add(hostCard, Row(bind, start, stop), 48);

        var safety = Card(multiplayer, cz ? "OCHRANA ULOŽENÝCH POZIC" : "SAVE SAFETY",
            cz ? "Před spuštěním se vytváří místní záloha. Savy se automaticky neposílají ani neslučují." : "A local snapshot is created before launch. Saves are never uploaded or merged automatically.", 126);
        Add(safety, new Label
        {
            Text = cz ? "Hra může dál používat svůj běžný profil a cloudové ukládání." : "The game may still use its normal profile and cloud-save settings.",
            ForeColor = DashboardTheme.Muted,
            Font = new Font("Segoe UI", 9)
        }, 30);

        var playersPage = CreatePage("Players");
        var playersCard = Card(playersPage, cz ? "SEZNAM HRÁČŮ" : "PLAYER ROSTER",
            cz ? "Stav podpory hráčských profilů." : "Player-profile support status.", 154);
        Add(playersCard, new Label
        {
            Text = cz ? "LLN3 zatím neposkytuje úplný seznam profilů. Tato stránka se aktivuje po doplnění podpory rosteru." :
                "LLN3 does not yet expose a complete profile roster. This page will activate when roster support is available.",
            ForeColor = DashboardTheme.Muted,
            Font = new Font("Segoe UI", 9.5f)
        }, 58);

        var gamePage = CreatePage("Game setup");
        var gameCard = Card(gamePage, cz ? "INSTALACE GTA IV" : "GTA IV INSTALLATION",
            cz ? "Detekce a bezpečná instalace pouze souborů vlastněných LibertyLinkem." : "Detect GTA IV and safely install only LibertyLink-owned files.", 188);
        Add(gameCard, Row(game, browse, detect), 46);
        Add(gameCard, Row(state, install, remove), 48);

        var guestCard = Card(gamePage, cz ? "KOPIE ULOŽENÝCH POZIC" : "GUEST SAVE COPY",
            cz ? "Připraví oddělenou složku Documents a statický audit; hra se nespustí." : "Prepare a separate Documents tree and static audit; does not launch GTA IV.", 140);
        guestCopyButton=MakeButton(cz ? "Připravit kopii savů" : "Prepare guest save copy",
            () => PrepareGuestSaves(cz), DashboardButtonKind.Secondary,190);
        Add(guestCard,Row(guestCopyButton),48);

        var compatibility = Card(gamePage, cz ? "KOMPATIBILITA" : "COMPATIBILITY",
            cz ? "Windows adaptér cílí na ověřenou verzi GTA IV Complete Edition 1.2.0.59." :
                "The Windows adapter currently targets verified GTA IV Complete Edition 1.2.0.59.", 122);
        Add(compatibility, new Label
        {
            Text = cz ? "Původní soubory hry, uložené pozice a ostatní mody zůstávají zachované." :
                "Original game files, saves and unrelated mods are preserved.",
            ForeColor = DashboardTheme.Muted,
            Font = new Font("Segoe UI", 9)
        }, 30);

        var modsPage = CreatePage("Mods");
        var modsCard = Card(modsPage, "MODS", cz ? "Správce modů zatím není implementován." : "Mod management is not implemented in this development build.", 126);
        Add(modsCard, new Label
        {
            Text = cz ? "Launcher nebude zobrazovat falešný seznam ani nabízet nefunkční instalace." :
                "No fabricated mod list or non-functional install actions are shown.",
            ForeColor = DashboardTheme.Muted,
            Font = new Font("Segoe UI", 9)
        }, 38);

        var diagnosticsPage = CreatePage("Diagnostics");
        var autoReportsCard = Card(diagnosticsPage, cz ? "Místní strukturovaná diagnostika" : "Local structured diagnostics",
            cz ? "Vzdálené odesílání je pozastavené. Repozitář není ověřený jako soukromý." :
                 "Remote sending is paused. The repository is not verified private.", 208);
        var reportToggle = new CheckBox {
            Text = cz ? "Ukládat strukturované chyby pouze místně" : "Keep structured error reports locally",
            ForeColor = DashboardTheme.Text, Font = new Font("Segoe UI", 10), AutoSize = true,
            Checked = structuredDiagnostics?.Enabled == true, Enabled = structuredDiagnostics is not null
        };
        bool revertingReportToggle = false;
        reportToggle.CheckedChanged += (_, _) => {
            if (revertingReportToggle || structuredDiagnostics is null) return;
            if (!structuredDiagnostics.SetEnabled(reportToggle.Checked)) {
                revertingReportToggle = true;
                reportToggle.Checked = structuredDiagnostics.Enabled;
                revertingReportToggle = false;
                Append(cz ? "Nastavení reportů se nepodařilo bezpečně uložit. Zkontroluj oprávnění místní složky." :
                    "Could not safely persist report settings. Check local folder permissions.");
            }
        };
        Add(autoReportsCard, reportToggle, 38);
        Add(autoReportsCard, new Label {
            Text = cz ? "Ukládá pouze verzi, kategorii, fázi a relativní adresu v modulu do místní fronty. Nic se neodesílá. Žádné logy, IP, uživatelská jména ani savy. Vypnutí vymaže místní frontu." :
                "Only build, category, phase and module-relative offset are kept in the local queue. Nothing is sent. No logs, IPs, usernames or saves. Turning off clears the queue.",
            ForeColor = DashboardTheme.Muted, Font = new Font("Segoe UI", 9),
            Padding = new Padding(3)
        }, 62);
        var diagnosticsCard = Card(diagnosticsPage, cz ? "SYSTÉMOVÝ PROTOKOL" : "SYSTEM LOG",
            cz ? "Výstup relay serveru, preflightu a instalace." : "Relay, preflight and installation output.", 575);
        Add(diagnosticsCard, log, 430);
        Add(diagnosticsCard, Row(diag), 46);

        var keyPage = CreatePage("Keybinds");
        var keysCard = Card(keyPage, cz ? "VÝCHOZÍ HERNÍ KLÁVESY" : "DEFAULT IN-GAME KEYS",
            cz ? "Aktuální mapování kláves herního adaptéru." : "Current in-game adapter bindings.", 200);
        Add(keysCard, new Label
        {
            Text = "F10   Multiplayer menu\nF11   Manual join (Windows)\nF4     Original trainer\nF12   Enter / exit replicated vehicle",
            ForeColor = DashboardTheme.Text,
            Font = new Font("Cascadia Mono", 10),
            Padding = new Padding(5, 4, 0, 0)
        }, 112);

        var settingsPage = CreatePage("Settings");
        var settingsCard = Card(settingsPage, cz ? "JAZYK" : "LANGUAGE",
            cz ? "Jazyk launcheru a herního adaptéru." : "Launcher and game-adapter language.", 164);
        Add(settingsCard, Row(new Label
        {
            Text = cz ? "Jazyk rozhraní" : "Interface language",
            ForeColor = DashboardTheme.Text,
            TextAlign = ContentAlignment.MiddleLeft,
            Font = new Font("Segoe UI", 9.5f)
        }, languageSettings), 44);
        Add(settingsCard, new Label
        {
            Text = cz ? "Změna se projeví po restartu launcheru a hry." :
                "Changes apply after restarting the launcher and game.",
            ForeColor = DashboardTheme.Muted,
            Font = new Font("Segoe UI", 8.5f)
        }, 28);

        var storySettings = Card(settingsPage, cz ? "PŘÍBĚH A ULOŽENÉ POZICE" : "STORY & SAVES",
            cz ? "Chování uložených pozic při hostování a připojení." : "Save behavior when hosting or joining a session.", 174);
        Add(storySettings, new Label
        {
            Text = cz
                ? "Hostitel používá běžný profil a před spuštěním vytváří ověřenou zálohu. Připojený hráč používá vlastní běžné savy; hra i cloud je mohou změnit. Izolace ani synchronizace nejsou ověřeny."
                : "The host uses the normal profile with a verified pre-launch snapshot. A LAN guest uses their own normal saves; the game and cloud may change them. Isolation and synchronization are not verified.",
            ForeColor = DashboardTheme.Muted,
            Font = new Font("Segoe UI", 9),
            Padding = new Padding(4, 2, 4, 2)
        }, 82);

        var networkSettings = Card(settingsPage, cz ? "SÍŤ" : "NETWORK",
            cz ? "Dostupné možnosti připojení." : "Available connection modes.", 132);
        Add(networkSettings, new Label
        {
            Text = cz
                ? "Tato vývojová verze podporuje důvěryhodnou LAN nebo privátní virtuální LAN. Veřejný matchmaking a NAT traversal nejsou zapojeny."
                : "This development build supports trusted LAN or private virtual LAN only. Public matchmaking and NAT traversal are not connected.",
            ForeColor = DashboardTheme.Muted,
            Font = new Font("Segoe UI", 9),
            Padding = new Padding(4, 2, 4, 2)
        }, 42);

        var exitCard=Card(settingsPage,cz?"UKONČIT":"EXIT",cz?"Ukončí launcher a jeho lokální relay.":"Closes the launcher and its local relay.",140);
        exitButton=MakeButton(cz?"Ukončit launcher":"Exit launcher",Close,DashboardButtonKind.Secondary,160);
        Add(exitCard,Row(exitButton),48);
        ShowPage("Servers");
    }

    void RefreshControls(){
        if(closing||IsDisposed||start is null)return;
        var a=Availability;
        browse.Enabled=detect.Enabled=a.ChooseGame;
        install.Enabled=remove.Enabled=a.MaintainGame;
        game.Enabled=host.Enabled=port.Enabled=nickname.Enabled=a.Edit;
        bind.Enabled=a.Edit&&!loadingInterfaces;
        play.Enabled=a.Play;
        cancel.Enabled=a.Cancel;
        scan.Enabled=a.Scan;
        serverName.Enabled=a.Edit&&!ServerRunning;
        start.Enabled=a.Host&&LauncherRelayLifetime.ValidName(serverName.Text);
        stop.Enabled=a.Stop;
        servers.Enabled=a.SelectServer;
        if(jumpInServers!=null)jumpInServers.Enabled=a.SelectServer;
        if(joinSelectedButton!=null)joinSelectedButton.Enabled=a.Join;
        if(jumpInJoin!=null)jumpInJoin.Enabled=a.HomeJoin;
        if(homePlayButton!=null)homePlayButton.Enabled=a.Play;
        if(homeRefreshButton!=null)homeRefreshButton.Enabled=a.Scan;
        if(homeFindButton!=null)homeFindButton.Enabled=a.Scan;
        if(guestCopyButton!=null)guestCopyButton.Enabled=a.SaveCopy;
        if(exitButton!=null)exitButton.Enabled=a.Idle;
        string reason=working?(launching?(dashboardCzech?"Příprava spuštění…":"Preparing launch…"):(dashboardCzech?"Probíhá operace…":"Operation in progress…")):
            GameActive?(dashboardCzech?"GTA IV běží nebo se spouští.":"GTA IV is running or starting."):
            loadingInterfaces?(dashboardCzech?"Zjišťuji síťová rozhraní…":"Loading network interfaces…"):
            !HasInterface?(dashboardCzech?"Vyber nebo obnov síťové rozhraní v sekci Servery.":"Refresh network interfaces on the Servers page."):
            string.IsNullOrWhiteSpace(game.Text)?(dashboardCzech?"Vyber složku GTA IV v Nastavení hry.":"Choose a GTA IV folder in Game setup."):
            !GameInstall.ValidNickname(nickname.Text)?(dashboardCzech?"Přezdívka má neplatné znaky.":"Nickname contains unsupported characters."):
            !ValidEndpoint?(dashboardCzech?"Zadej platnou LAN adresu a port.":"Enter a valid LAN address and port."):
            (dashboardCzech?"Připraveno k předběžné kontrole.":"Ready for launch preflight.");
        if(directReady!=null)directReady.Text=reason;
        if(homeReady!=null)homeReady.Text=reason;
    }
    private void FitInitialWindow()
    {
        Rectangle area=Screen.FromControl(this).WorkingArea;
        MinimumSize=new Size(Math.Min(MinimumSize.Width,area.Width),Math.Min(MinimumSize.Height,area.Height));
        Size=new Size(Math.Min(Width,area.Width),Math.Min(Height,area.Height));
        Location=new Point(Math.Clamp(Left,area.Left,Math.Max(area.Left,area.Right-Width)),
            Math.Clamp(Top,area.Top,Math.Max(area.Top,area.Bottom-Height)));
    }

    private static void StyleServerList(ListBox list,bool czech)
    {
        list.DrawMode = DrawMode.OwnerDrawFixed;
        list.ItemHeight = 62;
        list.DrawItem += (_, e) =>
        {
            if (e.Index < 0 || e.Index >= list.Items.Count || list.Items[e.Index] is not Server item) return;
            e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
            using var background = new SolidBrush(DashboardTheme.Panel);
            e.Graphics.FillRectangle(background, e.Bounds);
            var card = Rectangle.Inflate(e.Bounds, -3, -3);
            if (card.Width <= 0 || card.Height <= 0) return;
            using var path = DashboardTheme.RoundedRectangle(card, 11);
            bool selected = (e.State & DrawItemState.Selected) != 0;
            using var fill = new SolidBrush(selected ? DashboardTheme.Selected : DashboardTheme.Surface);
            using var border = new Pen(selected ? DashboardTheme.Green : DashboardTheme.Line);
            e.Graphics.FillPath(fill, path); e.Graphics.DrawPath(border, path);
            using var icon = new SolidBrush(Color.FromArgb(52, 69, 61));
            e.Graphics.FillEllipse(icon, card.X + 11, card.Y + 9, 36, 36);
            TextRenderer.DrawText(e.Graphics, "◎", list.Font, new Rectangle(card.X+11, card.Y+9, 36, 36), DashboardTheme.Green, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
            using var titleFont = new Font("Segoe UI", 9, FontStyle.Bold);
            using var smallFont = new Font("Cascadia Mono", 8, FontStyle.Regular);
            var left = card.X + 60;
            var infoWidth = Math.Max(1, card.Width - 210);
            TextRenderer.DrawText(e.Graphics, item.AdvertisedName??(czech?"LAN relace":"LAN session"), titleFont, new Rectangle(left, card.Y+5, infoWidth, 20), DashboardTheme.Text, TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine);
            TextRenderer.DrawText(e.Graphics, $"{item.Ip}:{item.Port}", smallFont, new Rectangle(left, card.Y+28, infoWidth, 17), DashboardTheme.Muted, TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine);
            TextRenderer.DrawText(e.Graphics, $"{item.Players}/{item.Cap}   ·   {item.PingMs} ms", smallFont, new Rectangle(card.Right-150, card.Y+4, 140, card.Height-8), DashboardTheme.Green, TextFormatFlags.Right | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine);
            if (selected && (e.State & DrawItemState.Focus) != 0) e.DrawFocusRectangle();
        };
    }

    private void SetDashboardGameStatus(string message)
    {
        bool ready = message.StartsWith("Current module verified", StringComparison.OrdinalIgnoreCase);
        bool update = message.StartsWith("Update required", StringComparison.OrdinalIgnoreCase);
        string display = message;
        if (dashboardCzech)
        {
            display = ready ? "Ověřený modul — LLN3" :
                update ? "Je nutná aktualizace modulu" :
                message.StartsWith("No verified install", StringComparison.OrdinalIgnoreCase) ? "Ověřená instalace nenalezena" :
                message.StartsWith("Unsupported GTA IV", StringComparison.OrdinalIgnoreCase) ? "Nepodporovaná verze GTA IV" :
                message.StartsWith("Repair required", StringComparison.OrdinalIgnoreCase) ? "Instalace změněna — nutná oprava" :
                message.StartsWith("Launcher payload unavailable", StringComparison.OrdinalIgnoreCase) ? "Balíček launcheru nedostupný nebo neplatný" :
                "Kompatibilní hra — instalace nutná";
        }
        state.Text = display;
        if (overviewStatus != null) overviewStatus.Text = display;
        if (libraryStatus != null)
        {
            libraryStatus.Text = display;
            libraryStatus.ForeColor = ready ? DashboardTheme.Green : DashboardTheme.Accent;
        }
        if (gameMetric != null)
            gameMetric.Value = ready ? (dashboardCzech ? "PŘIPRAVENO" : "READY") :
                update ? (dashboardCzech ? "AKTUALIZACE" : "UPDATE") :
                (dashboardCzech ? "NASTAVIT" : "SETUP");
    }

    private void SetDashboardServerCount(int count)
    {
        if (serverMetric != null) serverMetric.Value = count.ToString();
        if (jumpInServers != null && jumpInEmpty != null)
        {
            jumpInServers.BeginUpdate();
            try
            {
                // Copy current discovery results only. Reset selection: refresh must never join.
                jumpInServers.Items.Clear();
                jumpInServers.Items.AddRange(servers.Items.Cast<Server>().Take(4).Cast<object>().ToArray());
                jumpInServers.ClearSelected();
                jumpInServers.Visible = jumpInServers.Items.Count > 0;
                jumpInEmpty.Visible = jumpInServers.Items.Count == 0;
                RefreshControls();
            }
            finally { jumpInServers.EndUpdate(); }
        }
    }

    private void SetDashboardHostStatus(string value, bool online)
    {
        if (IsDisposed) return;
        if (InvokeRequired)
        {
            BeginInvoke(new System.Action(() => SetDashboardHostStatus(value, online)));
            return;
        }
        if (hostMetric != null) hostMetric.Value = value;
        if (dashboardTopStatus != null)
        {
            dashboardTopStatus.Text = online
                ? (dashboardCzech ? "HOSTOVÁNÍ AKTIVNÍ" : "HOST ACTIVE")
                : (dashboardCzech ? "MÍSTNÍ / VIRTUÁLNÍ LAN" : "LOCAL / VIRTUAL LAN");
            dashboardTopStatus.Online = online;
        }
    }
}

internal static class LauncherLayout
{
    internal static TableLayoutPanel Row(params Control[] controls) {
        bool expandable=controls.Length>0 && controls[0] is not Button;
        var panel=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=controls.Length+(expandable?0:1),
            RowCount=1,Margin=new Padding(0),Padding=new Padding(0),BackColor=DashboardTheme.Panel};
        for(int i=0;i<controls.Length;i++) {
            panel.ColumnStyles.Add(i==0&&expandable?new ColumnStyle(SizeType.Percent,100):new ColumnStyle(SizeType.AutoSize));
            controls[i].Dock=DockStyle.Fill;
            panel.Controls.Add(controls[i],i,0);
        }
        if(!expandable)panel.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        return panel;
    }
}

internal enum DashboardButtonKind { Primary, Secondary, Ghost }

internal static class DashboardTheme
{
    // Tomáš's Modrinth-inspired charcoal/green palette. Gold is kept for the LibertyLink identity.
    internal static readonly Color Background = Color.FromArgb(28, 30, 34);
    internal static readonly Color Sidebar = Color.FromArgb(23, 25, 29);
    internal static readonly Color Topbar = Color.FromArgb(32, 35, 41);
    internal static readonly Color Panel = Color.FromArgb(37, 41, 47);
    internal static readonly Color Surface = Color.FromArgb(44, 48, 55);
    internal static readonly Color Selected = Color.FromArgb(41, 54, 47);
    internal static readonly Color Line = Color.FromArgb(56, 61, 69);
    internal static readonly Color Accent = Color.FromArgb(244, 189, 78);
    internal static readonly Color Text = Color.FromArgb(241, 243, 245);
    internal static readonly Color Muted = Color.FromArgb(164, 172, 181);
    internal static readonly Color Green = Color.FromArgb(53, 208, 127);

    internal static GraphicsPath RoundedRectangle(Rectangle bounds, int radius)
    {
        var path = new GraphicsPath();
        int diameter = Math.Max(2, radius * 2);
        int width = Math.Max(1, bounds.Width);
        int height = Math.Max(1, bounds.Height);
        diameter = Math.Min(diameter, Math.Min(width, height));
        var arc = new Rectangle(bounds.X, bounds.Y, diameter, diameter);
        path.AddArc(arc, 180, 90);
        arc.X = bounds.Right - diameter;
        path.AddArc(arc, 270, 90);
        arc.Y = bounds.Bottom - diameter;
        path.AddArc(arc, 0, 90);
        arc.X = bounds.Left;
        path.AddArc(arc, 90, 90);
        path.CloseFigure();
        return path;
    }
}

internal sealed class DashboardCard : Panel
{
    public DashboardCard()
    {
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        BackColor = DashboardTheme.Panel;
    }

    protected override void OnPaintBackground(PaintEventArgs e)
    {
        e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
        using var path = DashboardTheme.RoundedRectangle(ClientRectangle, 17);
        using var brush = new SolidBrush(BackColor);
        e.Graphics.FillPath(brush, path);
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        base.OnPaint(e);
        e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
        using var path = DashboardTheme.RoundedRectangle(new Rectangle(0, 0, Width - 1, Height - 1), 17);
        using var pen = new Pen(Color.FromArgb(35, 255, 255, 255), 1);
        e.Graphics.DrawPath(pen, path);
    }
}

internal sealed class DashboardBrandMark : Control
{
    public DashboardBrandMark()
    {
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        BackColor = DashboardTheme.Sidebar;
        AccessibleName = "LibertyLink";
        Font = new Font("Segoe UI", 16, FontStyle.Bold);
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
        int side = Math.Min(44, Math.Min(Width-2, Height-2));
        if(side <= 0) return;
        var rect = new Rectangle((Width-side)/2,(Height-side)/2,side,side);
        using var p = DashboardTheme.RoundedRectangle(rect, 12);
        using var fill = new SolidBrush(DashboardTheme.Accent);
        e.Graphics.FillPath(fill,p);
        TextRenderer.DrawText(e.Graphics,"LL",Font,rect,DashboardTheme.Sidebar,TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter);
    }
}

internal sealed class DashboardHeroPanel : Panel
{
    public DashboardHeroPanel()
    {
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        BackColor = DashboardTheme.Panel;
    }

    protected override void OnPaintBackground(PaintEventArgs e)
    {
        e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
        using var path = DashboardTheme.RoundedRectangle(ClientRectangle, 22);
        using var brush = new LinearGradientBrush(ClientRectangle,
            Color.FromArgb(38, 48, 44), DashboardTheme.Panel, LinearGradientMode.ForwardDiagonal);
        e.Graphics.FillPath(brush, path);
        var graphicsState = e.Graphics.Save();
        e.Graphics.SetClip(path);
        // Original geometric city silhouette, not bundled Rockstar artwork.
        int cityStart = Math.Max(Width - 340, Width * 2 / 3);
        using var cityBrush = new SolidBrush(Color.FromArgb(72, 10, 18, 15));
        using var topBrush = new SolidBrush(Color.FromArgb(24, DashboardTheme.Green));
        int[] heights = { 34, 72, 47, 105, 61, 86, 38, 115, 75, 53 };
        for (int i=0; i<heights.Length; ++i)
        {
            int x = cityStart + i*31, h = heights[i];
            e.Graphics.FillRectangle(cityBrush,x,Height-h,25,h);
            e.Graphics.FillRectangle(topBrush,x+2,Height-h,21,2);
        }
        e.Graphics.Restore(graphicsState);
        using var border = new Pen(Color.FromArgb(45, 255, 255, 255), 1);
        e.Graphics.DrawPath(border, path);
    }
}

internal sealed class DashboardButton : Button
{
    private DashboardButtonKind kind=DashboardButtonKind.Secondary;
    public DashboardButtonKind Kind {get=>kind;set{kind=value;ApplyTheme();}}
    public DashboardButton()
    {
        FlatStyle=FlatStyle.Flat;
        UseVisualStyleBackColor=false;
        Font=new Font("Segoe UI",9,FontStyle.Bold);
        TextAlign=ContentAlignment.MiddleCenter;
        TabStop=true;
        ApplyTheme();
    }
    protected override void OnEnabledChanged(EventArgs e){base.OnEnabledChanged(e);ApplyTheme();}
    private void ApplyTheme()
    {
        BackColor=Kind==DashboardButtonKind.Primary?DashboardTheme.Green:
            Kind==DashboardButtonKind.Ghost?DashboardTheme.Panel:DashboardTheme.Surface;
        ForeColor=Kind==DashboardButtonKind.Primary?DashboardTheme.Background:DashboardTheme.Text;
        FlatAppearance.BorderSize=Kind==DashboardButtonKind.Primary?0:1;
        FlatAppearance.BorderColor=DashboardTheme.Line;
        FlatAppearance.MouseOverBackColor=Kind==DashboardButtonKind.Primary?Color.FromArgb(85,225,151):Color.FromArgb(51,56,62);
        FlatAppearance.MouseDownBackColor=ControlPaint.Dark(BackColor,.12f);
    }
}

internal sealed class DashboardNavButton : Button
{
    private bool selected,iconOnly;
    private string iconText="•";
    public string IconText {get=>iconText;set{iconText=value;if(iconOnly)Text=value;}}
    public bool IconOnly {get=>iconOnly;set{iconOnly=value;if(value){Text=IconText;Font=new Font("Segoe UI Symbol",13);TextAlign=ContentAlignment.MiddleCenter;}}}
    public bool Selected {get=>selected;set{selected=value;ApplyTheme();}}
    public DashboardNavButton()
    {
        FlatStyle=FlatStyle.Flat;
        UseVisualStyleBackColor=false;
        Font=new Font("Segoe UI",9.5f);
        TextAlign=ContentAlignment.MiddleCenter;
        TabStop=true;
        ApplyTheme();
    }
    private void ApplyTheme()
    {
        BackColor=Selected?DashboardTheme.Selected:DashboardTheme.Sidebar;
        ForeColor=Selected?DashboardTheme.Green:DashboardTheme.Muted;
        FlatAppearance.BorderSize=Selected?1:0;
        FlatAppearance.BorderColor=DashboardTheme.Green;
        FlatAppearance.MouseOverBackColor=DashboardTheme.Surface;
        FlatAppearance.MouseDownBackColor=DashboardTheme.Selected;
    }
}

internal sealed class DashboardMetricTile : Panel
{
    private static readonly Font IconFont = new("Segoe UI Symbol", 16, FontStyle.Regular);
    private static readonly Font ValueFont = new("Segoe UI", 15, FontStyle.Bold);
    private static readonly Font TitleFont = new("Segoe UI", 7.5f, FontStyle.Bold);
    private string value;
    private readonly string title;
    private readonly string symbol;

    public string Value
    {
        get => value;
        set { this.value = value; Invalidate(); }
    }

    public DashboardMetricTile(string symbol, string title, string value)
    {
        this.symbol = symbol;
        this.title = title;
        this.value = value;
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        BackColor = DashboardTheme.Panel;
        MinimumSize = new Size(150, 96);
    }

    protected override void OnPaintBackground(PaintEventArgs e)
    {
        e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
        using var path = DashboardTheme.RoundedRectangle(ClientRectangle, 15);
        using var brush = new SolidBrush(BackColor);
        e.Graphics.FillPath(brush, path);
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        base.OnPaint(e);
        e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
        using var path = DashboardTheme.RoundedRectangle(new Rectangle(0, 0, Width - 1, Height - 1), 15);
        using var border = new Pen(Color.FromArgb(28, 255, 255, 255), 1);
        e.Graphics.DrawPath(border, path);
        using var iconPath = DashboardTheme.RoundedRectangle(new Rectangle(15, 25, 42, 42), 11);
        using var iconBrush = new SolidBrush(Color.FromArgb(28, DashboardTheme.Accent));
        e.Graphics.FillPath(iconBrush, iconPath);
        TextRenderer.DrawText(e.Graphics, symbol, IconFont, new Rectangle(15, 25, 42, 42),
            DashboardTheme.Accent, TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
        TextRenderer.DrawText(e.Graphics, Value, ValueFont, new Rectangle(68, 23, Math.Max(30, Width - 80), 27),
            DashboardTheme.Text, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine);
        TextRenderer.DrawText(e.Graphics, title.ToUpperInvariant(), TitleFont, new Rectangle(69, 51, Math.Max(30, Width - 80), 21),
            DashboardTheme.Muted, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine);
    }
}

internal sealed class DashboardStatusPill : Control
{
    private bool online;
    public bool Online
    {
        get => online;
        set { online = value; Invalidate(); }
    }

    public DashboardStatusPill()
    {
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        Font = new Font("Cascadia Mono", 8, FontStyle.Bold);
        ForeColor = DashboardTheme.Muted;
        BackColor = DashboardTheme.Background;
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
        using var path = DashboardTheme.RoundedRectangle(new Rectangle(0, 0, Width - 1, Height - 1), Height / 2);
        using var brush = new SolidBrush(DashboardTheme.Panel);
        e.Graphics.FillPath(brush, path);
        using var border = new Pen(Color.FromArgb(30, 255, 255, 255), 1);
        e.Graphics.DrawPath(border, path);
        using var dot = new SolidBrush(online ? DashboardTheme.Green : DashboardTheme.Muted);
        e.Graphics.FillEllipse(dot, 13, Height / 2 - 4, 8, 8);
        TextRenderer.DrawText(e.Graphics, Text, Font, new Rectangle(28, 0, Math.Max(0, Width - 36), Height),
            ForeColor, TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.SingleLine);
    }
}


