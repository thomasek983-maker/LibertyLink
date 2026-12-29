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
  let mode = "offline", lanMode = "ready";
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
    if (name === "discover_servers") { if (lanMode === "error") throw Error("fixture-discovery-failed"); return [{ip:"192.168.10.3",port:27890,players:1,cap:4,pingMs:5}]; }
    if (name === "save_settings") return null;
    if (name === "community_account_me") return {kind:"signedOut"};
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
    await waitFor(() => w.document.querySelector(".server-browser-layout .server-row"));
    assert.ok(body().includes("LibertyLink Community") && body().includes("OFFLINE") && body().includes("NEPŘIPOJITELNÝ"));
    assert.ok(body().includes("192.168.10.3:27890"));
    assert.equal(w.document.querySelector(".official-server-status .server-metric").textContent.trim(),"—");
    assert.equal(button("KOMUNITA UZAMČENA").disabled,true);
    assert.deepEqual([...w.document.querySelectorAll(".primary-nav button")].map(b=>b.textContent.trim()),["Servery","Hostovat LAN","Nastavení"]);
    assert.equal(w.document.querySelector(".advanced-nav"),null,"advanced navigation must not occupy the default server browser");
    await waitFor(()=>!button("OBNOVIT").disabled);
    mode="online";button("OBNOVIT").click();
    await waitFor(()=>w.document.querySelector(".official-server-status .server-metric").textContent.trim()==="2/4");
    assert.ok(body().includes("PŘIPOJITELNÝ"));
    assert.equal(button("KOMUNITA UZAMČENA").disabled,true);
    await waitFor(()=>!button("OBNOVIT").disabled);
    mode="error";lanMode="error";button("OBNOVIT").click();
    await waitFor(()=>body().includes("Vyhledávání LAN selhalo") && body().includes("Adresář není dostupný"));
    assert.equal(w.document.querySelector(".server-row"),null,"failed discovery must clear stale LAN rows");
    assert.ok(!body().includes("LibertyLink Community") && !body().includes("secret-token-rejected"));
    assert.equal(w.document.querySelector(".official-server-status .server-metric").textContent.trim(),"—");
    await waitFor(()=>!button("OBNOVIT").disabled);
    mode="offline";lanMode="ready";button("OBNOVIT").click();
    await waitFor(()=>w.document.querySelector(".server-row") && body().includes("LibertyLink Community"));
    button("Účet a detaily").click();
    await waitFor(() => body().includes("HTTPS adresář odpověděl"));
    assert.ok(body().includes("Neznámý") && body().includes("Offline"));
    assert.equal(button("Hraní zatím nedostupné").disabled, true);
    assert.equal(button("PŘIPOJIT COMMUNITY BETA"),undefined,"unavailable native bridge cannot expose entry");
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
    assert.equal(button("PŘIPOJIT COMMUNITY BETA"),undefined,"unavailable directory cannot expose game entry");
    assert.ok(!button("Hraní zatím nedostupné") || button("Hraní zatím nedostupné").disabled,"full gameplay remains unavailable after directory failure");
    assert.ok(!calls.some(x => ["connect_server","host_server","community_preview_join"].includes(x.name)));
    button("Zpět na servery").click();
    (await waitFor(() => w.document.querySelector(".server-row"))).click();
    await waitFor(() => button("SPUŠTĚNÍ UZAMČENO"));
    assert.equal(button("SPUŠTĚNÍ UZAMČENO").disabled, true);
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
  let active=false, installComplete=false, hosting=false, repairRequired=false, deferStatus=false, finishOldStatus, copiedInvite;
  Object.defineProperty(w.navigator,"clipboard",{value:{writeText:async(value)=>{copiedInvite=value;}}});
  const invokeFixture=async(name,args)=>{
    calls.push({name,args});
    switch(name){
      case "load_settings": return {language:"en",reducedMotion:true,gamePath:"C:\\Games\\GTAIV",host:"192.168.10.3",port:27890,bindIp:"192.168.10.2",nickname:"Player",serverRules:{serverName:"Friends LAN"}};
      case "runtime_info": return {os:"windows",arch:"x64"};
      case "lan_bridge_available": return true;
      case "poll_lan_bridge": return {active,messages:[],server:{running:hosting,pid:hosting?123:null,endpoint:hosting?"192.168.10.2:27890":null,name:hosting?"Friends LAN":null}};
      case "list_interfaces": return [{name:"Test adapter",ip:"192.168.10.2"}];
      case "server_status": return {running:hosting,pid:hosting?123:null,endpoint:hosting?"192.168.10.2:27890":null,name:hosting?"Friends LAN":null};
      case "host_server": hosting=true;return {pid:123,endpoint:"192.168.10.2:27890",name:"Friends LAN",rulesEnforced:false};
      case "stop_server": hosting=false;return null;
      case "discover_servers": return [
        {ip:"192.168.10.3",port:27890,players:1,cap:4,pingMs:5,name:"Broker Friends"},
        {ip:"192.168.10.4",port:27890,players:4,cap:4,pingMs:9,name:"Bad\n"},
        {ip:"8.8.8.8",port:27890,players:1,cap:4,pingMs:4},
        {ip:"192.168.10.5",port:27890,players:1,cap:4,pingMs:8},
        {ip:"192.168.10.5",port:27890,players:3,cap:4,pingMs:20}
      ];
      case "save_settings": return null;
      case "game_status":
        if(deferStatus){deferStatus=false;return new Promise(resolve=>{finishOldStatus=resolve;});}
        return {state:repairRequired?"repairRequired":installComplete?"current":"installRequired",gameDetected:!repairRequired,executableExists:true,multiplayerInstalled:installComplete&&!repairRequired,details:"Test fixture"};
      case "lan_install": installComplete=true;return "Current module verified.";
      case "lan_play": active=true;return "GTA IV launch requested after verified module, network and local story-save snapshot.";
      case "community_account_me": return {kind:"signedOut"};
      case "community_directory": return {registrationOpen:false,servers:[{id:"official-community",name:"LibertyLink Community",description:"Fixture data",mode:"Freeroam",persistent:true,campaign:false,equalPlayerAccess:true,playerOperators:false,privilegedTrainer:false,plannedActivities:["Jobs","Apartments","Garages","Racing","Minigames"],maxPlayers:4,online:true,players:1,joinable:true,reason:"Fixture"}]};
      default: throw Error("Unexpected native command "+name);
    }
  };
  const inFlight=new Set();
  w.__TAURI_INTERNALS__={invoke(name,args){
    const reply=invokeFixture(name,args);
    inFlight.add(reply);
    const done=()=>inFlight.delete(reply);
    reply.then(done,done);
    return reply;
  }};
  async function settleFixture(){
    // Drain real mock IPC promises and the queued React event-loop work before
    // tearing down browser globals, including when an early assertion fails.
    for(let turn=0;turn<20;turn++){
      const count=calls.length;
      await Promise.allSettled([...inFlight]);
      await new Promise(resolve=>setImmediate(resolve));
      if(!inFlight.size&&calls.length===count)return;
    }
    throw Error("Fixture IPC did not settle before DOM teardown");
  }
  const button=name=>[...w.document.querySelectorAll("button")].find(b=>b.textContent.trim()===name);
  try {
    const script=w.document.querySelector('script[type="module"]').getAttribute("src");
    const url=new URL(script.replace(/^\//,""),dist);url.searchParams.set("fixture","native-lan");
    await import(url);
    await waitFor(()=>w.document.querySelector(".server-browser-layout .server-row") && button("PLAY / JOIN LAN"));
    assert.equal(button("PLAY / JOIN LAN").disabled,true,"unverified/older module cannot launch from the dashboard");
    assert.equal(w.document.querySelectorAll(".server-row").length,2,"invalid and ambiguous duplicate discovery rows omitted");
    assert.equal(w.document.querySelector(".server-row-full").disabled,true,"full row cannot be selected");
    assert.ok(w.document.querySelector(".server-row-full").textContent.includes("FULL"));
    assert.ok(w.document.querySelector(".server-row:not(.server-row-full)").textContent.includes("Broker Friends"));
    assert.ok(w.document.querySelector(".server-row-full").textContent.includes("LAN session"));
    assert.ok(!w.document.querySelector(".server-row-full").textContent.includes("Bad"));
    assert.equal((await waitFor(()=>button("COMMUNITY BETA"))).disabled,false,"integrated bridge exposes beta details, not a game launch");
    assert.ok(!calls.some(x=>x.name==="community_preview_join"),"navigation never initiates preview admission");
    assert.ok(calls.some(x=>x.name==="game_status" && x.args.gamePath==="C:\\Games\\GTAIV"),"startup checks the loaded path, not blank defaults");
    assert.ok(calls.some(x=>x.name==="discover_servers" && x.args.target==="192.168.10.3"),"startup discovers the saved target");
    button("Host LAN").click();
    const modal=await waitFor(()=>w.document.querySelector('[role="dialog"]'));
    assert.ok(modal.textContent.includes("PRIVATE LAN ONLY"));
    assert.ok(modal.textContent.includes("4 player slots"));
    assert.equal(modal.querySelector('input[maxlength="32"]').value,"Friends LAN");
    assert.ok(modal.textContent.includes("Host permissions · F10"));
    assert.ok(modal.textContent.includes("Activities · F3"));
    assert.equal(modal.querySelector(".rule-block"),null,"no saved-only gameplay toggles masquerade as real rules");
    assert.ok(!calls.some(x=>x.name==="host_server"),"opening host settings never starts a relay");
    button("START LAN SERVER").click();
    await waitFor(()=>calls.some(x=>x.name==="host_server"));
    const hostCall=calls.find(x=>x.name==="host_server");
    assert.equal(hostCall.args.rules.public,false);
    assert.equal(hostCall.args.name,"Friends LAN");
    assert.equal(hostCall.args.rules.serverName,"Friends LAN");
    assert.equal(hostCall.args.bindIp,"192.168.10.2");
    const invite=await waitFor(()=>w.document.querySelector('input[readonly][value="192.168.10.2:27890"]'));
    assert.equal(invite.value,"192.168.10.2:27890");
    assert.equal(w.document.querySelector(".local-relay-name").textContent,"Friends LAN");
    (await waitFor(()=>w.document.querySelector(".server-row:not(.server-row-full)"))).click();
    (await waitFor(()=>button("Copy address"))).click();
    await waitFor(()=>copiedInvite==="192.168.10.2:27890");
    assert.equal(invite.value,"192.168.10.2:27890","local invite never changes to selected remote address");
    (await waitFor(()=>button("STOP LAN SERVER"))).click();
    await waitFor(()=>calls.some(x=>x.name==="stop_server"));
    button("COMMUNITY BETA").click();
    await waitFor(()=>button("Gameplay not available yet"));
    assert.equal(button("Gameplay not available yet").disabled,true);
    await waitFor(()=>button("Sign in")&&!button("Sign in").disabled);
    assert.equal(button("JOIN COMMUNITY BETA"),undefined,"signed-out account must not offer a game entry");
    assert.ok(!calls.some(x=>x.name==="community_preview_join"),"beta navigation and signed-out account never invoke native entry");
    assert.equal(button("Create account").disabled,true);
    assert.ok(!calls.some(x=>x.name==="lan_play"));
    button("Back to servers").click();
    (await waitFor(()=>button("Game Setup"))).click();
    await waitFor(()=>w.document.body.textContent.includes("A snapshot is a backup, not guest isolation"));
    deferStatus=true;
    (await waitFor(()=>button("VERIFY INSTALLATION"))).click();
    await waitFor(()=>finishOldStatus);
    repairRequired=true;
    button("VERIFY INSTALLATION").click();
    await waitFor(()=>w.document.body.textContent.includes("REPAIR REQUIRED"));
    finishOldStatus({state:"current",gameDetected:true,executableExists:true,multiplayerInstalled:true,details:"Obsolete result"});
    await new Promise(resolve=>setTimeout(resolve,30));
    assert.ok(w.document.body.textContent.includes("REPAIR REQUIRED"),"out-of-order current result must not overwrite newer damaged status");
    assert.equal(button("INSTALL MODULE").disabled,true,"damaged receipt must not offer overwrite");
    button("Servers").click();
    assert.equal((await waitFor(()=>button("PLAY / JOIN LAN"))).disabled,true,"damaged install cannot request play");
    (await waitFor(()=>button("Game Setup"))).click();
    repairRequired=false;
    (await waitFor(()=>button("VERIFY INSTALLATION"))).click();
    const install=await waitFor(()=>button("INSTALL MODULE")&&!button("INSTALL MODULE").disabled&&button("INSTALL MODULE"));
    assert.equal(install.disabled,false);
    install.click();
    await waitFor(()=>calls.some(x=>x.name==="lan_install")&&w.document.body.textContent.includes("CURRENT · VERIFIED"));
    assert.deepEqual(calls.find(x=>x.name==="lan_install").args,{gamePath:"C:\\Games\\GTAIV"});
    button("Servers").click();
    (await waitFor(()=>w.document.querySelector(".server-row"))).click();
    let play=await waitFor(()=>button("PLAY / JOIN LAN"));
    assert.ok(!calls.some(x=>x.name==="lan_play"),"selection is not a launch");
    assert.equal(play.disabled,false);
    assert.ok(w.document.body.textContent.includes("A snapshot is a backup, not isolation"));
    (await waitFor(()=>button("REFRESH")&&!button("REFRESH").disabled&&button("REFRESH"))).click();
    await waitFor(()=>button("USE DIRECT ADDRESS"));
    assert.equal(button("PLAY / JOIN LAN").disabled,true,"old selected scan cannot launch after refresh");
    (await waitFor(()=>w.document.querySelector(".server-row:not(.server-row-full)"))).click();
    play=await waitFor(()=>button("PLAY / JOIN LAN")&&!button("PLAY / JOIN LAN").disabled&&button("PLAY / JOIN LAN"));
    play.click();
    await waitFor(()=>calls.some(x=>x.name==="lan_play"));
    assert.deepEqual(calls.find(x=>x.name==="lan_play").args,
      {gamePath:"C:\\Games\\GTAIV",host:"192.168.10.3",port:27890,nickname:"Player",bindIp:"192.168.10.2",language:"en",sharedWorld:true});
    await waitFor(()=>button("GAME STARTING / ACTIVE"));
    assert.equal(button("GAME STARTING / ACTIVE").disabled,true);
    assert.ok(!calls.some(x=>x.name==="connect_server"));
    assert.ok(!calls.some(x=>x.name==="community_preview_join"),"LAN actions never invoke Community entry");
  } finally {
    // Release the deliberately held mock response if an assertion interrupted it.
    finishOldStatus?.({state:"current",gameDetected:true,executableExists:true,multiplayerInstalled:true,details:"Obsolete result"});
    try { await settleFixture(); } finally {
      w.close();
      for(const [name,descriptor] of previous){if(descriptor)Object.defineProperty(globalThis,name,descriptor);else delete globalThis[name];}
    }
  }
});

