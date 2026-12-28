import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { AnimatePresence, motion, useReducedMotion } from "framer-motion";
import { CommunityPage } from "./CommunityPage";
import { fetchCommunityDirectory, type DirectoryState } from "./community";
import {
  Activity, AlertTriangle, ArrowDownToLine, ArrowRight, Bell, Car, Check, CheckCircle2,
  ChevronDown, ChevronRight, CircleHelp, Clipboard, CloudSun, Command, Cpu, Crosshair,
  Database, ExternalLink, Eye, FileCheck2, FolderOpen, Gamepad2, Gauge, Globe2, HardDrive,
  House, Keyboard, Languages, Laptop, LockKeyhole, MapPin, Menu, Monitor, Network,
  Palette, Play, Plus, Power, RefreshCw, Search, Server, Settings as SettingsIcon,
  Shield, ShieldCheck, SlidersHorizontal, Sparkles, Terminal, Users, Volume2, Wifi,
  X, XCircle, Zap
} from "lucide-react";

type Page = "community" | "servers" | "players" | "gameSetup" | "mods" | "diagnostics" | "keybinds" | "settings";
type ServerInfo = { ip: string; port: number; players: number; cap: number; pingMs: number; name?:string };
type InterfaceInfo = { name: string; ip: string };
type PortDiagnostic = { ok: boolean; latencyMs: number; error?: string | null };
type Diagnostic = { protocol: string; gamePort: PortDiagnostic; discoveryPort: PortDiagnostic; success: boolean; recommendations?: string[] };
type ServerRules = {
  serverName: string; maxPlayers: number; public: boolean; allowCheats: boolean; cheatPermission: string;
  friendlyFire: boolean; pvp: boolean; sharedWantedLevel: boolean; npcDensity: number; trafficDensity: number;
};
type Settings = {
  gamePath: string; nickname: string; host: string; port: number; bindIp: string; language: string;
  reducedMotion: boolean; sharedWorldTest: boolean; keybinds: Record<string, string>; serverRules: ServerRules;
};
type GameInstallState = "missingGame" | "unsupportedGame" | "installRequired" | "updateRequired" | "current" | "repairRequired" | "bridgeUnavailable";
type GameStatus = { state: GameInstallState; gameDetected: boolean; executableExists: boolean; multiplayerInstalled: boolean; details: string };
type RuntimeInfo = { os: string; arch: string; version: string; protocol: string };
type HostResult = { endpoint: string; pid: number; rulesEnforced: boolean; name?:string };
type ServerStatus = { running: boolean; pid: number | null; endpoint?:string|null; name?:string|null };
type NativeLanStatus = { active: boolean; messages: string[]; server: ServerStatus };

const defaults: Settings = {
  gamePath: "", nickname: "Player", host: "127.0.0.1", port: 27890, bindIp: "", language: "cs",
  reducedMotion: false, sharedWorldTest: true,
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
  { id: "servers", label: "Servers", icon: Server, group: "PLAY" },
  { id: "community", label: "Community", icon: Globe2, group: "DETAIL" },
  { id: "players", label: "Players", icon: Users, group: "COMMUNITY" },
  { id: "gameSetup", label: "Game Setup", icon: FolderOpen, group: "CLIENT" },
  { id: "mods", label: "Mods", icon: Sparkles, group: "CLIENT" },
  { id: "diagnostics", label: "Diagnostics", icon: Activity, group: "CLIENT" },
  { id: "keybinds", label: "Keybinds", icon: Keyboard, group: "PREFERENCES" },
  { id: "settings", label: "Settings", icon: SettingsIcon, group: "PREFERENCES" }
];

const titles: Record<Page, { title: string; eyebrow: string; description: string }> = {
  community: { title: "Community", eyebrow: "OFFICIAL WORLD", description: "Verified directory and Community world information." },
  servers: { title: "Server browser", eyebrow: "DISCOVER LIBERTY CITY", description: "Find reachable LAN and virtual-LAN sessions." },
  players: { title: "Players", eyebrow: "SESSION ROSTER", description: "People connected to your current session." },
  gameSetup: { title: "Game setup", eyebrow: "INSTALLATION & COMPATIBILITY", description: "Select your GTA IV installation and verify the multiplayer module." },
  mods: { title: "Extensions", eyebrow: "LIBERTYLINK MODULES", description: "Inspect the installed game integration and available components." },
  diagnostics: { title: "Diagnostics", eyebrow: "SYSTEM HEALTH", description: "Check the relay, discovery channel and local network." },
  keybinds: { title: "Keybinds", eyebrow: "CONTROLS", description: "Configure your LibertyLink desktop and game control profile." },
  settings: { title: "Settings", eyebrow: "PREFERENCES", description: "Personalize the client and connection defaults." }
};

