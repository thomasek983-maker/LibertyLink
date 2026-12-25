import { useMemo, useState, type ReactNode } from "react";
import { AnimatePresence, motion } from "framer-motion";
import {
  Activity, AlertTriangle, ArrowRight, Bell, Check, CheckCircle2, ChevronDown,
  ChevronRight, CircleHelp, FolderOpen, Gamepad2, Gauge, Globe2, House, Keyboard,
  LockKeyhole, Monitor, Network, Play, Plus, Puzzle, RefreshCw, Search, Server,
  Settings, ShieldCheck, SlidersHorizontal, Sparkles, Users, Wifi, X
} from "lucide-react";
import type { Diagnostic, GameStatus, InterfaceInfo, Page, RuntimeInfo, ServerInfo, ServerRules, ServerStatus, Settings as LauncherSettings } from "./App";
import "./windows-modrinth.css";

type Props = {
  page: Page; setPage: (page: Page) => void; settings: LauncherSettings;
  patch: (partial: Partial<LauncherSettings>) => void;
  patchRules: (partial: Partial<ServerRules>) => void;
  save: (next: LauncherSettings) => Promise<void>;
  runtime: RuntimeInfo | null; servers: ServerInfo[]; interfaces: InterfaceInfo[];
  gameStatus: GameStatus | null; serverStatus: ServerStatus; diagnostic: Diagnostic | null;
  busy: string; toast: string; logs: string[]; hostOpen: boolean;
  setHostOpen: (open: boolean) => void; capture: string | null;
  setCapture: (action: string | null) => void;
  onScan: () => void; onRefreshNetwork: () => void; onRefreshGame: () => void;
  onChooseGameFolder: () => void; onCheckServer: (host: string, port: number) => Promise<Diagnostic | null>;
  onHost: () => void; onStop: () => void; onClearLogs: () => void;
};

const nav: {id:Page;label:string;icon:typeof House}[] = [
  {id:"home",label:"Home",icon:House},{id:"multiplayer",label:"Multiplayer",icon:Gamepad2},
  {id:"servers",label:"Servers",icon:Server},{id:"players",label:"Players",icon:Users},
  {id:"gameSetup",label:"Game setup",icon:FolderOpen},{id:"mods",label:"Mods",icon:Puzzle},
  {id:"diagnostics",label:"Diagnostics",icon:Activity},{id:"keybinds",label:"Keybinds",icon:Keyboard},
  {id:"settings",label:"Settings",icon:Settings}
];
const pageTitles:Record<Page,string> = {
  home:"Home",multiplayer:"Multiplayer",servers:"Server browser",players:"Players",
  gameSetup:"Game setup",mods:"Mods",diagnostics:"Diagnostics",keybinds:"Keybinds",settings:"Settings"
};

