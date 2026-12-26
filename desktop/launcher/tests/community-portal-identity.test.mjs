// SPDX-License-Identifier: GPL-3.0-only
// Real portal script/DOM + disposable real Node account API. Browser Origin
// is injected into the loopback fixture; this is not browser TLS acceptance.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {once} from 'node:events';
import {JSDOM} from 'jsdom';
import {createCommunity} from '../../../community-server/server.mjs';
const html=await readFile(new URL('../../../website/community.html',import.meta.url),'utf8');
const script=await readFile(new URL('../../../website/community.js',import.meta.url),'utf8');
const portal='https://portal.example',api='https://api.example';
const fixtureKey='local-portal-test-secret-not-for-production-123';
const creds={username:'PortalFixture',password:'unique local fixture passphrase'};
async function waitFor(fn){for(let i=0;i<200;i++){if(fn())return;await new Promise(r=>setTimeout(r,15));}assert.fail('Portal state did not settle');}
function dom(origin){
  const d=new JSDOM(html,{url:portal+'/community.html',runScripts:'outside-only'});
  d.window.LIBERTYLINK_COMMUNITY_API_ORIGIN=origin;d.window.AbortSignal=AbortSignal;d.window.TextDecoder=TextDecoder;d.window.TextEncoder=TextEncoder;
  return d;
}
const world={id:'official-community',name:'Fixture community',description:'Synthetic listing',mode:'Freeroam',persistent:true,campaign:false,equalPlayerAccess:true,playerOperators:false,privilegedTrainer:false,plannedActivities:['Jobs','Apartments','Garages','Racing','Minigames'],maxPlayers:4,online:true,players:1,joinable:false,reason:'Entry closed'};
test('portal treats an unconfigured endpoint as not verified, not falsely offline',()=>{
  const d=dom('');try{d.window.fetch=()=>{throw new Error('unexpected network')};d.window.eval(script);
    assert.match(d.window.document.querySelector('#server-results').textContent,/NOT VERIFIED/);
    assert.equal(d.window.document.querySelector('[value=login]').disabled,true);
    assert.equal(d.window.document.querySelector('[value=register]').disabled,true);
  }finally{d.window.close();}
});
test('portal verified identity and preference share the native account; invalid directory fails closed without logout',async t=>{
  const server=createCommunity({adminKey:fixtureKey,proxy:true,publicOrigin:portal});server.listen(0,'127.0.0.1');await once(server,'listening');
  t.after(()=>{server.closeAllConnections();server.close();});
  const local='http://127.0.0.1:'+server.address().port;
  const direct=(path,{method='GET',body,bearer,ip='192.0.2.11'}={})=>fetch(local+path,{method,headers:{'X-Real-IP':ip,...(body===undefined?{}:{'content-type':'application/json'}),...(bearer?{Authorization:'Bearer '+bearer}:{})},body:body===undefined?undefined:JSON.stringify(body)});
  const d=dom(api);t.after(()=>d.window.close());const w=d.window,$=s=>w.document.querySelector(s);
  let bad=false;const calls=[],webTokens=new Set();
  w.fetch=async (url,options)=>{
    const u=new URL(url);assert.equal(u.origin,api);assert.equal(options.credentials,'omit');assert.equal(options.redirect,'error');
    const headers=new Headers(options.headers);headers.set('Origin',portal);headers.set('X-Real-IP','192.0.2.10');
    calls.push({path:u.pathname,auth:headers.has('Authorization')});
    if(headers.has('Authorization'))webTokens.add(headers.get('Authorization').slice(7));
    if(u.pathname==='/v1/servers'){
      assert.equal(headers.has('Authorization'),false);
      return new Response(JSON.stringify({servers:[bad?{...world,playerOperators:true}:world]}),{headers:{'content-type':'application/json'}});
    }
    return fetch(local+u.pathname,{...options,headers});
  };
  w.eval(script);
  await waitFor(()=>!$('[value=login]').disabled);
  assert.equal($('[value=register]').disabled,true);
  assert.match($('#server-results').textContent,/ONLINE · ENTRY CLOSED/);
  assert.equal((await direct('/v1/admin/settings',{method:'PATCH',bearer:fixtureKey,body:{allowRegistration:true},ip:'127.0.0.1'})).status,200);
  $('[data-refresh]').click();await waitFor(()=>!$('[value=register]').disabled);
  const accountForm=$('#account-form');accountForm.elements.username.value=creds.username;accountForm.elements.password.value=creds.password;
  accountForm.dispatchEvent(new w.SubmitEvent('submit',{bubbles:true,cancelable:true,submitter:$('[value=register]')}));
  await waitFor(()=>!$('#account-user').hidden);
  assert.equal($('#account-name').textContent,creds.username);
  assert.equal(accountForm.elements.password.value,'');
  assert.ok(calls.some(c=>c.path==='/v1/me'&&c.auth));
  const native=await (await direct('/v1/login',{method:'POST',body:creds})).json();assert.equal(native.account.username,creds.username);
  const preference=$('#preference-form');preference.elements.preferredMode.value='Jobs';preference.dispatchEvent(new w.SubmitEvent('submit',{bubbles:true,cancelable:true}));
  await waitFor(()=>$('#account-status').textContent.includes('Preference saved'));
  assert.equal((await (await direct('/v1/me',{bearer:native.token})).json()).preferredMode,'Jobs');
  assert.equal(webTokens.size,1);for(const token of webTokens)assert.ok(!w.document.documentElement.outerHTML.includes(token));
  assert.ok(!w.document.documentElement.outerHTML.includes(native.token));assert.equal(w.localStorage.length,0);assert.equal(w.sessionStorage.length,0);
  bad=true;$('[data-refresh]').click();await waitFor(()=>$('#server-status').textContent.includes('Could not verify'));
  assert.equal($('#account-user').hidden,false);assert.equal(preference.elements.preferredMode.disabled,true);
  bad=false;$('[data-refresh]').click();await waitFor(()=>!preference.elements.preferredMode.disabled);
  $('[data-logout-all]').click();await waitFor(()=>$('#account-user').hidden);
  assert.equal((await direct('/v1/me',{bearer:native.token})).status,401);
  // The newer public design must retain password rotation and all-device logout.
  accountForm.elements.username.value=creds.username;accountForm.elements.password.value=creds.password;
  accountForm.dispatchEvent(new w.SubmitEvent('submit',{bubbles:true,cancelable:true,submitter:$('[value=login]')}));
  await waitFor(()=>!$('#account-user').hidden);
  const oldNative=await (await direct('/v1/login',{method:'POST',body:creds})).json();
  const nextPassword='new isolated portal fixture password';
  const passwordForm=$('#password-form');passwordForm.elements.currentPassword.value=creds.password;passwordForm.elements.newPassword.value=nextPassword;
  passwordForm.dispatchEvent(new w.SubmitEvent('submit',{bubbles:true,cancelable:true}));
  await waitFor(()=>$('#account-user').hidden);
  assert.equal((await direct('/v1/me',{bearer:oldNative.token})).status,401);
  assert.equal((await direct('/v1/login',{method:'POST',body:creds})).status,401);
  const fresh=await (await direct('/v1/login',{method:'POST',body:{...creds,password:nextPassword}})).json();
  assert.equal(fresh.account.id,native.account.id);assert.equal(fresh.preferredMode,'Jobs');
  accountForm.elements.username.value=creds.username;accountForm.elements.password.value=nextPassword;
  accountForm.dispatchEvent(new w.SubmitEvent('submit',{bubbles:true,cancelable:true,submitter:$('[value=login]')}));
  await waitFor(()=>!$('#account-user').hidden);
  // Invalid password input is cleared and never leaves the browser.
  const beforeInvalid=calls.length;
  passwordForm.elements.currentPassword.value=nextPassword;
  passwordForm.elements.newPassword.value='this is too long '+('x'.repeat(140));
  passwordForm.dispatchEvent(new w.SubmitEvent('submit',{bubbles:true,cancelable:true}));
  await waitFor(()=>passwordForm.elements.newPassword.value==='');
  assert.equal(calls.length,beforeInvalid);
  // A locally expired bearer must not be used by any mutation even if the
  // disposable real server's clock has not advanced.
  w.Date.now=()=>Date.now()+604801000;
  const beforeExpiry=calls.length;
  preference.elements.preferredMode.value='Racing';
  preference.dispatchEvent(new w.SubmitEvent('submit',{bubbles:true,cancelable:true}));
  passwordForm.elements.currentPassword.value=nextPassword;passwordForm.elements.newPassword.value='another isolated fixture password';
  passwordForm.dispatchEvent(new w.SubmitEvent('submit',{bubbles:true,cancelable:true}));
  $('[data-logout-all]').dispatchEvent(new w.MouseEvent('click',{bubbles:true}));
  await new Promise(resolve=>setTimeout(resolve,30));
  assert.equal(calls.length,beforeExpiry,"expired session must not send account mutations");
  assert.equal(preference.elements.preferredMode.disabled,true);
  assert.equal(passwordForm.elements.currentPassword.value,'');
  assert.ok(calls.filter(c=>c.path==='/v1/servers'||c.path==='/health'||c.path==='/v1/accounts').every(c=>!c.auth));
});
