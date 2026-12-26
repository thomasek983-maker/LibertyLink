// SPDX-License-Identifier: GPL-3.0-only
// Explicit combined UI+recovery backend rehearsal. Run after the backend
// candidate is integrated; uses an in-memory database and loopback Node
// listener, not real credentials, production HTTPS, or browser TLS.
import test from 'node:test';
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {readFile} from 'node:fs/promises';
import {randomBytes} from 'node:crypto';
import {JSDOM} from 'jsdom';
import {createCommunity} from '../../../community-server/server.mjs';
const html=await readFile(new URL('../../../website/community.html',import.meta.url),'utf8');
const script=await readFile(new URL('../../../website/community.js',import.meta.url),'utf8');
const portal='https://portal.fixture.invalid',api='https://api.fixture.invalid';
async function waitFor(fn){for(let i=0;i<250;i++){if(fn())return;await new Promise(r=>setTimeout(r,15));}assert.fail('Portal state did not settle');}

test('actual enabled Node recovery API + website receipt/reset/revoke lifecycle',async t=>{
  const adminKey=randomBytes(32).toString('base64url');
  const username='RecoveryFixture',password=randomBytes(24).toString('base64url');
  const newPassword=randomBytes(24).toString('base64url'),thirdPassword=randomBytes(24).toString('base64url');
  const server=createCommunity({adminKey,proxy:true,publicOrigin:portal,recoveryEnabled:true});
  server.listen(0,'127.0.0.1');await once(server,'listening');
  t.after(()=>{server.closeAllConnections();server.close();});
  const local='http://127.0.0.1:'+server.address().port;
  const direct=(path,{method='GET',body,bearer,ip='192.0.2.11'}={})=>fetch(local+path,{method,headers:{
    'X-Real-IP':ip,...(body===undefined?{}:{'content-type':'application/json'}),...(bearer?{Authorization:'Bearer '+bearer}:{})
  },body:body===undefined?undefined:JSON.stringify(body)});
  const cap=await direct('/v1/recovery');
  assert.equal(cap.status,200,'the combined test requires the explicit recovery backend candidate');
  assert.deepEqual(await cap.json(),{enabled:true});
  assert.equal((await direct('/v1/admin/settings',{method:'PATCH',body:{allowRegistration:true},bearer:adminKey,ip:'127.0.0.1'})).status,200);
  const d=new JSDOM(html,{url:portal+'/community.html',runScripts:'outside-only',pretendToBeVisual:true});
  t.after(()=>d.window.close());const w=d.window,$=s=>w.document.querySelector(s);
  w.LIBERTYLINK_COMMUNITY_API_ORIGIN=api;w.AbortSignal=AbortSignal;w.TextDecoder=TextDecoder;w.TextEncoder=TextEncoder;
  w.fetch=async (url,options)=>{
    const u=new URL(url);assert.equal(u.origin,api);assert.equal(u.search,'');
    const headers=new Headers(options.headers);headers.set('Origin',portal);headers.set('X-Real-IP','192.0.2.10');
    if(u.pathname==='/v1/recovery/reset'||u.pathname==='/v1/recovery')assert.equal(headers.has('Authorization'),false);
    const response=await fetch(local+u.pathname,{...options,headers});
    assert.equal(response.headers.get('access-control-allow-origin'),portal);
    if(u.pathname.startsWith('/v1/recovery')&&response.ok)assert.equal(response.headers.get('cache-control'),'no-store');
    return response;
  };
  w.eval(script);
  const submit=(form,button)=>form.dispatchEvent(new w.SubmitEvent('submit',{bubbles:true,cancelable:true,submitter:button}));
  const account=$('#account-form'),manage=$('#recovery-manage-form'),reset=$('#recovery-reset-form');
  const accountAction=(pass,action)=>{
    account.elements.username.value=username;account.elements.password.value=pass;submit(account,account.querySelector('[value='+action+']'));
  };
  const manageAction=(pass,action)=>{
    manage.elements.currentPassword.value=pass;manage.elements.confirm.checked=true;submit(manage,manage.querySelector('[value='+action+']'));
  };
  const resetAction=(saved,pass)=>{
    reset.elements.username.value=username;reset.elements.recoveryCode.value=saved;reset.elements.newPassword.value=pass;reset.elements.confirmPassword.value=pass;
    submit(reset,reset.querySelector('button'));
  };
  const clear=()=>{
    assert.equal($('#recovery-receipt').hidden,true);assert.equal($('#recovery-code').textContent,'');
    assert.equal(manage.elements.currentPassword.value,'');assert.equal(reset.elements.recoveryCode.value,'');
    assert.equal(reset.elements.newPassword.value,'');assert.equal(reset.elements.confirmPassword.value,'');
    assert.equal(w.localStorage.length,0);assert.equal(w.sessionStorage.length,0);
  };
  await waitFor(()=>!$('[value=register]').disabled&&!$('#recovery-reset').hidden);
  accountAction(password,'register');await waitFor(()=>!$('#recovery-manage').hidden&&!manage.elements.currentPassword.disabled);
  const other=await (await direct('/v1/login',{method:'POST',body:{username,password}})).json();
  assert.equal(other.account.username,username);assert.equal(typeof other.token,'string');
  $('#recovery-manage').open=true;await new Promise(r=>setTimeout(r,20));
  manageAction(password,'generate');await waitFor(()=>!$('#recovery-receipt').hidden);
  const saved=$('#recovery-code').textContent;assert.equal(saved.length,43);
  assert.ok(!w.document.documentElement.outerHTML.includes(other.token));
  $('[data-logout]').click();clear();
  await waitFor(()=>!$('#recovery-reset').hidden&&!$('[value=login]').disabled);
  $('#recovery-reset').open=true;await new Promise(r=>setTimeout(r,20));
  resetAction(saved,newPassword);await waitFor(()=>$('#account-status').textContent.includes('Sign in with your new'));
  clear();assert.equal($('#account-user').hidden,true);
  // Recovery revokes the other device's bearer and consumes the code.
  assert.equal((await direct('/v1/me',{bearer:other.token})).status,401);
  assert.equal((await direct('/v1/login',{method:'POST',body:{username,password}})).status,401);
  const after=await (await direct('/v1/login',{method:'POST',body:{username,password:newPassword}})).json();
  assert.equal(after.account.id,other.account.id);
  resetAction(saved,thirdPassword);await waitFor(()=>$('#recovery-reset-status').textContent.includes('Recovery denied'));
  clear();accountAction(newPassword,'login');
  await waitFor(()=>!$('#recovery-manage').hidden&&!manage.elements.currentPassword.disabled);
  $('#recovery-manage').open=true;await new Promise(r=>setTimeout(r,20));
  manageAction(newPassword,'generate');await waitFor(()=>!$('#recovery-receipt').hidden);
  const revoked=$('#recovery-code').textContent;assert.equal(revoked.length,43);assert.notEqual(revoked,saved);
  manageAction(newPassword,'revoke');clear();await waitFor(()=>$('#recovery-manage-status').textContent.includes('revoked'));
  $('[data-logout]').click();await waitFor(()=>!$('#recovery-reset').hidden&&!$('[value=login]').disabled);
  $('#recovery-reset').open=true;await new Promise(r=>setTimeout(r,20));
  resetAction(revoked,thirdPassword);await waitFor(()=>$('#recovery-reset-status').textContent.includes('Recovery denied'));
  clear();assert.ok(!w.document.documentElement.outerHTML.includes(saved)&&!w.document.documentElement.outerHTML.includes(revoked));
});