export default function WindowsModrinthShell(p:Props) {
  const {page,setPage,settings,patch,patchRules,save,runtime,servers,interfaces,gameStatus,serverStatus,diagnostic,busy,toast,logs,hostOpen,setHostOpen,capture,setCapture,onScan,onRefreshNetwork,onRefreshGame,onChooseGameFolder,onCheckServer,onHost,onStop,onClearLogs}=p;
  const [filter,setFilter]=useState("");
  const cz=settings.language==="cs";
  const t=(en:string,cs:string)=>cz?cs:en;
  const found=!!gameStatus?.executableExists;
  const moduleFound=!!gameStatus?.multiplayerInstalled;
  const filtered=useMemo(()=>servers.filter(s=>(s.ip+":"+s.port).toLowerCase().includes(filter.toLowerCase())),[servers,filter]);
  const check=(host:string,port:number)=>{patch({host,port});void onCheckServer(host,port);};
  const pageSubtitle:Record<Page,string>={
    home:t("Jump back into Liberty City.","Vrať se do Liberty City."),
    multiplayer:t("Connect to a friend or host a private LAN relay.","Připoj se ke kamarádovi nebo spusť privátní LAN relay."),
    servers:t("Discover sessions on your local or virtual network.","Hledej relace v lokální nebo virtuální síti."),
    players:t("Session roster and player identity.","Seznam hráčů a jejich identita."),
    gameSetup:t("Manage your local GTA IV installation.","Spravuj lokální instalaci GTA IV."),
    mods:t("Installed LibertyLink components.","Nainstalované komponenty LibertyLink."),
    diagnostics:t("Check network reachability and client health.","Ověř dostupnost sítě a stav klienta."),
    keybinds:t("Your desktop and in-game control profile.","Profil ovládání launcheru a hry."),
    settings:t("Personalize your LibertyLink experience.","Přizpůsob LibertyLink.")
  };
  const serverCard=(server:ServerInfo)=>(
    <div className="wm-server-card" key={server.ip+":"+server.port}>
      <div className="wm-server-icon"><Globe2 size={20}/></div>
      <div className="wm-server-copy"><strong>Liberty City session</strong><span>{server.ip}:{server.port}</span></div>
      <div className="wm-server-stat"><Users size={14}/>{server.players}/{server.cap}</div>
      <div className="wm-server-stat"><Gauge size={14}/>{server.pingMs} ms</div>
      <button className="wm-button wm-button-secondary" onClick={()=>check(server.ip,server.port)}>{t("TEST","TEST")} <ArrowRight size={14}/></button>
    </div>
  );
  return <div className="wm-shell">
    <aside className="wm-rail">
      <button className="wm-brand" title="LibertyLink" onClick={()=>setPage("home")}>LL</button>
      <div className="wm-rail-divider"/>
      <nav className="wm-rail-nav">{nav.map(item=>{const Icon=item.icon;return <button key={item.id} className={"wm-rail-button "+(page===item.id?"is-active":"")} title={item.label} aria-label={item.label} aria-current={page===item.id?"page":undefined} onClick={()=>setPage(item.id)}><Icon size={20}/><span className="wm-rail-tooltip">{item.label}</span></button>;})}</nav>
      <div className="wm-rail-bottom"><button className="wm-rail-button" title={t("Settings","Nastavení")} onClick={()=>setPage("settings")}><Settings size={19}/></button><span>0.5</span></div>
    </aside>
    <div className="wm-workspace">
      <header className="wm-topbar">
        <div className="wm-breadcrumb"><span>LIBERTYLINK</span><ChevronRight size={13}/><strong>{pageTitles[page]}</strong></div>
        <div className="wm-top-actions"><span className="wm-platform"><Monitor size={14}/> WINDOWS · x64</span><button className="wm-icon-button" title={t("Refresh network","Obnovit síť")} onClick={onRefreshNetwork}><RefreshCw size={16}/></button><button className="wm-profile-mini" onClick={()=>setPage("settings")}><span>{(settings.nickname||"P").slice(0,1).toUpperCase()}</span>{settings.nickname||"Player"}<ChevronDown size={13}/></button></div>
      </header>
      <main className="wm-main">
        {page!=="home"&&<div className="wm-page-heading"><div><h1>{pageTitles[page]}</h1><p>{pageSubtitle[page]}</p></div><span className={"wm-status-pill "+(serverStatus.running?"online":"")}><i/>{serverStatus.running?t("LOCAL RELAY ONLINE","LOKÁLNÍ RELAY ONLINE"):t("NOT IN SESSION","MIMO RELAY")}</span></div>}
        <AnimatePresence mode="wait" initial={false}>
          <motion.div key={page} className="wm-page-content" initial={settings.reducedMotion?false:{opacity:0,y:7}} animate={{opacity:1,y:0}} exit={{opacity:0}} transition={{duration:settings.reducedMotion ? 0.08 : 0.16}}>
            {page==="home"&&<div className="wm-home-layout">
              <div className="wm-primary">
                <section className="wm-section">
                  <div className="wm-section-head"><div><h1>{t("Jump in","Připojit se")}</h1><p>{t("Pick a session on your network.","Vyber relaci ve své síti.")}</p></div><button className="wm-text-button" onClick={onScan} disabled={busy==="scan"}><RefreshCw size={14}/>{t("Refresh","Obnovit")}</button></div>
                  {servers.length?<div className="wm-server-list">{servers.slice(0,4).map(serverCard)}</div>:<div className="wm-empty-card"><span className="wm-empty-icon"><Wifi size={21}/></span><div><strong>{t("No sessions found","Nebyly nalezeny žádné relace")}</strong><p>{t("Start a LAN relay on another PC, or refresh discovery.","Spusť LAN relay na druhém počítači nebo obnov vyhledávání.")}</p></div><button className="wm-button wm-button-secondary" onClick={onScan}>{t("Find servers","Najít servery")}</button></div>}
                </section>
                <section className="wm-section">
                  <div className="wm-section-head"><div><h2>{t("Library","Knihovna")}</h2><p>{t("Your installed games and launch profiles.","Nainstalované hry a herní profily.")}</p></div><button className="wm-text-button" onClick={()=>setPage("gameSetup")}>{t("Manage library","Spravovat knihovnu")} <ArrowRight size={14}/></button></div>
                  <div className="wm-library-card">
                    <div className="wm-game-art"><span>LIBERTY CITY</span></div>
                    <div className="wm-library-copy"><small>ROCKSTAR GAMES</small><h3>Grand Theft Auto IV</h3><p>{found?t("Game executable detected on this PC.","Herní soubor byl nalezen."):t("Select your existing GTA IV installation.","Vyber existující instalaci GTA IV.")}</p><div className="wm-tags"><span className={found?"good":"warn"}>{found?t("DETECTED","NALEZENO"):t("NOT SET UP","NENASTAVENO")}</span><span className={moduleFound?"good":"neutral"}>{moduleFound?t("MODULE FOUND","MODUL NALEZEN"):t("MODULE NOT VERIFIED","MODUL NEOVĚŘEN")}</span></div></div>
                    <div className="wm-library-actions"><button className="wm-button wm-button-secondary" onClick={()=>setPage("gameSetup")}>{t("Manage","Spravovat")}</button><button className="wm-button wm-button-locked" disabled title={t("Waiting for verified Windows save-snapshot integration.","Čeká se na propojení ověřených záloh savů.")}><LockKeyhole size={14}/>{t("Launch locked","Spuštění zamčeno")}</button></div>
                  </div>
                </section>
                <section className="wm-section">
                  <div className="wm-section-head"><div><h2>{t("Quick actions","Rychlé akce")}</h2><p>{t("Common launcher tools.","Nejpoužívanější nástroje.")}</p></div></div>
                  <div className="wm-quick-grid">
                    <button onClick={()=>{setPage("servers");onScan();}}><Search/><strong>{t("Find a server","Najít server")}</strong><small>{t("Browse local sessions","Procházet relace")}</small><ChevronRight/></button>
                    <button onClick={()=>setHostOpen(true)}><Plus/><strong>{t("Host a relay","Hostovat relay")}</strong><small>{t("Private LAN session","Privátní LAN relace")}</small><ChevronRight/></button>
                    <button onClick={()=>setPage("diagnostics")}><Activity/><strong>{t("Diagnostics","Diagnostika")}</strong><small>{t("Check UDP connectivity","Ověřit UDP spojení")}</small><ChevronRight/></button>
                  </div>
                </section>
              </div>
              <aside className="wm-context">
                <section className="wm-context-card"><div className="wm-context-head"><h3>{t("Getting started","Začínáme")}</h3><CircleHelp size={16}/></div>
                  <Step done={found} number="1" title={t("Select GTA IV","Vybrat GTA IV")} detail={found?t("Game folder detected","Složka hry nalezena"):t("Choose your game folder","Vyber složku hry")} action={t("Open","Otevřít")} onClick={()=>setPage("gameSetup")}/>
                  <Step done={moduleFound} number="2" title={t("Check module","Ověřit modul")} detail={moduleFound?t("Module marker found","Záznam modulu nalezen"):t("Verify local adapter","Ověř lokální adaptér")} action={t("Check","Ověřit")} onClick={()=>{setPage("gameSetup");onRefreshGame();}}/>
                  <Step done={interfaces.length>0} number="3" title={t("Network ready","Síť připravena")} detail={interfaces.length?t("Interface available","Rozhraní dostupné"):t("No interface detected","Rozhraní nenalezeno")} action={t("Scan","Skenovat")} onClick={onRefreshNetwork}/>
                  <Step done={false} number="4" title={t("Safe game launch","Bezpečné spuštění")} detail={t("Save-safety bridge pending","Čeká se na propojení ochrany savů")} action={t("PENDING","ČEKÁ")}/>
                </section>
                <section className="wm-context-card"><div className="wm-context-head"><h3>{t("Playing as","Hráč")}</h3><button className="wm-text-button" onClick={()=>setPage("settings")}>{t("Edit","Upravit")}</button></div><div className="wm-player"><span>{(settings.nickname||"P").slice(0,1).toUpperCase()}</span><div><strong>{settings.nickname||"Player"}</strong><small>{t("Local profile","Lokální profil")}</small></div><i/></div></section>
                <section className="wm-context-card wm-news"><div className="wm-news-banner"><small>LIBERTYLINK</small><strong>WINDOWS UI</strong><span>0.5 PREVIEW</span></div><strong>{t("A new way into Liberty City","Nová cesta do Liberty City")}</strong><p>{t("Modrinth-inspired Windows interface. The original launcher remains as a fallback.","Windows rozhraní inspirované Modrinth. Původní launcher zůstává jako záloha.")}</p></section>
              </aside>
            </div>}

            {page==="multiplayer"&&<div className="wm-grid">
              <section className="wm-panel"><PanelHead title={t("Direct connect","Přímé připojení")} subtitle={t("Trusted LAN or virtual-LAN address.","Důvěryhodná LAN nebo virtuální LAN adresa.")}/>
                <div className="wm-form-grid"><Field label={t("SERVER ADDRESS","ADRESA SERVERU")}><input value={settings.host} onChange={e=>patch({host:e.target.value})}/></Field><Field label="PORT"><input type="number" value={settings.port} onChange={e=>patch({port:Number(e.target.value)||27890})}/></Field><Field label={t("NICKNAME","PŘEZDÍVKA")}><input value={settings.nickname} maxLength={24} onChange={e=>patch({nickname:e.target.value})}/></Field><Field label={t("NETWORK INTERFACE","SÍŤOVÉ ROZHRANÍ")}><select value={settings.bindIp} onChange={e=>patch({bindIp:e.target.value})}><option value="">{t("Automatic","Automaticky")}</option>{interfaces.map(i=><option key={i.ip} value={i.ip}>{i.ip} — {i.name}</option>)}</select></Field></div>
                <div className="wm-actions"><button className="wm-button wm-button-primary" onClick={()=>check(settings.host,settings.port)} disabled={busy==="diagnostics"}><Activity size={14}/>{t("Test connection","Otestovat připojení")}</button><button className="wm-button wm-button-locked" disabled><LockKeyhole size={14}/>{t("Join locked","Připojení zamčeno")}</button></div>
                <Notice warning icon={<ShieldCheck size={16}/>} text={t("Game launch is disabled until this Windows Tauri path uses the verified save-snapshot flow.","Spuštění hry je vypnuté do propojení ověřeného systému záloh savů pro Windows.")}/>
              </section>
              <section className="wm-panel"><PanelHead title={t("Host a LAN relay","Hostovat LAN relay")} subtitle={t("Start a private relay on this network.","Spusť privátní relay v této síti.")}/>
                <div className="wm-host-state"><span className={serverStatus.running?"live":""}><Server size={21}/></span><div><strong>{serverStatus.running?t("Relay is running","Relay běží"):t("No local relay","Lokální relay neběží")}</strong><small>{serverStatus.running?"PID "+serverStatus.pid:"UDP 27890 · discovery 27891"}</small></div><em>{serverStatus.running?"ONLINE":"OFFLINE"}</em></div>
                <InfoLine title={t("Bind address","Síťová adresa")} value={settings.bindIp||t("Select an interface","Vyber rozhraní")}/>
                <InfoLine title={t("Session preset","Předvolba relace")} value={settings.serverRules.serverName}/>
                <div className="wm-actions">{!serverStatus.running?<button className="wm-button wm-button-primary" onClick={()=>setHostOpen(true)} disabled={!interfaces.length||busy==="host"}><Plus size={14}/>{t("Configure & host","Nastavit a hostovat")}</button>:<button className="wm-button wm-button-danger" onClick={onStop}>{t("Stop relay","Zastavit relay")}</button>}<button className="wm-button wm-button-secondary" onClick={onRefreshNetwork}><RefreshCw size={14}/>{t("Refresh","Obnovit")}</button></div>
                <Notice warning icon={<AlertTriangle size={16}/>} text={t("This starts the network relay only. LLN3 does not enforce the saved gameplay rules yet.","Spustí se pouze síťový relay. LLN3 zatím nevynucuje uložená herní pravidla.")}/>
              </section>
              <section className="wm-panel wm-wide"><div className="wm-panel-head-row"><PanelHead title={t("Nearby sessions","Blízké relace")} subtitle={t("Discovered on your local or virtual network.","Nalezené v lokální nebo virtuální síti.")}/><button className="wm-button wm-button-secondary" onClick={onScan}><RefreshCw size={14}/>{t("Refresh","Obnovit")}</button></div>{servers.length?<div className="wm-server-list">{servers.map(serverCard)}</div>:<EmptyState title={t("No servers discovered","Nebyly nalezeny žádné servery")} detail={t("Check that the host is running the relay and both devices share a private network.","Ověř, že hostitel spustil relay a obě zařízení jsou v privátní síti.")}/>}</section>
            </div>}

            {page==="servers"&&<section className="wm-panel"><div className="wm-panel-head-row"><PanelHead title={t("LAN server browser","Prohlížeč LAN serverů")} subtitle={t("Local subnet and virtual-LAN discovery.","Vyhledávání v lokální podsíti a virtuální LAN.")}/><button className="wm-button wm-button-secondary" onClick={onScan} disabled={busy==="scan"}><RefreshCw size={14}/>{t("Refresh","Obnovit")}</button></div><label className="wm-search"><Search size={15}/><input value={filter} onChange={e=>setFilter(e.target.value)} placeholder={t("Filter by address...","Filtrovat podle adresy...")}/></label><div className="wm-server-list">{filtered.length?filtered.map(serverCard):<EmptyState title={t("No matching sessions","Žádné odpovídající relace")} detail={t("Try another address or refresh discovery.","Zkus jinou adresu nebo obnov vyhledávání.")}/>}</div></section>}

            {page==="players"&&<section className="wm-panel wm-empty-panel"><Users size={28}/><h2>{t("Player roster is not available yet","Seznam hráčů zatím není dostupný")}</h2><p>{t("The current LLN3 relay does not expose a complete player roster. This page will activate when the in-game identity bridge is connected.","Současný LLN3 relay neposkytuje kompletní seznam hráčů. Stránka se aktivuje po propojení herního identity bridge.")}</p></section>}

            {page==="gameSetup"&&<div className="wm-grid"><section className="wm-panel"><PanelHead title="Grand Theft Auto IV" subtitle={t("Select and verify your existing installation.","Vyber a ověř svou existující instalaci.")}/><div className="wm-game-status"><Gamepad2 size={24}/><div><strong>{found?t("Game detected","Hra nalezena"):t("Game folder not selected","Složka hry není vybrána")}</strong><small>{gameStatus?.details||"GTAIV.exe"}</small></div><span className={found?"good":"warn"}>{found?"DETECTED":"NOT FOUND"}</span></div><Field label={t("GAME DIRECTORY","SLOŽKA HRY")}><input value={settings.gamePath} onChange={e=>patch({gamePath:e.target.value})} placeholder="GTA IV folder..."/></Field><div className="wm-actions"><button className="wm-button wm-button-primary" onClick={onChooseGameFolder}><FolderOpen size={14}/>{t("Browse folder","Vybrat složku")}</button><button className="wm-button wm-button-secondary" onClick={onRefreshGame}><RefreshCw size={14}/>{t("Verify installation","Ověřit instalaci")}</button></div><Notice icon={<ShieldCheck size={16}/>} text={t("Only files recorded in the LibertyLink installation receipt may be managed. The original game executable is not replaced.","Spravovat lze pouze soubory v instalačním záznamu LibertyLink. Původní GTAIV.exe se nenahrazuje.")}/></section><section className="wm-panel"><PanelHead title={t("Compatibility","Kompatibilita")}/><InfoLine title={t("Game executable","Spustitelný soubor")} value={found?"GTAIV.exe":t("Not detected","Nenalezeno")}/><InfoLine title={t("LibertyLink module","LibertyLink modul")} value={moduleFound?"DETECTED":"NOT VERIFIED"}/><InfoLine title={t("Architecture","Architektura")} value={runtime?.arch||"x64"}/><InfoLine title={t("Safe game launch","Bezpečné spuštění")} value={t("Pending save-safety bridge","Čeká na propojení ochrany savů")}/></section></div>}

            {page==="mods"&&<div className="wm-grid"><section className="wm-panel"><PanelHead title={t("LibertyLink components","Komponenty LibertyLink")}/><InfoLine title={t("Windows game adapter","Windows herní adaptér")} value={moduleFound?"DETECTED":"NOT VERIFIED"}/><InfoLine title="LLN3 networking" value="AVAILABLE"/><InfoLine title={t("Dedicated LAN relay","Dedikované LAN relay")} value={serverStatus.running?"ONLINE":"OFFLINE"}/><InfoLine title={t("World synchronization","Synchronizace světa")} value="EXPERIMENTAL"/></section><section className="wm-panel"><PanelHead title={t("Compatibility notes","Poznámky ke kompatibilitě")}/><Notice warning icon={<AlertTriangle size={16}/>} text={t("Player locomotion and selected visual replicas are experimental. Full traffic, police, vehicle physics and story synchronization are not complete.","Pohyb hráčů a vybrané vizuální repliky jsou experimentální. Plná doprava, policie, fyzika vozidel a synchronizace příběhu nejsou dokončené.")}/></section></div>}

            {page==="diagnostics"&&<div className="wm-grid"><section className="wm-panel"><div className="wm-panel-head-row"><PanelHead title={t("Network diagnostics","Síťová diagnostika")} subtitle="UDP 27890 · UDP 27891"/><button className="wm-button wm-button-primary" onClick={()=>check(settings.host,settings.port)} disabled={busy==="diagnostics"}><Activity size={14}/>{t("Run test","Spustit test")}</button></div><div className="wm-form-grid"><Field label="TARGET IP"><input value={settings.host} onChange={e=>patch({host:e.target.value})}/></Field><Field label="GAME PORT"><input type="number" value={settings.port} onChange={e=>patch({port:Number(e.target.value)||27890})}/></Field></div>{diagnostic?<><InfoLine title="Protocol" value={diagnostic.protocol}/><InfoLine title="UDP 27890" value={diagnostic.gamePort.ok?"PASS · "+diagnostic.gamePort.latencyMs+" ms":"FAIL · "+(diagnostic.gamePort.error||"No response")}/><InfoLine title="UDP 27891" value={diagnostic.discoveryPort.ok?"PASS · "+diagnostic.discoveryPort.latencyMs+" ms":"FAIL · "+(diagnostic.discoveryPort.error||"No response")}/>{(diagnostic.recommendations||[]).map((v,i)=><p className="wm-hint" key={i}>{v}</p>)}</>:<EmptyState title={t("No diagnostic report","Žádný diagnostický report")} detail={t("Run a test to check the LLN3 handshake and discovery port.","Spusť test pro ověření LLN3 handshake a discovery portu.")}/>}</section><section className="wm-panel"><div className="wm-panel-head-row"><PanelHead title={t("Network interfaces","Síťová rozhraní")}/><button className="wm-icon-button" onClick={onRefreshNetwork}><RefreshCw size={15}/></button></div>{interfaces.map(i=><button className={"wm-interface "+(settings.bindIp===i.ip?"selected":"")} key={i.ip} onClick={()=>patch({bindIp:i.ip})}><Network size={16}/><span><strong>{i.ip}</strong><small>{i.name}</small></span>{settings.bindIp===i.ip&&<Check size={15}/>}</button>)}</section><section className="wm-panel wm-wide"><div className="wm-panel-head-row"><PanelHead title={t("Client log","Log klienta")}/><button className="wm-text-button" onClick={onClearLogs}>{t("Clear","Vymazat")}</button></div><div className="wm-log">{logs.length?logs.map((line,i)=><div key={i}>{String(i+1).padStart(2,"0")}　{line}</div>):t("No events recorded yet.","Zatím žádné události.")}</div></section></div>}

            {page==="keybinds"&&<section className="wm-panel"><div className="wm-panel-head-row"><PanelHead title={t("Control profile","Profil ovládání")} subtitle={t("Choose a binding and press the new key.","Vyber akci a stiskni novou klávesu.")}/><button className="wm-text-button" onClick={()=>void save({...settings,keybinds:{"Control Center":"F4","Quick Multiplayer Overlay":"F10",Chat:"T","Team Chat":"Y","Push to Talk":"U","Player List":"M","Vehicle Menu":"F6","Player Menu":"F7","Server Information":"F8"}})}>{t("Reset defaults","Obnovit výchozí")}</button></div>{Object.entries(settings.keybinds).map(([action,key])=><div className="wm-key-row" key={action}><span><Keyboard size={15}/>{action}</span><button className={capture===action?"capturing":""} onClick={()=>setCapture(action)}>{capture===action?t("PRESS A KEY...","STISKNI KLÁVESU..."):key}</button></div>)}<Notice icon={<CircleHelp size={16}/>} text={t("Launcher keybind preferences are saved. Native in-game remapping is still under development.","Předvolby kláves launcher ukládá. Přemapování přímo ve hře se stále vyvíjí.")}/></section>}

            {page==="settings"&&<div className="wm-grid"><section className="wm-panel"><PanelHead title={t("Profile & appearance","Profil a vzhled")}/><Field label={t("NICKNAME","PŘEZDÍVKA")}><input value={settings.nickname} maxLength={24} onChange={e=>patch({nickname:e.target.value})}/></Field><Field label={t("LANGUAGE","JAZYK")}><select value={settings.language} onChange={e=>patch({language:e.target.value})}><option value="cs">Čeština</option><option value="en">English</option></select></Field><ToggleRow title={t("Reduce motion","Omezit animace")} detail={t("Use simpler transitions.","Používat jednodušší přechody.")} value={settings.reducedMotion} onChange={v=>patch({reducedMotion:v})}/></section><section className="wm-panel"><PanelHead title={t("Network defaults","Výchozí síť")}/><Field label="DEFAULT SERVER IP"><input value={settings.host} onChange={e=>patch({host:e.target.value})}/></Field><Field label="DEFAULT PORT"><input type="number" value={settings.port} onChange={e=>patch({port:Number(e.target.value)||27890})}/></Field><Field label="LOCAL INTERFACE"><select value={settings.bindIp} onChange={e=>patch({bindIp:e.target.value})}><option value="">Automatic</option>{interfaces.map(i=><option key={i.ip} value={i.ip}>{i.ip} — {i.name}</option>)}</select></Field></section><section className="wm-panel wm-wide"><PanelHead title="About LibertyLink"/><div className="wm-about"><InfoLine title="Platform" value="Windows · x64"/><InfoLine title="Launcher" value="0.5.0-dev.1"/><InfoLine title="Protocol" value="LLN3"/><InfoLine title={t("World","Svět")} value={t("Original Liberty City overlay","Původní svět Liberty City")}/></div></section></div>}
          </motion.div>
        </AnimatePresence>
      </main>
      <footer className="wm-statusbar"><span><i/> {t("Ready","Připraveno")}</span><span>LLN3</span><span>{t("Private LAN / virtual LAN","Privátní LAN / virtuální LAN")}</span></footer>
    </div>

    <AnimatePresence>{toast&&<motion.div className="wm-toast" initial={{opacity:0,y:8}} animate={{opacity:1,y:0}} exit={{opacity:0,y:8}}><CheckCircle2 size={16}/>{toast}</motion.div>}</AnimatePresence>
    <AnimatePresence>{hostOpen&&<motion.div className="wm-backdrop" initial={{opacity:0}} animate={{opacity:1}} exit={{opacity:0}} onMouseDown={e=>{if(e.target===e.currentTarget)setHostOpen(false);}}><motion.div className="wm-host-modal" initial={{opacity:0,y:14,scale:.99}} animate={{opacity:1,y:0,scale:1}} exit={{opacity:0,y:8}}><div className="wm-modal-head"><div><small>CREATE A SESSION</small><h2>{t("Host a LAN relay","Hostovat LAN relay")}</h2><p>{t("Configure your private session preset.","Nastav předvolbu privátní relace.")}</p></div><button className="wm-icon-button" onClick={()=>setHostOpen(false)}><X size={18}/></button></div><div className="wm-modal-body">
      <Field label={t("SERVER NAME","NÁZEV SERVERU")}><input value={settings.serverRules.serverName} maxLength={40} onChange={e=>patchRules({serverName:e.target.value})}/></Field>
      <div className="wm-form-grid"><Field label={t("MAX PLAYERS","MAX. HRÁČŮ")}><select value={settings.serverRules.maxPlayers} onChange={e=>patchRules({maxPlayers:Number(e.target.value)})}><option value={2}>2</option><option value={3}>3</option><option value={4}>4</option></select></Field><Field label={t("VISIBILITY","VIDITELNOST")}><select value="private" disabled><option value="private">{t("Private LAN only","Pouze privátní LAN")}</option></select></Field></div>
      <div className="wm-rule-box"><div className="wm-rule-heading"><SlidersHorizontal size={15}/><strong>{t("GAMEPLAY PRESET","HERNÍ PŘEDVOLBA")}</strong><span>{t("NOT ENFORCED YET","ZATÍM NEVYNUCOVÁNO")}</span></div>
        <ToggleRow title={t("Allow cheats","Povolit cheaty")} detail={t("Save preferred trainer policy.","Uložit preferovanou politiku traineru.")} value={settings.serverRules.allowCheats} onChange={v=>patchRules({allowCheats:v})}/>
        <Field label={t("CHEAT PERMISSIONS","OPRÁVNĚNÍ K CHEATŮM")}><select value={settings.serverRules.cheatPermission} onChange={e=>patchRules({cheatPermission:e.target.value})}><option>Host only</option><option>Administrators only</option><option>Everyone</option><option>Disabled</option></select></Field>
        <ToggleRow title="PvP" detail={t("Preferred player damage setting.","Preferované nastavení poškození hráčů.")} value={settings.serverRules.pvp} onChange={v=>patchRules({pvp:v})}/>
        <ToggleRow title={t("Friendly fire","Přátelská palba")} detail={t("Preferred teammate damage setting.","Preferované nastavení poškození spoluhráčů.")} value={settings.serverRules.friendlyFire} onChange={v=>patchRules({friendlyFire:v})}/>
        <ToggleRow title={t("Shared wanted level","Sdílená hledanost")} detail={t("Preferred wanted-level presentation.","Preferované zobrazení hledanosti.")} value={settings.serverRules.sharedWantedLevel} onChange={v=>patchRules({sharedWantedLevel:v})}/>
        <Field label={t("NPC DENSITY","HUSTOTA NPC")}><input type="range" min="0" max="200" step="10" value={settings.serverRules.npcDensity} onChange={e=>patchRules({npcDensity:Number(e.target.value)})}/></Field>
        <Field label={t("TRAFFIC DENSITY","HUSTOTA DOPRAVY")}><input type="range" min="0" max="200" step="10" value={settings.serverRules.trafficDensity} onChange={e=>patchRules({trafficDensity:Number(e.target.value)})}/></Field>
      </div>
      <Notice warning icon={<AlertTriangle size={16}/>} text={t("The relay starts network transport only. These rule presets are saved but are not enforced by LLN3 yet. Public internet hosting is unavailable.","Relay spouští pouze síťový transport. Pravidla se ukládají, ale LLN3 je zatím nevynucuje. Veřejné internetové hostování není dostupné.")}/>
    </div><div className="wm-modal-footer"><button className="wm-button wm-button-secondary" onClick={()=>setHostOpen(false)}>{t("Cancel","Zrušit")}</button><button className="wm-button wm-button-primary" onClick={onHost} disabled={!settings.bindIp||busy==="host"}><Play size={14}/>{busy==="host"?t("STARTING...","SPOUŠTÍM..."):t("Start LAN relay","Spustit LAN relay")}</button></div></motion.div></motion.div>}</AnimatePresence>
  </div>;
}

