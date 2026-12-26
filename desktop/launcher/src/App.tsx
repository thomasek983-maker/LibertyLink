import { useEffect, useMemo, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { AnimatePresence, motion } from "framer-motion";
import { CommunityPage } from "./CommunityPage";
import {
  Activity, AlertTriangle, ArrowDownToLine, ArrowRight, Bell, Car, Check, CheckCircle2,
  ChevronDown, ChevronRight, CircleHelp, Clipboard, CloudSun, Command, Cpu, Crosshair,
  Database, ExternalLink, Eye, FileCheck2, FolderOpen, Gamepad2, Gauge, Globe2, HardDrive,
  House, Keyboard, Languages, Laptop, LockKeyhole, MapPin, Menu, Monitor, Network,
  Palette, Play, Plus, Power, RefreshCw, Search, Server, Settings as SettingsIcon,
  Shield, ShieldCheck, SlidersHorizontal, Sparkles, Terminal, Users, Volume2, Wifi,
  X, XCircle, Zap
} from "lucide-react";

type Page = "home" | "community" | "multiplayer" | "servers" | "players" | "gameSetup" | "mods" | "diagnostics" | "keybinds" | "settings";
type ServerInfo = { ip: string; port: number; players: number; cap: number; pingMs: number };
type InterfaceInfo = { name: string; ip: string };
type PortDiagnostic = { ok: boolean; latencyMs: number; error?: string | null };
type Diagnostic = { protocol: string; gamePort: PortDiagnostic; discoveryPort: PortDiagnostic; success: boolean; recommendations?: string[] };
type ServerRules = {
  serverName: string; maxPlayers: number; public: boolean; allowCheats: boolean; cheatPermission: string;
  friendlyFire: boolean; pvp: boolean; sharedWantedLevel: boolean; npcDensity: number; trafficDensity: number;
};
type Settings = {
  gamePath: string; nickname: string; host: string; port: number; bindIp: string; language: string;
  reducedMotion: boolean; keybinds: Record<string, string>; serverRules: ServerRules;
};
type GameStatus = { gameDetected: boolean; executableExists: boolean; multiplayerInstalled: boolean; details: string };
type RuntimeInfo = { os: string; arch: string; version: string; protocol: string };
type HostResult = { endpoint: string; pid: number; rulesEnforced: boolean };
type ServerStatus = { running: boolean; pid: number | null };
type NativeLanStatus = { active: boolean; messages: string[]; server: ServerStatus };

const defaults: Settings = {
  gamePath: "", nickname: "Player", host: "127.0.0.1", port: 27890, bindIp: "", language: "cs",
  reducedMotion: false,
  keybinds: {
    "Control Center": "F4", "Quick Multiplayer Overlay": "F10", "Chat": "T",
    "Team Chat": "Y", "Push to Talk": "U", "Player List": "M",
    "Vehicle Menu": "F6", "Player Menu": "F7", "Server Information": "F8"
  },
  serverRules: {
    serverName: "LibertyLink Session", maxPlayers: 4, public: false, allowCheats: false,
    cheatPermission: "Host only", friendlyFire: false, pvp: true, sharedWantedLevel: true,
    npcDensity: 100, trafficDensity: 100
  }
};

const nav: { id: Page; label: string; icon: typeof House; group: string }[] = [
  { id: "home", label: "Home", icon: House, group: "PLAY" },
  { id: "community", label: "Community", icon: Globe2, group: "PLAY" },
  { id: "multiplayer", label: "LAN Multiplayer", icon: Gamepad2, group: "PLAY" },
  { id: "servers", label: "Servers", icon: Server, group: "PLAY" },
  { id: "players", label: "Players", icon: Users, group: "COMMUNITY" },
  { id: "gameSetup", label: "Game Setup", icon: FolderOpen, group: "CLIENT" },
  { id: "mods", label: "Mods", icon: Sparkles, group: "CLIENT" },
  { id: "diagnostics", label: "Diagnostics", icon: Activity, group: "CLIENT" },
  { id: "keybinds", label: "Keybinds", icon: Keyboard, group: "PREFERENCES" },
  { id: "settings", label: "Settings", icon: SettingsIcon, group: "PREFERENCES" }
];

const titles: Record<Page, { title: string; eyebrow: string; description: string }> = {
  home: { title: "Welcome back.", eyebrow: "LIBERTY CITY / MULTIPLAYER", description: "Your city. Your session. Your people." },
  community: { title: "Community", eyebrow: "OFFICIAL WORLD", description: "Verified directory and Community world information." },
  multiplayer: { title: "LAN Multiplayer", eyebrow: "FIND YOUR SESSION", description: "Discover a friend’s server or host a private relay." },
  servers: { title: "Server browser", eyebrow: "DISCOVER LIBERTY CITY", description: "Find reachable LAN and virtual-LAN sessions." },
  players: { title: "Players", eyebrow: "SESSION ROSTER", description: "People connected to your current session." },
  gameSetup: { title: "Game setup", eyebrow: "INSTALLATION & COMPATIBILITY", description: "Select your GTA IV installation and verify the multiplayer module." },
  mods: { title: "Extensions", eyebrow: "LIBERTYLINK MODULES", description: "Inspect the installed game integration and available components." },
  diagnostics: { title: "Diagnostics", eyebrow: "SYSTEM HEALTH", description: "Check the relay, discovery channel and local network." },
  keybinds: { title: "Keybinds", eyebrow: "CONTROLS", description: "Configure your LibertyLink desktop and game control profile." },
  settings: { title: "Settings", eyebrow: "PREFERENCES", description: "Personalize the client and connection defaults." }
};

function App() {
  const [page, setPage] = useState<Page>("home");
  const [settings, setSettings] = useState<Settings>(defaults);
  const [runtime, setRuntime] = useState<RuntimeInfo | null>(null);
  const [servers, setServers] = useState<ServerInfo[]>([]);
  const [interfaces, setInterfaces] = useState<InterfaceInfo[]>([]);
  const [gameStatus, setGameStatus] = useState<GameStatus | null>(null);
  const [serverStatus, setServerStatus] = useState<ServerStatus>({ running: false, pid: null });
  const [diagnostic, setDiagnostic] = useState<Diagnostic | null>(null);
  const [nativeLanReady, setNativeLanReady] = useState(false);
  const [nativeGameActive, setNativeGameActive] = useState(false);
  const [busy, setBusy] = useState("");
  const [toast, setToast] = useState("");
  const [logs, setLogs] = useState<string[]>([]);
  const [hostOpen, setHostOpen] = useState(false);
  const [capture, setCapture] = useState<string | null>(null);
  const [directHost, setDirectHost] = useState("");
  const [directPort, setDirectPort] = useState("27890");

  const active = useMemo(() => nav.find(item => item.id === page)!, [page]);
  const pageInfo = titles[page];

  function log(message: string) {
    setLogs(current => [new Date().toLocaleTimeString() + "  " + message, ...current].slice(0, 40));
  }

  function notify(message: string) {
    setToast(message);
    window.setTimeout(() => setToast(""), 3400);
  }

  async function load() {
    try {
      const loaded = await invoke<Settings>("load_settings");
      setSettings({ ...defaults, ...loaded, serverRules: { ...defaults.serverRules, ...(loaded.serverRules || {}) }, keybinds: { ...defaults.keybinds, ...(loaded.keybinds || {}) } });
    } catch (error) { log("Settings: " + String(error)); }
    try { setRuntime(await invoke<RuntimeInfo>("runtime_info")); } catch (error) { log("Runtime: " + String(error)); }
    try { setNativeLanReady(await invoke<boolean>("lan_bridge_available") === true); }
    catch { setNativeLanReady(false); }
    await refreshNetwork();
    await refreshGame();
  }

  async function refreshNetwork() {
    try {
      const values = await invoke<InterfaceInfo[]>("list_interfaces");
      setInterfaces(values);
      if (!settings.bindIp && values.length) setSettings(current => ({ ...current, bindIp: values[0].ip }));
    } catch (error) { log("Network interfaces: " + String(error)); }
    try { setServerStatus(await invoke<ServerStatus>("server_status")); } catch (error) { log("Server status: " + String(error)); }
    try {
      const values = await invoke<ServerInfo[]>("discover_servers", { target: settings.host || "" });
      setServers(values);
    } catch (error) { log("LAN discovery: " + String(error)); }
  }

  async function refreshGame() {
    if (!settings.gamePath) { setGameStatus({ gameDetected: false, executableExists: false, multiplayerInstalled: false, details: "Choose your GTA IV folder." }); return; }
    try { setGameStatus(await invoke<GameStatus>("game_status", { gamePath: settings.gamePath })); }
    catch (error) { setGameStatus({ gameDetected: false, executableExists: false, multiplayerInstalled: false, details: String(error) }); }
  }

  useEffect(() => { void load(); }, []);
  useEffect(() => {
    if (!nativeLanReady || busy === "launch" || busy === "install") return;
    let pending = false, disposed = false;
    const poll = async () => {
      if (pending) return;
      pending = true;
      try {
        const status = await invoke<NativeLanStatus>("poll_lan_bridge");
        if (disposed) return;
        setNativeGameActive(status.active);
        setServerStatus(status.server);
        for (const message of status.messages) log(message);
      } catch (error) { if (!disposed) log("Native LAN status: " + String(error)); }
      finally { pending = false; }
    };
    void poll();
    const timer = window.setInterval(() => void poll(), 1000);
    return () => { disposed = true; window.clearInterval(timer); };
  }, [nativeLanReady, busy]);

  useEffect(() => {
    if (!capture) return;
    const onKey = (event: KeyboardEvent) => {
      event.preventDefault();
      event.stopPropagation();
      const parts: string[] = [];
      if (event.ctrlKey) parts.push("CTRL");
      if (event.altKey) parts.push("ALT");
      if (event.shiftKey) parts.push("SHIFT");
      if (event.metaKey) parts.push("META");
      const key = event.key.length === 1 ? event.key.toUpperCase() : event.key.toUpperCase();
      if (!["CONTROL", "ALT", "SHIFT", "META"].includes(key)) parts.push(key);
      if (parts.length) {
        const next = { ...settings, keybinds: { ...settings.keybinds, [capture]: parts.join(" + ") } };
        setSettings(next);
        void invoke("save_settings", { settings: next }).catch(error => log("Keybind save: " + String(error)));
        setCapture(null);
        notify("Keybind updated");
      }
    };
    window.addEventListener("keydown", onKey, true);
    return () => window.removeEventListener("keydown", onKey, true);
  }, [capture, settings]);

  async function save(next: Settings) {
    setSettings(next);
    try { await invoke("save_settings", { settings: next }); }
    catch (error) { notify("Could not save settings: " + String(error)); }
  }

  function patch(partial: Partial<Settings>) { void save({ ...settings, ...partial }); }
  function patchRules(partial: Partial<ServerRules>) { patch({ serverRules: { ...settings.serverRules, ...partial } }); }

  async function scan() {
    if (busy) return;
    setBusy("scan");
    try {
      const values = await invoke<ServerInfo[]>("discover_servers", { target: settings.host || "" });
      setServers(values);
      log("LAN discovery found " + values.length + " server(s).");
      notify(values.length ? "Found " + values.length + " server(s)" : "No LAN servers found");
    } catch (error) { notify("Discovery failed: " + String(error)); log("Discovery failed: " + String(error)); }
    finally { setBusy(""); }
  }

  async function runDiagnostics(host = settings.host, port = settings.port) {
    if (busy) return null;
    setBusy("diagnostics");
    try {
      const result = await invoke<Diagnostic>("diagnose_server", { host, port });
      setDiagnostic(result);
      log("Diagnostics: " + (result.success ? "LLN3 reachable" : "preflight failed"));
      notify(result.success ? "LLN3 preflight passed" : "Network preflight failed");
      return result;
    } catch (error) { notify("Diagnostics failed: " + String(error)); log(String(error)); return null; }
    finally { setBusy(""); }
  }

  // Server selection never starts GTA IV. Only the explicit LAN Play action
  // can call the packaged native engine, which owns all save protection.
  function selectLanServer(host: string, port: number) {
    patch({ host, port });
    setPage("multiplayer");
    notify("LAN server selected");
  }

  const canLaunchLan = nativeLanReady && !nativeGameActive && !busy &&
    !!settings.gamePath.trim() && !!settings.host.trim() && settings.port >= 1024 && settings.port <= 65535;
  async function launchLan() {
    if (!canLaunchLan) return;
    setBusy("launch");
    try {
      const result = await invoke<string>("lan_play", {
        gamePath: settings.gamePath, host: settings.host, port: settings.port,
        nickname: settings.nickname, bindIp: settings.bindIp, language: settings.language
      });
      setNativeGameActive(true);
      log(result); notify(result);
      await refreshGame();
    } catch (error) { log("LAN launch refused: " + String(error)); notify(String(error)); }
    finally { setBusy(""); }
  }
  async function installNativeModule() {
    if (!nativeLanReady || nativeGameActive || busy || !settings.gamePath.trim()) return;
    setBusy("install");
    try {
      const result = await invoke<string>("lan_install", { gamePath: settings.gamePath });
      log(result); notify(result); await refreshGame();
    } catch (error) { log("Install refused: " + String(error)); notify(String(error)); }
    finally { setBusy(""); }
  }

  async function hostServer() {
    if (busy) return;
    setBusy("host");
    try {
      const result = await invoke<HostResult>("host_server", {
        name: settings.serverRules.serverName,
        bindIp: settings.bindIp,
        port: settings.port,
        rules: settings.serverRules
      });
      setServerStatus({ running: true, pid: result.pid });
      setSettings(current => ({ ...current, host: settings.bindIp }));
      log("LAN relay started at " + result.endpoint);
      notify("LAN server started");
      setHostOpen(false);
      if (!result.rulesEnforced) log("Note: gameplay rule enforcement is not available in the current LLN3 relay.");
    } catch (error) { log("Host failed: " + String(error)); notify("Could not host: " + String(error)); }
    finally { setBusy(""); }
  }

  async function stopServer() {
    try {
      await invoke("stop_server");
      setServerStatus({ running: false, pid: null });
      log("Local LAN relay stopped.");
      notify("Server stopped");
    } catch (error) { notify("Stop failed: " + String(error)); }
  }

  async function chooseGameFolder() {
    try {
      const path = await invoke<string | null>("choose_game_folder");
      if (path) {
        const next = { ...settings, gamePath: path };
        await save(next);
        const status = await invoke<GameStatus>("game_status", { gamePath: path });
        setGameStatus(status);
        notify("Game folder selected");
      }
    } catch (error) { notify("Folder selection failed: " + String(error)); }
  }

  const reduced = settings.reducedMotion;
  const motionProps = reduced ? { initial: false, animate: { opacity: 1 } } : { initial: { opacity: 0, y: 10 }, animate: { opacity: 1, y: 0 }, transition: { duration: 0.22, ease: "easeOut" as const } };

  return (
    <div className="app-shell">
      <aside className="sidebar">
        <div className="brand-lockup">
          <div className="brand-mark"><span>LL</span><i /></div>
          <div><div className="brand-name">LIBERTY<span>LINK</span></div><div className="brand-sub">MULTIPLAYER PLATFORM</div></div>
        </div>
        <div className="sidebar-status"><span className="status-dot" /> DESKTOP CLIENT <span className="version-tag">DEV</span></div>
        {["PLAY", "COMMUNITY", "CLIENT", "PREFERENCES"].map(group => (
          <div className="nav-group" key={group}>
            <div className="nav-label">{group}</div>
            {nav.filter(item => item.group === group).map(item => {
              const Icon = item.icon;
              return <button key={item.id} className={"nav-item " + (page === item.id ? "active" : "")} onClick={() => setPage(item.id)}>
                <Icon size={17} strokeWidth={1.8} /><span>{item.label}</span>{page === item.id && <ChevronRight size={14} className="nav-chevron" />}
              </button>;
            })}
          </div>
        ))}
        <div className="sidebar-bottom">
          <div className="profile-card">
            <div className="avatar">LL</div>
            <div className="profile-copy"><strong>{settings.nickname || "Player"}</strong><span>LOCAL PROFILE</span></div>
            <button className="icon-button" title="Settings" onClick={() => setPage("settings")}><SettingsIcon size={16} /></button>
          </div>
          <div className="sidebar-foot"><span>LIBERTYLINK</span><span>0.5 DEV</span></div>
        </div>
      </aside>

      <main className="main-area">
        <header className="topbar">
          <div className="breadcrumbs"><span>LIBERTYLINK</span><ChevronRight size={13} /><strong>{active.label.toUpperCase()}</strong></div>
          <div className="top-actions">
            <div className="platform-chip"><Monitor size={14} /> {runtime ? runtime.os.toUpperCase() + " / " + runtime.arch.toUpperCase() : "DETECTING PLATFORM"}</div>
            <button className="icon-button top-icon" title="Refresh network" onClick={() => void refreshNetwork()}><RefreshCw size={16} /></button>
            <button className="icon-button top-icon" title="Notifications"><Bell size={16} /></button>
          </div>
        </header>

        <AnimatePresence mode="wait">
          <motion.div key={page} className="page-wrap" {...motionProps}>
            <div className="page-heading">
              <div><div className="eyebrow">{pageInfo.eyebrow}</div><h1>{pageInfo.title}</h1><p>{pageInfo.description}</p></div>
              <div className="heading-actions">
                <div className={"connection-pill " + (serverStatus.running ? "is-live" : "")}><span />{serverStatus.running ? "LOCAL SERVER RUNNING" : "NOT IN SESSION"}</div>
              </div>
            </div>

            {page === "home" && <section className="content-grid">
              <div className="hero-card">
                <div className="hero-grid" />
                <div className="hero-copy">
                  <div className="hero-kicker"><span className="kicker-line" /> THE CITY IS YOURS</div>
                  <h2>One city.<br /><em>More stories.</em></h2>
                  <p>Explore the Community directory, discover LAN sessions and prepare your original Liberty City installation.</p>
                  <div className="hero-actions">
                    <button className="button button-primary button-large" onClick={() => setPage("community")}><Globe2 size={16} /> COMMUNITY</button>
                    <button className="button button-secondary button-large" onClick={() => setHostOpen(true)}><Plus size={16} /> HOST SERVER</button>
                  </div>
                </div>
                <div className="hero-city"><div className="city-moon" /><div className="skyline skyline-back" /><div className="skyline skyline-front" /><div className="hero-road" /></div>
                <div className="hero-caption"><span>LIBERTY CITY</span><span>EST. 2008 · RECONNECTED</span></div>
              </div>
              <div className="stat-grid">
                <StatCard icon={<HardDrive size={17} />} label="GAME INSTALLATION" value={gameStatus?.executableExists ? "DETECTED" : "NOT SET"} detail={gameStatus?.multiplayerInstalled ? "Multiplayer module ready" : "Select game folder"} tone={gameStatus?.executableExists ? "good" : "warn"} />
                <StatCard icon={<Wifi size={17} />} label="LAN DISCOVERY" value={servers.length.toString().padStart(2, "0")} detail="Reachable servers" />
                <StatCard icon={<Server size={17} />} label="LOCAL RELAY" value={serverStatus.running ? "ONLINE" : "OFFLINE"} detail={serverStatus.running ? "Hosting on " + settings.bindIp : "No local server"} tone={serverStatus.running ? "good" : "neutral"} />
              </div>
              <Panel className="quick-panel">
                <PanelTitle title="QUICK ACCESS" detail="YOUR MOST USED ACTIONS" />
                <div className="quick-actions">
                  <QuickAction icon={<Search size={18} />} title="Find a LAN server" detail="Browse LAN sessions" onClick={() => { setPage("servers"); void scan(); }} />
                  <QuickAction icon={<Server size={18} />} title="Host a session" detail="Configure your own rules" onClick={() => setHostOpen(true)} />
                  <QuickAction icon={<FolderOpen size={18} />} title="Game setup" detail="Check your installation" onClick={() => setPage("gameSetup")} />
                  <QuickAction icon={<Activity size={18} />} title="Run diagnostics" detail="Test UDP 27890 / 27891" onClick={() => { setPage("diagnostics"); void runDiagnostics(); }} />
                </div>
              </Panel>
              <Panel className="servers-panel">
                <PanelTitle title="NEARBY SESSIONS" detail="LOCAL NETWORK & VIRTUAL LAN" action={<button className="text-button" onClick={() => { setPage("servers"); void scan(); }}>VIEW ALL <ArrowRight size={14} /></button>} />
                {servers.length === 0 ? <EmptyState icon={<Globe2 size={20} />} title="No sessions discovered" detail="Refresh discovery or enter a known LAN address for diagnostics." action={<button className="button button-secondary" onClick={() => void scan()}><RefreshCw size={14} /> SCAN NETWORK</button>} /> :
                  <div className="server-list">{servers.slice(0, 4).map(server => <ServerRow key={server.ip + ":" + server.port} server={server} onSelect={() => selectLanServer(server.ip, server.port)} />)}</div>}
              </Panel>
              <Panel className="activity-panel">
                <PanelTitle title="ACTIVITY" detail="RECENT CLIENT EVENTS" />
                <div className="activity-list">{logs.slice(0, 5).map((line, i) => <div className="activity-row" key={i}><span className="activity-dot" /><span>{line}</span></div>)}{logs.length === 0 && <div className="muted-copy">Your connection and system events will appear here.</div>}</div>
              </Panel>
            </section>}

            {page === "community" && <CommunityPage language={settings.language} />}

            {page === "multiplayer" && <section className="two-column">
              <Panel>
                <PanelTitle title="DIRECT CONNECT" detail="SELECT A KNOWN LAN OR VIRTUAL-LAN ADDRESS" />
                <div className="form-grid">
                  <Field label="SERVER IP"><input value={settings.host} onChange={e => patch({ host: e.target.value })} placeholder="LAN IP address" /></Field>
                  <Field label="PORT"><input value={settings.port} type="number" onChange={e => patch({ port: Number(e.target.value) || 27890 })} /></Field>
                  <Field label="NICKNAME"><input value={settings.nickname} onChange={e => patch({ nickname: e.target.value })} maxLength={24} /></Field>
                  <Field label="NETWORK INTERFACE"><select value={settings.bindIp} onChange={e => patch({ bindIp: e.target.value })}><option value="">Automatic</option>{interfaces.map(item => <option value={item.ip} key={item.ip}>{item.ip} — {item.name}</option>)}</select></Field>
                </div>
                <div className="panel-actions"><button className="button button-primary" disabled={!canLaunchLan} title={nativeLanReady ? "Verify the module, LAN and local story-save snapshot, then request GTA IV launch" : "Integrated Windows native LAN engine required"} onClick={() => void launchLan()}>{nativeLanReady ? <Play size={15} /> : <LockKeyhole size={15} />} {busy === "launch" ? "PREPARING GAME" : nativeGameActive ? "GAME STARTING / ACTIVE" : nativeLanReady ? "PLAY / JOIN LAN" : "LAUNCH LOCKED"}</button><button className="button button-secondary" onClick={() => void runDiagnostics()}><Activity size={15} /> TEST CONNECTION</button></div>
                <div className="notice-box">{nativeLanReady ? <ShieldCheck size={17} /> : <LockKeyhole size={17} />} {nativeLanReady ? "LAN uses your current local story world. The native engine verifies the module, network and local story-save snapshot before requesting game launch. This is not Community mode." : "Integrated Windows LAN engine not present. Game launch is disabled; use the complete Windows package."}</div>
              </Panel>
              <Panel>
                <PanelTitle title="SESSION CHECKLIST" detail="BEFORE ENTERING LIBERTY CITY" />
                <Checklist ok={!!settings.gamePath} title="Game folder selected" detail={settings.gamePath || "Choose your GTA IV installation"} />
                <Checklist ok={!!gameStatus?.multiplayerInstalled} title="Multiplayer module" detail={gameStatus?.multiplayerInstalled ? "Installation receipt verified" : "Install the existing 0.4.0 module first"} />
                <Checklist ok={interfaces.length > 0} title="Network interface" detail={settings.bindIp || "Automatic interface selection"} />
                <Checklist ok={!!diagnostic?.success} title="Server preflight" detail={diagnostic?.success ? "LLN3 handshake successful" : "Run diagnostics before connecting"} />
              </Panel>
              <Panel className="wide-panel">
                <PanelTitle title="DISCOVERED SERVERS" detail="SELECT A LAN SERVER" action={<button className="text-button" onClick={() => void scan()}><RefreshCw size={14} /> REFRESH</button>} />
                {servers.length ? <div className="server-list">{servers.map(server => <ServerRow key={server.ip + ":" + server.port} server={server} onSelect={() => selectLanServer(server.ip, server.port)} />)}</div> : <EmptyState icon={<Network size={20} />} title="No reachable servers" detail="Check that your friend is hosting on UDP 27890 and discovery on UDP 27891." action={<button className="button button-secondary" onClick={() => void scan()}>SCAN LAN</button>} />}
              </Panel>
            </section>}

            {page === "servers" && <Panel>
              <PanelTitle title="LAN SERVER BROWSER" detail="LOCAL BROADCAST, SUBNETS AND VIRTUAL LAN" action={<button className="button button-secondary" onClick={() => void scan()} disabled={busy === "scan"}><RefreshCw size={14} className={busy === "scan" ? "spin" : ""} /> {busy === "scan" ? "SCANNING" : "REFRESH SERVERS"}</button>} />
              <div className="browser-toolbar"><div className="search-field"><Search size={15} /><input placeholder="Filter by address..." value={directHost} onChange={e => setDirectHost(e.target.value)} /></div><div className="browser-meta">{servers.length} SERVER(S) FOUND</div></div>
              {servers.filter(s => (s.ip + ":" + s.port).includes(directHost) || !directHost).length ?
                <div className="server-list">{servers.filter(s => (s.ip + ":" + s.port).includes(directHost) || !directHost).map(server => <ServerRow key={server.ip + ":" + server.port} server={server} onSelect={() => selectLanServer(server.ip, server.port)} />)}</div> :
                <EmptyState icon={<Search size={20} />} title="No matching server" detail="Try another search or refresh LAN discovery." action={<button className="button button-secondary" onClick={() => { setDirectHost(""); void scan(); }}>CLEAR FILTER</button>} />}
            </Panel>}

            {page === "players" && <Panel>
              <PanelTitle title="SESSION ROSTER" detail="LIVE PLAYERS FROM YOUR ACTIVE SESSION" />
              <EmptyState icon={<Users size={22} />} title="No active session roster" detail="The current LLN3 relay does not yet expose a public roster endpoint. Player rows will appear here when the in-game roster bridge is connected." action={<button className="button button-secondary" onClick={() => setPage("multiplayer")}>OPEN MULTIPLAYER</button>} />
            </Panel>}

            {page === "gameSetup" && <section className="two-column">
              <Panel className="wide-panel">
                <PanelTitle title="GTA IV INSTALLATION" detail="SELECT THE ORIGINAL GAME FOLDER" />
                <div className="game-detect-card">
                  <div className="game-icon"><Gamepad2 size={27} /></div>
                  <div className="game-detect-copy"><strong>Grand Theft Auto IV</strong><span>{gameStatus?.details || "Checking installation…"}</span></div>
                  <div className={"status-tag " + (gameStatus?.executableExists ? "tag-good" : "tag-warn")}>{gameStatus?.executableExists ? "DETECTED" : "NOT DETECTED"}</div>
                </div>
                <Field label="GAME DIRECTORY"><input value={settings.gamePath} onChange={e => patch({ gamePath: e.target.value })} placeholder="Select your GTA IV folder..." /></Field>
                <div className="panel-actions"><button className="button button-primary" onClick={() => void chooseGameFolder()} disabled={!!busy}><FolderOpen size={15} /> BROWSE FOLDER</button><button className="button button-secondary" onClick={() => void refreshGame()}><RefreshCw size={15} /> VERIFY INSTALLATION</button>{nativeLanReady && <button className="button button-secondary" disabled={!!busy || nativeGameActive || !settings.gamePath.trim()} onClick={() => void installNativeModule()}><ArrowDownToLine size={15} /> {busy === "install" ? "INSTALLING" : "INSTALL / UPDATE MODULE"}</button>}</div>
                <div className="notice-box"><ShieldCheck size={17} /><span>LibertyLink only changes files recorded in its installation receipt. Your saves and unrelated mods are preserved.</span></div>
              </Panel>
              <Panel>
                <PanelTitle title="COMPATIBILITY" detail="CURRENT GAME ADAPTER STATUS" />
                <Checklist ok={!!gameStatus?.executableExists} title="Game executable" detail={gameStatus?.executableExists ? "GTAIV.exe found" : "Not found"} />
                <Checklist ok={!!gameStatus?.multiplayerInstalled} title="LibertyLink module" detail={gameStatus?.multiplayerInstalled ? "Receipt present" : "Not installed / not detected"} />
                <Checklist ok={!!runtime} title="Platform" detail={runtime ? runtime.os + " · " + runtime.arch : "Detecting"} />
                <div className="muted-copy small">The launcher does not downgrade or replace your original game executable.</div>
              </Panel>
            </section>}

            {page === "mods" && <section className="two-column">
              <Panel className="wide-panel">
                <PanelTitle title="LIBERTYLINK CORE" detail="INSTALLED COMPONENTS" />
                <ModuleRow icon={<Gamepad2 size={18} />} title="Game integration" detail="ASI / native Liberty Pro Max adapter" state={gameStatus?.multiplayerInstalled ? "DETECTED" : "NOT DETECTED"} good={!!gameStatus?.multiplayerInstalled} />
                <ModuleRow icon={<Network size={18} />} title="LLN3 networking" detail="UDP transport, discovery and relay" state="AVAILABLE" good />
                <ModuleRow icon={<Server size={18} />} title="Dedicated relay" detail="Bundled LAN server sidecar" state="CHECKING" good={serverStatus.running} />
                <ModuleRow icon={<Activity size={18} />} title="World synchronization" detail="Player and initial ambient entity replication" state="EXPERIMENTAL" />
              </Panel>
              <Panel>
                <PanelTitle title="COMPONENT POLICY" detail="SAFE INSTALLATION" />
                <p className="body-copy">The redesigned launcher reuses the existing 0.4.0 install receipt and relay. It will not overwrite game files it does not own.</p>
                <div className="notice-box"><AlertTriangle size={17} /><span>Full NPC, police, vehicle physics and story-event synchronization are not yet verified as complete.</span></div>
              </Panel>
            </section>}

            {page === "diagnostics" && <section className="two-column">
              <Panel>
                <PanelTitle title="NETWORK DIAGNOSTICS" detail="TEST THE SELECTED SERVER" action={<button className="button button-secondary" onClick={() => void runDiagnostics()} disabled={busy === "diagnostics"}><RefreshCw size={14} className={busy === "diagnostics" ? "spin" : ""} /> RUN TEST</button>} />
                <Field label="TARGET IP"><input value={settings.host} onChange={e => patch({ host: e.target.value })} /></Field>
                <Field label="GAME PORT"><input type="number" value={settings.port} onChange={e => patch({ port: Number(e.target.value) || 27890 })} /></Field>
                {diagnostic ? <div className="diagnostic-stack">
                  <div className="diagnostic-head"><div className={"diagnostic-icon " + (diagnostic.success ? "good" : "bad")}>{diagnostic.success ? <CheckCircle2 size={20} /> : <XCircle size={20} />}</div><div><strong>{diagnostic.success ? "Preflight passed" : "Preflight failed"}</strong><span>Protocol: {diagnostic.protocol}</span></div></div>
                  <DiagnosticRow title="UDP 27890 · GAME" item={diagnostic.gamePort} />
                  <DiagnosticRow title="UDP 27891 · DISCOVERY" item={diagnostic.discoveryPort} />
                  {(diagnostic.recommendations || []).map((item, i) => <div className="recommendation" key={i}><AlertTriangle size={14} />{item}</div>)}
                </div> : <EmptyState icon={<Activity size={20} />} title="No diagnostic report" detail="Run a test to check the LLN3 handshake and discovery port." />}
              </Panel>
              <Panel>
                <PanelTitle title="LOCAL NETWORK" detail="AVAILABLE INTERFACES" action={<button className="text-button" onClick={() => void refreshNetwork()}><RefreshCw size={13} /> REFRESH</button>} />
                {interfaces.map(item => <div className="interface-row" key={item.ip}><div className="interface-icon"><Network size={15} /></div><div><strong>{item.ip}</strong><span>{item.name}</span></div><button className={"select-mini " + (settings.bindIp === item.ip ? "selected" : "")} onClick={() => patch({ bindIp: item.ip })}>{settings.bindIp === item.ip ? <Check size={14} /> : "SELECT"}</button></div>)}
                {!interfaces.length && <div className="muted-copy">No eligible non-loopback IPv4 interface detected.</div>}
              </Panel>
              <Panel className="wide-panel">
                <PanelTitle title="CLIENT LOG" detail="LATEST CONNECTION AND SYSTEM EVENTS" action={<button className="text-button" onClick={() => setLogs([])}>CLEAR LOG</button>} />
                <div className="log-console">{logs.length ? logs.map((line, i) => <div key={i}><span>{String(i + 1).padStart(2, "0")}</span>{line}</div>) : <span className="muted-copy">No events recorded yet.</span>}</div>
              </Panel>
            </section>}

            {page === "keybinds" && <Panel>
              <PanelTitle title="CONTROL PROFILE" detail="SELECT A BINDING AND PRESS THE NEW KEY" action={<button className="text-button" onClick={() => { const next = { ...settings, keybinds: defaults.keybinds }; void save(next); }}>RESET DEFAULTS</button>} />
              <div className="keybind-list">{Object.entries(settings.keybinds).map(([action, key]) => <div className="keybind-row" key={action}><div className="keybind-action"><Keyboard size={16} /><strong>{action}</strong></div><button className={"keybind-value " + (capture === action ? "capturing" : "")} onClick={() => setCapture(action)}>{capture === action ? "PRESS A KEY…" : key}<span>{capture === action ? <Activity size={14} /> : <Command size={13} />}</span></button></div>)}</div>
              <div className="notice-box"><CircleHelp size={17} /><span>Keybind profiles are stored by the new launcher. Full in-game remapping is applied only after the native game input bridge is completed; the current 0.4.0 game module retains its existing F4/F10 behavior.</span></div>
            </Panel>}

            {page === "settings" && <section className="two-column">
              <Panel>
                <PanelTitle title="GENERAL" detail="YOUR CLIENT PREFERENCES" />
                <Field label="NICKNAME"><input value={settings.nickname} maxLength={24} onChange={e => patch({ nickname: e.target.value })} /></Field>
                <Field label="LANGUAGE"><select value={settings.language} onChange={e => patch({ language: e.target.value })}><option value="cs">Čeština</option><option value="en">English</option></select></Field>
                <ToggleRow title="Reduced motion" detail="Reduce animated transitions and movement." value={settings.reducedMotion} onChange={value => patch({ reducedMotion: value })} />
              </Panel>
              <Panel>
                <PanelTitle title="NETWORK DEFAULTS" detail="CONNECTION PREFERENCES" />
                <Field label="DEFAULT SERVER IP"><input value={settings.host} onChange={e => patch({ host: e.target.value })} /></Field>
                <Field label="DEFAULT PORT"><input type="number" value={settings.port} onChange={e => patch({ port: Number(e.target.value) || 27890 })} /></Field>
                <Field label="LOCAL INTERFACE"><select value={settings.bindIp} onChange={e => patch({ bindIp: e.target.value })}><option value="">Automatic</option>{interfaces.map(item => <option value={item.ip} key={item.ip}>{item.ip} — {item.name}</option>)}</select></Field>
              </Panel>
              <Panel className="wide-panel">
                <PanelTitle title="ABOUT LIBERTYLINK" detail="CLIENT INFORMATION" />
                <div className="about-grid"><AboutItem icon={<Monitor size={17} />} label="PLATFORM" value={runtime ? runtime.os + " / " + runtime.arch : "Detecting"} /><AboutItem icon={<FileCheck2 size={17} />} label="LAUNCHER" value="0.5.0-dev.1" /><AboutItem icon={<Network size={17} />} label="NETWORK" value="LLN3" /><AboutItem icon={<ShieldCheck size={17} />} label="WORLD MODEL" value="Original Liberty City overlay" /></div>
              </Panel>
            </section>}
          </motion.div>
        </AnimatePresence>
      </main>

      <AnimatePresence>{toast && <motion.div className="toast" initial={{ opacity: 0, y: 12 }} animate={{ opacity: 1, y: 0 }} exit={{ opacity: 0, y: 8 }}><CheckCircle2 size={16} />{toast}</motion.div>}</AnimatePresence>
      <AnimatePresence>{hostOpen && <HostWizard settings={settings} patchRules={patchRules} onClose={() => setHostOpen(false)} onHost={() => void hostServer()} busy={busy === "host"} />}</AnimatePresence>
    </div>
  );
}

function Panel({ children, className = "" }: { children: React.ReactNode; className?: string }) {
  return <section className={"panel " + className}>{children}</section>;
}
function PanelTitle({ title, detail, action }: { title: string; detail?: string; action?: React.ReactNode }) {
  return <div className="panel-title"><div><h3>{title}</h3>{detail && <span>{detail}</span>}</div>{action}</div>;
}
function StatCard({ icon, label, value, detail, tone = "neutral" }: { icon: React.ReactNode; label: string; value: string; detail: string; tone?: string }) {
  return <div className="stat-card"><div className="stat-top"><span className="stat-icon">{icon}</span><span>{label}</span></div><strong className={"stat-value " + tone}>{value}</strong><small>{detail}</small></div>;
}
function QuickAction({ icon, title, detail, onClick }: { icon: React.ReactNode; title: string; detail: string; onClick: () => void }) {
  return <button className="quick-action" onClick={onClick}><span className="quick-icon">{icon}</span><span><strong>{title}</strong><small>{detail}</small></span><ChevronRight size={16} /></button>;
}
function ServerRow({ server, onSelect }: { server: ServerInfo; onSelect: () => void }) {
  return <button className="server-row" onClick={onSelect}><div className="server-symbol"><Server size={17} /></div><div className="server-main"><strong>Liberty City Session</strong><span>{server.ip}:{server.port}</span></div><div className="server-metric"><Users size={14} /><span>{server.players}/{server.cap}</span></div><div className="server-metric"><Activity size={14} /><span>{server.pingMs} ms</span></div><span className="join-label">SELECT <ArrowRight size={14} /></span></button>;
}
function EmptyState({ icon, title, detail, action }: { icon: React.ReactNode; title: string; detail: string; action?: React.ReactNode }) {
  return <div className="empty-state"><div className="empty-icon">{icon}</div><strong>{title}</strong><p>{detail}</p>{action}</div>;
}
function Field({ label, children }: { label: string; children: React.ReactNode }) {
  return <label className="field"><span>{label}</span>{children}</label>;
}
function Checklist({ ok, title, detail }: { ok: boolean; title: string; detail: string }) {
  return <div className="check-row"><span className={ok ? "check-icon ok" : "check-icon"}>{ok ? <Check size={13} /> : <AlertTriangle size={13} />}</span><span><strong>{title}</strong><small>{detail}</small></span></div>;
}
function ModuleRow({ icon, title, detail, state, good = false }: { icon: React.ReactNode; title: string; detail: string; state: string; good?: boolean }) {
  return <div className="module-row"><span className="module-icon">{icon}</span><span className="module-copy"><strong>{title}</strong><small>{detail}</small></span><span className={"status-tag " + (good ? "tag-good" : "tag-neutral")}>{state}</span></div>;
}
function DiagnosticRow({ title, item }: { title: string; item: PortDiagnostic }) {
  return <div className="diagnostic-row"><span>{title}</span><strong className={item.ok ? "good-text" : "bad-text"}>{item.ok ? "PASS · " + item.latencyMs + " ms" : "FAIL · " + (item.error || "No response")}</strong></div>;
}
function ToggleRow({ title, detail, value, onChange }: { title: string; detail: string; value: boolean; onChange: (value: boolean) => void }) {
  return <div className="toggle-row"><span><strong>{title}</strong><small>{detail}</small></span><button className={"switch " + (value ? "on" : "")} onClick={() => onChange(!value)} aria-pressed={value}><i /></button></div>;
}
function AboutItem({ icon, label, value }: { icon: React.ReactNode; label: string; value: string }) {
  return <div className="about-item"><span>{icon}</span><small>{label}</small><strong>{value}</strong></div>;
}
function HostWizard({ settings, patchRules, onClose, onHost, busy }: { settings: Settings; patchRules: (partial: Partial<ServerRules>) => void; onClose: () => void; onHost: () => void; busy: boolean }) {
  const rules = settings.serverRules;
  return <motion.div className="modal-backdrop" initial={{ opacity: 0 }} animate={{ opacity: 1 }} exit={{ opacity: 0 }} onMouseDown={event => { if (event.target === event.currentTarget) onClose(); }}>
    <motion.div className="host-modal" initial={{ opacity: 0, y: 18, scale: .98 }} animate={{ opacity: 1, y: 0, scale: 1 }} exit={{ opacity: 0, y: 12, scale: .98 }}>
      <div className="modal-head"><div><div className="eyebrow">CREATE A SESSION</div><h2>Host server</h2><p>Configure your private Liberty City session.</p></div><button className="icon-button" onClick={onClose}><X size={18} /></button></div>
      <div className="modal-body">
        <Field label="SERVER NAME"><input value={rules.serverName} onChange={e => patchRules({ serverName: e.target.value })} maxLength={40} /></Field>
        <div className="form-grid"><Field label="MAX PLAYERS"><select value={rules.maxPlayers} onChange={e => patchRules({ maxPlayers: Number(e.target.value) })}><option value={2}>2 PLAYERS</option><option value={3}>3 PLAYERS</option><option value={4}>4 PLAYERS</option></select></Field><Field label="VISIBILITY"><select value={rules.public ? "public" : "private"} onChange={e => patchRules({ public: e.target.value === "public" })}><option value="private">PRIVATE / LAN</option><option value="public">PUBLIC (INFRASTRUCTURE REQUIRED)</option></select></Field></div>
        <div className="rule-block"><div className="rule-heading"><Shield size={16} /><strong>GAMEPLAY RULES</strong></div>
          <ToggleRow title="Allow cheats" detail="Permit trainer and sandbox actions in this session." value={rules.allowCheats} onChange={value => patchRules({ allowCheats: value })} />
          <Field label="CHEAT PERMISSIONS"><select value={rules.cheatPermission} onChange={e => patchRules({ cheatPermission: e.target.value })}><option>Host only</option><option>Administrators only</option><option>Everyone</option><option>Disabled</option></select></Field>
          <ToggleRow title="PvP enabled" detail="Allow player-versus-player damage." value={rules.pvp} onChange={value => patchRules({ pvp: value })} />
          <ToggleRow title="Friendly fire" detail="Allow damage to teammates." value={rules.friendlyFire} onChange={value => patchRules({ friendlyFire: value })} />
          <ToggleRow title="Shared wanted level" detail="Use one shared session wanted-level policy." value={rules.sharedWantedLevel} onChange={value => patchRules({ sharedWantedLevel: value })} />
        </div>
        <div className="notice-box"><AlertTriangle size={17} /><span>Rule presets are saved with the host profile. The current LLN3 relay does not yet enforce gameplay cheats, PvP or NPC-density rules server-side. Do not treat these selections as active protection.</span></div>
      </div>
      <div className="modal-footer"><button className="button button-secondary" onClick={onClose}>CANCEL</button><button className="button button-primary" onClick={onHost} disabled={busy || !settings.bindIp}>{busy ? "STARTING..." : "START LAN SERVER"} <ArrowRight size={15} /></button></div>
    </motion.div>
  </motion.div>;
}

export default App;