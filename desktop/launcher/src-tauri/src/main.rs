#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::{
    collections::BTreeMap,
    fs,
    io::{BufRead, BufReader, Read, Write},
    net::Ipv4Addr,
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
    sync::{mpsc, Arc, Mutex},
};
use tauri::{AppHandle, Manager, State};
use tempfile::NamedTempFile;
use uuid::Uuid;
mod lan_process;

mod native_lan_marker;

const PROTOCOL: &str = "LLN3";
const MAC_GAME_SHA256: &str = "3d90e7c516fa450ca002e5031e62c0f66b404590f33e6cc9793b0da4fffbfd0f";

#[derive(Clone, Serialize, Deserialize)]
#[serde(default, rename_all = "camelCase")]
struct ServerRules {
    server_name: String,
    max_players: u8,
    public: bool,
    allow_cheats: bool,
    cheat_permission: String,
    friendly_fire: bool,
    pvp: bool,
    shared_wanted_level: bool,
    npc_density: u8,
    traffic_density: u8,
}
impl Default for ServerRules {
    fn default() -> Self {
        Self {
            server_name: "LibertyLink Session".into(), max_players: 4, public: false,
            allow_cheats: false, cheat_permission: "Host only".into(), friendly_fire: false,
            pvp: true, shared_wanted_level: true, npc_density: 100, traffic_density: 100,
        }
    }
}

#[derive(Clone, Serialize, Deserialize)]
#[serde(default, rename_all = "camelCase")]
struct Settings {
    game_path: String,
    nickname: String,
    host: String,
    port: u16,
    bind_ip: String,
    language: String,
    reduced_motion: bool,
    keybinds: BTreeMap<String, String>,
    server_rules: ServerRules,
}
impl Default for Settings {
    fn default() -> Self {
        let mut keybinds = BTreeMap::new();
        for (action, key) in [
            ("Control Center", "F4"), ("Quick Multiplayer Overlay", "F10"),
            ("Chat", "T"), ("Team Chat", "Y"), ("Push to Talk", "U"),
            ("Player List", "M"), ("Vehicle Menu", "F6"), ("Player Menu", "F7"),
            ("Server Information", "F8"),
        ] { keybinds.insert(action.into(), key.into()); }
        Self {
            game_path: String::new(), nickname: "Player".into(), host: "127.0.0.1".into(),
            port: 27890, bind_ip: String::new(), language: "cs".into(),
            reduced_motion: false, keybinds, server_rules: ServerRules::default(),
        }
    }
}

