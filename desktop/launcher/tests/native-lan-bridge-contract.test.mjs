// Cross-source IPC/package contract. This is not a native Windows execution.
import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
const read = path => readFileSync(new URL(path,import.meta.url),"utf8");
test("managed status/probe and dashboard marker share exact v2 contract",()=>{
  const bridge=read("../../windows/WindowsDashboardBridge.cs"), program=read("../../windows/Program.cs");
  const rust=read("../src-tauri/src/main.rs"), marker=read("../src-tauri/src/native_lan_marker.rs"), ship=read("../../windows/integrate-dashboard.ps1");
  assert.ok(bridge.includes('Protocol="LibertyLink-LAN-Bridge/2"') && marker.includes('"LibertyLink-LAN-Bridge/2"') && ship.includes("'LibertyLink-LAN-Bridge/2'"));
  assert.ok(bridge.includes('"--tauri-lan-status"')&&program.includes('command.Action=="status"')&&rust.includes('"--tauri-lan-status"'));
  assert.ok(bridge.includes('GameInstall.Current(folder,payload)')&&bridge.includes('VerifyPayloadManifest(payload)'));
  for(const key of ["native","relay","dashboard","payload-version","payload-checksums","loader-checksum"]){assert.ok(marker.includes(`"${key}"`)&&ship.includes(`"${key}=`),key);}
  assert.ok(rust.includes('sha256_file(&relay)?!=expected.relay'));assert.ok(rust.includes('sha256_file(&file)?!=expected'));
  assert.match(rust,/async fn game_status\(game_path:\s*String\)\s*->\s*GameStatus/);
  assert.ok(!rust.includes('let installed = false;'),"unconditional installed-state shadow remains");
});
test("explicit Play/Install retain managed verification and Community remains locked",()=>{
  const app=read("../src/App.tsx"), rust=read("../src-tauri/src/main.rs");
  assert.ok(app.includes('gameStatus?.state==="current"')&&app.includes('generation === gameGeneration.current')&&app.includes('path===gamePathRef.current'));
  assert.ok(app.includes('invoke<string>("lan_play"')&&app.includes('invoke<string>("lan_install"'));
  const registered=rust.split('tauri::generate_handler![')[1].split(']')[0];
  assert.ok(registered.includes('lan_bridge_available, lan_install, lan_play, poll_lan_bridge')&&!registered.includes('connect_server'));
});