const titlesCs: Record<Page,{eyebrow:string;description:string}> = {
  community:{eyebrow:"OFICIÁLNÍ SVĚT",description:"Ověřený seznam a informace o komunitním světě."},
  servers:{eyebrow:"LIBERTY CITY / MULTIPLAYER",description:"Vyber server nebo se připoj přímo ke kamarádovi."},
  players:{eyebrow:"SEZNAM HRÁČŮ",description:"Stav seznamu hráčů aktuální relace."},
  gameSetup:{eyebrow:"INSTALACE A KOMPATIBILITA",description:"Vyber instalaci GTA IV a ověř multiplayerový modul."},
  mods:{eyebrow:"MODULY LIBERTYLINK",description:"Zkontroluj herní modul a dostupné součásti."},
  diagnostics:{eyebrow:"KONTROLA SYSTÉMU",description:"Ověř lokální síť, server a vyhledávací port."},
  keybinds:{eyebrow:"OVLÁDÁNÍ",description:"Předvolby kláves v launcheru; herní změny nejsou aktivní."},
  settings:{eyebrow:"PŘEDVOLBY",description:"Přizpůsob klienta a výchozí připojení."}
};
const gameStatusCs:Record<GameInstallState,string>={
  missingGame:"GTAIV.exe nebyl nalezen. Vyber původní složku GTA IV.",
  unsupportedGame:"Tento Windows modul podporuje GTA IV 1.2.0.59.",
  installRequired:"Kompatibilní GTA IV. Nainstaluj ověřený modul LibertyLink.",
  updateRequired:"Ověřený starší modul potřebuje aktualizaci.",
  current:"Aktuální modul LibertyLink a instalační záznam ověřeny.",
  repairRequired:"Instalaci nelze bezpečně ověřit. Před aktualizací obnov původní zaznamenané soubory.",
  bridgeUnavailable:"Je vyžadován kompletní ověřený Windows balíček."
};
function App() {
  const [page, setPage] = useState<Page>("servers");
  const prefersReducedMotion=useReducedMotion();
  const [settings, setSettings] = useState<Settings>(defaults);
  const [runtime, setRuntime] = useState<RuntimeInfo | null>(null);
  const [servers, setServers] = useState<ServerInfo[]>([]);
  const [interfaces, setInterfaces] = useState<InterfaceInfo[]>([]);
  const [gameCheck, setGameCheck] = useState<{path:string; status:GameStatus} | null>(null);
  const gameStatus = gameCheck?.path === settings.gamePath ? gameCheck.status : null;
  const gameGeneration = useRef(0);
  const gamePathRef = useRef(defaults.gamePath);
  const [serverStatus, setServerStatus] = useState<ServerStatus>({ running: false, pid: null });
  const [serverStatusKnown,setServerStatusKnown]=useState(false);
  const relayGeneration=useRef(0);
  const localRelay=serverStatusKnown&&serverStatus.running ? privateEndpoint(serverStatus.endpoint) : null;
  const [diagnosticRun, setDiagnosticRun] = useState<{host:string;port:number;result:Diagnostic} | null>(null);
  const diagnostic = diagnosticRun?.host === settings.host && diagnosticRun.port === settings.port ? diagnosticRun.result : null;
  const [nativeLanReady, setNativeLanReady] = useState(false);
  const [nativeGameActive, setNativeGameActive] = useState(false);
  const [busy, setBusy] = useState("");
  const [toast, setToast] = useState("");
  const [logs, setLogs] = useState<string[]>([]);
  const [hostOpen, setHostOpen] = useState(false);
  const [capture, setCapture] = useState<string | null>(null);
  const [directHost, setDirectHost] = useState("");
  const [directory, setDirectory] = useState<DirectoryState>({kind: "loading"});
  const [lanState, setLanState] = useState<"loading" | "ready" | "error">("loading");
  const [lanCheckedAt, setLanCheckedAt] = useState<number | null>(null);
  const [selectedLan, setSelectedLan] = useState<{host:string;port:number;generation:number}|null>(null);
  const directoryGeneration = useRef(0);
  const lanGeneration = useRef(0);
  const selectedAtCurrentScan=selectedLan?.generation===lanGeneration.current;
  const selectionStale=!!selectedLan && !selectedAtCurrentScan &&
    selectedLan.host===settings.host && selectedLan.port===settings.port;
  const saveQueue=useRef<Promise<void>>(Promise.resolve());
  const cz = settings.language === "cs";
  const tr = (en: string, cs: string) => cz ? cs : en;
  const advancedPages = ["gameSetup", "mods", "diagnostics", "keybinds", "players"] as const;
  const settingsSection = page === "settings" || advancedPages.some(id => page === id);
  const label = (id: Page, fallback: string) => tr(fallback, ({
    servers:"Servery", community:"Komunita", players:"Hráči", gameSetup:"Nastavení hry",
    mods:"Moduly", diagnostics:"Diagnostika", keybinds:"Klávesy", settings:"Nastavení"
  } satisfies Record<Page,string>)[id]);
  const official = directory.kind === "ready" ? directory.directory.servers[0] : null;
  const matchingServers = servers.filter(server => !directHost || (server.ip + ":" + server.port + " " + (server.name??"")).toLowerCase().includes(directHost.trim().toLowerCase()));


  const active = useMemo(() => nav.find(item => item.id === page)!, [page]);
  const pageInfo = cz ? {...titles[page],...titlesCs[page]} : titles[page];

  function log(message: string) {
    setLogs(current => [new Date().toLocaleTimeString() + "  " + message, ...current].slice(0, 40));
  }

  function notify(message: string) {
    setToast(message);
    window.setTimeout(() => setToast(""), 3400);
  }

  const refreshDirectory = useCallback(async () => {
    const current = ++directoryGeneration.current;
    setDirectory({kind:"loading"});
    const result = await fetchCommunityDirectory(() => invoke<unknown>("community_directory"));
    if (directoryGeneration.current === current) setDirectory(result);
  }, []);

  async function load() {
    let current = defaults;
    try {
      const loaded = await invoke<Settings>("load_settings");
      current = { ...defaults, ...loaded, serverRules: { ...defaults.serverRules, ...(loaded.serverRules || {}) }, keybinds: { ...defaults.keybinds, ...(loaded.keybinds || {}) } };
      gamePathRef.current=current.gamePath;
      setSettings(current);
    } catch (error) { log("Settings: " + String(error)); }
    try { setRuntime(await invoke<RuntimeInfo>("runtime_info")); } catch (error) { log("Runtime: " + String(error)); }
    try { setNativeLanReady(await invoke<boolean>("lan_bridge_available") === true); }
    catch { setNativeLanReady(false); }
    await Promise.all([refreshNetwork(current.host), refreshGame(current.gamePath)]);
  }

  async function discoverLan(target: string, announce = false) {
    const current = ++lanGeneration.current;
    setLanState("loading");
    setLanCheckedAt(null);
    setServers([]);
    try {
      const values = checkedLanRows(await invoke<unknown>("discover_servers", { target }));
      if (lanGeneration.current !== current) return;
      setServers(values);
      setLanState("ready");
      setLanCheckedAt(Date.now());
      if (announce) log("LAN discovery found " + values.length + " server(s).");
    } catch (error) {
      if (lanGeneration.current !== current) return;
      setServers([]);
      setLanState("error");
      log("LAN discovery failed");
      if (announce) notify(tr("LAN discovery failed.", "Vyhledávání LAN selhalo."));
    }
  }

  async function refreshNetwork(target = settings.host) {
    try {
      const values = await invoke<InterfaceInfo[]>("list_interfaces");
      setInterfaces(values);
      if (values.length) setSettings(current => ({ ...current, bindIp: current.bindIp || values[0].ip }));
    } catch (error) { setInterfaces([]); log("Network interfaces: " + String(error)); }
    const serial=++relayGeneration.current;
    try {
      const current=await invoke<ServerStatus>("server_status");
      if(serial===relayGeneration.current){setServerStatus(current);setServerStatusKnown(true);}
    } catch { if(serial===relayGeneration.current)setServerStatusKnown(false); }
    await discoverLan(target || "");
  }

  async function refreshGame(path = settings.gamePath) {
    if (path !== gamePathRef.current) return;
    const generation = ++gameGeneration.current;
    setGameCheck(null);
    const unavailable:GameStatus={state:"bridgeUnavailable",gameDetected:false,executableExists:false,multiplayerInstalled:false,details:"The complete verified native launcher package is required."};
    const states:GameInstallState[]=["missingGame","unsupportedGame","installRequired","updateRequired","current","repairRequired","bridgeUnavailable"];
    let result:GameStatus;
    if (!path.trim()) result={state:"missingGame",gameDetected:false,executableExists:false,multiplayerInstalled:false,details:"Choose your GTA IV folder."};
    else try {
      const status=await invoke<GameStatus>("game_status", { gamePath: path });
      result=states.includes(status?.state) && (status.multiplayerInstalled === (status.state==="current")) ? status : unavailable;
    } catch { result=unavailable; }
    if (generation === gameGeneration.current && path===gamePathRef.current) setGameCheck({path,status:result});
  }

  useEffect(() => { void load(); void refreshDirectory(); return () => { ++directoryGeneration.current; ++lanGeneration.current; ++gameGeneration.current; ++relayGeneration.current; }; }, [refreshDirectory]);
  useEffect(() => {
    if (busy) return;
    let pending = false, disposed = false;
    const poll = async () => {
      if (pending) return;
      pending = true;
      const serial=++relayGeneration.current;
      try {
        let current:ServerStatus;
        if(nativeLanReady) {
          const status=await invoke<NativeLanStatus>("poll_lan_bridge");
          if(disposed)return;
          setNativeGameActive(status.active);
          for(const message of status.messages){log(message);if(message.startsWith("Community") || message.startsWith("Připojeno") || message.startsWith("Spusť"))notify(message);}
          current=status.server;
        } else current=await invoke<ServerStatus>("server_status");
        if(!disposed&&serial===relayGeneration.current){setServerStatus(current);setServerStatusKnown(true);}
      } catch {
        if(!disposed&&serial===relayGeneration.current)setServerStatusKnown(false);
      } finally {pending=false;}
    };
    void poll();
    const timer=window.setInterval(()=>void poll(),1000);
    return ()=>{disposed=true;window.clearInterval(timer);};
  }, [nativeLanReady,busy]);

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
    if (next.gamePath !== gamePathRef.current) {
      gamePathRef.current=next.gamePath;
      ++gameGeneration.current;
      setGameCheck(null);
    }
    setSettings(next);
    const pending=saveQueue.current.then(async ()=>{
      try { await invoke("save_settings", { settings: next }); }
      catch { notify("Could not save settings."); }
    });
    saveQueue.current=pending;
    await pending;
  }

  function patch(partial: Partial<Settings>) {
    if (("host" in partial && partial.host!==settings.host)||("port" in partial && partial.port!==settings.port)) setSelectedLan(null);
    void save({ ...settings, ...partial });
  }

  async function scan() {
    if (busy) return;
    setBusy("scan");
    try { await Promise.all([discoverLan(settings.host || "", true), refreshDirectory()]); }
    finally { setBusy(""); }
  }

  async function runDiagnostics(host = settings.host, port = settings.port) {
    if (busy) return null;
    setBusy("diagnostics");
    try {
      const result = await invoke<Diagnostic>("diagnose_server", { host, port });
      setDiagnosticRun({host,port,result});
      log("Diagnostics: " + (result.success ? "LLN3 reachable" : "preflight failed"));
      notify(result.success ? "LLN3 preflight passed" : "Network preflight failed");
      return result;
    } catch (error) { notify("Diagnostics failed: " + String(error)); log(String(error)); return null; }
    finally { setBusy(""); }
  }

  // Server selection never starts GTA IV. Only the explicit LAN Play action
  // can call the packaged native engine, which owns all save protection.
  function selectLanServer(server: ServerInfo) {
    if(lanState!=="ready"||server.players>=server.cap||
       !servers.some(row=>row.ip===server.ip&&row.port===server.port&&row.players<row.cap)) return;
    setSelectedLan({host:server.ip,port:server.port,generation:lanGeneration.current});
    void save({...settings,host:server.ip,port:server.port});
    setPage("servers");
    notify(tr("LAN server selected", "LAN server vybrán"));
  }

  const moduleReady = gameStatus?.state==="current";
  const canInstallModule = gameStatus?.state==="installRequired" || gameStatus?.state==="updateRequired";
  const moduleLabel = !gameStatus ? tr("UNVERIFIED","NEOVĚŘENO") : ({
    missingGame:tr("GAME REQUIRED","HRA VYŽADOVÁNA"),unsupportedGame:tr("UNSUPPORTED VERSION","NEPODPOROVANÁ VERZE"),
    installRequired:tr("INSTALL REQUIRED","VYŽADOVÁNA INSTALACE"),updateRequired:tr("UPDATE REQUIRED","VYŽADOVÁNA AKTUALIZACE"),
    current:tr("CURRENT · VERIFIED","AKTUÁLNÍ · OVĚŘENO"),repairRequired:tr("REPAIR REQUIRED","VYŽADOVÁNA OPRAVA"),
    bridgeUnavailable:tr("PACKAGE UNAVAILABLE","BALÍČEK NEDOSTUPNÝ")
  } satisfies Record<GameInstallState,string>)[gameStatus.state];
  const sharedWorldControl = <ToggleRow title={tr("Shared world (test)","Sdílený svět (test)")} detail={tr("Tests host environment, people and vehicle sharing. Enable on both launchers before starting. Local people and traffic may remain; check actual status in F10.","Test sdílení prostředí, lidí a aut hostitele. Zapněte u obou hráčů před spuštěním. Vlastní lidé a provoz mohou zůstat; skutečný stav ověřte v F10.")} value={settings.sharedWorldTest !== false} disabled={!!busy || nativeGameActive} onChange={value => patch({ sharedWorldTest: value })} />;
  const canLaunchLan = nativeLanReady && !nativeGameActive && !busy &&
    moduleReady && !selectionStale && !!settings.gamePath.trim() && trustedLanAddress(settings.host) && validLanNickname(settings.nickname) &&
    Number.isInteger(settings.port) && settings.port >= 1024 && settings.port <= 65535 && settings.port!==27891 &&
    interfaces.some(item => trustedLanAddress(item.ip) && (!settings.bindIp || settings.bindIp === item.ip));
  async function launchCommunityPreview() {
    if (!nativeLanReady || nativeGameActive || busy || !settings.gamePath.trim()) return;
    if (!window.confirm(tr("Experimental Community: on-foot player markers only. GTA can modify or cloud-sync ordinary saves. LibertyLink creates a backup, not isolation. Disable autosave and cloud saves manually. Steam and Rockstar Launcher can stay open; close GTA IV itself first. Continue?", "Experimentální Community: pouze značky hráčů pěšky. GTA může měnit nebo synchronizovat běžné savy. LibertyLink vytvoří zálohu, ne izolaci. Ručně vypni autosave a cloudové savy. Steam a Rockstar Launcher mohou zůstat spuštěné; zavři jen samotné GTA IV. Pokračovat?"))) return;
    setBusy("launch");
    try {
      const result=await invoke<string>("community_preview_join",{gamePath:settings.gamePath,language:settings.language,confirmed:true});
      setNativeGameActive(true);log(result);notify(result);
    } catch(error){log("Community: "+String(error));notify(String(error));}
    finally {setBusy("");}
  }
  async function launchLan() {
    if (!canLaunchLan) return;
    setBusy("launch");
    try {
      const result = await invoke<string>("lan_play", {
        gamePath: settings.gamePath, host: settings.host, port: settings.port,
        nickname: settings.nickname, bindIp: settings.bindIp, language: settings.language, sharedWorld: settings.sharedWorldTest !== false
      });
      setNativeGameActive(true);
      log(result); notify(result);
      await refreshGame();
    } catch (error) { log("LAN launch refused: " + String(error)); notify(String(error)); }
    finally { setBusy(""); }
  }
  async function installNativeModule() {
    if (!nativeLanReady || nativeGameActive || busy || !canInstallModule || !settings.gamePath.trim()) return;
    setBusy("install");
    try {
      const result = await invoke<string>("lan_install", { gamePath: settings.gamePath });
      log(result); notify(result); await refreshGame();
    } catch (error) { log("Install refused: " + String(error)); notify(String(error)); }
    finally { setBusy(""); }
  }

  async function hostServer() {
    if (busy || !serverStatusKnown || serverStatus.running || !validLanName(settings.serverRules.serverName) || !trustedLanAddress(settings.bindIp) || !interfaces.some(item=>item.ip===settings.bindIp) || !Number.isInteger(settings.port) || settings.port < 1024 || settings.port > 65535 || settings.port === 27891) return;
    ++relayGeneration.current;setBusy("host");
    try {
      const result = await invoke<HostResult>("host_server", {
        name: settings.serverRules.serverName,
        bindIp: settings.bindIp,
        port: settings.port,
        rules: { ...defaults.serverRules, serverName:settings.serverRules.serverName, public:false }
      });
      setServerStatus({ running: true, pid: result.pid, endpoint:result.endpoint, name:validLanName(result.name)?result.name:null });setServerStatusKnown(true);
      setSelectedLan(null);
      void save({...settings,host:settings.bindIp});
      log("LAN relay started at " + result.endpoint);
      notify("LAN server started");
      setHostOpen(false);
      await discoverLan(settings.bindIp);
      if (!result.rulesEnforced) log("LAN started. Host gameplay permissions are managed in F10.");
    } catch (error) {setServerStatusKnown(false);log("Host failed: " + String(error)); notify("Could not host: " + String(error)); }
    finally { setBusy(""); }
  }

  async function copyLocalInvite() {
    if(!localRelay)return;
    try {
      if(!navigator.clipboard)throw new Error("clipboard");
      await navigator.clipboard.writeText(localRelay.endpoint);
      notify(tr("Private LAN address copied","Privátní LAN adresa zkopírována"));
    } catch { notify(tr("Select and copy the displayed private address","Označ a zkopíruj zobrazenou privátní adresu")); }
  }
  function useLocalRelay() {
    if(!localRelay)return;
    setSelectedLan(null);
    void save({...settings,host:localRelay.host,port:localRelay.port});
  }

  async function stopServer() {
    if(busy)return;
    ++relayGeneration.current;setBusy("stop");
    try {
      await invoke("stop_server");
      setServerStatus({ running:false,pid:null,endpoint:null });setServerStatusKnown(true);
      log("Local LAN relay stopped.");
      notify("Server stopped");
    } catch (error) {setServerStatusKnown(false);notify("Stop failed: " + String(error));}
    finally {setBusy("");}
  }

  async function chooseGameFolder() {
    try {
      const path = await invoke<string | null>("choose_game_folder");
      if (path) {
        const next = { ...settings, gamePath: path };
        await save(next);
        await refreshGame(path);
        notify("Game folder selected");
      }
    } catch (error) { notify("Folder selection failed: " + String(error)); }
  }

  const reduced = settings.reducedMotion || !!prefersReducedMotion;
  const motionProps = reduced ? { initial: false, animate: { opacity: 1 } } : { initial: { opacity: 0, y: 10 }, animate: { opacity: 1, y: 0 }, transition: { duration: 0.22, ease: "easeOut" as const } };

  return (
    <div className="app-shell">
      <aside className="sidebar">
        <div className="brand-lockup">
          <div className="brand-mark"><span>LL</span><i /></div>
          <div><div className="brand-name">LIBERTY<span>LINK</span></div><div className="brand-sub">MULTIPLAYER PLATFORM</div></div>
        </div>
        <div className="sidebar-status"><span className="status-dot" /> {tr("DESKTOP CLIENT","DESKTOP KLIENT")} <span className="version-tag">DEV</span></div>
        <nav className="nav-group primary-nav" aria-label={tr("Main navigation", "Hlavní navigace")}>
          <button className={"nav-item " + (page === "servers" || page === "community" ? "active" : "")} aria-current={page === "servers" ? "page" : undefined} onClick={() => setPage("servers")}><Server size={19}/><span>{tr("Servers","Servery")}</span>{page === "servers" && <ChevronRight className="nav-chevron" size={14}/>}</button>
          <button className="nav-item" onClick={() => serverStatus.running?setPage("servers"):setHostOpen(true)} disabled={!!busy||!serverStatusKnown}><Plus size={19}/><span>{serverStatus.running?tr("Local server","Lokální server"):tr("Host LAN","Hostovat LAN")}</span></button>
          <button className={"nav-item " + (settingsSection ? "active" : "")} aria-current={page === "settings" ? "page" : undefined} onClick={() => setPage("settings")}><SettingsIcon size={19}/><span>{tr("Settings","Nastavení")}</span>{settingsSection && <ChevronRight className="nav-chevron" size={14}/>}</button>
        </nav>
        {settingsSection && <nav className="nav-group advanced-nav" aria-label={tr("Settings sections","Sekce nastavení")}>
          <div className="nav-label">{tr("OPTIONS","MOŽNOSTI")}</div>
          {nav.filter(item => advancedPages.some(id => item.id === id)).map(item => {
            const Icon = item.icon;
            return <button key={item.id} className={"nav-item " + (page === item.id ? "active" : "")} aria-current={page === item.id ? "page":undefined} onClick={() => setPage(item.id)}><Icon size={16}/><span>{label(item.id,item.label)}</span></button>;
          })}
        </nav>}
        <div className="sidebar-bottom">
          <div className="profile-card">
            <div className="avatar">LL</div>
            <div className="profile-copy"><strong>{settings.nickname || "Player"}</strong><span>{tr("LOCAL PROFILE","LOKÁLNÍ PROFIL")}</span></div>
            <button className="icon-button" title={tr("Settings","Nastavení")} onClick={() => setPage("settings")}><SettingsIcon size={16} /></button>
          </div>
          <div className="sidebar-foot"><span>LIBERTYLINK</span><span>0.5 DEV</span></div>
        </div>
      </aside>

      <main className="main-area">
        <header className="topbar">
          <div className="breadcrumbs"><span>LIBERTYLINK</span><ChevronRight size={13} /><strong>{label(active.id,active.label).toUpperCase()}</strong></div>
          <div className="top-actions">
            <div className="platform-chip"><Monitor size={14} /> {runtime ? runtime.os.toUpperCase() + " / " + runtime.arch.toUpperCase() : tr("DETECTING PLATFORM","ZJIŠŤUJI PLATFORMU")}</div>
            <button className="icon-button top-icon" title={tr("Refresh servers","Obnovit servery")} onClick={() => void scan()} disabled={!!busy}><RefreshCw size={16} className={busy === "scan" ? "spin" : ""} /></button>
          </div>
        </header>

        <AnimatePresence mode="wait">
          <motion.div key={page} className="page-wrap" {...motionProps}>
            <div className="page-heading">
              <div><div className="eyebrow">{page === "servers" ? tr("LIBERTY CITY / MULTIPLAYER","LIBERTY CITY / MULTIPLAYER") : pageInfo.eyebrow}</div><h1>{page === "servers" ? tr("Servers","Servery") : label(page,pageInfo.title)}</h1><p>{page === "servers" ? tr("Choose a server or connect directly to a friend.","Vyber server nebo se připoj přímo ke kamarádovi.") : pageInfo.description}</p></div>
              <div className="heading-actions">
                <div className={"connection-pill " + (serverStatusKnown&&serverStatus.running ? "is-live" : "")}><span />{!serverStatusKnown?tr("LOCAL RELAY STATUS UNKNOWN","STAV LOKÁLNÍHO SERVERU NEZNÁMÝ"):serverStatus.running?tr("LOCAL LAN RELAY RUNNING","LOKÁLNÍ LAN BĚŽÍ"):tr("NO LOCAL LAN RELAY","BEZ LOKÁLNÍHO LAN")}</div>
              </div>
            </div>

            {page === "servers" && <section className="server-browser-layout" aria-label={tr("Server browser","Seznam serverů")}>
              <Panel className="server-browser-main">
                <PanelTitle title={tr("SERVER LIST","SEZNAM SERVERŮ")} detail={tr("COMMUNITY & LOCAL NETWORK","KOMUNITA A LOKÁLNÍ SÍŤ")} action={<button className="button button-secondary" disabled={!!busy || directory.kind === "loading" || lanState === "loading"} onClick={() => void scan()}><RefreshCw size={15} className={busy === "scan" ? "spin" : ""}/>{tr("REFRESH","OBNOVIT")}</button>} />
                <div className="server-section-heading"><Globe2 size={16}/><strong>{tr("Official Community","Oficiální komunita")}</strong><span>{tr("FREEROAM","FREEROAM")}</span></div>
                <div className="official-server-row">
                  <div className="server-symbol"><Globe2 size={23}/></div>
                  <div className="official-server-info">
                    <strong>{official ? official.name : tr("Community directory","Komunitní adresář")}</strong>
                    <span>{official ? official.description : directory.kind === "loading" ? tr("Checking secure directory…","Kontroluji zabezpečený adresář…") : tr("Directory unavailable","Adresář není dostupný")}</span>
                    <span>{official ? (directory.kind === "ready" && directory.directory.registrationOpen ? tr("Registration open","Registrace otevřená") : tr("Registration closed","Registrace uzavřená")) : tr("Status unknown","Stav neznámý")}</span>{directory.kind === "ready" && <span className="last-scan">{tr("Checked","Kontrola")}: {new Date(directory.checkedAt).toLocaleTimeString(cz ? "cs-CZ" : "en-US")}</span>}
                  </div>
                  <div className="official-server-status">
                    <span className={"status-tag " + (official?.online ? "tag-good" : "tag-neutral")}>{official ? official.online ? tr("ONLINE","ONLINE") : tr("OFFLINE","OFFLINE") : tr("UNKNOWN","NEZNÁMÝ")}</span>
                    <span className={"status-tag " + (official?.joinable ? "tag-good" : "tag-neutral")}>{official ? official.joinable ? tr("JOINABLE","PŘIPOJITELNÝ") : tr("NOT JOINABLE","NEPŘIPOJITELNÝ") : tr("JOIN UNKNOWN","PŘIPOJENÍ NEZNÁMÉ")}</span>
                    <span className="server-metric"><Users size={14}/>{official?.players !== null && official?.players !== undefined ? official.players + "/" + official.maxPlayers : "—"}</span>
                  </div>
                  <div className="official-server-actions">
                    <button className="button button-secondary" onClick={() => setPage("community")}>{tr("Account & details","Účet a detaily")}</button>
                    <button className="button button-primary" disabled={!nativeLanReady} onClick={() => setPage("community")}><Play size={15}/>{nativeLanReady?tr("COMMUNITY BETA","COMMUNITY BETA"):tr("COMMUNITY LOCKED","KOMUNITA UZAMČENA")}</button>
                  </div>
                </div>
                <p className="server-browser-note" role="status">{official?.joinable ? tr("Directory reports gameplay available; this client does not yet support safe Community entry.","Adresář hlásí dostupnou hru, ale tento klient zatím neumí bezpečné komunitní připojení.") : official?.reason || tr("Community gameplay is not available in this client.","Komunitní hraní zatím není v tomto klientu dostupné.")}</p>
                <div className="server-section-heading"><Network size={16}/><strong>{tr("LAN / friends","LAN / kamarádi")}</strong><span>{lanState === "ready" ? servers.length.toString() : "—"}{lanCheckedAt !== null && " · " + new Date(lanCheckedAt).toLocaleTimeString(cz ? "cs-CZ" : "en-US")}</span></div>
                <div className="browser-toolbar"><div className="search-field"><Search size={16}/><input aria-label={tr("Filter LAN servers","Filtrovat LAN servery")} placeholder={tr("Filter by name or address…","Filtrovat podle názvu či adresy…")} value={directHost} onChange={event => setDirectHost(event.target.value)} /></div></div>
                {lanState === "loading" ? <EmptyState icon={<RefreshCw size={20}/>} title={tr("Discovering LAN…","Hledám LAN…")} detail={tr("Checking local network and virtual LAN adapters.","Kontroluji síť a virtuální LAN adaptéry.")}/> :
                  lanState === "error" ? <EmptyState icon={<AlertTriangle size={22}/>} title={tr("LAN discovery failed","Vyhledávání LAN selhalo")} detail={tr("Refresh the list or enter a known private address.","Obnov seznam nebo zadej známou privátní adresu.")}/> :
                  matchingServers.length ? <div className="server-list">{matchingServers.map(server => <ServerRow key={server.ip + ":" + server.port} server={server} selected={selectedAtCurrentScan && selectedLan?.host===server.ip && selectedLan?.port===server.port} language={settings.language} onSelect={() => selectLanServer(server)} />)}</div> :
                  <EmptyState icon={<Network size={22}/>} title={directHost ? tr("No matching LAN server","Žádný odpovídající LAN server") : tr("No LAN servers found","Nenalezeny žádné LAN servery")} detail={tr("Start a local server or use Quick Connect with a friend's private address.","Hostuj lokální server nebo zadej privátní adresu kamaráda.")}/>}
              </Panel>
              <div className="server-browser-side">
                <Panel>
                  <PanelTitle title={tr("QUICK CONNECT","RYCHLÉ PŘIPOJENÍ")} detail={tr("PRIVATE LAN ONLY","POUZE PRIVÁTNÍ LAN")} />
                  <Field label={tr("SERVER IP","IP SERVERU")}><input value={settings.host} onChange={event => patch({host:event.target.value})} placeholder="192.168.1.10" /></Field>
                  <Field label={tr("PORT","PORT")}><input value={settings.port || ""} type="number" min={1024} max={65535} onChange={event => patch({port:Number(event.target.value)})} /></Field>
                  <Field label={tr("NICKNAME","PŘEZDÍVKA")}><input value={settings.nickname} onChange={event => patch({nickname:event.target.value})} maxLength={24} /></Field>
                  {selectionStale && <div className="notice-box" role="status"><AlertTriangle size={17}/><span>{tr("LAN list changed. Select a current server again, or explicitly use this direct address.","Seznam LAN se změnil. Znovu vyber aktuální server nebo potvrď přímou adresu.")}</span></div>}
                  {selectionStale && <button className="button button-secondary server-connect-button" onClick={()=>setSelectedLan(null)} disabled={!!busy}>{tr("USE DIRECT ADDRESS","POUŽÍT PŘÍMOU ADRESU")}</button>}
                  {sharedWorldControl}
                  <button className="button button-primary server-connect-button" disabled={!canLaunchLan} title={tr("Verify module, LAN and local story-save snapshot, then request GTA IV launch.","Ověřit modul, LAN a zálohu příběhového savu, poté spustit GTA IV.")} onClick={() => void launchLan()}>{nativeLanReady ? <Play size={16}/> : <LockKeyhole size={16}/>} {busy === "launch" ? tr("PREPARING GAME","PŘIPRAVUJI HRU") : nativeGameActive ? tr("GAME STARTING / ACTIVE","HRA STARTUJE / BĚŽÍ") : nativeLanReady ? tr("PLAY / JOIN LAN","HRÁT / PŘIPOJIT LAN") : tr("LAUNCH LOCKED","SPUŠTĚNÍ UZAMČENO")}</button>
                  <div className="server-browser-note" role="status">{!nativeLanReady ? tr("Integrated Windows package required.","Je vyžadován integrovaný Windows balíček.") : !settings.gamePath.trim() ? tr("Choose your GTA IV folder first.","Nejprve vyber složku GTA IV.") : !moduleReady ? tr("Verify and install the current module in Game Setup.","Ověř a nainstaluj aktuální modul v Nastavení hry.") : selectionStale ? tr("Confirm the current endpoint before joining.","Před připojením potvrď aktuální adresu.") : !trustedLanAddress(settings.host) ? tr("Enter a private LAN address.","Zadej privátní LAN adresu.") : settings.port===27891 ? tr("27891 is the discovery port, not a game port.","27891 je vyhledávací port, ne herní port.") : !validLanNickname(settings.nickname) ? tr("Use up to 24 ASCII letters, digits, spaces, - or _ without leading or trailing spaces.","Přezdívka může mít nejvýše 24 ASCII znaků, bez mezery na začátku či konci.") : !interfaces.some(item => trustedLanAddress(item.ip) && (!settings.bindIp || settings.bindIp === item.ip)) ? tr("Choose an available network interface in Settings.","Vyber dostupný síťový adaptér v Nastavení.") : tr("LAN uses your Windows account’s normal saves. A snapshot is a backup, not isolation. Guest story isolation and full co-op are not verified.","LAN používá běžné savy tvého účtu Windows. Snímek je záloha, ne izolace. Izolace hostů a plný co-op nejsou ověřeny.")}</div>
                  <button className="button button-secondary server-connect-button" disabled={!!busy || !trustedLanAddress(settings.host) || settings.port < 1024 || settings.port > 65535 || settings.port===27891 || !Number.isInteger(settings.port)} onClick={() => void runDiagnostics()}><Activity size={15}/>{tr("TEST CONNECTION","OTESTOVAT SPOJENÍ")}</button>
                  {diagnostic && <span className={"server-test-result " + (diagnostic.success ? "good-text":"bad-text")}>{diagnostic.success ? tr("LLN3 preflight passed","LLN3 kontrola prošla") : tr("Preflight failed","Kontrola selhala")}</span>}
                </Panel>
                {serverStatus.running && <Panel>
                  <PanelTitle title={tr("YOUR LAN SERVER","TVŮJ LAN SERVER")} detail={tr("LOCAL RELAY · NO PUBLIC GAMEPLAY","LOKÁLNÍ LAN · BEZ VEŘEJNÉ HRY")} />
                  {localRelay ? <>{validLanName(serverStatus.name)&&<p className="local-relay-name">{serverStatus.name}</p>}<Field label={tr("PRIVATE INVITE ADDRESS","PRIVÁTNÍ POZVÁNKA")}><input value={localRelay.endpoint} readOnly onFocus={event=>event.target.select()}/></Field>
                    <div className="local-relay-actions"><button className="button button-secondary" onClick={()=>void copyLocalInvite()}><Clipboard size={15}/>{tr("Copy address","Kopírovat adresu")}</button><button className="button button-secondary" onClick={useLocalRelay}><ArrowRight size={15}/>{tr("Use address","Použít adresu")}</button></div>
                    <p className="server-browser-note">{tr("Share with trusted LAN/VPN friends only. Closing the launcher stops this relay. Set host permissions in F10 after joining.","Sdílej jen v důvěryhodné LAN/VPN. Zavřením launcheru tento server zastavíš. Oprávnění nastav po připojení v F10.")}</p></>
                    : <p className="server-browser-note">{tr("Running relay address unavailable. Refresh status.","Adresa běžícího serveru není dostupná. Obnov stav.")}</p>}
                  <button className="button button-secondary server-connect-button" disabled={!!busy} onClick={() => void stopServer()}><Power size={15}/>{tr("STOP LAN SERVER","ZASTAVIT LAN SERVER")}</button>
                </Panel>}
                <Panel>
                  <PanelTitle title={tr("GAME SETUP","NASTAVENÍ HRY")} detail={moduleLabel} />
                  <button className="button button-secondary server-connect-button" onClick={() => setPage("gameSetup")}><FolderOpen size={16}/>{tr("Game Setup","Nastavení hry")}</button>
                </Panel>
              </div>
            </section>}

            {page === "community" && <><button className="button button-secondary detail-back" onClick={() => setPage("servers")}><ChevronRight size={14} className="back-icon"/>{tr("Back to servers","Zpět na servery")}</button><CommunityPage language={settings.language} previewReady={nativeLanReady && !nativeGameActive && !busy && !!settings.gamePath.trim()} onJoin={nativeLanReady ? () => void launchCommunityPreview() : undefined} /></>}

            {page === "players" && <Panel>
              <PanelTitle title={tr("SESSION ROSTER","SEZNAM HRÁČŮ")} detail={tr("LIVE PLAYERS FROM YOUR ACTIVE SESSION","HRÁČI AKTUÁLNÍ RELACE")} />
              <EmptyState icon={<Users size={22} />} title={tr("No active session roster","Seznam hráčů není dostupný")} detail={tr("The current LLN3 relay does not yet expose a public roster endpoint. Player rows will appear here when the in-game roster bridge is connected.","Současný LLN3 relay neposkytuje veřejný seznam hráčů. Hráči se zde zobrazí až po ověření herního propojení.")} action={<button className="button button-secondary" onClick={() => setPage("servers")}>{tr("OPEN MULTIPLAYER","OTEVŘÍT MULTIPLAYER")}</button>} />
            </Panel>}

            {page === "gameSetup" && <section className="two-column">
              <Panel className="wide-panel">
                <PanelTitle title={tr("GTA IV INSTALLATION","INSTALACE GTA IV")} detail={tr("SELECT THE ORIGINAL GAME FOLDER","VYBER PŮVODNÍ SLOŽKU HRY")} />
                <div className="game-detect-card">
                  <div className="game-icon"><Gamepad2 size={27} /></div>
                  <div className="game-detect-copy"><strong>Grand Theft Auto IV</strong><span>{(gameStatus ? (cz ? gameStatusCs[gameStatus.state] : gameStatus.details) : null) || tr("Choose Verify installation to check this folder.","Klikni na Ověřit instalaci pro kontrolu této složky.")}</span></div>
                  <div className={"status-tag " + (moduleReady ? "tag-good" : "tag-warn")}>{moduleLabel}</div>
                </div>
                <Field label={tr("GAME DIRECTORY","SLOŽKA HRY")}><input value={settings.gamePath} onChange={e => patch({ gamePath: e.target.value })} disabled={!!busy || nativeGameActive} placeholder={tr("Select your GTA IV folder...","Vyber složku GTA IV...")} /></Field>
                <div className="panel-actions"><button className="button button-primary" onClick={() => void chooseGameFolder()} disabled={!!busy || nativeGameActive}><FolderOpen size={15} /> {tr("BROWSE FOLDER","VYBRAT SLOŽKU")}</button><button className="button button-secondary" onClick={() => void refreshGame()} disabled={!!busy}><RefreshCw size={15} /> {tr("VERIFY INSTALLATION","OVĚŘIT INSTALACI")}</button>{nativeLanReady && <button className="button button-secondary" disabled={!!busy || nativeGameActive || !canInstallModule} onClick={() => void installNativeModule()}><ArrowDownToLine size={15} /> {busy === "install" ? tr("INSTALLING","INSTALUJI") : gameStatus?.state==="updateRequired" ? tr("UPDATE MODULE","AKTUALIZOVAT MODUL") : tr("INSTALL MODULE","INSTALOVAT MODUL")}</button>}</div>
                <div className="notice-box"><ShieldCheck size={17} /><span>{tr("Module installation changes only checked files recorded in the installation receipt. It does not modify saves or unrelated mods.","Instalace modulu mění jen ověřené soubory uvedené v instalačním záznamu. Savy ani ostatní mody nemění.")}</span></div>
                <div className="notice-box"><AlertTriangle size={17}/><span>{tr("LAN uses this Windows account’s normal saves. A snapshot is a backup, not guest isolation; GTA IV and cloud synchronization may change active saves. Full co-op is not verified.","LAN používá běžné savy tohoto účtu Windows. Snímek je záloha, ne izolace hosta; GTA IV a cloud mohou aktivní savy změnit. Plný co-op není ověřen.")}</span></div>
              </Panel>
              <Panel>
                <PanelTitle title={tr("COMPATIBILITY","KOMPATIBILITA")} detail={tr("CURRENT GAME ADAPTER STATUS","STAV HERNÍHO MODULU")} />
                <Checklist ok={!!gameStatus?.gameDetected} title={tr("Game executable","Spustitelný soubor hry")} detail={gameStatus?.gameDetected ? tr("Compatible GTA IV 1.2.0.59","Kompatibilní GTA IV 1.2.0.59") : tr("Compatibility not verified","Kompatibilita neověřena")} />
                <Checklist ok={moduleReady} title={tr("LibertyLink module","Modul LibertyLink")} detail={moduleLabel} />
                <Checklist ok={!!runtime} title={tr("Platform","Platforma")} detail={runtime ? runtime.os + " · " + runtime.arch : tr("Detecting","Zjišťuji")} />
                <div className="muted-copy small">{tr("The launcher does not downgrade or replace your original game executable.","Launcher nesnižuje verzi ani nenahrazuje původní spustitelný soubor hry.")}</div>
              </Panel>
            </section>}

            {page === "mods" && <section className="two-column">
              <Panel className="wide-panel">
                <PanelTitle title={tr("LIBERTYLINK CORE","LIBERTYLINK CORE")} detail={tr("INSTALLED COMPONENTS","NAINSTALOVANÉ SOUČÁSTI")} />
                <ModuleRow icon={<Gamepad2 size={18} />} title={tr("Game integration","Herní integrace")} detail={tr("ASI / native Liberty Pro Max adapter","ASI / nativní adaptér Liberty Pro Max")} state={moduleLabel} good={moduleReady} />
                <ModuleRow icon={<Network size={18} />} title={tr("LLN3 networking","LLN3 síť")} detail={tr("UDP transport, discovery and relay","UDP transport, vyhledávání a relay")} state={tr("AVAILABLE","DOSTUPNÉ")} good />
                <ModuleRow icon={<Server size={18} />} title={tr("Dedicated relay","LAN server")} detail={tr("Bundled LAN server sidecar","Přibalená služba LAN serveru")} state={!serverStatusKnown?tr("UNVERIFIED","NEOVĚŘENO"):serverStatus.running?tr("RUNNING","BĚŽÍ"):tr("STOPPED","ZASTAVENO")} good={serverStatusKnown&&serverStatus.running} />
                <ModuleRow icon={<Activity size={18} />} title={tr("World synchronization","Synchronizace světa")} detail={tr("Player and initial ambient entity replication","Hráči a počáteční replikace okolních postav")} state={tr("EXPERIMENTAL","EXPERIMENTÁLNÍ")} />
              </Panel>
              <Panel>
                <PanelTitle title={tr("COMPONENT POLICY","PRAVIDLA MODULŮ")} detail={tr("SAFE INSTALLATION","BEZPEČNÁ INSTALACE")} />
                <p className="body-copy">{tr("The redesigned launcher reuses the existing install receipt and relay. It will not overwrite game files it does not own.","Nový launcher používá stávající instalační záznam a relay verze a nepřepisuje soubory, které mu nepatří.")}</p>
                <div className="notice-box"><AlertTriangle size={17} /><span>{tr("Full NPC, police, vehicle physics and story-event synchronization are not yet verified as complete.","Úplná synchronizace NPC, policie, fyziky vozidel a příběhu ještě není ověřena.")}</span></div>
              </Panel>
            </section>}

            {page === "diagnostics" && <section className="two-column">
              <Panel>
                <PanelTitle title={tr("NETWORK DIAGNOSTICS","SÍŤOVÁ DIAGNOSTIKA")} detail={tr("TEST THE SELECTED SERVER","OVĚŘ VYBRANÝ SERVER")} action={<button className="button button-secondary" onClick={() => void runDiagnostics()} disabled={busy === "diagnostics"}><RefreshCw size={14} className={busy === "diagnostics" ? "spin" : ""} /> {tr("RUN TEST","SPUSTIT TEST")}</button>} />
                <Field label={tr("TARGET IP","CÍLOVÁ IP")}><input value={settings.host} onChange={e => patch({ host: e.target.value })} /></Field>
                <Field label={tr("GAME PORT","HERNÍ PORT")}><input type="number" value={settings.port} onChange={e => patch({ port: Number(e.target.value) || 27890 })} /></Field>
                {diagnostic ? <div className="diagnostic-stack">
                  <div className="diagnostic-head"><div className={"diagnostic-icon " + (diagnostic.success ? "good" : "bad")}>{diagnostic.success ? <CheckCircle2 size={20} /> : <XCircle size={20} />}</div><div><strong>{diagnostic.success ? tr("Preflight passed","Kontrola prošla") : tr("Preflight failed","Kontrola selhala")}</strong><span>Protocol: {diagnostic.protocol}</span></div></div>
                  <DiagnosticRow title={`UDP ${diagnosticRun?.port ?? settings.port} · GAME`} item={diagnostic.gamePort} />
                  <DiagnosticRow title="UDP 27891 · DISCOVERY" item={diagnostic.discoveryPort} />
                  {(diagnostic.recommendations || []).map((item, i) => <div className="recommendation" key={i}><AlertTriangle size={14} />{item}</div>)}
                </div> : <EmptyState icon={<Activity size={20} />} title={tr("No diagnostic report","Žádný výsledek diagnostiky")} detail={tr("Run a test to check the LLN3 handshake and discovery port.","Spusť test pro ověření LLN3 spojení a vyhledávacího portu.")} />}
              </Panel>
              <Panel>
                <PanelTitle title={tr("LOCAL NETWORK","LOKÁLNÍ SÍŤ")} detail={tr("AVAILABLE INTERFACES","DOSTUPNÉ ADAPTÉRY")} action={<button className="text-button" onClick={() => void refreshNetwork()}><RefreshCw size={13} /> {tr("REFRESH","OBNOVIT")}</button>} />
                {interfaces.map(item => <div className="interface-row" key={item.ip}><div className="interface-icon"><Network size={15} /></div><div><strong>{item.ip}</strong><span>{item.name}</span></div><button className={"select-mini " + (settings.bindIp === item.ip ? "selected" : "")} onClick={() => patch({ bindIp: item.ip })}>{settings.bindIp === item.ip ? <Check size={14} /> : tr("SELECT","VYBRAT")}</button></div>)}
                {!interfaces.length && <div className="muted-copy">{tr("No eligible non-loopback IPv4 interface detected.","Nenalezen vhodný síťový adaptér IPv4 mimo loopback.")}</div>}
              </Panel>
              <Panel className="wide-panel">
                <PanelTitle title={tr("CLIENT LOG","ZÁZNAM KLIENTA")} detail={tr("LATEST CONNECTION AND SYSTEM EVENTS","POSLEDNÍ SÍŤOVÉ A SYSTÉMOVÉ UDÁLOSTI")} action={<button className="text-button" onClick={() => setLogs([])}>{tr("CLEAR LOG","VYMAZAT ZÁZNAM")}</button>} />
                <div className="log-console">{logs.length ? logs.map((line, i) => <div key={i}><span>{String(i + 1).padStart(2, "0")}</span>{line}</div>) : <span className="muted-copy">{tr("No events recorded yet.","Zatím žádné události.")}</span>}</div>
              </Panel>
            </section>}

            {page === "keybinds" && <Panel>
              <PanelTitle title={tr("CONTROL PROFILE","PROFIL OVLÁDÁNÍ")} detail={tr("SELECT A BINDING AND PRESS THE NEW KEY","VYBER PŘEDVOLBU A STISKNI KLÁVESU")} action={<button className="text-button" onClick={() => { const next = { ...settings, keybinds: defaults.keybinds }; void save(next); }}>{tr("RESET DEFAULTS","OBNOVIT VÝCHOZÍ")}</button>} />
              <div className="keybind-list">{Object.entries(settings.keybinds).map(([action, key]) => <div className="keybind-row" key={action}><div className="keybind-action"><Keyboard size={16} /><strong>{action}</strong></div><button className={"keybind-value " + (capture === action ? "capturing" : "")} onClick={() => setCapture(action)}>{capture === action ? tr("PRESS A KEY…","STISKNI KLÁVESU…") : key}<span>{capture === action ? <Activity size={14} /> : <Command size={13} />}</span></button></div>)}</div>
              <div className="notice-box"><CircleHelp size={17} /><span>{tr("Keybind profiles are stored by the launcher. Full in-game remapping is not active; the current game module retains its existing F4/F10 behavior.","Předvolby kláves se ukládají do launcheru. Změny kláves ve hře nejsou aktivní; současný modul zachovává stávající F4/F10.")}</span></div>
            </Panel>}

            {page === "settings" && <section className="two-column">
              <Panel>
                <PanelTitle title={tr("GENERAL","OBECNÉ")} detail={tr("YOUR CLIENT PREFERENCES","PŘEDVOLBY KLIENTA")} />
                <Field label={tr("NICKNAME","PŘEZDÍVKA")}><input value={settings.nickname} maxLength={24} onChange={e => patch({ nickname: e.target.value })} /></Field>
                <Field label={tr("LANGUAGE","JAZYK")}><select value={settings.language} onChange={e => patch({ language: e.target.value })}><option value="cs">Čeština</option><option value="en">English</option></select></Field>
                <ToggleRow title={tr("Reduced motion","Omezení animací")} detail={tr("Reduce animated transitions and movement.","Omez animované přechody a pohyb.")} value={settings.reducedMotion} onChange={value => patch({ reducedMotion: value })} />
                {sharedWorldControl}
              </Panel>
              <Panel>
                <PanelTitle title={tr("NETWORK DEFAULTS","VÝCHOZÍ SÍŤ")} detail={tr("CONNECTION PREFERENCES","PŘEDVOLBY PŘIPOJENÍ")} />
                <Field label={tr("DEFAULT SERVER IP","VÝCHOZÍ IP SERVERU")}><input value={settings.host} onChange={e => patch({ host: e.target.value })} /></Field>
                <Field label={tr("DEFAULT PORT","VÝCHOZÍ PORT")}><input type="number" value={settings.port} onChange={e => patch({ port: Number(e.target.value) || 27890 })} /></Field>
                <Field label={tr("LOCAL INTERFACE","SÍŤOVÝ ADAPTÉR")}><select value={settings.bindIp} onChange={e => patch({ bindIp: e.target.value })}><option value="">{tr("Automatic","Automaticky")}</option>{interfaces.map(item => <option value={item.ip} key={item.ip}>{item.ip} — {item.name}</option>)}</select></Field>
              </Panel>
              <Panel className="wide-panel">
                <PanelTitle title={tr("ABOUT LIBERTYLINK","O LIBERTYLINK")} detail={tr("CLIENT INFORMATION","INFORMACE O KLIENTOVI")} />
                <div className="about-grid"><AboutItem icon={<Monitor size={17} />} label={tr("PLATFORM","PLATFORMA")} value={runtime ? runtime.os + " / " + runtime.arch : tr("Detecting","Zjišťuji")} /><AboutItem icon={<FileCheck2 size={17} />} label={tr("LAUNCHER","LAUNCHER")} value="0.5.0-dev.1" /><AboutItem icon={<Network size={17} />} label={tr("NETWORK","SÍŤ")} value="LLN3" /><AboutItem icon={<ShieldCheck size={17} />} label={tr("WORLD MODEL","MODEL SVĚTA")} value={tr("Original Liberty City overlay","Původní Liberty City s multiplayerem")} /></div>
              </Panel>
            </section>}
          </motion.div>
        </AnimatePresence>
      </main>

      <AnimatePresence>{toast && <motion.div className="toast" initial={reduced?false:{ opacity: 0, y: 12 }} animate={{ opacity: 1, y: 0 }} exit={reduced?{opacity:1}:{ opacity: 0, y: 8 }} transition={{duration:reduced?0:.18}}><CheckCircle2 size={16} />{toast}</motion.div>}</AnimatePresence>
      <AnimatePresence>{hostOpen && <HostWizard settings={settings} interfaces={interfaces} patch={patch} onClose={() => setHostOpen(false)} onHost={() => void hostServer()} busy={busy === "host"} reduced={reduced} statusKnown={serverStatusKnown} />}</AnimatePresence>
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
function trustedLanAddress(value: string) {
  const octets = value.split(".");
  if (octets.length !== 4 || octets.some(part => !/^(0|[1-9][0-9]{0,2})$/.test(part) || Number(part) > 255)) return false;
  const [a,b] = octets.map(Number);
  return a === 10 || (a === 172 && b >= 16 && b <= 31) || (a === 192 && b === 168) || (a === 100 && b >= 64 && b <= 127);
}
function privateEndpoint(value:unknown):{host:string;port:number;endpoint:string}|null {
  if(typeof value!=="string")return null;
  const [host,portText,extra]=value.split(":");
  if(extra!==undefined||!trustedLanAddress(host)||!portText||!/^([1-9][0-9]{3,4})$/.test(portText))return null;
  const port=Number(portText);
  return port>=1024&&port<=65535&&port!==27891?{host,port,endpoint:value}:null;
}
function validLanName(value:unknown):value is string {return typeof value==="string" && !/[^A-Za-z0-9 _-]/.test(value) && /^[A-Za-z0-9](?:[A-Za-z0-9 _-]{0,30}[A-Za-z0-9])?$/.test(value);}
function validLanNickname(value:string):boolean {return value.length<=24&&!value.startsWith(" ")&&!value.endsWith(" ")&&/^[A-Za-z0-9 _-]*$/.test(value);}
function checkedLanRows(value:unknown):ServerInfo[] {
  if(!Array.isArray(value)||value.length>256) throw new Error("Invalid discovery response");
  const unique=new Map<string,ServerInfo>();const duplicates=new Set<string>();
  for(const item of value) {
    if(!item||typeof item!=="object")continue;
    const {ip,port,players,cap,pingMs,name}=item as Partial<ServerInfo>;
    if(typeof ip!=="string"||!trustedLanAddress(ip)||typeof port!=="number"||!Number.isInteger(port)||port<1024||port>65535||
       port===27891||cap!==4||typeof players!=="number"||!Number.isInteger(players)||players<0||players>cap||
       typeof pingMs!=="number"||!Number.isFinite(pingMs)||pingMs<0||pingMs>60000)continue;
    const key=ip+":"+port;if(unique.has(key)){duplicates.add(key);continue;}
    unique.set(key,{ip,port,players,cap,pingMs,...(validLanName(name)?{name}:{})});
  }
  return [...unique.entries()].filter(([key])=>!duplicates.has(key)).map(([,row])=>row);
}
function ServerRow({ server, onSelect, selected, language }: { server: ServerInfo; onSelect: () => void; selected: boolean; language: string }) {
  const cs = language === "cs";
  const full=server.players===server.cap;
  return <button className={"server-row " + (selected ? "server-row-selected " : "")+(full?"server-row-full":"")} aria-pressed={selected} disabled={full} onClick={onSelect}><div className="server-symbol"><Server size={17} /></div><div className="server-main"><strong title={server.name || undefined}>{server.name || (cs ? "LAN relace" : "LAN session")}</strong><span>{server.ip}:{server.port}</span></div><div className="server-metric"><Users size={14} /><span>{server.players}/{server.cap}</span></div><div className="server-metric"><Activity size={14} /><span>{server.pingMs} ms</span></div><span className="join-label">{full?(cs?"PLNO":"FULL"):selected?(cs?"VYBRÁNO":"SELECTED"):(cs?"VYBRAT":"SELECT")} {full?<LockKeyhole size={14}/>:selected?<Check size={14}/>:<ArrowRight size={14}/>}</span></button>;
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
function ToggleRow({ title, detail, value, onChange, disabled = false }: { title: string; detail: string; value: boolean; onChange: (value: boolean) => void; disabled?: boolean }) {
  return <div className="toggle-row"><span><strong>{title}</strong><small>{detail}</small></span><button className={"switch " + (value ? "on" : "")} onClick={() => onChange(!value)} aria-label={title} aria-pressed={value} disabled={disabled}><i /></button></div>;
}
function AboutItem({ icon, label, value }: { icon: React.ReactNode; label: string; value: string }) {
  return <div className="about-item"><span>{icon}</span><small>{label}</small><strong>{value}</strong></div>;
}
function HostWizard({ settings, interfaces, patch, onClose, onHost, busy, reduced, statusKnown }: { settings: Settings; interfaces: InterfaceInfo[]; patch: (partial:Partial<Settings>)=>void; onClose: () => void; onHost: () => void; busy: boolean; reduced: boolean; statusKnown:boolean }) {
  const tr = (en:string,cs:string)=>settings.language==="cs"?cs:en;
  const ready=statusKnown&&validLanName(settings.serverRules.serverName)&&trustedLanAddress(settings.bindIp) && interfaces.some(item=>item.ip===settings.bindIp) && Number.isInteger(settings.port) && settings.port>=1024 && settings.port<=65535 && settings.port!==27891;
  return <motion.div className="modal-backdrop" initial={reduced?false:{opacity:0}} animate={{opacity:1}} exit={reduced?{opacity:1}:{opacity:0}} transition={{duration:reduced?0:.18}} onMouseDown={event => { if (!busy && event.target === event.currentTarget) onClose(); }}>
    <motion.div className="host-modal" role="dialog" aria-modal="true" aria-label={tr("Host LAN","Hostovat LAN")} initial={reduced?false:{opacity:0,y:18,scale:.98}} animate={{opacity:1,y:0,scale:1}} exit={reduced?{opacity:1}:{opacity:0,y:12,scale:.98}} transition={{duration:reduced?0:.18}}>
      <div className="modal-head"><div><div className="eyebrow">{tr("PRIVATE LAN ONLY","POUZE PRIVÁTNÍ LAN")}</div><h2>{tr("Host LAN server","Hostovat LAN server")}</h2><p>{tr("Start a local relay for friends. This is not a public Community server.","Spusť lokální server pro kamarády. Nejde o veřejný komunitní server.")}</p></div><button className="icon-button" disabled={busy} aria-label={tr("Close","Zavřít")} onClick={onClose}><X size={18}/></button></div>
      <div className="modal-body">
        <Field label={tr("LAN DISPLAY NAME","NÁZEV LAN SERVERU")}><input disabled={busy} maxLength={32} value={settings.serverRules.serverName} onChange={event=>patch({serverRules:{...settings.serverRules,serverName:event.target.value}})}/></Field>
        <p className="server-browser-note">{tr("1–32 ASCII letters, numbers, spaces, - or _. Start and end with a letter/number. This label is visible only to LAN discovery; avoid personal details.","1–32 ASCII znaků: písmena, číslice, mezery, - nebo _. Začni a skonči písmenem či číslicí. Název uvidí hráči v LAN; nepoužívej osobní údaje.")}</p>
        <Field label={tr("PRIVATE NETWORK INTERFACE","PRIVÁTNÍ SÍŤOVÝ ADAPTÉR")}><select disabled={busy} value={settings.bindIp} onChange={event=>patch({bindIp:event.target.value})}><option value="">{tr("Choose interface","Vyber adaptér")}</option>{interfaces.filter(item=>trustedLanAddress(item.ip)).map(item=><option key={item.ip} value={item.ip}>{item.ip} — {item.name}</option>)}</select></Field>
        <Field label="PORT"><input disabled={busy} value={settings.port || ""} type="number" min={1024} max={65535} onChange={event=>patch({port:Number(event.target.value)})}/></Field>
        {ready && <div className="notice-box"><Network size={16}/><span>{tr("Give friends this private address after starting:","Po spuštění pošli kamarádům tuto privátní adresu:")} <strong>{settings.bindIp}:{settings.port}</strong></span></div>}
        {settings.port===27891 && <div className="notice-box" role="alert"><AlertTriangle size={17}/><span>{tr("Port 27891 is reserved for LAN discovery. Choose another game port.","Port 27891 slouží k vyhledávání LAN. Zvol jiný herní port.")}</span></div>}
        <div className="host-session-summary">
          <div><Users size={18}/><span><strong>{tr("4 player slots","4 místa pro hráče")}</strong><small>{tr("Current LLN3 capacity","Aktuální kapacita LLN3")}</small></span></div>
          <div><ShieldCheck size={18}/><span><strong>{tr("Host permissions · F10","Oprávnění hostitele · F10")}</strong><small>{tr("Grant/revoke individual rights in the game","Práva jednotlivým hráčům nastavíš přímo ve hře")}</small></span></div>
          <div><Gamepad2 size={18}/><span><strong>{tr("Activities · F3","Aktivity · F3")}</strong><small>{tr("Choose supported private LAN modes in game","Podporované privátní LAN režimy vybereš ve hře")}</small></span></div>
        </div>
      </div>
      <div className="modal-footer"><button className="button button-secondary" disabled={busy} onClick={onClose}>{tr("CANCEL","ZRUŠIT")}</button><button className="button button-primary" disabled={busy || !ready} onClick={onHost}>{busy ? tr("STARTING…","SPOUŠTÍM…") : tr("START LAN SERVER","SPUSTIT LAN SERVER")} <ArrowRight size={15}/></button></div>
    </motion.div>
  </motion.div>;
}

export default App;