#[derive(Default)]
struct AppState {
    server: Mutex<Option<LocalRelay>>,
    game: Mutex<Option<Child>>,
    native_lan: Mutex<Option<NativeLanSession>>,
    settings: Mutex<Settings>,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct RuntimeInfo { os: String, arch: String, version: String, protocol: String }

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct GameStatus {
    state: GameInstallState,
    game_detected: bool,
    executable_exists: bool,
    multiplayer_installed: bool,
    details: String,
}

#[derive(Clone, Copy, PartialEq, Eq, Deserialize, Serialize)]
#[serde(rename_all = "camelCase")]
enum GameInstallState { MissingGame, UnsupportedGame, InstallRequired, UpdateRequired, Current, RepairRequired, BridgeUnavailable }
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct NativeGameStatus { state: GameInstallState }
impl GameStatus {
    fn new(state: GameInstallState) -> Self {
        use GameInstallState::*;
        let details=match state {
            MissingGame => "GTAIV.exe was not found. Choose the original GTA IV folder.",
            UnsupportedGame => "This Windows adapter supports GTA IV 1.2.0.59 only.",
            InstallRequired => "Compatible GTA IV. Install the verified LibertyLink module.",
            UpdateRequired => "An intact older LibertyLink module needs an update.",
            Current => "Exact current LibertyLink module and installation receipt verified.",
            RepairRequired => "Installation cannot be safely verified. Restore the original recorded files before updating.",
            BridgeUnavailable => "The complete verified native launcher package is required.",
        };
        Self { state, game_detected: matches!(state,InstallRequired|UpdateRequired|Current),
            executable_exists: !matches!(state,MissingGame|BridgeUnavailable),
            multiplayer_installed: state==Current, details:details.into() }
    }
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct HostResult { endpoint: String, name:String, pid: u32, rules_enforced: bool }

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct ServerStatus { running: bool, pid: Option<u32>, endpoint: Option<String>, name:Option<String> }

struct LocalRelay { child:Child, endpoint:String, name:String }

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct ConnectionResult { endpoint: String, pid: u32, platform: String, message: String }

#[derive(Deserialize)]
struct NativeLanResult { ok: bool, message: String }

#[derive(Deserialize)]
struct NativeMenuEvent { menu: String, bind: String, port: u16, #[serde(default)] message: String }

struct NativeLanSession {
    child: Child,
    events: mpsc::Receiver<NativeMenuEvent>,
    bind: String,
    port: u16,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct NativeLanStatus { active: bool, messages: Vec<String>, server: ServerStatus }


#[derive(Deserialize, Serialize)]
#[serde(rename_all = "PascalCase")]
struct InstallEntry { relative_path: String, hash: String }

#[derive(Deserialize, Serialize)]
#[serde(rename_all = "PascalCase")]
struct InstallReceipt { game_sha: String, files: Vec<InstallEntry>, config_hash: Option<String> }

fn settings_path(app: &AppHandle) -> Result<PathBuf, String> {
    app.path().app_config_dir().map(|p| p.join("settings.json")).map_err(|e| e.to_string())
}

fn write_atomic(path: &Path, bytes: &[u8]) -> Result<(), String> {
    let parent = path.parent().ok_or("Target has no parent directory")?;
    fs::create_dir_all(parent).map_err(|e| e.to_string())?;
    let mut temp = NamedTempFile::new_in(parent).map_err(|e| e.to_string())?;
    temp.write_all(bytes).map_err(|e| e.to_string())?;
    temp.persist(path).map_err(|e| e.error.to_string())?;
    Ok(())
}

fn resource_server_path(app: &AppHandle) -> Result<PathBuf, String> {
    #[cfg(windows)] {
        let exe=std::env::current_exe().map_err(|e|e.to_string())?;
        let root=exe.parent().ok_or("Launcher package directory missing")?;
        let marker=root.join("LibertyLink-LAN-Bridge.txt");
        let packaged=exe.file_name().and_then(|n|n.to_str()).is_some_and(|n|n.eq_ignore_ascii_case("LibertyLink-Dashboard.exe"));
        if packaged || match fs::symlink_metadata(&marker){Ok(_)=>true,Err(e) if e.kind()==std::io::ErrorKind::NotFound=>false,Err(_)=>return Err("Native LAN package marker could not be inspected.".into())}{
            // Every integrated operation, including relay host/tools, requires the complete matching package.
            native_lan_path()?;
            // An integrated package must use its adjacent verified relay, not
            // a development/preview sidecar from another build.
            let text=read_native_lan_marker(root)?;
            let expected=native_lan_marker::parse(&text).ok_or("Native LAN package marker invalid")?;
            let relay=root.join("LibertyLink-Server.exe");
            if !fs::symlink_metadata(&relay).map_err(|_|"Native LAN relay package file missing.")?.file_type().is_file()||sha256_file(&relay)?!=expected.relay{return Err("Native LAN relay package verification failed.".into());}
            return Ok(relay);
        }
    }
    let name = if cfg!(windows) { "LibertyLink-Server.exe" } else { "LibertyLink-Server" };
    let mut candidates = Vec::new();
    if let Ok(resource) = app.path().resource_dir() {
        candidates.push(resource.join(name));
        candidates.push(resource.join("resources").join(name));
        candidates.push(resource.join("bin").join(name));
    }
    #[cfg(not(windows))] {
        let manifest = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
        candidates.push(manifest.join("resources").join(name));
        candidates.push(manifest.join("resources").join("bin").join(name));
    }
    if let Ok(exe) = std::env::current_exe() {
        if let Some(parent) = exe.parent() {
            candidates.push(parent.join(name));
            candidates.push(parent.join("resources").join(name));
        }
    }
    candidates.into_iter().find(|p| p.is_file()).ok_or_else(|| {
        format!("LibertyLink server sidecar is missing ({name}). Reinstall the launcher package built by CI.")
    })
}

fn run_server_tool(app: &AppHandle, args: &[String]) -> Result<String, String> {
    let binary = resource_server_path(app)?;
    let mut command=Command::new(binary);
    #[cfg(windows)] {
        use std::os::windows::process::CommandExt;
        command.creation_flags(0x08000000);
    }
    let output = command.args(args).output().map_err(|e| e.to_string())?;
    if !output.status.success() {
        return Err(String::from_utf8_lossy(&output.stderr).trim().to_string());
    }
    String::from_utf8(output.stdout).map_err(|e| e.to_string())
}

fn valid_local_ip(value: &str) -> Result<Ipv4Addr, String> {
    let ip: Ipv4Addr = value.parse().map_err(|_| "Enter a valid IPv4 address".to_string())?;
    let o = ip.octets();
    let cgnat = o[0] == 100 && (64..=127).contains(&o[1]);
    if ip.is_loopback() || ip.is_link_local() || !(ip.is_private() || cgnat) {
        return Err("Use a private LAN or virtual-LAN IPv4 address (not loopback/link-local)".into());
    }
    Ok(ip)
}

fn diagnose_value(app: &AppHandle, host: &str, port: u16) -> Result<serde_json::Value, String> {
    valid_local_ip(host)?;
    if port < 1024 { return Err("Port must be between 1024 and 65535".into()); }
    let args = vec![
        "diagnose".into(), "--target".into(), host.into(), "--port".into(), port.to_string(),
        "--discovery-port".into(), "27891".into(), "--timeout-ms".into(), "1200".into(),
    ];
    let raw = run_server_tool(app, &args)?;
    serde_json::from_str(&raw).map_err(|e| format!("Invalid diagnostic response: {e}"))
}

fn local_bind(app: &AppHandle, requested: &str) -> Result<String, String> {
    let raw = run_server_tool(app, &["interfaces".into()])?;
    let list: Vec<serde_json::Value> = serde_json::from_str(&raw).map_err(|e| e.to_string())?;
    if !requested.is_empty() {
        let exists = list.iter().any(|v| v.get("ip").and_then(|x| x.as_str()) == Some(requested));
        if exists { valid_local_ip(requested)?; return Ok(requested.to_string()); }
        return Err("Selected network interface is no longer available. Refresh interfaces.".into());
    }
    list.iter().filter_map(|v| v.get("ip").and_then(|x| x.as_str()))
        .find(|ip| valid_local_ip(ip).is_ok()).map(str::to_string)
        .ok_or_else(|| "No eligible non-loopback IPv4 interface was found.".into())
}

fn sha256_bytes(bytes: &[u8]) -> String { format!("{:x}", Sha256::digest(bytes)) }
fn sha256_file(path: &Path) -> Result<String, String> {
    let mut file=fs::File::open(path).map_err(|e|e.to_string())?;
    let mut digest=Sha256::new();let mut buffer=[0u8;65536];
    loop{let n=file.read(&mut buffer).map_err(|e|e.to_string())?;if n==0{break;}digest.update(&buffer[..n]);}
    Ok(format!("{:x}",digest.finalize()))
}

fn normalize_game_folder(path: &str) -> PathBuf {
    let mut folder = PathBuf::from(path);
    if !folder.join("GTAIV.exe").is_file() && folder.join("GTAIV").join("GTAIV.exe").is_file() {
        folder.push("GTAIV");
    }
    folder
}

fn valid_nickname(value: &str) -> bool {
    value.len() <= 24 && (value.is_empty() || (!value.starts_with(' ') && !value.ends_with(' ')))
        && value.chars().all(|c| c.is_ascii_alphanumeric() || c == ' ' || c == '-' || c == '_')
}

fn load_receipt(folder: &Path) -> Result<InstallReceipt, String> {
    let path = folder.join("plugins/libertylink-install.json");
    let bytes = fs::read(path).map_err(|_| "LibertyLink installation receipt not found. Install the existing game module first.".to_string())?;
    let receipt: InstallReceipt = serde_json::from_slice(&bytes).map_err(|e| format!("Invalid installation receipt: {e}"))?;
    if receipt.files.is_empty() || receipt.files.iter().any(|e| e.relative_path != "plugins/iv-coop.asi" && e.relative_path != "dinput8.dll") {
        return Err("Installation receipt contains an unknown file entry; refusing to modify the game.".into());
    }
    let plugin = folder.join("plugins/iv-coop.asi");
    let loader = folder.join("dinput8.dll");
    if !plugin.is_file() || !loader.is_file() || !receipt.files.iter().any(|e| e.relative_path == "plugins/iv-coop.asi") {
        return Err("The installed ASI module or loader is missing.".into());
    }
    let exe_hash = sha256_file(&folder.join("GTAIV.exe"))?;
    if receipt.game_sha != exe_hash { return Err("GTA IV executable changed since LibertyLink installation.".into()); }
    for entry in &receipt.files {
        if sha256_file(&folder.join(&entry.relative_path))? != entry.hash {
            return Err(format!("Installed file {} changed; refusing to overwrite it.", entry.relative_path));
        }
    }
    Ok(receipt)
}

#[cfg(windows)]
fn verify_windows_game(folder: &Path) -> Result<InstallReceipt, String> {
    let exe = folder.join("GTAIV.exe");
    if !exe.is_file() { return Err("GTAIV.exe not found in the selected folder.".into()); }
    let output = Command::new("powershell.exe")
        .args(["-NoProfile", "-NonInteractive", "-Command", "(Get-Item -LiteralPath $env:LLMP_GAME_EXE).VersionInfo.FileVersion"])
        .env("LLMP_GAME_EXE", &exe)
        .output().map_err(|e| e.to_string())?;
    if !output.status.success() { return Err("Could not read GTA IV executable version.".into()); }
    let version = String::from_utf8_lossy(&output.stdout).trim().to_string();
    if !version.starts_with("1.2.0.59") {
        return Err(format!("Unsupported GTA IV executable version: {version}. The current Windows adapter targets 1.2.0.59."));
    }
    load_receipt(folder)
}

#[cfg(windows)]
fn configure_windows_game(folder: &Path, receipt: &mut InstallReceipt, host: &str, port: u16, bind: &str, nickname: &str) -> Result<(), String> {
    let config = folder.join("plugins/llmp-native-host.txt");
    let old_config = if config.exists() { Some(fs::read(&config).map_err(|e| e.to_string())?) } else { None };
    let old_hash = receipt.config_hash.clone();
    if let Some(bytes) = &old_config {
        let expected = receipt.config_hash.as_ref().ok_or("Existing native configuration is not tracked; back it up before changing it.")?;
        if sha256_bytes(bytes) != *expected { return Err("Native configuration was edited outside LibertyLink; refusing to overwrite it.".into()); }
    }
    let token = Uuid::new_v4().simple().to_string();
    let bytes = format!("{host} {port} 1 {bind} {token}\n{nickname}\n").into_bytes();
    receipt.config_hash = Some(sha256_bytes(&bytes));
    write_atomic(&config, &bytes)?;
    let receipt_path = folder.join("plugins/libertylink-install.json");
    if let Err(error) = write_atomic(&receipt_path, &serde_json::to_vec(receipt).map_err(|e| e.to_string())?) {
        receipt.config_hash = old_hash;
        if let Some(old) = old_config { let _ = write_atomic(&config, &old); } else { let _ = fs::remove_file(&config); }
        return Err(error);
    }
    Ok(())
}

#[cfg(target_os = "macos")]
fn launch_mac_native(folder: &Path, host: &str, port: u16, bind: &str, nickname: &str, language: &str) -> Result<Child, String> {
    let game_exe = folder.join("GTAIV.exe");
    if !game_exe.is_file() { return Err("The selected source folder does not contain GTAIV.exe.".into()); }
    if sha256_file(&game_exe)? != MAC_GAME_SHA256 {
        return Err("The native Mac adapter requires the verified GTA IV 1.0.8.0 source executable. The selected file fingerprint does not match.".into());
    }
    let home = dirs::home_dir().ok_or("Cannot resolve the current user's home directory")?;
    let support = home.join("Library/Application Support/LibertyLink");
    let native_path = fs::read_to_string(support.join("native-app")).map_err(|_| "Native Liberty Pro Max build not found. Build/install it using the existing Mac setup first.".to_string())?;
    let native_app = PathBuf::from(native_path.trim());
    if !native_app.starts_with(support.join("builds")) { return Err("Native app path is outside the managed LibertyLink builds directory.".into()); }
    let executable = native_app.join("Contents/MacOS/gtaiv");
    if !executable.is_file() { return Err("The installed native Liberty Pro Max executable is missing.".into()); }
    fs::create_dir_all(&support).map_err(|e| e.to_string())?;
    let token = Uuid::new_v4().simple().to_string();
    let request = support.join(format!("menu-request-{token}.txt"));
    let mut command = Command::new(executable);
    command.args(["--no-launcher", "--game-dir", folder.to_string_lossy().as_ref()])
        .env("LLMP_NICKNAME", nickname)
        .env("LLMP_UI_LANGUAGE", language)
        .env("LLMP_NATIVE_HOST", host)
        .env("LLMP_NATIVE_PORT", port.to_string())
        .env("LLMP_NATIVE_VEHICLES", "1")
        .env("LLMP_AUTO_JOIN", "1")
        .env("LLMP_LOCAL_BIND", bind)
        .env("LLMP_MENU_REQUEST", request)
        .env("LLMP_MENU_TOKEN", token)
        .env("GTAIV_GFX", "metal")
        .env("GTAIV_SAVE_SYNC", "0")
        .env("GTAIV_ACHIEVEMENTS", "0")
        .env("GTAIV_STEAM_ACHIEVEMENTS", "0");
    command.spawn().map_err(|e| e.to_string())
}

#[tauri::command]
fn runtime_info() -> RuntimeInfo {
    RuntimeInfo { os: std::env::consts::OS.into(), arch: std::env::consts::ARCH.into(), version: env!("CARGO_PKG_VERSION").into(), protocol: PROTOCOL.into() }
}

#[tauri::command]
fn load_settings(app: AppHandle, state: State<'_, AppState>) -> Result<Settings, String> {
    let path = settings_path(&app)?;
    let settings = match fs::read(&path) {
        Ok(bytes) => serde_json::from_slice::<Settings>(&bytes).unwrap_or_default(),
        Err(_) => Settings::default(),
    };
    *state.settings.lock().map_err(|e| e.to_string())? = settings.clone();
    Ok(settings)
}

#[tauri::command]
fn save_settings(app: AppHandle, state: State<'_, AppState>, settings: Settings) -> Result<Settings, String> {
    let path = settings_path(&app)?;
    write_atomic(&path, &serde_json::to_vec_pretty(&settings).map_err(|e| e.to_string())?)?;
    *state.settings.lock().map_err(|e| e.to_string())? = settings.clone();
    Ok(settings)
}

#[tauri::command]
fn choose_game_folder() -> Option<String> {
    rfd::FileDialog::new().set_title("Select your GTA IV folder").pick_folder()
        .map(|path| path.to_string_lossy().to_string())
}

#[tauri::command]
fn list_interfaces(app: AppHandle) -> Result<Vec<serde_json::Value>, String> {
    let raw = run_server_tool(&app, &["interfaces".into()])?;
    serde_json::from_str(&raw).map_err(|e| format!("Invalid interface response: {e}"))
}

#[tauri::command]
fn discover_servers(app: AppHandle, target: String) -> Result<Vec<serde_json::Value>, String> {
    let mut args = vec!["discover".into()];
    if !target.trim().is_empty() { args.extend(["--target".into(), target.trim().into()]); }
    let raw = run_server_tool(&app, &args)?;
    serde_json::from_str(&raw).map_err(|e| format!("Invalid server discovery response: {e}"))
}

#[tauri::command]
fn diagnose_server(app: AppHandle, host: String, port: u16) -> Result<serde_json::Value, String> {
    diagnose_value(&app, &host, port)
}

fn host_server_impl(app: &AppHandle, state: State<'_, AppState>, name: String, bind_ip: String, port: u16, rules: ServerRules) -> Result<HostResult, String> {
    let bind=local_bind(app,&bind_ip)?;
    let ip=valid_local_ip(&bind)?;
    if port < 1024 || port==27891 { return Err("Choose a game port between 1024 and 65535 distinct from discovery port 27891.".into()); }
    let mut slot = state.server.lock().map_err(|e| e.to_string())?;
    if let Some(relay) = slot.as_mut() {
        if relay.child.try_wait().map_err(|e| e.to_string())?.is_none() {
            return Err("A local server is already running.".into());
        }
    }
    *slot=None;
    let mut child=lan_process::start(&resource_server_path(app)?,ip,port,27891,&name).map_err(str::to_string)?;
    // Save local preferences only after binding succeeded. They are NOT
    // authoritative gameplay rules; the in-game host ACL owns permissions.
    let saved=(|| -> Result<(),String> {
        let path=app.path().app_config_dir().map_err(|e|e.to_string())?.join("server-rules.json");
        let mut saved_rules=rules;
        saved_rules.server_name=name.clone();
        saved_rules.public=false;
        write_atomic(&path,&serde_json::to_vec_pretty(&saved_rules).map_err(|e|e.to_string())?)
    })();
    if let Err(error)=saved {lan_process::stop(&mut child);return Err(error);}
    let pid=child.id();
    let endpoint=format!("{}:{}",ip,port);
    *slot=Some(LocalRelay{child,endpoint:endpoint.clone(),name:name.clone()});
    Ok(HostResult { endpoint,name,pid,rules_enforced:false })
}

#[tauri::command]
async fn host_server(app: AppHandle,name: String,bind_ip: String,port: u16,rules: ServerRules) -> Result<HostResult,String> {
    tauri::async_runtime::spawn_blocking(move || host_server_impl(&app,app.state(),name,bind_ip,port,rules))
        .await.map_err(|_|"LAN hosting task failed.".to_string())?
}

#[tauri::command]
fn stop_server(state: State<'_, AppState>) -> Result<(), String> {
    let mut slot = state.server.lock().map_err(|e| e.to_string())?;
    if let Some(mut relay) = slot.take() {
        lan_process::stop(&mut relay.child);
    }
    Ok(())
}

#[tauri::command]
fn server_status(state: State<'_, AppState>) -> Result<ServerStatus, String> {
    let mut slot = state.server.lock().map_err(|e| e.to_string())?;
    if let Some(relay) = slot.as_mut() {
        match relay.child.try_wait().map_err(|e| e.to_string())? {
            None => return Ok(ServerStatus { running:true,pid:Some(relay.child.id()),endpoint:Some(relay.endpoint.clone()),name:Some(relay.name.clone()) }),
            Some(_) => { *slot = None; }
        }
    }
    Ok(ServerStatus { running:false,pid:None,endpoint:None,name:None })
}

#[tauri::command]
async fn game_status(game_path: String) -> GameStatus {
    if game_path.trim().is_empty() { return GameStatus::new(GameInstallState::MissingGame); }
    #[cfg(windows)] {
        tauri::async_runtime::spawn_blocking(move || {
            // Only a package with the exact v2 bridge marker may receive this
            // command. Never run any program from the chosen GTA directory.
            let Ok(path)=native_lan_path() else { return GameStatus::new(GameInstallState::BridgeUnavailable); };
            let Ok(output)=Command::new(path).args(["--tauri-lan-status",&game_path]).stdin(Stdio::null()).output() else {
                return GameStatus::new(GameInstallState::BridgeUnavailable);
            };
            if !output.status.success() || output.stdout.len()>512 {
                return GameStatus::new(GameInstallState::BridgeUnavailable);
            }
            match serde_json::from_slice::<NativeGameStatus>(&output.stdout) {
                Ok(result)=>GameStatus::new(result.state),
                Err(_)=>GameStatus::new(GameInstallState::BridgeUnavailable),
            }
        }).await.unwrap_or_else(|_|GameStatus::new(GameInstallState::BridgeUnavailable))
    }
    #[cfg(not(windows))] {
        let _=game_path;
        GameStatus::new(GameInstallState::BridgeUnavailable)
    }
}

