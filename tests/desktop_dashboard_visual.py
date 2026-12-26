#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Render the actual built Tauri React frontend using synthetic IPC responses.

Browser visual preview, not a WebView2 window or actual GTA gameplay.
Requires the app's built dist served on 127.0.0.1:18744 and Playwright Chromium.
"""
from pathlib import Path
from playwright.sync_api import sync_playwright,expect

INIT=r"""
(() => {
  const calls=[];
  window.__llPreviewCalls=calls;window.__llInstallState="current";window.__llHostRunning=false;
  const relay=()=>window.__llHostRunning?{running:true,pid:1001,endpoint:"192.168.10.2:28000",name:"Local Friends"}:{running:false,pid:null,endpoint:null};
  window.__TAURI_INTERNALS__={invoke:async(name,args)=>{
    calls.push(name);
    switch(name){
      case "load_settings": return {language:"en",reducedMotion:true,gamePath:"C:\\Fixture\\GTAIV",host:"192.168.10.3",port:27890,bindIp:"192.168.10.2",nickname:"FixturePlayer"};
      case "runtime_info": return {os:"windows",arch:"x64",version:"0.5.0-dev",protocol:"LLN3"};
      case "lan_bridge_available": return true;
      case "poll_lan_bridge": return {active:false,messages:[],server:relay()};
      case "list_interfaces": return [{name:"Synthetic LAN adapter",ip:"192.168.10.2"}];
      case "server_status": return relay();
      case "discover_servers": return [{ip:"192.168.10.3",port:27890,players:1,cap:4,pingMs:8,name:"Broker Friends"},{ip:"192.168.10.4",port:27890,players:4,cap:4,pingMs:12,name:"Full Liberty LAN"},{ip:"192.168.10.5",port:27890,players:2,cap:4,pingMs:28}];
      case "save_settings": return args.settings;
      case "game_status": return {state:window.__llInstallState,gameDetected:window.__llInstallState==="current",executableExists:true,multiplayerInstalled:window.__llInstallState==="current",details:window.__llInstallState==="current"?"Exact current fixture module verified.":"Fixture install cannot be safely verified."};
      case "community_account_me": return {kind:"signedOut"};
      case "community_directory": return {registrationOpen:false,servers:[{id:"official-community",name:"LibertyLink Community",description:"Synthetic directory preview",mode:"Freeroam",persistent:true,campaign:false,equalPlayerAccess:true,playerOperators:false,privilegedTrainer:false,plannedActivities:["Jobs","Apartments","Garages","Racing","Minigames"],maxPlayers:4,online:false,players:null,joinable:false,reason:"Public entry is closed"}]};
      default: throw Error("Unexpected preview IPC "+name);
    }
  }};
})();
"""
OUT=Path('desktop-dashboard-visual')
OUT.mkdir(exist_ok=True)
URL='http://127.0.0.1:18744/'

def badge(page):
    page.evaluate("""() => {let badge=document.createElement('span');badge.textContent='SYNTHETIC FRONTEND PREVIEW · NO GAME';Object.assign(badge.style,{position:'fixed',right:'0',top:'0',zIndex:'9999',background:'#ffc45c',color:'#151515',padding:'4px 8px',font:'bold 10px sans-serif'});document.body.appendChild(badge)}""")

def make_page(browser,width,height,language="en"):
    page=browser.new_page(viewport={'width':width,'height':height},reduced_motion='reduce')
    page.add_init_script(INIT.replace('language:"en"', 'language:"cs"') if language == "cs" else INIT)
    # No account network or external font request required for the fixture.
    page.route('https://**/*',lambda route:route.abort())
    page.goto(URL,wait_until='domcontentloaded')
    expect(page.locator('.server-row')).to_have_count(3,timeout=10000)
    expect(page.get_by_text('Broker Friends',exact=True)).to_be_visible()
    expect(page.get_by_role('button',name='HRÁT / PŘIPOJIT LAN' if language=='cs' else 'PLAY / JOIN LAN')).to_be_enabled()
    expect(page.get_by_role('button',name='KOMUNITA UZAMČENA' if language=='cs' else 'COMMUNITY LOCKED')).to_be_disabled()
    expect(page.locator('.server-row-full')).to_be_disabled()
    assert page.evaluate('document.documentElement.scrollWidth <= innerWidth+1')
    page.evaluate('document.fonts.ready')
    page.wait_for_function('getComputedStyle(document.querySelector(".page-wrap")).opacity==="1"')
    badge(page)
    return page

with sync_playwright() as p:
    browser=p.chromium.launch(headless=True)
    desktop=make_page(browser,1440,940)
    desktop.screenshot(path=str(OUT/'server-browser-en.png'))
    desktop.locator('.server-row:not(.server-row-full)').first.click()
    desktop.get_by_role('button',name='REFRESH',exact=True).click()
    expect(desktop.get_by_role('button',name='USE DIRECT ADDRESS')).to_be_visible(timeout=5000)
    expect(desktop.get_by_role('button',name='PLAY / JOIN LAN')).to_be_disabled()
    desktop.locator('.server-row:not(.server-row-full)').first.click()
    expect(desktop.get_by_role('button',name='PLAY / JOIN LAN')).to_be_enabled()
    desktop.get_by_role('button',name='Host LAN',exact=True).click()
    expect(desktop.get_by_role('dialog')).to_be_visible()
    expect(desktop.get_by_role('dialog')).to_contain_text('Host permissions · F10')
    desktop.wait_for_function('getComputedStyle(document.querySelector(".host-modal")).opacity==="1"')
    desktop.screenshot(path=str(OUT/'host-en.png'))
    desktop.get_by_role('button',name='CANCEL',exact=True).click()
    desktop.get_by_role('button',name='Game Setup',exact=True).click()
    expect(desktop.get_by_role('button',name='VERIFY INSTALLATION')).to_be_visible()
    desktop.evaluate('window.__llInstallState="repairRequired"')
    desktop.get_by_role('button',name='VERIFY INSTALLATION').click()
    expect(desktop.get_by_text('REPAIR REQUIRED',exact=True).first).to_be_visible()
    expect(desktop.get_by_role('button',name='INSTALL MODULE')).to_be_disabled()
    desktop.screenshot(path=str(OUT/'game-setup-damaged-en.png'))
    active=make_page(browser,1440,1080)
    active.evaluate('window.__llHostRunning=true')
    expect(active.get_by_text('YOUR LAN SERVER',exact=True)).to_be_visible(timeout=5000)
    expect(active.locator('input[readonly]')).to_have_value('192.168.10.2:28000')
    expect(active.get_by_text('Local Friends',exact=True)).to_be_visible()
    active.get_by_role('button',name='Use address',exact=True).click()
    expect(active.get_by_placeholder('192.168.1.10')).to_have_value('192.168.10.2')
    active.screenshot(path=str(OUT/'active-local-relay-en.png'),full_page=True)
    compact=make_page(browser,1080,700)
    for size,page in [((1080,700),compact),((1044,788),make_page(browser,1044,788))]:
        primary=page.get_by_role('button',name='PLAY / JOIN LAN')
        box=primary.bounding_box()
        assert box and 0<=box['y'] and box['y']+box['height']<=size[1], 'Primary Join must be visible without scrolling at compact Windows sizes'
        page.screenshot(path=str(OUT/('server-browser-compact-en.png' if size[0]==1080 else 'server-browser-1044-en.png')))
    czech=make_page(browser,1280,920,"cs")
    czech.get_by_role("button",name="Nastavení hry",exact=True).click()
    expect(czech.get_by_role("button",name="OVĚŘIT INSTALACI")).to_be_visible()
    expect(czech.get_by_text("Snímek je záloha, ne izolace hosta",exact=False)).to_be_visible()
    czech.wait_for_function('getComputedStyle(document.querySelector(".page-wrap")).opacity==="1"')
    czech.screenshot(path=str(OUT/"game-setup-cs.png"))
    for page in (desktop,compact,active,czech):
        assert page.evaluate('window.__llPreviewCalls.every(c=>!["lan_play","lan_install","host_server"].includes(c))')
    browser.close()
print('PASS actual built frontend server list, full-row and stale selection, host/repair UX, desktop and compact screenshots. No game.')
