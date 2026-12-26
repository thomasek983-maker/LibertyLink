// SPDX-License-Identifier: GPL-3.0-only
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { once } from 'node:events';
import { createCommunity } from './server.mjs';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { cleanup, trackServer } from './fixture-cleanup.mjs';

const adminKey='A'.repeat(43), entryKey='B'.repeat(43);
const scope={version:1,server:'official-community',context:'Community',mode:'Freeroam'};
const challenge=Buffer.alloc(32,1).toString('base64url');
const next=Buffer.alloc(32,2).toString('base64url');
const initial={...scope,challenge,previous:null};
async function fixture(t,options={}) {
  const s=createCommunity({adminKey,entryKey,...options});
  const close=trackServer(t,s);
  s.listen(0,'127.0.0.1');
  await once(s,'listening');
  const post=async(path,body,key,expected=200,headers={})=>{
    const r=await fetch('http://127.0.0.1:'+s.address().port+path,{
      method:'POST',headers:{'content-type':'application/json',authorization:'Bearer '+key,...headers},
      body:JSON.stringify(body)
    });
    if(expected===null) { await r.json(); return r.status; }
    assert.equal(r.status,expected,path);
    return r.json();
  };
  const user=async(username,login=false)=>(await post(login?'/v1/login':'/v1/accounts',
    {username,password:'only a test password'},'',login?200:201)).token;
  const issue=async(key,data=initial,status=200)=>post('/v1/entry',data,key,status);
  const redeem=(reply,status=200,key=entryKey)=>post('/internal/v1/redeem',
    {ticket:reply.ticket,challenge:reply.challenge,previous:reply.previous,...scope},key,status);
  const check=(g,status=200,op='check')=>post('/internal/v1/'+op,
    {...scope,accountId:g.accountId,binding:g.binding},entryKey,status);
  const setCapacity=async maxPlayers=>{
    const r=await fetch('http://127.0.0.1:'+s.address().port+'/v1/admin/settings',{
      method:'PATCH',headers:{'content-type':'application/json',authorization:'Bearer '+adminKey},
      body:JSON.stringify({maxPlayers})});
    assert.equal(r.status,200);assert.equal((await r.json()).maxPlayers,maxPlayers);
  };
  return {post,user,issue,redeem,check,close,setCapacity};
}
test('entry disabled by default and service key distinct from admin',async t=>{
  assert.throws(()=>createCommunity({adminKey,entryKey:adminKey}));
  const {issue,redeem}=await fixture(t,{entryKey:undefined});
  await issue(adminKey,initial,404);
  await redeem({},404);
});
test('strict scope, separate credentials, no browser, no client profile or permissions',async t=>{
  const {user,issue,post,redeem}=await fixture(t);
  const session=await user('Alpha');
  await issue(adminKey,initial,401);
  await post('/v1/entry',initial,session,403,{Origin:'https://portal.example'});
  for(const bad of [{version:2},{server:'lan'},{context:'LAN'},{mode:'Story'},{host:true},
      {profile:'../save'},{admin:true},{trainer:true},{challenge:'bad'}]){
    await issue(session,{...initial,...bad},400);
  }
  const ticket=await issue(session);
  await redeem(ticket,403,adminKey);
  await redeem(ticket,403,session);
  await redeem({...ticket,challenge:next},403);
  await redeem(ticket,403);
});
test('single redemption even under concurrent requests, immutable reconnect, rotating lease',async t=>{
  const {user,issue,post,redeem,check}=await fixture(t);
  const a=await user('Alpha'), b=await user('Bravo');
  const ticket=await issue(await user('Charlie'));
  const race=await Promise.all([redeem(ticket,null),redeem(ticket,null)]);
  assert.deepEqual(race.sort(),[200,403]);
  const g=await redeem(await issue(a));
  assert.deepEqual(g.permissions,{lanHost:false,trainer:false,admin:false,op:false,campaign:false});
  assert.match(g.saveKey,/^community\/v1\/[0-9a-f]{32}\/world$/);
  const reconnect={...initial,challenge:next,previous:g.binding};
  await issue(a,initial,409);
  await issue(a,{...initial,previous:g.binding},409);
  await issue(b,reconnect,403);
  await issue(await user('Alpha',true),reconnect,403);
  await issue(a,{...reconnect,mode:'Story'},400);
  const renewed=await issue(a,reconnect);
  await post('/internal/v1/redeem',{...reconnect,context:'LAN',ticket:renewed.ticket},entryKey,400);
  const h=await redeem(renewed);
  assert.equal(g.saveKey,h.saveKey);
  assert.notEqual(g.binding,h.binding);
  await check(g,403);
  assert.deepEqual(await check(h),h);
  const other=await redeem(await issue(b));
  assert.notEqual(other.profile,g.profile);
  await check(h,200,'close');
  await check(h,403);
  await issue(a,reconnect,403);
});
test('expiry, logout and idle lease deny entry without fallback',async t=>{
  let time=1;
  const {user,issue,post,redeem,check}=await fixture(t,{now:()=>time});
  const a=await user('Alpha');
  const stale=await issue(a);
  time+=30000;
  await redeem(stale,403);
  const g=await redeem(await issue(a));
  time+=90000;
  await check(g,403);
  await issue(a,{...initial,previous:g.binding},403);
  const h=await redeem(await issue(a));
  const pending=await issue(a,{...initial,challenge:next,previous:h.binding});
  await post('/v1/logout',{},a);
  await check(h,403);
  await redeem(pending,403);
});
test('restart retains profile only, drops tickets and leases',async t=>{
  const dir=await mkdtemp(join(tmpdir(),'entry-'));
  cleanup(t,()=>rm(dir,{recursive:true,force:true}));
  const database=join(dir,'community.sqlite');
  const before=await fixture(t,{database});
  const a=await before.user('Alpha');
  const g=await before.redeem(await before.issue(a));
  const ticket=await before.issue(a,{...initial,challenge:next,previous:g.binding});
  await before.close();
  const after=await fixture(t,{database});
  await after.redeem(ticket,403);
  await after.check(g,403);
  assert.equal((await after.redeem(await after.issue(a))).profile,g.profile);
});
test('clock rollback cannot extend tickets or bindings',async t=>{
  let wall=1000000, monotonic=0;
  const {user,issue,redeem,check}=await fixture(t,{now:()=>wall,elapsed:()=>monotonic});
  const a=await user('Alpha');
  const ticket=await issue(a);
  wall-=100000;
  monotonic+=30000;
  await redeem(ticket,403);
  const grant=await redeem(await issue(a));
  wall-=100000;
  monotonic+=90000;
  await check(grant,403);
});