// Historical launch implementation retained for later parity work. It is not
// registered as an IPC command until platform save protection is verified.
#[allow(dead_code)]
fn connect_server(app: AppHandle, state: State<'_, AppState>, game_path: String, host: String, port: u16, nickname: String, bind_ip: String, language: String) -> Result<ConnectionResult, String> {
    if !valid_nickname(&nickname) { return Err("Nickname must contain up to 24 ASCII letters, digits, spaces, - or _.".into()); }
    let ip = valid_local_ip(&host)?;
    let report = diagnose_value(&app, &ip.to_string(), port)?;
    if report.get("success").and_then(|v| v.as_bool()) != Some(true)
        || report.get("protocol").and_then(|v| v.as_str()) != Some(PROTOCOL) {
        return Err("LLN3 network preflight failed. Check UDP 27890 and discovery UDP 27891.".into());
    }
    let bind = local_bind(&app, &bind_ip)?;
    let folder = normalize_game_folder(&game_path);
    if !folder.is_dir() { return Err("Select a valid GTA IV game folder first.".into()); }

    #[cfg(windows)]
    {
        let mut receipt = verify_windows_game(&folder)?;
        configure_windows_game(&folder, &mut receipt, &ip.to_string(), port, &bind, &nickname)?;
        let launcher = if folder.join("PlayGTAIV.exe").is_file() { folder.join("PlayGTAIV.exe") } else { folder.join("GTAIV.exe") };
        let child = Command::new(&launcher).current_dir(&folder)
            .env("LLMP_UI_LANGUAGE", &language)
            .env("LLMP_NATIVE_HOST", ip.to_string())
            .env("LLMP_NATIVE_PORT", port.to_string())
            .env("LLMP_NATIVE_VEHICLES", "1")
            .env("LLMP_AUTO_JOIN", "1")
            .spawn().map_err(|e| format!("Could not launch GTA IV: {e}"))?;
        let pid = child.id();
        *state.game.lock().map_err(|e| e.to_string())? = Some(child);
        return Ok(ConnectionResult { endpoint: format!("{}:{}", ip, port), pid, platform: "windows".into(), message: "GTA IV launch requested; LLN3 auto-join is configured.".into() });
    }

    #[cfg(target_os = "macos")]
    {
        let child = launch_mac_native(&folder, &ip.to_string(), port, &bind, &nickname, &language)?;
        let pid = child.id();
        *state.game.lock().map_err(|e| e.to_string())? = Some(child);
        return Ok(ConnectionResult { endpoint: format!("{}:{}", ip, port), pid, platform: "macos-arm64".into(), message: "Native Liberty Pro Max launch requested; LLN3 auto-join is configured.".into() });
    }

    #[cfg(not(any(windows, target_os = "macos")))]
    {
        let _ = state;
        Err("Launching GTA IV from this platform is not supported by this client.".into())
    }
}