test("actual Community account screen handles bilingual native account operations without storing tokens or launching gameplay", async () => {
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
  const canonical={id:"a".repeat(32),username:"FixturePlayer"};
  let registrationOpen=false, view={kind:"signedOut"}, rejected=true, revoked=false;
  const publicView=()=>structuredClone(view);
  w.__TAURI_INTERNALS__={invoke:async(name,args)=>{
    calls.push({name,args});
    switch(name){
      case "load_settings": return {language:"cs",reducedMotion:true};
      case "runtime_info": return {os:"windows",arch:"x64"};
      case "list_interfaces": return [];
      case "server_status": return {running:false,pid:null};
      case "discover_servers": return [];
      case "community_directory": return {registrationOpen,servers:[{id:"official-community",name:"LibertyLink Community",description:"Fixture",mode:"Freeroam",persistent:true,campaign:false,equalPlayerAccess:true,playerOperators:false,privilegedTrainer:false,plannedActivities:["Jobs","Apartments","Garages","Racing","Minigames"],maxPlayers:4,online:false,players:null,joinable:false,reason:"not verified"}]};
      case "community_account_me": if(revoked){view={kind:"signedOut"};revoked=false;throw "session_expired";}return publicView();
      case "community_account_login":
        assert.deepEqual(Object.keys(args).sort(),["password","username"]);
        if(rejected){rejected=false;throw Error("secret-token-must-not-display");}
        view={kind:"signedIn",account:canonical,preferredMode:"Freeroam"};return publicView();
      case "community_account_register":
        assert.equal(registrationOpen,true);assert.deepEqual(Object.keys(args).sort(),["password","username"]);
        view={kind:"signedIn",account:canonical,preferredMode:"Freeroam"};return publicView();
      case "community_account_preference":
        assert.deepEqual(args,{preferredMode:"Jobs"});view={...view,preferredMode:args.preferredMode};return publicView();
      case "community_account_logout": case "community_account_logout_all":
        view={kind:"signedOut"};return publicView();
      case "community_account_password":
        assert.deepEqual(args,{currentPassword:"fixture old password",newPassword:"fixture new password"});
        view={kind:"signedOut"};return publicView();
      default: throw Error("Unexpected native command "+name);
    }
  }};
  const button=name=>[...w.document.querySelectorAll("button")].find(b=>b.textContent.trim()===name);
  const text=()=>w.document.body.textContent;
  const labelControl=name=>[...w.document.querySelectorAll(".community-account label")].find(l=>l.textContent.trim()===name)?.querySelector("input,select");
  const authFields=()=>{labelControl("Uživatelské jméno").value="FixturePlayer";labelControl("Heslo").value="fixture old password";};
  try {
    const script=w.document.querySelector('script[type="module"]').getAttribute("src");
    const url=new URL(script.replace(/^\//,""),dist);url.searchParams.set("fixture","community-account");
    await import(url);
    (await waitFor(()=>button("Účet a detaily"))).click();
    await waitFor(()=>button("Přihlásit se")&&!button("Přihlásit se").disabled);
    assert.equal(button("Vytvořit účet").disabled,true);
    assert.equal(button("Hraní zatím nedostupné").disabled,true);
    assert.ok(text().includes("Připojení dle adresáře")&&text().includes("Registrace je uzavřená"));
    assert.ok(!calls.some(x=>x.name==="community_account_register"));
    authFields();button("Přihlásit se").click();
    await waitFor(()=>text().includes("Nativní přístup k účtu nedokončil požadavek."));
    assert.ok(!text().includes("secret-token-must-not-display"));
    assert.equal(labelControl("Heslo").value,"","password field cleared on attempted authentication");
    authFields();button("Přihlásit se").click();
    await waitFor(()=>text().includes("FixturePlayer")&&button("Odhlásit se"));
    assert.equal(button("Hraní zatím nedostupné").disabled,true);
    const preference=w.document.querySelector(".community-account select");
    preference.value="Jobs";preference.dispatchEvent(new w.Event("change",{bubbles:true}));
    await waitFor(()=>!button("Uložit preferenci").disabled);
    button("Uložit preferenci").click();
    await waitFor(()=>text().includes("Preference uložena do komunitního účtu."));
    assert.equal(button("Uložit preferenci").disabled,true);
    button("Odhlásit všechna zařízení").click();
    await waitFor(()=>button("Potvrdit odhlášení všech zařízení"));
    assert.ok(!calls.some(x=>x.name==="community_account_logout_all"),"explicit confirmation required");
    button("Potvrdit odhlášení všech zařízení").click();
    await waitFor(()=>text().includes("Všechny relace účtu byly odvolány."));
    registrationOpen=true;button("Obnovit stav").click();
    await waitFor(()=>button("Vytvořit účet")&&!button("Vytvořit účet").disabled);
    authFields();button("Vytvořit účet").click();
    await waitFor(()=>button("Změnit heslo")&&!button("Změnit heslo").disabled);
    button("Změnit heslo").click();
    await waitFor(()=>button("Uložit nové heslo"));
    labelControl("Aktuální heslo").value="fixture old password";
    labelControl("Nové heslo").value="fixture new password";
    labelControl("Potvrdit nové heslo").value="fixture typo password";
    button("Uložit nové heslo").click();
    await waitFor(()=>text().includes("Nová hesla se neshodují."));
    assert.ok(!calls.some(x=>x.name==="community_account_password"));
    labelControl("Potvrdit nové heslo").value="fixture new password";
    button("Uložit nové heslo").click();
    await waitFor(()=>text().includes("Heslo změněno. Všechny relace byly odhlášeny."));
    authFields();button("Přihlásit se").click();
    await waitFor(()=>button("Odhlásit se")&&!button("Odhlásit se").disabled);
    revoked=true;button("Obnovit účet").click();
    await waitFor(()=>text().includes("Relace vypršela nebo byla odvolána."));
    assert.equal(button("Hraní zatím nedostupné").disabled,true);
    assert.equal(w.localStorage.length,0);assert.equal(w.sessionStorage.length,0);
    assert.ok(!calls.some(x=>["lan_play","connect_server","host_server","save_settings"].includes(x.name)));
    assert.ok(calls.filter(x=>x.name.startsWith("community_account")).every(x=>!Object.hasOwn(x.args??{},"token")&&!Object.hasOwn(x.args??{},"origin")));
    button("Zpět na servery").click();
    (await waitFor(()=>button("Nastavení hry"))).click();
    await waitFor(()=>button("OVĚŘIT INSTALACI"));
    assert.ok(text().includes("Snímek je záloha, ne izolace hosta"));
    assert.ok(text().includes("INSTALACE GTA IV"));
    assert.ok(text().includes("INSTALACE A KOMPATIBILITA"));
    assert.ok(text().includes("Vyber instalaci GTA IV a ověř multiplayerový modul."));
    assert.ok(!text().includes("INSTALLATION & COMPATIBILITY"));
    (await waitFor(()=>button("Nastavení"))).click();
    await waitFor(()=>text().includes("PŘEDVOLBY KLIENTA"));
    assert.ok(text().includes("Omezení animací"));
  } finally {
    w.close();
    for(const [name,descriptor] of previous){if(descriptor)Object.defineProperty(globalThis,name,descriptor);else delete globalThis[name];}
  }
});
