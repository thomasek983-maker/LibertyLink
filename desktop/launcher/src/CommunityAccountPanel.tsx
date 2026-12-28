import { useCallback, useEffect, useRef, useState, type FormEvent } from "react";
import { invoke } from "@tauri-apps/api/core";
import { KeyRound, LogIn, LogOut, RefreshCw, ShieldCheck, UserRound } from "lucide-react";
import { parseAccountView, preferences, safeAccountError, validPassword, validUsername, type AccountErrorCode, type AccountView, type PreferredMode } from "./communityAccount";
import type { DirectoryState } from "./community";

const accountCommands = {
  me: "community_account_me", login: "community_account_login", register: "community_account_register",
  preference: "community_account_preference", logout: "community_account_logout",
  logoutAll: "community_account_logout_all", password: "community_account_password",
} as const;
type Action = keyof typeof accountCommands;
type View = AccountView | { kind: "loading" | "unknown" };
const errors: Record<AccountErrorCode, [string, string]> = {
  not_configured: ["Community service is not configured.", "Komunitní služba není nastavena."],
  invalid_configuration: ["Invalid Community HTTPS configuration.", "Neplatné nastavení HTTPS komunity."],
  directory_unavailable: ["Community HTTPS identity could not be verified. Try refreshing.", "Identitu HTTPS komunity se nepodařilo ověřit. Zkus obnovit."],
  invalid_response: ["The service returned an invalid account response. Refresh the account.", "Služba vrátila neplatnou odpověď účtu. Obnov účet."],
  invalid_input: ["Use a name with 3–24 letters, numbers, _ or -, and a password of at least 12 characters, up to 128 UTF-8 bytes.", "Použij jméno o 3–24 písmenech, číslicích, _ nebo - a heslo alespoň 12 znaků, nejvýše 128 bajtů UTF-8."],
  already_signed_in: ["An account is already signed in. Refresh its status.", "Účet je již přihlášený. Obnov jeho stav."],
  invalid_credentials: ["Incorrect username or password.", "Nesprávné jméno nebo heslo."],
  registration_closed: ["Registration is closed by the operator. Existing accounts can sign in.", "Registraci uzavřel správce. Existující účty se mohou přihlásit."],
  username_unavailable: ["This username is not available.", "Toto uživatelské jméno není dostupné."],
  rate_limited: ["Too many requests. Wait before trying again.", "Příliš mnoho požadavků. Před dalším pokusem chvíli počkej."],
  session_expired: ["Session expired or was revoked. Sign in again.", "Relace vypršela nebo byla odvolána. Přihlas se znovu."],
  not_signed_in: ["No authenticated account session.", "Žádná ověřená relace účtu."],
  wrong_password: ["The current password is incorrect.", "Aktuální heslo není správné."],
  operation_failed: ["The account request could not be completed. Refresh before retrying.", "Požadavek na účet se nepodařilo dokončit. Před opakováním obnov stav."],
  logout_unconfirmed: ["Signed out locally, but server revocation was not confirmed. Sign in again to manage other sessions.", "Místní odhlášení proběhlo, ale zrušení relace na serveru nebylo potvrzeno. Přihlas se znovu pro správu dalších relací."],
  password_unconfirmed: ["Password change was not confirmed. Local session closed; check your credentials before retrying.", "Změna hesla nebyla potvrzena. Místní relace byla ukončena; před opakováním ověř přihlašovací údaje."],
  account_task_failed: ["The native account bridge did not complete this request.", "Nativní přístup k účtu nedokončil požadavek."],
};
const success: Partial<Record<Action, [string, string]>> = {
  login: ["Signed in.", "Přihlášeno."], register: ["Account created and signed in.", "Účet vytvořen a přihlášen."],
  preference: ["Preference saved to the Community account.", "Preference uložena do komunitního účtu."],
  logout: ["Signed out.", "Odhlášeno."], logoutAll: ["All account sessions revoked.", "Všechny relace účtu byly odvolány."],
  password: ["Password changed. All sessions were signed out.", "Heslo změněno. Všechny relace byly odhlášeny."],
};