// Only the adjacent native payload shipped with this exact Windows package.
// Never search PATH, registry, the game folder, or take an executable path
// from the webview. A standalone UI-only ZIP stays locked.
#[cfg(windows)]
fn read_native_lan_marker(root:&Path)->Result<String,String>{
    let file=root.join("LibertyLink-LAN-Bridge.txt");
    let metadata=fs::symlink_metadata(&file).map_err(|_|"Integrated Windows LAN package marker missing.")?;
    if !metadata.file_type().is_file()||metadata.file_type().is_symlink()||metadata.len()>1024{return Err("Invalid native bridge package marker.".into());}
    let text=fs::read_to_string(file).map_err(|_|"Invalid native bridge package marker.")?;
    if native_lan_marker::parse(&text).is_none(){return Err("Native LAN package version/hash marker invalid.".into());}
    Ok(text)
}

#[cfg(windows)]
fn native_lan_path()->Result<PathBuf,String>{
    let exe=std::env::current_exe().map_err(|e|e.to_string())?;
    let root=exe.parent().ok_or("Launcher package directory missing")?;
    if !exe.file_name().and_then(|n|n.to_str()).is_some_and(|n|n.eq_ignore_ascii_case("LibertyLink-Dashboard.exe")){
        return Err("The integrated Windows LAN engine requires the packaged dashboard executable.".into());
    }
    let text=read_native_lan_marker(root)?;let marker=native_lan_marker::parse(&text).ok_or("Native LAN package marker invalid")?;
    let bridge=root.join("LibertyLink.exe");let payload=root.join("payload");
    if !payload.join("iv-coop.asi").is_file()||!payload.join("dinput8.dll").is_file(){return Err("Integrated Windows LAN payload missing.".into());}
    for (file,expected) in [(bridge.clone(),marker.native),(root.join("LibertyLink-Server.exe"),marker.relay),(exe.clone(),marker.dashboard),(payload.join("LibertyLink-Version.txt"),marker.payload_version),(payload.join("SHA256SUMS.txt"),marker.payload_checksums),(payload.join("LOADER-SHA256.txt"),marker.loader_checksum)]{
        if !fs::symlink_metadata(&file).map_err(|_|"Native LAN package file missing.")?.file_type().is_file()||sha256_file(&file)?!=expected{return Err("Native LAN engine package verification failed.".into());}
    }
    Ok(bridge)
}

