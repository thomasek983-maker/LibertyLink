import { useCallback, useEffect, useRef, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { AlertTriangle, BriefcaseBusiness, Car, Check, ChevronRight, Flag, Gamepad2, Globe2, House, LockKeyhole, RefreshCw, ShieldCheck, Users, Wifi } from "lucide-react";
import { CommunityAccountPanel } from "./CommunityAccountPanel";
import { communityLaunchAvailable, fetchCommunityDirectory, plannedActivities, type ActivityName, type DirectoryState } from "./community";

const icons = { Jobs: BriefcaseBusiness, Apartments: House, Garages: Car, Racing: Flag, Minigames: Gamepad2 };

const strings = {
  cs: {
    eyebrow: "OFICIÁLNÍ KOMUNITNÍ SVĚT", heading: "Liberty City pro všechny.",
    intro: "Jeden trvalý Freeroam svět, oddělený od LAN a příběhových her.",
    refresh: "Obnovit stav", checking: "Kontroluji zabezpečený adresář…",
    unavailable: "Adresář není dostupný", unavailableDetail: "Bez aktuální odpovědi nezobrazujeme žádný počet hráčů ani stav hry.",
    verified: "HTTPS adresář odpověděl", status: "Stav hry dle adresáře", online: "Online", offline: "Offline",
    unknown: "Neznámý", players: "Hráči", capacity: "Kapacita", registration: "Registrace", open: "Otevřená", closed: "Uzavřená", joinable: "Připojení dle adresáře", yes: "Ano", no: "Ne",
    choose: "Vybrat server", selected: "Vybraný server", selectedDetail: "Výběr je pouze v tomto okně; nemění LAN nastavení.",
    policy: "Pravidla světa", equal: "Rovný přístup", noTrainer: "Bez privilegovaného traineru", noStory: "Odděleno od příběhu", noPlayerOperators: "Bez hráčských operátorů",
    activities: "Plánované aktivity", planned: "PLÁNOVÁNO", plannedDetail: "Adresář potvrzuje plán aktivit, nikoliv jejich funkčnost ve hře.",
    play: "Hraní zatím nedostupné", blocked: "Nativní Community připojení a oddělený herní profil ještě nejsou ověřeny pro tento launcher. Žádné automatické přepnutí do LAN.",
    noCredentials: "Komunitní účet a herní připojení jsou oddělené. Heslo se neukládá do nastavení.", lastChecked: "Poslední kontrola",
    reportedJoinable: "Adresář hlásí dostupné připojení; tento klient jej ještě neumí bezpečně zahájit.",
    fallback: "Důvod nebyl uveden.", activityNames: { Jobs: "Práce", Apartments: "Apartmány", Garages: "Garáže", Racing: "Závody", Minigames: "Minihry" },
  },
  en: {
    eyebrow: "OFFICIAL COMMUNITY WORLD", heading: "Liberty City for everyone.",
    intro: "One persistent Freeroam world, separate from LAN and story sessions.",
    refresh: "Refresh status", checking: "Checking secure directory…",
    unavailable: "Directory unavailable", unavailableDetail: "No current response means no player count or gameplay status is shown.",
    verified: "HTTPS directory responded", status: "Gameplay status reported by directory", online: "Online", offline: "Offline",
    unknown: "Unknown", players: "Players", capacity: "Capacity", registration: "Registration", open: "Open", closed: "Closed", joinable: "Joinable per directory", yes: "Yes", no: "No",
    choose: "Select server", selected: "Selected server", selectedDetail: "This selection is local to this screen; LAN settings are unchanged.",
    policy: "World rules", equal: "Equal access", noTrainer: "No privileged trainer", noStory: "Separate from story", noPlayerOperators: "No player operators",
    activities: "Planned activities", planned: "PLANNED", plannedDetail: "The directory confirms planned activities, not working gameplay.",
    play: "Gameplay not available yet", blocked: "Native Community entry and an isolated game profile are not verified for this launcher. No automatic LAN fallback.",
    noCredentials: "Community account access and gameplay are separate. Passwords are not saved in settings.", lastChecked: "Last checked",
    reportedJoinable: "The directory reports a joinable server; safe entry is not implemented in this client.",
    fallback: "No reason provided.", activityNames: { Jobs: "Jobs", Apartments: "Apartments", Garages: "Garages", Racing: "Racing", Minigames: "Minigames" },
  },
};

export function CommunityPage({ language, previewReady, onJoin }: { language: string; previewReady?: boolean; onJoin?: () => void }) {
  const t = language === "cs" ? strings.cs : strings.en;
  const [state, setState] = useState<DirectoryState>({ kind: "loading" });
  const [selected, setSelected] = useState(false);
  const generation = useRef(0);

  const refresh = useCallback(async () => {
    const current = ++generation.current;
    setState({ kind: "loading" });
    setSelected(false);
    const result = await fetchCommunityDirectory(() => invoke<unknown>("community_directory"));
    if (generation.current === current) setState(result);
  }, []);

  useEffect(() => {
    void refresh();
    return () => { ++generation.current; };
  }, [refresh]);

  const server = state.kind === "ready" ? state.directory.servers[0] : null;
  const policy = [t.equal, t.noTrainer, t.noStory, t.noPlayerOperators];

  return <section className="community-page" aria-label="Community">
    <div className="community-hero">
      <div className="community-hero-content">
        <div className="hero-kicker"><span className="kicker-line" /> {t.eyebrow}</div>
        <h2>{t.heading}</h2><p>{t.intro}</p>
        <button className="button button-secondary" onClick={() => void refresh()} disabled={state.kind === "loading"}>
          <RefreshCw size={15} className={state.kind === "loading" ? "spin" : ""} /> {t.refresh}
        </button>
      </div>
      <Globe2 className="community-hero-art" size={190} strokeWidth={0.65} aria-hidden="true" />
      <div className="community-hero-label"><span>LIBERTYLINK</span><strong>COMMUNITY / 01</strong></div>
    </div>

    <div className="community-indicator" role="status" aria-live="polite">
      {state.kind === "loading" && <><RefreshCw size={18} className="spin" /><div><strong>{t.checking}</strong></div></>}
      {state.kind === "error" && <><AlertTriangle size={18} /><div><strong>{t.unavailable}</strong><p>{t.unavailableDetail}</p><small>{state.message}</small></div></>}
      {state.kind === "ready" && <><Wifi size={18} className="good-text" /><div><strong>{t.verified}</strong><small>{t.lastChecked}: {new Date(state.checkedAt).toLocaleTimeString(language === "cs" ? "cs-CZ" : "en-US")}</small></div></>}
    </div>

    <CommunityAccountPanel language={language} directory={state} previewReady={previewReady} onJoin={onJoin} />
    {server && state.kind === "ready" && <>
      <div className="community-layout">
        <div className="panel community-world">
          <div className="panel-title"><div><h3>{t.status}</h3><span>FREEROAM · OFFICIAL COMMUNITY</span></div>
            <span className={"status-tag " + (server.online ? "tag-good" : "tag-neutral")}>{server.online ? t.online : t.offline}</span>
          </div>
          <div className="community-world-card">
            <div className="community-world-icon"><Globe2 size={26} /></div>
            <div className="community-world-main"><h3>{server.name}</h3><p>{server.description}</p></div>
            <button type="button" className={"button " + (selected ? "button-secondary" : "button-primary")} aria-pressed={selected} onClick={() => setSelected(value => !value)}>
              {selected ? <Check size={16} /> : <ChevronRight size={16} />}{selected ? t.selected : t.choose}
            </button>
          </div>
          <div className="community-stats">
            <div><Users size={17} /><span>{t.players}</span><strong>{server.players === null ? t.unknown : server.players}</strong></div>
            <div><Gamepad2 size={17} /><span>{t.capacity}</span><strong>{server.maxPlayers}</strong></div>
            <div><LockKeyhole size={17} /><span>{t.registration}</span><strong>{state.directory.registrationOpen ? t.open : t.closed}</strong></div>
            <div><Wifi size={17} /><span>{t.joinable}</span><strong>{server.joinable ? t.yes : t.no}</strong></div>
          </div>
          {selected && <p className="community-selection" role="status">{t.selectedDetail}</p>}
          <div className="community-transport-note"><AlertTriangle size={17} /><span>{server.joinable ? t.reportedJoinable : server.reason || t.fallback}</span></div>
        </div>

        <div className="panel">
          <div className="panel-title"><div><h3>{t.policy}</h3><span>COMMUNITY ONLY</span></div><ShieldCheck size={21} className="good-text" /></div>
          <div className="community-rules">{policy.map(rule => <div key={rule}><Check size={16} />{rule}</div>)}</div>
          <button type="button" className="button button-primary community-play" disabled={!communityLaunchAvailable}><LockKeyhole size={16} /> {t.play}</button>
          <p className="community-safe-copy">{onJoin ? (language==="cs"?"Beta: přihlaste se výše pro zkušební připojení. Plné hraní zůstává uzamčeno.":"Beta: sign in above for experimental entry. Full gameplay remains locked.") : t.blocked}</p>
        </div>
      </div>

      <div className="panel community-activities">
        <div className="panel-title"><div><h3>{t.activities}</h3><span>{t.plannedDetail}</span></div></div>
        <div className="community-activity-grid">
          {plannedActivities.map((activity: ActivityName) => {
            const Icon = icons[activity];
            return <article className="community-activity" key={activity}><Icon size={22} strokeWidth={1.7} /><strong>{t.activityNames[activity]}</strong><span>{t.planned}</span></article>;
          })}
        </div>
      </div>
    </>}
    <div className="community-privacy"><ShieldCheck size={15} /><span>{t.noCredentials}</span></div>
  </section>;
}
