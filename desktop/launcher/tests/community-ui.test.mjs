/** Render the actual production React bundle in a DOM with stub Tauri IPC.
 * This is frontend interaction evidence, not native or gameplay acceptance. */
import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { JSDOM } from "jsdom";

const timeout = (ms) => new Promise(resolve => setTimeout(resolve, ms));
async function waitFor(get) {
  for (let i = 0; i < 80; i++) {
    const value = get();
    if (value) return value;
    await timeout(25);
  }
  throw Error("Timed out waiting for UI state");
}

test("actual React Community page selects, refreshes and fails closed; LAN does not launch GTA", async () => {
  const dist = new URL("../dist/index.html", import.meta.url);
  const html = readFileSync(dist, "utf8");
  const dom = new JSDOM(html, { url: "http://127.0.0.1:1420", pretendToBeVisual: true });
  const w = dom.window;
  const calls = [];
  let mode = "offline";
  // Use real browser globals expected by React and framer-motion.
  const globals = ["window","document","navigator","HTMLElement","Element","SVGElement","MutationObserver","getComputedStyle","requestAnimationFrame","cancelAnimationFrame","Event"];
  const previous = new Map(globals.map(name => [name, Object.getOwnPropertyDescriptor(globalThis,name)]));
  for (const name of globals) {
    const value = name === "window" ? w : ["getComputedStyle","requestAnimationFrame","cancelAnimationFrame"].includes(name) ? w[name].bind(w) : w[name];
    Object.defineProperty(globalThis, name, { value, configurable:true, writable:true });
  }
  w.matchMedia = () => ({ matches:true, addListener(){}, removeListener(){}, addEventListener(){}, removeEventListener(){} });
  w.__TAURI_INTERNALS__ = { invoke: async (name, args) => {
    calls.push({name, args});
    if (name === "load_settings") return {language:"cs",reducedMotion:true};
    if (name === "runtime_info") return {os:"windows", arch:"x64"};
    if (name === "list_interfaces") return [{name:"Test adapter",ip:"192.168.10.2"}];
    if (name === "server_status") return {running:false,pid:null};
    if (name === "discover_servers") return [{ip:"192.168.10.3",port:27890,players:1,cap:4,pingMs:5}];
    if (name === "save_settings") return null;
    if (name === "community_directory") {
      if (mode === "error") throw Error("secret-token-rejected");
      const online = mode === "online";
      return {registrationOpen:false, servers:[{id:"official-community",name:"LibertyLink Community",description:"Fixture data—not live",mode:"Freeroam",persistent:true,campaign:false,equalPlayerAccess:true,playerOperators:false,privilegedTrainer:false,plannedActivities:["Jobs","Apartments","Garages","Racing","Minigames"],maxPlayers:4,online,players:online?2:null,joinable:online,reason:"Fixture gameplay transport not verified"}]};
    }
    throw Error("Unexpected native command "+name);
  }};
  const button = name => [...w.document.querySelectorAll("button")].find(b => b.textContent.trim() === name);
  const body = () => w.document.body.textContent;
  try {
    const script = w.document.querySelector('script[type="module"]').getAttribute("src");
    await import(new URL(script.replace(/^\//, ""), dist));
    (await waitFor(() => button("Community"))).click();
    await waitFor(() => body().includes("HTTPS adresář odpověděl"));
    assert.ok(body().includes("Neznámý") && body().includes("Offline"));
    assert.equal(button("Hraní zatím nedostupné").disabled, true);
    button("Vybrat server").click();
    await waitFor(() => button("Vybraný server"));
    assert.equal(button("Vybraný server").getAttribute("aria-pressed"), "true");
    assert.ok(!calls.some(x => ["save_settings","connect_server"].includes(x.name)));
    mode = "online"; button("Obnovit stav").click();
    await waitFor(() => body().includes("Adresář hlásí dostupné připojení"));
    assert.equal(button("Hraní zatím nedostupné").disabled, true);
    assert.equal(button("Vybrat server").getAttribute("aria-pressed"), "false");
    mode = "error"; button("Obnovit stav").click();
    await waitFor(() => body().includes("Adresář není dostupný"));
    assert.ok(!body().includes("LibertyLink Community") && !body().includes("secret-token-rejected"));
    assert.ok(!calls.some(x => ["connect_server","host_server"].includes(x.name)));
    button("Servers").click();
    (await waitFor(() => w.document.querySelector(".server-row"))).click();
    await waitFor(() => button("LAUNCH LOCKED"));
    assert.equal(button("LAUNCH LOCKED").disabled, true);
    assert.ok(!calls.some(x => x.name === "connect_server"));
  } finally {
    w.close();
    for (const [name, descriptor] of previous) {
      if (descriptor) Object.defineProperty(globalThis,name,descriptor); else delete globalThis[name];
    }
  }
});

test("integrated dashboard uses only explicit native LAN Play/Install and never Community launch", async () => {
  const dist = new URL("../dist/index.html", import.meta.url);
  const dom = new JSDOM(readFileSync(dist,"utf8"),{url:"http://127.0.0.1:1420",pretendToBeVisual:true});
  const w=dom.window,calls=[];
  const globals=["window","document","navigator","HTMLElement","Element","SVGElement","MutationObserver","getComputedStyle","requestAnimationFrame","cancelAnimationFrame","Event"];
  const previous=new Map(globals.map(name=>[name,Object.getOwnPropertyDescriptor(globalThis,name)]));
  for (const name of globals) {
    const value=name==="window"?w:["getComputedStyle","requestAnimationFrame","cancelAnimationFrame"].includes(name)?w[name].bind(w):w[name];
    Object.defineProperty(globalThis,name,{value,configurable:true,writable:true});
  }
  w.matchMedia=()=>({matches:true,addListener(){},removeListener(){},addEventListener(){},removeEventListener(){}});
  let active=false, installComplete=false;
  w.__TAURI_INTERNALS__={invoke:async(name,args)=>{
    calls.push({name,args});
    switch(name){
      case "load_settings": return {language:"en",reducedMotion:true,gamePath:"C:\\Games\\GTAIV",host:"192.168.10.3",port:27890,bindIp:"192.168.10.2",nickname:"Player"};
      case "runtime_info": return {os:"windows",arch:"x64"};
      case "lan_bridge_available": return true;
      case "poll_lan_bridge": return {active,messages:[],server:{running:false,pid:null}};
      case "list_interfaces": return [{name:"Test adapter",ip:"192.168.10.2"}];
      case "server_status": return {running:false,pid:null};
      case "discover_servers": return [{ip:"192.168.10.3",port:27890,players:1,cap:4,pingMs:5}];
      case "save_settings": return null;
      case "game_status": return {gameDetected:true,executableExists:true,multiplayerInstalled:installComplete,details:"Test fixture"};
      case "lan_install": installComplete=true;return "Current module verified.";
      case "lan_play": active=true;return "GTA IV launch requested after verified module, network and local story-save snapshot.";
      case "community_directory": return {registrationOpen:false,servers:[{id:"official-community",name:"LibertyLink Community",description:"Fixture data",mode:"Freeroam",persistent:true,campaign:false,equalPlayerAccess:true,playerOperators:false,privilegedTrainer:false,plannedActivities:["Jobs","Apartments","Garages","Racing","Minigames"],maxPlayers:4,online:true,players:1,joinable:true,reason:"Fixture"}]};
      default: throw Error("Unexpected native command "+name);
    }
  }};
  const button=name=>[...w.document.querySelectorAll("button")].find(b=>b.textContent.trim()===name);
  try {
    const script=w.document.querySelector('script[type="module"]').getAttribute("src");
    const url=new URL(script.replace(/^\//,""),dist);url.searchParams.set("fixture","native-lan");
    await import(url);
    (await waitFor(()=>button("Community"))).click();
    await waitFor(()=>button("Gameplay not available yet"));
    assert.equal(button("Gameplay not available yet").disabled,true);
    assert.ok(!calls.some(x=>x.name==="lan_play"));
    button("Game Setup").click();
    const install=await waitFor(()=>button("INSTALL / UPDATE MODULE"));
    assert.equal(install.disabled,false);
    install.click();
    await waitFor(()=>calls.some(x=>x.name==="lan_install"));
    assert.deepEqual(calls.find(x=>x.name==="lan_install").args,{gamePath:"C:\\Games\\GTAIV"});
    button("Servers").click();
    (await waitFor(()=>w.document.querySelector(".server-row"))).click();
    const play=await waitFor(()=>button("PLAY / JOIN LAN"));
    assert.ok(!calls.some(x=>x.name==="lan_play"),"selection is not a launch");
    assert.equal(play.disabled,false);
    play.click();
    await waitFor(()=>calls.some(x=>x.name==="lan_play"));
    assert.deepEqual(calls.find(x=>x.name==="lan_play").args,
      {gamePath:"C:\\Games\\GTAIV",host:"192.168.10.3",port:27890,nickname:"Player",bindIp:"192.168.10.2",language:"en"});
    await waitFor(()=>button("GAME STARTING / ACTIVE"));
    assert.equal(button("GAME STARTING / ACTIVE").disabled,true);
    assert.ok(!calls.some(x=>x.name==="connect_server"));
  } finally {
    w.close();
    for(const [name,descriptor] of previous){if(descriptor)Object.defineProperty(globalThis,name,descriptor);else delete globalThis[name];}
  }
});