#[tauri::command]
async fn lan_bridge_available() -> bool {
    #[cfg(windows)] {
        tauri::async_runtime::spawn_blocking(|| {
            let Ok(path)=native_lan_path() else { return false; };
            Command::new(path).arg("--tauri-lan-probe").stdin(Stdio::null())
                .output().ok().is_some_and(|o| o.status.success() &&
                   String::from_utf8_lossy(&o.stdout).trim()==native_lan_marker::VERSION)
        }).await.unwrap_or(false)
    }
    #[cfg(not(windows))] { false }
}

#[tauri::command]
async fn lan_install(app: AppHandle, game_path: String) -> Result<String,String> {
    #[cfg(windows)] {
        tauri::async_runtime::spawn_blocking(move || {
            let state=app.state::<AppState>();
            let mut slot=state.native_lan.lock().map_err(|e|e.to_string())?;
            if native_lan_active(&mut slot)? { return Err("GTA IV is active or starting.".into()); }
            let path=native_lan_path()?;
            let output=Command::new(path).args(["--tauri-lan-install",&game_path])
                .stdin(Stdio::null()).output().map_err(|e|e.to_string())?;
            let result:NativeLanResult=serde_json::from_slice(&output.stdout)
                .map_err(|_|"Native module engine returned no verified result.".to_string())?;
            if !output.status.success() || !result.ok { return Err(result.message); }
            Ok(result.message)
        }).await.map_err(|_|"Native module engine task failed.".to_string())?
    }
    #[cfg(not(windows))] { let _=(app,game_path); Err("Only the integrated Windows engine supports this action.".into()) }
}