export function CommunityAccountPanel({ language, directory, previewReady, onJoin }: { language: string; directory: DirectoryState; previewReady?: boolean; onJoin?: () => void }) {
  const cz = language === "cs";
  const tr = (en: string, cs: string) => cz ? cs : en;
  const [view, setView] = useState<View>({ kind: "loading" });
  const [busy, setBusy] = useState<Action | null>(null);
  const [notice, setNotice] = useState<{ error: AccountErrorCode } | { success: Action } | { mismatch: true } | null>(null);
  const [preferred, setPreferred] = useState<PreferredMode>("Freeroam");
  const [confirmAll, setConfirmAll] = useState(false);
  const [showPassword, setShowPassword] = useState(false);
  const username = useRef<HTMLInputElement>(null), password = useRef<HTMLInputElement>(null);
  const currentPassword = useRef<HTMLInputElement>(null), newPassword = useRef<HTMLInputElement>(null), confirmPassword = useRef<HTMLInputElement>(null);
  const busyRef = useRef(false), operation = useRef(0);
  const verified = directory.kind === "ready";
  const registrationOpen = verified && directory.directory.registrationOpen;

  const run = useCallback(async (action: Action, args?: Record<string, string>, force = false) => {
    if (busyRef.current && !force) return;
    busyRef.current = true;
    const id = ++operation.current;
    setBusy(action);
    setNotice(null);
    try {
      const result = parseAccountView(await invoke<unknown>(accountCommands[action], args));
      if (operation.current !== id) return;
      setView(result);
      if (result.kind === "signedIn") setPreferred(result.preferredMode);
      if (success[action]) setNotice({ success: action });
      if (result.kind === "signedOut") { setConfirmAll(false); setShowPassword(false); }
    } catch (error) {
      if (operation.current !== id) return;
      const code = safeAccountError(error);
      setNotice({ error: code });
      // The native session is already discarded on these outcomes. Never
      // claim the server revoked other devices if its response was lost.
      if (["session_expired", "not_signed_in", "logout_unconfirmed", "password_unconfirmed"].includes(code)) {
        setView({ kind: "signedOut" }); setConfirmAll(false); setShowPassword(false);
      } else if (action === "me" || code === "invalid_response" || code === "already_signed_in" ||
          (action === "preference" && code === "operation_failed") || action === "logout" || action === "logoutAll") {
        setView({ kind: "unknown" });
      }
      // Wrong password and rate-limit errors do not silently sign out.
    } finally {
      if (operation.current === id) { busyRef.current = false; setBusy(null); }
    }
  }, []);

  useEffect(() => {
    void run("me", undefined, true);
    return () => { operation.current++; busyRef.current = false; };
  }, [run]);

  function authenticate(action: "login" | "register", event?: FormEvent) {
    event?.preventDefault();
    if (busyRef.current || !verified || (action === "register" && !registrationOpen)) return;
    const name = username.current?.value ?? "", secret = password.current?.value ?? "";
    if (!validUsername(name) || !validPassword(secret)) { setNotice({ error: "invalid_input" }); return; }
    if (password.current) password.current.value = "";
    void run(action, { username: name, password: secret });
  }
  function rotatePassword(event: FormEvent) {
    event.preventDefault();
    if (busyRef.current || !verified) return;
    const old = currentPassword.current?.value ?? "", next = newPassword.current?.value ?? "", confirm = confirmPassword.current?.value ?? "";
    if (!validPassword(old) || !validPassword(next) || old === next) { setNotice({ error: "invalid_input" }); return; }
    if (next !== confirm) { setNotice({ mismatch: true }); return; }
    for (const field of [currentPassword, newPassword, confirmPassword]) if (field.current) field.current.value = "";
    void run("password", { currentPassword: old, newPassword: next });
  }

  const modeNames: Record<PreferredMode, string> = {
    Freeroam: tr("Freeroam", "Freeroam"), Jobs: tr("Jobs", "Práce"), Racing: tr("Racing", "Závody"), Minigames: tr("Minigames", "Minihry"),
  };
  return <section className="panel community-account" aria-label={tr("Community account", "Komunitní účet")}>
    <div className="panel-title">
      <div><h3><UserRound size={18}/> {tr("Community account", "Komunitní účet")}</h3>
        <span>{tr("Same account as the website when configured for the same Community service.", "Stejný účet jako na webu při nastavení stejné komunitní služby.")}</span></div>
      <button type="button" className="button button-secondary" disabled={busy !== null} onClick={() => void run("me")}>
        <RefreshCw size={15} className={busy === "me" ? "spin" : ""}/>{tr("Refresh account", "Obnovit účet")}
      </button>
    </div>
    {!verified && <p className="community-account-note" role="status">{tr("Verify the secure directory before account actions. Local sign out is always available.", "Před akcemi s účtem ověř zabezpečený adresář. Místní odhlášení je vždy dostupné.")}</p>}
    {view.kind === "loading" && <p role="status">{tr("Checking the native session…", "Kontroluji nativní relaci…")}</p>}
    {view.kind === "unknown" && <div className="community-account-note">
      <p>{tr("Account status is not verified. Refresh or sign out from this launcher.", "Stav účtu není ověřený. Obnov účet nebo se odhlas z tohoto launcheru.")}</p>
      <button className="button button-secondary" disabled={busy !== null} onClick={() => void run("logout")}>{tr("Sign out locally", "Odhlásit místně")}</button>
    </div>}
    {view.kind === "signedOut" && <form className="community-account-form" onSubmit={event => authenticate("login", event)} autoComplete="off">
      <div className="community-account-fields">
        <label>{tr("Username", "Uživatelské jméno")}<input autoComplete="off" ref={username} required maxLength={24} placeholder="Player_123" disabled={busy !== null || !verified}/></label>
        <label>{tr("Password", "Heslo")}<input autoComplete="off" ref={password} type="password" required maxLength={128} placeholder={tr("At least 12 characters", "Alespoň 12 znaků")} disabled={busy !== null || !verified}/></label>
      </div>
      <div className="community-account-actions">
        <button type="submit" className="button button-primary" disabled={busy !== null || !verified}><LogIn size={16}/>{tr("Sign in", "Přihlásit se")}</button>
        <button type="button" className="button button-secondary" disabled={busy !== null || !registrationOpen} onClick={() => authenticate("register")}>{tr("Create account", "Vytvořit účet")}</button>
      </div>
      {verified && !registrationOpen && <p className="community-account-note">{tr("Registration is closed. Existing accounts can still sign in.", "Registrace je uzavřená. Existující účty se stále mohou přihlásit.")}</p>}
    </form>}
    {view.kind === "signedIn" && <>
      <div className="community-account-identity"><ShieldCheck size={21} className="good-text"/><div><strong>{view.account.username}</strong><span>{verified ? tr("Account verified at the last account check", "Účet ověřen při poslední kontrole účtu") : tr("Last verified account; service status unknown", "Naposledy ověřený účet; stav služby je neznámý")}</span></div><span className="status-tag tag-good">{tr("SIGNED IN", "PŘIHLÁŠENO")}</span></div>
      {onJoin && <div className="community-account-actions">
        <button type="button" className="button button-primary" disabled={!previewReady || !verified || busy !== null} onClick={onJoin}>{tr("JOIN COMMUNITY BETA","PŘIPOJIT COMMUNITY BETA")}</button>
        <p className="community-account-note">{tr("Experimental on-foot position markers only. Not full shared-world gameplay.","Experimentální značky poloh hráčů pěšky. Zatím ne celý sdílený svět.")}</p>
      </div>}
      <div className="community-account-preference">
        <label>{tr("Preferred activity (not a game launch)", "Preferovaná aktivita (nespouští hru)")}<select value={preferred} disabled={busy !== null || !verified} onChange={e => setPreferred(e.target.value as PreferredMode)}>
          {preferences.map(mode => <option key={mode} value={mode}>{modeNames[mode]}</option>)}
        </select></label>
        <button type="button" className="button button-primary" disabled={busy !== null || !verified || preferred === view.preferredMode} onClick={() => void run("preference", { preferredMode: preferred })}>{tr("Save preference", "Uložit preferenci")}</button>
      </div>
      <div className="community-account-actions">
        <button type="button" className="button button-secondary" disabled={busy !== null} onClick={() => void run("logout")}><LogOut size={16}/>{tr("Sign out", "Odhlásit se")}</button>
        <button type="button" className="button button-secondary" disabled={busy !== null || !verified} onClick={() => setConfirmAll(value => !value)}>{tr("Sign out all devices", "Odhlásit všechna zařízení")}</button>
        <button type="button" className="button button-secondary" disabled={busy !== null || !verified} onClick={() => setShowPassword(value => !value)}><KeyRound size={16}/>{tr("Change password", "Změnit heslo")}</button>
      </div>
      {confirmAll && <div className="community-account-note">
        <p>{tr("This will revoke all sessions, including the website and other launchers.", "Tím se odvolají všechny relace, včetně webu a ostatních launcherů.")}</p>
        <div className="community-account-actions"><button type="button" className="button button-primary" disabled={busy !== null || !verified} onClick={() => void run("logoutAll")}>{tr("Confirm all-device sign out", "Potvrdit odhlášení všech zařízení")}</button>
          <button type="button" className="button button-secondary" disabled={busy !== null} onClick={() => setConfirmAll(false)}>{tr("Cancel", "Zrušit")}</button></div>
      </div>}
      {showPassword && <form className="community-account-form" onSubmit={rotatePassword} autoComplete="off">
        <p className="community-account-note">{tr("Changing your password revokes all existing account sessions.", "Změna hesla odvolá všechny stávající relace účtu.")}</p>
        <div className="community-account-fields password-fields">
          <label>{tr("Current password", "Aktuální heslo")}<input autoComplete="off" ref={currentPassword} type="password" required maxLength={128} disabled={busy !== null || !verified}/></label>
          <label>{tr("New password", "Nové heslo")}<input autoComplete="off" ref={newPassword} type="password" required maxLength={128} disabled={busy !== null || !verified}/></label>
          <label>{tr("Confirm new password", "Potvrdit nové heslo")}<input autoComplete="off" ref={confirmPassword} type="password" required maxLength={128} disabled={busy !== null || !verified}/></label>
        </div>
        <div className="community-account-actions"><button type="submit" className="button button-primary" disabled={busy !== null || !verified}>{tr("Save new password", "Uložit nové heslo")}</button>
          <button type="button" className="button button-secondary" disabled={busy !== null} onClick={() => setShowPassword(false)}>{tr("Cancel", "Zrušit")}</button></div>
      </form>}
    </>}
    {busy !== null && <p className="community-account-note" role="status">{tr("Working securely…", "Bezpečně zpracovávám…")}</p>}
    {notice && <p className={"community-account-notice " + ("success" in notice ? "good-text" : "")} role="status" aria-live="polite">
      {"error" in notice ? errors[notice.error][cz ? 1 : 0] : "mismatch" in notice ? tr("The new passwords do not match.", "Nová hesla se neshodují.") : success[notice.success]?.[cz ? 1 : 0]}
    </p>}
    <p className="community-account-note">{tr("The launcher keeps its session token only in native memory, never in browser or saved settings. Account access does not unlock Community gameplay.", "Launcher drží přihlašovací token pouze v nativní paměti, nikdy v prohlížeči ani uloženém nastavení. Přístup k účtu neodemyká komunitní hraní.")}</p>
  </section>;
}