function PanelHead({title,subtitle}:{title:string;subtitle?:string}){return <div className="wm-panel-heading"><h2>{title}</h2>{subtitle&&<p>{subtitle}</p>}</div>;}
function Field({label,children}:{label:string;children:ReactNode}){return <label className="wm-field"><span>{label}</span>{children}</label>;}
function EmptyState({title,detail}:{title:string;detail:string}){return <div className="wm-empty-state"><Network size={22}/><strong>{title}</strong><p>{detail}</p></div>;}
function Notice({icon,text,warning=false}:{icon:ReactNode;text:string;warning?:boolean}){return <div className={"wm-notice "+(warning?"warning":"")}>{icon}<span>{text}</span></div>;}
function InfoLine({title,value}:{title:string;value:string}){return <div className="wm-info-line"><span>{title}</span><strong>{value}</strong></div>;}
function Step({done,number,title,detail,action,onClick}:{done:boolean;number:string;title:string;detail:string;action:string;onClick?:()=>void}){return <div className="wm-step"><span className={done?"done":""}>{done?<Check size={12}/>:number}</span><div><strong>{title}</strong><small>{detail}</small></div>{onClick?<button onClick={onClick}>{action}</button>:<em>{action}</em>}</div>;}
function ToggleRow({title,detail,value,onChange}:{title:string;detail:string;value:boolean;onChange:(value:boolean)=>void}){return <div className="wm-toggle"><div><strong>{title}</strong><small>{detail}</small></div><button className={value?"on":""} onClick={()=>onChange(!value)} aria-pressed={value}><i/></button></div>;}