fn native_lan_active(slot:&mut Option<NativeLanSession>) -> Result<bool,String> {
    if let Some(session)=slot.as_mut() {
        if session.child.try_wait().map_err(|e|e.to_string())?.is_none(){ return Ok(true); }
        *slot=None;
    }
    Ok(false)
}

// Calls the original Windows launcher with a narrow, validated LAN-only
// protocol. The native process still owns module installation, local bind
// verification, LLN3 diagnostics, verified save snapshot and game launch.
#[tauri::command]
async fn lan_play(app:AppHandle, game_path:String, host:String, port:u16,
    nickname:String, bind_ip:String, language:String, shared_world:Option<bool>) -> Result<String,String> {
    #[cfg(windows)] {
        tauri::async_runtime::spawn_blocking(move || {
            let ip=valid_local_ip(&host)?;
            if port<1024 || port==27891 || !valid_nickname(&nickname) || !["cs","en"].contains(&language.as_str()) {
                return Err("Invalid LAN port, nickname or language.".into());
            }
            let bind=local_bind(&app,&bind_ip)?;
            let state=app.state::<AppState>();
            let mut slot=state.native_lan.lock().map_err(|e|e.to_string())?;
            if native_lan_active(&mut slot)? { return Err("GTA IV is active or starting.".into()); }
            let path=native_lan_path()?;
            let mut child=Command::new(path)
                .args(["--tauri-lan-play",&game_path,&ip.to_string(),&port.to_string(),&bind,&nickname,&language])
                .args(if shared_world==Some(true) {&["shared-world-test"][..]} else {&[]})
                .stdin(Stdio::null()).stdout(Stdio::piped()).stderr(Stdio::null())
                .spawn().map_err(|e|e.to_string())?;
            let stdout=child.stdout.take().ok_or("Native launcher result pipe missing")?;
            let mut reader=BufReader::new(stdout);
            let mut first=String::new();
            if reader.read_line(&mut first).map_err(|e|e.to_string())?==0 {
                let _=child.wait();
                return Err("Native launcher exited without a verified launch result.".into());
            }
            let result:NativeLanResult=serde_json::from_str(&first)
                .map_err(|_|"Native launcher returned an invalid result.".to_string())?;
            if !result.ok {
                let _=child.wait();
                return Err(result.message);
            }
            // Native menu requests remain under the same token-checked
            // WinForms request parser. Drain them without blocking the game.
            let (sender,events)=mpsc::sync_channel(16);
            std::thread::spawn(move || {
                for line in reader.lines().map_while(Result::ok) {
                    if line.len()>4096 {continue;}
                    if let Ok(event)=serde_json::from_str::<NativeMenuEvent>(&line) {
                        let _=sender.try_send(event);
                    }
                }
            });
            *slot=Some(NativeLanSession{child,events,bind,port});
            Ok(result.message)
        }).await.map_err(|_|"Native LAN engine task failed.".to_string())?
    }
    #[cfg(not(windows))] { let _=(app,game_path,host,port,nickname,bind_ip,language,shared_world); Err("Only the integrated Windows engine supports this action.".into()) }
}

