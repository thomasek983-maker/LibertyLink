// SPDX-License-Identifier: GPL-3.0-only
// Actual portal HTML/script and synthetic, allowlisted, bounded API replies.
// No real credentials, network, hosted API, or browser TLS claim.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {JSDOM} from 'jsdom';
const html=await readFile(new URL('../../../website/community.html',import.meta.url),'utf8');
const script=await readFile(new URL('../../../website/community.js',import.meta.url),'utf8');
const app=await readFile(new URL('../../../website/app.js',import.meta.url),'utf8');
const api='https://api.fixture.invalid',portal='https://portal.fixture.invalid';
const account={id:'a'.repeat(32),username:'FixturePlayer'};
const token='B'.repeat(42)+'E',code='A'.repeat(43),nextCode='C'.repeat(42)+'I';
const password='isolated fixture password',newPassword='another isolated fixture password';
const world={id:'official-community',name:'Fixture community',description:'Synthetic listing',mode:'Freeroam',persistent:true,campaign:false,equalPlayerAccess:true,playerOperators:false,privilegedTrainer:false,plannedActivities:['Jobs','Apartments','Garages','Racing','Minigames'],maxPlayers:4,online:false,players:null,joinable:false,reason:'Entry closed'};
const tick=()=>new Promise(resolve=>setTimeout(resolve,10));
async function waitFor(fn){for(let i=0;i<200;i++){if(fn())return;await tick();}assert.fail('Portal state did not settle');}
const json=(value,status=200)=>new Response(JSON.stringify(value),{status,headers:{'content-type':'application/json','cache-control':'no-store'}});
function fixture(t,{origin=api,cap={enabled:true},badDirectory=false,page=portal,language='en'}={}){
  const d=new JSDOM(html,{url:page+'/community.html',runScripts:'outside-only',pretendToBeVisual:true});
  t.after(()=>d.window.close());
  const w=d.window,$=s=>w.document.querySelector(s),calls=[],copies=[],timers=new Map();
  let capability=cap,invalidDirectory=badDirectory,generateReply={recoveryCode:code},revokeReply={revoked:true},resetReply={signedOut:true},generationWait=null,resetWait=null;
  w.LIBERTYLINK_COMMUNITY_API_ORIGIN=origin;w.AbortSignal=AbortSignal;w.TextDecoder=TextDecoder;w.TextEncoder=TextEncoder;
  const realTimeout=w.setTimeout.bind(w),realClear=w.clearTimeout.bind(w);
  let timerId=10000;w.setTimeout=(fn,delay,...args)=>{
    if(delay>1000&&delay<=60000){const id=++timerId;timers.set(id,()=>fn(...args));return id;}
    return realTimeout(fn,delay,...args);
  };w.clearTimeout=id=>{if(!timers.delete(id))realClear(id);};
  Object.defineProperty(w.navigator,'clipboard',{value:{writeText:async value=>copies.push(value)}});
  const expectedOrigin=origin||page;
  w.fetch=async (url,options)=>{
    const u=new URL(url);assert.equal(u.origin,expectedOrigin);
    assert.equal(u.search,'');assert.equal(u.hash,'');
    assert.equal(options.credentials,'omit');assert.equal(options.redirect,'error');assert.equal(options.cache,'no-store');assert.equal(options.referrerPolicy,'no-referrer');
    assert.ok(options.signal);
    const headers=new Headers(options.headers),body=options.body===undefined?undefined:JSON.parse(options.body),authorization=headers.get('Authorization');
    calls.push({path:u.pathname,method:options.method,body,authorization});
    switch(u.pathname){
      case '/health':assert.equal(authorization,null);return json({status:'ok',service:'libertylink-community',version:1,registrationOpen:false});
      case '/v1/servers':assert.equal(authorization,null);return json({servers:[invalidDirectory?{...world,playerOperators:true}:world]});
      case '/v1/recovery':
        assert.equal(authorization,null);assert.equal(options.method,'GET');assert.equal(body,undefined);
        return capability===null?json({},404):capability instanceof Response?capability:json(capability);
      case '/v1/login':
        assert.equal(authorization,null);assert.deepEqual(body,{username:account.username,password});
        return json({account,token,expiresIn:120,preferredMode:'Jobs'});
      case '/v1/me':
        assert.equal(authorization,'Bearer '+token);return json({...account,preferredMode:'Jobs'});
      case '/v1/logout':
        assert.equal(authorization,'Bearer '+token);return json({ok:true});
      case '/v1/recovery/generate':
        assert.equal(options.method,'POST');assert.equal(authorization,'Bearer '+token);assert.deepEqual(body,{currentPassword:password});
        if(generationWait)await generationWait;
        return generateReply instanceof Response?generateReply:json(generateReply);
      case '/v1/recovery/revoke':
        assert.equal(options.method,'POST');assert.equal(authorization,'Bearer '+token);assert.deepEqual(body,{currentPassword:password});
        return revokeReply instanceof Response?revokeReply:json(revokeReply);
      case '/v1/recovery/reset':
        assert.equal(options.method,'POST');assert.equal(authorization,null);assert.deepEqual(body,{username:account.username,recoveryCode:code,newPassword});
        if(resetWait)await resetWait;
        return resetReply instanceof Response?resetReply:json(resetReply);
      default:assert.fail('Unexpected API path '+u.pathname);
    }
  };
  w.localStorage.setItem('libertylink-language',language);w.eval(app);w.eval(script);
  const submit=(form,button)=>form.dispatchEvent(new w.SubmitEvent('submit',{bubbles:true,cancelable:true,submitter:button}));
  const manage=$('#recovery-manage-form'),reset=$('#recovery-reset-form'),receipt=$('#recovery-receipt');
  async function login(){
    const f=$('#account-form');f.elements.username.value=account.username;f.elements.password.value=password;
    submit(f,$('[value=login]'));await waitFor(()=>!$('#recovery-manage').hidden&&!manage.elements.currentPassword.disabled);
    $('#recovery-manage').open=true;await tick();
  }
  function manageSubmit(action,confirm=true){
    manage.elements.currentPassword.value=password;manage.elements.confirm.checked=confirm;
    submit(manage,manage.querySelector('[value='+action+']'));
  }
  function resetSubmit(confirmation=newPassword,enteredCode=code){
    reset.elements.username.value=account.username;reset.elements.recoveryCode.value=enteredCode;
    reset.elements.newPassword.value=newPassword;reset.elements.confirmPassword.value=confirmation;
    submit(reset,reset.querySelector('button'));
  }
  function cleared(){
    assert.equal(receipt.hidden,true);assert.equal($('#recovery-code').textContent,'');assert.equal($('#recovery-copy').disabled,true);
    for(const [form,fields] of [[manage,['currentPassword']],[reset,['username','recoveryCode','newPassword','confirmPassword']]])for(const field of fields)assert.equal(form.elements[field].value,'');
    assert.equal(manage.elements.confirm.checked,false);
    assert.ok(!w.document.documentElement.outerHTML.includes(code));assert.ok(!w.document.documentElement.outerHTML.includes(nextCode));
    assert.ok(!w.document.documentElement.outerHTML.includes(token));assert.ok(!w.document.documentElement.outerHTML.includes(password));
    assert.deepEqual(Object.keys(w.localStorage),['libertylink-language']);assert.equal(w.sessionStorage.length,0);
    assert.ok(!w.location.href.includes(code)&&!w.location.href.includes(password));
  }
  return {w,$,calls,copies,timers,submit,manage,reset,receipt,login,manageSubmit,resetSubmit,cleared,
    capability:v=>capability=v,invalid:v=>invalidDirectory=v,generate:v=>generateReply=v,revoke:v=>revokeReply=v,resetReply:v=>resetReply=v,delayGenerate:v=>generationWait=v,delayReset:v=>resetWait=v};
}
test('recovery remains hidden/disabled when API not configured, directory invalid or capability absent/malformed',async t=>{
  for(const options of [{origin:''},{origin:'https://api.fixture.invalid/path'},{badDirectory:true},{cap:null},{cap:{enabled:false}},{cap:{enabled:true,unexpected:true}},{cap:new Response('x'.repeat(32769),{headers:{'content-type':'application/json'}})}]){
    const f=fixture(t,options);
    await tick();await tick();await tick();
    assert.equal(f.$('#recovery-manage').hidden,true);assert.equal(f.$('#recovery-reset').hidden,true);
    assert.equal(f.manage.elements.currentPassword.disabled,true);assert.equal(f.reset.elements.recoveryCode.disabled,true);
    if(options.origin===''||options.origin?.includes('/path')||options.badDirectory)assert.equal(f.calls.some(c=>c.path==='/v1/recovery'),false);
    f.cleared();
  }
});
test('verified capability, explicit generate/revoke, deliberate copy and receipt expiry',async t=>{
  const f=fixture(t);await waitFor(()=>!f.$('#recovery-reset').hidden);
  assert.deepEqual(f.calls.slice(0,3).map(c=>c.path),['/health','/v1/servers','/v1/recovery']);
  await f.login();
  assert.equal(f.$('#recovery-reset').hidden,true);
  const before=f.calls.length;f.manageSubmit('generate',false);
  assert.equal(f.calls.length,before);f.cleared();
  f.manageSubmit('generate');await waitFor(()=>!f.receipt.hidden);
  assert.equal(f.$('#recovery-code').textContent,code);assert.equal(f.manage.elements.currentPassword.value,'');
  assert.equal(f.copies.length,0);assert.equal(f.$('#recovery-copy').disabled,false);
  f.$('#recovery-copy').click();await waitFor(()=>f.copies.length===1);assert.deepEqual(f.copies,[code]);
  assert.equal(f.timers.size,1);
  [...f.timers.values()][0]();f.cleared();
  assert.match(f.$('#recovery-manage-status').textContent,/code was cleared/);
  f.generate({recoveryCode:nextCode});f.manageSubmit('generate');await waitFor(()=>!f.receipt.hidden);
  assert.equal(f.$('#recovery-code').textContent,nextCode);
  f.manageSubmit('revoke');f.cleared();
  await waitFor(()=>f.$('#recovery-manage-status').textContent.includes('revoked'));
  assert.equal(f.calls.filter(c=>c.path==='/v1/recovery/revoke').length,1);
});
test('late or invalid generation replies never reveal a code; refresh is required after uncertainty',async t=>{
  const f=fixture(t);await waitFor(()=>!f.$('#recovery-reset').hidden);await f.login();
  let release;f.delayGenerate(new Promise(r=>release=r));f.manageSubmit('generate');
  await waitFor(()=>f.calls.some(c=>c.path==='/v1/recovery/generate'));
  f.$('[data-refresh]').click();f.cleared();
  await waitFor(()=>f.calls.filter(c=>c.path==='/v1/recovery').length===2);
  release();f.delayGenerate(null);await waitFor(()=>!f.$('[data-logout]').disabled);
  assert.equal(f.$('#recovery-manage').hidden,true);f.cleared();
  f.$('[data-refresh]').click();await waitFor(()=>!f.manage.elements.currentPassword.disabled);
  f.$('#recovery-manage').open=true;await tick();
  f.generate({recoveryCode:'A'.repeat(42)+'B'});f.manageSubmit('generate');
  await waitFor(()=>f.$('#recovery-manage').hidden);
  assert.match(f.$('#account-status').textContent,/not confirmed/);f.cleared();
  f.$('[data-refresh]').click();await waitFor(()=>!f.$('#recovery-manage').hidden);
  f.$('#recovery-manage').open=true;await tick();
  f.generate({recoveryCode:code,extra:'unexpected'});f.manageSubmit('generate');
  await waitFor(()=>f.$('#recovery-manage').hidden);f.cleared();
  f.$('[data-refresh]').click();await waitFor(()=>!f.$('#recovery-manage').hidden);
  f.$('#recovery-manage').open=true;await tick();
  f.generate({recoveryCode:code+'\n'});f.manageSubmit('generate');
  await waitFor(()=>f.$('#recovery-manage').hidden);f.cleared();
  f.$('[data-refresh]').click();await waitFor(()=>!f.$('#recovery-manage').hidden);
  f.$('#recovery-manage').open=true;await tick();
  f.generate(new Response('x'.repeat(32769),{headers:{'content-type':'application/json'}}));f.manageSubmit('generate');
  await waitFor(()=>f.$('#recovery-manage').hidden);f.cleared();
  f.$('[data-refresh]').click();await waitFor(()=>!f.$('#recovery-manage').hidden);
  f.$('#recovery-manage').open=true;await tick();
  f.generate(new Response(JSON.stringify({recoveryCode:code}),{headers:{'content-type':'application/json','cache-control':'public,max-age=60'}}));f.manageSubmit('generate');
  await waitFor(()=>f.$('#recovery-manage').hidden);f.cleared();
});
test('receipt and sensitive fields clear on collapse, language refresh, navigation and logout',async t=>{
  const f=fixture(t,{language:'cs'});await waitFor(()=>!f.$('#recovery-reset').hidden);
  assert.match(f.$('#recovery-reset summary').textContent,/Zapomenuté heslo/);
  await f.login();
  f.manageSubmit('generate');await waitFor(()=>!f.receipt.hidden);
  assert.match(f.$('#recovery-manage-status').textContent,/Nový kód/);
  f.$('#recovery-manage').open=false;await waitFor(()=>f.receipt.hidden);f.cleared();
  f.$('#recovery-manage').open=true;await tick();f.manageSubmit('generate');await waitFor(()=>!f.receipt.hidden);
  f.$('[data-lang-toggle]').click();f.cleared();
  await waitFor(()=>!f.$('#recovery-manage').hidden&&!f.manage.elements.currentPassword.disabled);
  f.$('#recovery-manage').open=true;await tick();f.manageSubmit('generate');await waitFor(()=>!f.receipt.hidden);
  f.w.dispatchEvent(new f.w.PageTransitionEvent('pagehide',{persisted:true}));f.cleared();
  f.w.dispatchEvent(new f.w.PageTransitionEvent('pageshow',{persisted:true}));
  await waitFor(()=>!f.$('#recovery-manage').hidden&&!f.manage.elements.currentPassword.disabled);
  f.$('#recovery-manage').open=true;await tick();f.manageSubmit('generate');await waitFor(()=>!f.receipt.hidden);
  Object.defineProperty(f.w.document,'visibilityState',{value:'hidden',configurable:true});
  f.w.document.dispatchEvent(new f.w.Event('visibilitychange'));f.cleared();
  Object.defineProperty(f.w.document,'visibilityState',{value:'visible',configurable:true});
  f.manageSubmit('generate');await waitFor(()=>!f.receipt.hidden);
  // Closing by the actual summary click clears synchronously, before toggle.
  f.$('#recovery-manage summary').click();f.cleared();
  f.$('#recovery-manage').open=true;await tick();f.manageSubmit('generate');await waitFor(()=>!f.receipt.hidden);
  f.$('[data-logout]').click();f.cleared();
  await waitFor(()=>!f.$('[value=login]').disabled&&!f.$('#recovery-reset').hidden);
  assert.equal(f.$('#recovery-manage').hidden,true);
  // Another account context may never inherit the prior receipt.
  await f.login();f.cleared();
});
test('signed-out reset requires matching password and canonical code; 403 is uniform and no token is sent',async t=>{
  const f=fixture(t);await waitFor(()=>!f.$('#recovery-reset').hidden);f.$('#recovery-reset').open=true;await tick();
  const before=f.calls.length;
  f.resetSubmit('wrong confirmation');f.cleared();assert.equal(f.calls.length,before);
  f.resetSubmit(newPassword,'A'.repeat(42)+'B');f.cleared();assert.equal(f.calls.length,before);
  f.resetReply(json({message:'account-specific string must not be displayed'},403));
  f.resetSubmit();await waitFor(()=>f.$('#recovery-reset-status').textContent.includes('Recovery denied'));
  assert.equal(f.$('#recovery-reset-status').textContent,'Recovery denied. Check the username, code and new password.');f.cleared();
  f.resetReply({signedOut:true});f.resetSubmit();await waitFor(()=>f.$('#account-status').textContent.includes('Sign in with your new'));
  assert.equal(f.$('#account-user').hidden,true);assert.equal(f.$('[value=login]').disabled,false);
  assert.ok(f.calls.filter(c=>c.path==='/v1/recovery/reset').every(c=>c.authorization===null));
  f.cleared();
});
test('reset does not overlap login and late reset cannot apply an obsolete success',async t=>{
  const f=fixture(t);await waitFor(()=>!f.$('#recovery-reset').hidden);f.$('#recovery-reset').open=true;await tick();
  let release;f.delayReset(new Promise(r=>release=r));f.resetSubmit();await waitFor(()=>f.calls.some(c=>c.path==='/v1/recovery/reset'));
  assert.equal(f.$('[value=login]').disabled,true);
  const calls=f.calls.length;f.submit(f.$('#account-form'),f.$('[value=login]'));
  assert.equal(f.calls.length,calls);
  f.$('[data-refresh]').click();f.cleared();
  await waitFor(()=>f.calls.filter(c=>c.path==='/v1/recovery').length===2);
  release();f.delayReset(null);await waitFor(()=>!f.$('[value=login]').disabled);
  assert.equal(f.$('#recovery-reset').hidden,true);
  assert.ok(!f.$('#account-status').textContent.includes('Sign in with your new'));
  f.cleared();
  f.$('[data-refresh]').click();await waitFor(()=>!f.$('#recovery-reset').hidden);f.$('#recovery-reset').open=true;await tick();
  f.resetReply({signedOut:true,extra:true});f.resetSubmit();await waitFor(()=>f.$('#recovery-reset').hidden);
  assert.match(f.$('#account-status').textContent,/not confirmed/);f.cleared();
});
test('local-only fixture still requires exact directory and capability; no configured origin override',async t=>{
  const f=fixture(t,{origin:'',page:'http://127.0.0.1:8080'});
  await waitFor(()=>!f.$('#recovery-reset').hidden);
  assert.deepEqual(f.calls.slice(0,3).map(c=>c.path),['/health','/v1/servers','/v1/recovery']);
  f.cleared();
});
