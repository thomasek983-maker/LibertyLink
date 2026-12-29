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

// Separate Node test process: do not re-import a second production React
// root into the first fixture's torn-down DOM and global hooks.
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
  let active=false, installComplete=false, hosting=false, holdOldStatus=false, releaseOldStatus=null;
  const originalPath="C:\\Games\\GTAIV", unsupportedPath="C:\\Games\\Unsupported";
  const folderSelections=[unsupportedPath,originalPath];
  const invokeFixture=async(name,args)=>{
    calls.push({name,args});
    switch(name){
      case "load_settings": return {language:"en",reducedMotion:true,gamePath:"C:\\Games\\GTAIV",host:"192.168.10.3",port:27890,bindIp:"192.168.10.2",nickname:"Player"};
      case "runtime_info": return {os:"windows",arch:"x64"};
      case "lan_bridge_available": return true;
      case "poll_lan_bridge": return {active,messages:[],server:{running:hosting,pid:hosting?123:null}};
      case "list_interfaces": return [{name:"Test adapter",ip:"192.168.10.2"}];
      case "server_status": return {running:hosting,pid:hosting?123:null};
      case "host_server": hosting=true;return {pid:123,endpoint:"192.168.10.2:27890",rulesEnforced:false};
      case "stop_server": hosting=false;return null;
      case "discover_servers": return [{ip:"192.168.10.3",port:27890,players:1,cap:4,pingMs:5}];
      case "save_settings": return null;
      case "choose_game_folder": return folderSelections.shift() ?? null;
      case "game_status":
        if(args.gamePath===unsupportedPath)return {state:"unsupportedGame",gameDetected:false,executableExists:true,multiplayerInstalled:false,details:"Unsupported fixture executable"};
        if(holdOldStatus){holdOldStatus=false;return new Promise(resolve=>{releaseOldStatus=()=>resolve({state:"current",gameDetected:true,executableExists:true,multiplayerInstalled:true,details:"Stale old result"});});}
        return {state:installComplete?"current":"installRequired",gameDetected:true,executableExists:true,multiplayerInstalled:installComplete,details:"Test fixture"};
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
    await import(new URL(script.replace(/^\//,""),dist));
    await waitFor(()=>w.document.querySelector(".server-browser-layout .server-row") && button("PLAY / JOIN LAN")  );
    assert.equal(button("PLAY / JOIN LAN").disabled,true,"install required cannot play");
    assert.equal((await waitFor(()=>button("COMMUNITY BETA"))).disabled,false,"integrated bridge exposes beta details, not a game launch");
    assert.ok(!calls.some(x=>x.name==="community_preview_join"),"navigation never initiates preview admission");
    assert.ok(calls.some(x=>x.name==="game_status" && x.args.gamePath==="C:\\Games\\GTAIV"),"startup checks the loaded path, not blank defaults");
    assert.ok(calls.some(x=>x.name==="discover_servers" && x.args.target==="192.168.10.3"),"startup discovers the saved target");
    button("COMMUNITY BETA").click();
    await waitFor(()=>button("Gameplay not available yet"));
    assert.equal(button("Gameplay not available yet").disabled,true);
    await waitFor(()=>button("Sign in")&&!button("Sign in").disabled);
    assert.equal(button("JOIN COMMUNITY BETA"),undefined,"signed-out account must not offer a game entry");
    assert.ok(!calls.some(x=>x.name==="community_preview_join"),"beta navigation and signed-out account never invoke native entry");
    assert.ok(!calls.some(x=>x.name==="lan_play"));
    button("Back to servers").click();
    (await waitFor(()=>button("Game Setup"))).click();
    // A delayed verified response for the old folder must never certify a
    // newly selected unsupported folder. Status is tied to exact path.
    holdOldStatus=true;(await waitFor(()=>button("VERIFY INSTALLATION"))).click();await waitFor(()=>releaseOldStatus);
    button("BROWSE FOLDER").click();await waitFor(()=>w.document.body.textContent.includes("Unsupported fixture executable"));
    assert.equal(button("INSTALL MODULE").disabled,true);
    releaseOldStatus();await timeout(50);assert.equal(button("INSTALL MODULE").disabled,true);assert.ok(!w.document.body.textContent.includes("Stale old result"));
    button("Servers").click();assert.equal((await waitFor(()=>button("PLAY / JOIN LAN"))).disabled,true);
    button("Game Setup").click();(await waitFor(()=>button("BROWSE FOLDER"))).click();await waitFor(()=>button("INSTALL MODULE")&&!button("INSTALL MODULE").disabled);
    const install=await waitFor(()=>button("INSTALL MODULE"));
    assert.equal(install.disabled,false);
    install.click();
    await waitFor(()=>calls.some(x=>x.name==="lan_install"));
    assert.deepEqual(calls.find(x=>x.name==="lan_install").args,{gamePath:originalPath});
    await waitFor(()=>w.document.body.textContent.includes("CURRENT · VERIFIED"));
    button("Servers").click();
    (await waitFor(()=>w.document.querySelector(".server-row"))).click();
    const worldToggle=()=>w.document.querySelector('button[aria-label="Shared world (test)"]');
    assert.equal((await waitFor(worldToggle)).getAttribute("aria-pressed"),"true","default remains enabled");
    worldToggle().click();
    await waitFor(()=>worldToggle()?.getAttribute("aria-pressed")==="false");
    button("Settings").click();
    assert.equal((await waitFor(worldToggle)).getAttribute("aria-pressed"),"false","same preference in Settings");
    button("Servers").click();
    assert.equal((await waitFor(worldToggle)).getAttribute("aria-pressed"),"false","saved choice survives page return");
    await waitFor(()=>calls.some(x=>x.name==="save_settings" && x.args.settings.sharedWorldTest===false));
    const play=await waitFor(()=>button("PLAY / JOIN LAN")&&!button("PLAY / JOIN LAN").disabled&&button("PLAY / JOIN LAN"));
    assert.ok(!calls.some(x=>x.name==="lan_play"),"selection is not a launch");
    assert.equal(play.disabled,false);
    play.click();
    await waitFor(()=>calls.some(x=>x.name==="lan_play"));
    assert.deepEqual(calls.find(x=>x.name==="lan_play").args,
      {gamePath:"C:\\Games\\GTAIV",host:"192.168.10.3",port:27890,nickname:"Player",bindIp:"192.168.10.2",language:"en",sharedWorld:false});
    await waitFor(()=>button("GAME STARTING / ACTIVE"));
    assert.equal(button("GAME STARTING / ACTIVE").disabled,true);
    assert.equal(worldToggle().disabled,true,"active launch locks the next-start preference");
    assert.ok(!calls.some(x=>x.name==="connect_server"));
    assert.ok(!calls.some(x=>x.name==="community_preview_join"),"LAN actions never invoke Community entry");
  } finally {
    // Release the deliberately held mock response if an assertion interrupted it.
    releaseOldStatus?.();
    try { await settleFixture(); } finally {
      w.close();
      for(const [name,descriptor] of previous){if(descriptor)Object.defineProperty(globalThis,name,descriptor);else delete globalThis[name];}
    }
  }
});