#[tauri::command]
async fn poll_lan_bridge(app:AppHandle) -> Result<NativeLanStatus,String> {
    tauri::async_runtime::spawn_blocking(move || {
    let state=app.state::<AppState>();
    let (active,events)={
        let mut slot=state.native_lan.lock().map_err(|e|e.to_string())?;
        let events=slot.as_ref().map(|session|session.events.try_iter()
            .filter(|e|e.bind==session.bind && e.port==session.port)
            .take(16).collect::<Vec<_>>()).unwrap_or_default();
        let active=native_lan_active(&mut slot)?;
        (active,events)
    };
    let mut messages:Vec<String>=Vec::new();
    #[cfg(windows)]
    for event in events {
        if event.menu=="community-status" && event.bind=="community" && event.port==0 {
            messages.push(event.message);
        } else if event.menu=="host" {
            let mut rules=state.settings.lock().map_err(|e|e.to_string())?.server_rules.clone();
            rules.public=false;
            let name=rules.server_name.clone();
            match host_server_impl(&app,app.state(),name,event.bind,event.port,rules) {
                Ok(result)=>messages.push(format!("In-game menu started LAN relay at {}",result.endpoint)),
                Err(error)=>messages.push(error)
            }
        } else if event.menu=="stop" {
            match stop_server(app.state()) {
                Ok(_)=>messages.push("In-game menu stopped the local relay.".into()),
                Err(error)=>messages.push(error)
            }
        }
    }
    #[cfg(not(windows))] { let _=events; }
    Ok(NativeLanStatus{active,messages,server:server_status(state)?})
    }).await.map_err(|_|"Native LAN status task failed.".to_string())?
}

// One fixed operator-configured Community endpoint and a memory-only session
// for this application lifetime. This state is independent of LAN/Game state.
use libertylink_community_directory::{AccountClient, AccountView, PreferredMode};
struct CommunityState(Arc<Mutex<AccountClient>>);

#[tauri::command]
async fn community_directory(state: State<'_, CommunityState>) -> Result<libertylink_community_directory::Directory, String> {
    let account = Arc::clone(&state.inner().0);
    tauri::async_runtime::spawn_blocking(move || {
        account.lock().map_err(|_| "Community directory task failed.".to_string())?
            .directory().map_err(str::to_string)
    }).await.map_err(|_| "Community directory task failed.".to_string())?
}

