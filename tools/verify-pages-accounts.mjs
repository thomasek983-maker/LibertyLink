// SPDX-License-Identifier: GPL-3.0-only
// Local DOM + exact real Node API. This does not certify public DNS/TLS or browser behavior.
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {once} from 'node:events';
import {createRequire} from 'node:module';
import {randomBytes} from 'node:crypto';
import {join,resolve} from 'node:path';
import {pathToFileURL} from 'node:url';
import vm from 'node:vm';
const [backendPath,depsPath]=process.argv.slice(2);
if (!backendPath||!depsPath) throw Error('Usage: node tools/verify-pages-accounts.mjs <trusted backend checkout> <locked launcher dependencies dir>');
const {JSDOM}=createRequire(join(resolve(depsPath),'package.json'))('jsdom');
const {createCommunity}=await import(pathToFileURL(join(resolve(backendPath),'community-server/server.mjs')));
const get=name=>readFile(new URL('../website/'+name,import.meta.url),'utf8');
const [config,html,script]=await Promise.all(['community-config.js','community.html','community.js'].map(get));
const portal='https://thomasek983-maker.github.io',api='https://144.24.204.196',pagePath='/LibertyLink/community.html';
for(const [url,want] of [[portal+pagePath,api],[portal+'/other/community.html',''],['https://not-approved.invalid'+pagePath,''],['http://localhost/community.html','']]){
  const realm={window:{},location:new URL(url)};vm.runInNewContext(config,realm);assert.equal(realm.window.LIBERTYLINK_COMMUNITY_API_ORIGIN,want);
}
const admin=randomBytes(32).toString('base64url'),pw=randomBytes(24).toString('hex');
const name='PagesTest';const server=createCommunity({adminKey:admin,publicOrigin:portal,proxy:true,registrationLocked:false});
server.listen(0,'127.0.0.1');await once(server,'listening');
const src='http://127.0.0.1:'+server.address().port;
const dom=new JSDOM(html,{url:portal+pagePath,runScripts:'outside-only'});
try{
 const win=dom.window,$=s=>win.document.querySelector(s);
 Object.assign(win,{AbortSignal,TextDecoder,TextEncoder});
 const ready=async cb=>{for(let i=0;i<500;i++){if(cb())return;await new Promise(r=>setTimeout(r,10));}throw Error('DOM state timeout');};
 const settings=async open=>{
  const r=await fetch(src+'/v1/admin/settings',{method:'PATCH',headers:{'X-Real-IP':'127.0.0.1','content-type':'application/json',authorization:'Bearer '+admin},body:JSON.stringify({allowRegistration:open})});assert.equal(r.status,200);assert.equal((await r.json()).allowRegistration,open);
 };
 const pre=async (origin,path,method,names=[])=>fetch(src+path,{method:'OPTIONS',headers:{Origin:origin,'X-Real-IP':'192.0.2.17','Access-Control-Request-Method':method,'Access-Control-Request-Headers':names.join(',')}});
 const foreign=await pre('https://unrelated.invalid','/v1/accounts','POST',['content-type']);assert.equal(foreign.status,403);assert.equal(foreign.headers.get('access-control-allow-origin'),null);
 let blockPrivateCache=false; const paths=[];
 win.fetch=async (url,options)=>{
  const u=new URL(url);assert.equal(u.origin,api);assert.equal(options.credentials,'omit');assert.equal(options.redirect,'error');assert.equal(options.referrerPolicy,'no-referrer');assert.equal(options.cache,'no-store');
  const h=new Headers(options.headers), names=[...h.keys()];
  if(names.length||options.method==='PATCH'){
   const p=await pre(portal,u.pathname,options.method,names);assert.equal(p.status,204);assert.equal(p.headers.get('access-control-allow-origin'),portal);
   for(const name of names)assert.ok(p.headers.get('access-control-allow-headers').toLowerCase().split(',').map(x=>x.trim()).includes(name));
   assert.ok(p.headers.get('access-control-allow-methods').split(',').map(x=>x.trim()).includes(options.method));
  }
  paths.push([options.method,u.pathname]);h.set('origin',portal);h.set('x-real-ip','192.0.2.17');
  const r=await fetch(src+u.pathname,{...options,headers:h});assert.equal(r.headers.get('access-control-allow-origin'),portal);
  if(blockPrivateCache&&u.pathname==='/v1/me')return new Response(await r.text(),{status:r.status,headers:{'content-type':'application/json','cache-control':'public'}});
  return r;
 };
 win.eval(config);win.eval(script);
 await ready(()=>!$('[value=login]').disabled);assert.ok($('[value=register]').disabled);assert.ok($('#local-admin').hidden);
 await settings(true);$('[data-refresh]').click();await ready(()=>!$('[value=register]').disabled);
 const submit=(form,button)=>form.dispatchEvent(new win.SubmitEvent('submit',{bubbles:true,cancelable:true,submitter:button}));
 const sign=async action=>{const f=$('#account-form');f.elements.username.value=name;f.elements.password.value=pw;submit(f,$('[value='+action+']'));};
 await sign('register');await ready(()=>!$('#account-user').hidden);assert.equal($('#account-name').textContent,name);assert.equal($('#account-form').elements.password.value,'');
 $('[data-logout]').click();await ready(()=>!$('[value=login]').disabled);
 await settings(false);$('[data-refresh]').click();await ready(()=>!$('[value=login]').disabled&&$('[value=register]').disabled);
 await sign('login');await ready(()=>!$('#account-user').hidden);assert.equal($('#account-name').textContent,name);
 $('#preference-form').elements.preferredMode.value='Jobs';submit($('#preference-form'),$('#preference-form button'));await ready(()=>$('#account-status').textContent.includes('Preference saved'));
 $('[data-logout-all]').click();await ready(()=>!$('[value=login]').disabled);assert.ok($('#account-user').hidden);
 blockPrivateCache=true;await sign('login');await ready(()=>!$('[value=login]').disabled);assert.ok($('#account-user').hidden);
 assert.ok(paths.some(x=>x[0]==='POST'&&x[1]==='/v1/accounts'));assert.ok(paths.some(x=>x[0]==='PATCH'&&x[1]==='/v1/me'));
 assert.equal(win.localStorage.length,0);assert.equal(win.sessionStorage.length,0);
 console.log('PASS canonical page only; foreign origin denied; preflight + actual CORS headers; real disposable signup/profile/login/preference/logout-all; closed signup preserves login; cached profile rejected; in-memory session only.');
}finally{dom.window.close();server.closeAllConnections();server.close();}