test('password rotation also revokes an active binding and pending reconnect',async t=>{
  const {user,issue,redeem,check,post}=await fixture(t);
  const token=await user('Alpha');
  const grant=await redeem(await issue(token));
  const pending=await issue(token,{...initial,challenge:next,previous:grant.binding});
  await post('/v1/password',{currentPassword:'only a test password',newPassword:'updated test password'},token);
  await check(grant,403);
  await redeem(pending,403);
});

test('passive inspect checks the full grant but cannot renew idle leases',async t=>{
  let wall=1000000, monotonic=0;
  const {user,issue,redeem,check,post}=await fixture(t,{now:()=>wall,elapsed:()=>monotonic});
  const a=await user('Passive'), b=await user('Active');
  const idle=await redeem(await issue(a)), active=await redeem(await issue(b));
  const body={...scope,accountId:idle.accountId,binding:idle.binding};
  await post('/internal/v1/inspect',body,adminKey,403);
  await post('/internal/v1/inspect',body,a,403);
  await post('/internal/v1/inspect',body,entryKey,403,{Origin:'https://example.test'});
  await post('/internal/v1/inspect',{...body,mode:'Story'},entryKey,400);
  wall+=89000; monotonic+=89000;
  assert.deepEqual(await check(idle,200,'inspect'),idle);
  assert.deepEqual(await check(active),active);
  wall+=1000; monotonic+=1000;
  await check(idle,403,'inspect'); await check(idle,403);
  assert.deepEqual(await check(active,200,'inspect'),active);
  assert.equal((await redeem(await issue(a))).profile,idle.profile);
});


test('issuer atomically enforces operator capacity across fresh admissions and preserves exact reconnect',async t=>{
  const {user,issue,redeem,check,post,setCapacity}=await fixture(t);
  const a=await user('LimitAlpha'), b=await user('LimitBravo'), c=await user('LimitCharlie');
  await setCapacity(1);
  const [ta,tb]=await Promise.all([issue(a),issue(b)]);
  const race=await Promise.all([redeem(ta,null),redeem(tb,null)]);
  assert.deepEqual([...race].sort(),[200,409]);
  const reserved=race[0]===200?a:b;
  const blocked=race[0]===200?b:a;
  // Capacity denial consumes the ticket; no stale request can enter later.
  await redeem(race[0]===409?ta:tb,403);
  await redeem(await issue(c),409);
  await setCapacity(2);
  const g=await redeem(await issue(blocked));
  await setCapacity(1);
  const h=await redeem(await issue(blocked,{...initial,challenge:next,previous:g.binding}));
  assert.equal(h.profile,g.profile);assert.notEqual(h.binding,g.binding);
  await check(h,200,'inspect');
  await redeem(await issue(c),409);
  // Revoking one of two existing sessions while the cap is 1 is still full.
  await post('/v1/logout',{},reserved);
  await redeem(await issue(c),409);
  await check(h,200,'close');
  const admitted=await redeem(await issue(c));
  assert.notEqual(admitted.accountId,h.accountId);
});