async fn account_task<F>(state: State<'_, CommunityState>, operation: F) -> Result<AccountView, String>
where F: FnOnce(&mut AccountClient) -> Result<AccountView, libertylink_community_directory::AccountError> + Send + 'static {
    let account = Arc::clone(&state.inner().0);
    tauri::async_runtime::spawn_blocking(move || {
        let mut account = account.lock().map_err(|_| "account_task_failed".to_string())?;
        operation(&mut account).map_err(|e| e.code().to_string())
    }).await.map_err(|_| "account_task_failed".to_string())?
}

#[tauri::command]
async fn community_account_me(state: State<'_, CommunityState>) -> Result<AccountView, String> {
    account_task(state, AccountClient::me).await
}
#[tauri::command]
async fn community_account_login(state: State<'_, CommunityState>, username: String, password: String) -> Result<AccountView, String> {
    account_task(state, move |client| client.login(username, password)).await
}
#[tauri::command]
async fn community_account_register(state: State<'_, CommunityState>, username: String, password: String) -> Result<AccountView, String> {
    account_task(state, move |client| client.register(username, password)).await
}
#[tauri::command]
async fn community_account_preference(state: State<'_, CommunityState>, preferred_mode: PreferredMode) -> Result<AccountView, String> {
    account_task(state, move |client| client.set_preference(preferred_mode)).await
}
#[tauri::command]
async fn community_account_logout(app:AppHandle,state: State<'_, CommunityState>) -> Result<AccountView, String> {
    close_preview_session(&app);
    account_task(state, AccountClient::logout).await
}
#[tauri::command]
async fn community_account_logout_all(app:AppHandle,state: State<'_, CommunityState>) -> Result<AccountView, String> {
    close_preview_session(&app);
    account_task(state, AccountClient::logout_all).await
}
#[tauri::command]
async fn community_account_password(app:AppHandle,state: State<'_, CommunityState>, current_password: String, new_password: String) -> Result<AccountView, String> {
    close_preview_session(&app);
    account_task(state, move |client| client.change_password(current_password, new_password)).await
}

fn close_preview_session(app:&AppHandle){
    let state=app.state::<AppState>();
    if let Ok(mut slot)=state.native_lan.lock(){
        if let Some(session)=slot.as_mut(){if session.bind=="community" {drop(session.child.stdin.take());}}
    };
}
// Separate preview admission; never routes to LAN, never returns a credential.
#[tauri::command]
async fn community_preview_join(app:AppHandle, game_path:String, language:String, confirmed:bool) -> Result<String,String> {
    #[cfg(windows)] {
        tauri::async_runtime::spawn_blocking(move || {
            if !confirmed || !["cs","en"].contains(&language.as_str()) || game_path.trim().is_empty(){return Err("Choose GTA IV and confirm the preview warning.".into());}
            let state=app.state::<AppState>();
            let mut slot=state.native_lan.lock().map_err(|_|"Native launcher busy.")?;
            if native_lan_active(&mut slot)? {return Err("GTA IV is active or starting.".into());}
            let path=native_lan_path()?;
            let account_state=app.state::<CommunityState>();
            let mut account=account_state.0.lock().map_err(|_|"Community account unavailable.")?;
            let mut child=Command::new(path).args(["--tauri-community-preview",&game_path,&language,"confirmed"])
                .stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null()).spawn().map_err(|_|"Native preview could not start.")?;
            let result=account.write_official_preview_session(child.stdin.as_mut().ok_or("Native session pipe missing.")?);
            if let Err(e)=result { drop(child.stdin.take()); let _=child.wait();return Err(e.code().to_string()); }
            let stdout=child.stdout.take().ok_or("Native result pipe missing.")?;
            let (sender,events)=mpsc::sync_channel(16);
            std::thread::spawn(move || {
                for line in BufReader::new(stdout).lines().map_while(Result::ok) {
                    if line.len()>4096 {continue;}
                    if let Ok(event)=serde_json::from_str::<NativeMenuEvent>(&line) {let _=sender.try_send(event);}
                }
            });
            *slot=Some(NativeLanSession{child,events,bind:"community".into(),port:0});
            Ok("Community beta: preparing GTA IV. Keep this launcher open.".into())
        }).await.map_err(|_|"Native preview task failed.".to_string())?
    }
    #[cfg(not(windows))] {let _=(app,game_path,language,confirmed);Err("Windows preview only.".into())}
}
fn main() {
    tauri::Builder::default()
        .manage(AppState::default())
        .manage(CommunityState(Arc::new(Mutex::new(AccountClient::configured()))))
        .invoke_handler(tauri::generate_handler![
            runtime_info, load_settings, save_settings, choose_game_folder,
            list_interfaces, discover_servers, diagnose_server, host_server,
            stop_server, server_status, game_status, community_directory,
            community_account_me, community_account_login, community_account_register,
            community_account_preference, community_account_logout, community_account_logout_all,
            community_account_password,
            lan_bridge_available, lan_install, lan_play, poll_lan_bridge, community_preview_join
        ])
        .run(tauri::generate_context!())
        .expect("error while running LibertyLink");
}