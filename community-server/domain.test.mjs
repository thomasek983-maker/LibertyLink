// SPDX-License-Identifier: GPL-3.0-only
// Disposable trusted relay simulation exercising the actual internal HTTPS-edge service contract.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { once } from 'node:events';
import { randomBytes } from 'node:crypto';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { createCommunity } from './server.mjs';
import { cleanup, trackServer } from './fixture-cleanup.mjs';

const adminKey='A'.repeat(43),entryKey='B'.repeat(43),domainKey='C'.repeat(43);
const scope={version:1,server:'official-community',context:'Community',mode:'Freeroam'};
const catalog={apartments:[{id:'test-unit',label:'Fixture apartment'}],
 garages:[{id:'test-garage',label:'Fixture garage',capacity:1},{id:'test-replacement',label:'Fixture replacement',capacity:2}],vehicleModels:[]};
const routes=[{id:'test-taxi',kind:'Taxi',checkpoints:[[0,0,0],[60,0,0]],radiusM:5,timeLimitMs:30000,points:25}];
function configuration(verifiedNativeAdapter=false){return {key:domainKey,routes,catalog,verifiedNativeAdapter};}

async function start(t,options={}){
  const server=createCommunity({adminKey,entryKey,...options});
  const close=trackServer(t,server);
  server.listen(0,'127.0.0.1');await once(server,'listening');
  const root='http://127.0.0.1:'+server.address().port;
  const post=async(path,payload,key=null,headers={})=>{
    const response=await fetch(root+path,{method:'POST',
      headers:{'content-type':'application/json',...(key?{authorization:'Bearer '+key}:{}),...headers},
      body:JSON.stringify(payload)});
    return {status:response.status,body:await response.json()};
  };
  const require=async(path,payload,key,status=200,headers)=>{
    const r=await post(path,payload,key,headers);assert.equal(r.status,status,JSON.stringify(r.body));return r.body;
  };
  const newAccount=async username=>(await require('/v1/accounts',{username,password:'only test password'},null,201)).token;
  const entry=async token=>{
    const challenge=randomBytes(32).toString('base64url');
    const ticket=await require('/v1/entry',{...scope,challenge,previous:null},token);
    const grant=await require('/internal/v1/redeem',{...scope,challenge,previous:null,ticket:ticket.ticket},entryKey);
    return {...scope,accountId:grant.accountId,binding:grant.binding};
  };
  const domain=(actor,action,payload={},status=200,key=domainKey,headers)=>
    require('/internal/v1/domain',{actor,action,payload},key,status,headers);
  return {close,newAccount,domain,entry,require};
}

test('domain stays off by default, denies browser and wrong service credentials',async t=>{
  const off=await start(t);
  const a=await off.newAccount('NoDomain'),actor=await off.entry(a);
  await off.domain(actor,'properties.view',{},404);
  assert.throws(()=>createCommunity({adminKey,entryKey,domainConfig:{...configuration(),key:entryKey}}));
  const on=await start(t,{domainConfig:configuration()});
  const token=await on.newAccount('Configured'),bound=await on.entry(token);
  await on.domain(bound,'properties.view',{},403,token);
  await on.domain(bound,'properties.view',{},403,entryKey);
  await on.domain(bound,'properties.view',{},403,domainKey,{Origin:'https://example.test'});
  await on.domain({...bound,admin:true},'properties.view',{},400);
  const snapshot=await on.domain(bound,'properties.view');
  assert.equal(snapshot.nativeEffects,false);
  await on.domain(bound,'activities.start',{routeId:'test-taxi'},503);
  await on.domain(bound,'activities.complete',{points:10000},400);
});

test('trusted gameplay service preserves property and activity data across restart',async t=>{
  const dir=await mkdtemp(join(tmpdir(),'ll-domain-'));
  cleanup(t,()=>rm(dir,{recursive:true,force:true}));
  let monotonic=100,wall=1000000;
  const options={database:join(dir,'domain.sqlite'),elapsed:()=>monotonic,now:()=>wall,domainConfig:configuration(true)};
  let api=await start(t,options);
  const token=await api.newAccount('DomainA'),actor=await api.entry(token);
  const b=await api.newAccount('DomainB'),other=await api.entry(b);
  await api.domain({...actor,binding:other.binding},'properties.view',{},403);
  const prop=await api.domain(actor,'properties.view');
  await api.domain(actor,'properties.claimApartment',{revision:prop.revision,catalogId:'test-unit'});
  const claimed=await api.domain(actor,'properties.view');
  assert.equal(claimed.apartment.id,'test-unit');
  assert.equal(claimed.nativeEffects,false);
  await api.domain(actor,'activities.start',{routeId:'test-taxi'},409);
  const sample=(sequence,x)=>({sequence,position:[x,0,0],freeRoam:true,role:'driver',vehicleId:'fixture-car',vehicleKind:'Taxi'});
  await api.domain(actor,'activities.observe',sample(1,0));
  await api.domain(actor,'activities.start',{routeId:'test-taxi'});
  monotonic+=1000;wall+=1000;
  await api.domain(actor,'activities.observe',sample(2,0));
  monotonic+=1000;wall+=1000;
  const result=await api.domain(actor,'activities.observe',sample(3,60));
  assert.equal(result.lastResult.status,'completed');
  assert.equal(result.lastResult.points,25);
  await api.domain(actor,'activities.observe',sample(3,60),409);
  assert.equal((await api.domain(actor,'activities.profile')).points,25);
  await api.close();
  api=await start(t,options);
  await api.domain(actor,'properties.view',{},403);
  const newActor=await api.entry(token);
  const restored=await api.domain(newActor,'properties.view');
  assert.equal(restored.apartment.id,'test-unit');
  assert.equal((await api.domain(newActor,'activities.profile')).points,25);
  await api.require('/v1/logout',{},token);
  await api.domain(newActor,'properties.view',{},403);
});

test('admission and domain maintenance never renew an unrelated idle Entry lease',async t=>{
  let monotonic=0,wall=1000000;
  const api=await start(t,{elapsed:()=>monotonic,now:()=>wall,domainConfig:configuration(true)});
  const sample={sequence:1,position:[0,0,0],freeRoam:true,role:'driver',vehicleId:'fixture-car',vehicleKind:'Taxi'};
  const actor=async i=>api.entry(await api.newAccount('Idle'+i));
  const idle=await actor(0);
  await api.domain(idle,'activities.observe',sample);
  monotonic=45000;wall+=45000;
  for(let i=1;i<=3;i++)await api.domain(await actor(i),'activities.observe',sample);
  // Admission above must not have prolonged the first player's lease.
  monotonic=90001;wall+=45001;
  await api.domain(await actor(4),'activities.observe',sample);
  await api.domain(idle,'activities.status',{},403);
});

test('domain reads do not refresh even their own lease; only bound transport check does',async t=>{
  let monotonic=0,wall=1000000;
  const api=await start(t,{elapsed:()=>monotonic,now:()=>wall,domainConfig:configuration(true)});
  const a=await api.entry(await api.newAccount('NoRefresh'));
  const b=await api.entry(await api.newAccount('TransportRefresh'));
  monotonic=80000;wall+=80000;
  await api.domain(a,'properties.view');
  await api.require('/internal/v1/check',b,entryKey);
  monotonic=90001;wall+=10001;
  await api.domain(a,'properties.view',{},403);
  await api.domain(b,'properties.view');
});

test('typed garage relocation is an authenticated virtual ledger mutation only',async t=>{
  const api=await start(t,{domainConfig:configuration()});
  const ta=await api.newAccount('TransferA'),a=await api.entry(ta);
  const tb=await api.newAccount('TransferB'),b=await api.entry(tb);
  const owned=await api.domain(a,'properties.claimGarage',{revision:0,catalogId:'test-garage'});
  const prior=owned.garage.ownershipId;
  const move={revision:1,ownershipId:prior,catalogId:'test-replacement'};
  await api.domain(a,'properties.transferGarage',{...move,accountId:b.accountId},400);
  await api.domain(a,'properties.transferGarage',move,403,ta); // no player HTTP authority
  await api.domain(b,'properties.transferGarage',{...move,revision:0},403);
  await api.domain(a,'properties.transferGarage',{...move,revision:0},409);
  await api.domain(a,'properties.transferGarage',{...move,catalogId:'test-garage'},409);
  const occupied=await api.domain(b,'properties.claimGarage',{revision:0,catalogId:'test-replacement'});
  await api.domain(a,'properties.transferGarage',move,409);
  await api.domain(b,'properties.releaseGarage',{revision:1,ownershipId:occupied.garage.ownershipId});
  assert.deepEqual(await api.domain(a,'properties.view'),owned);
  const relocated=await api.domain(a,'properties.transferGarage',move);
  assert.equal(relocated.revision,2);
  assert.equal(relocated.garage.id,'test-replacement');
  assert.notEqual(relocated.garage.ownershipId,prior);
  assert.deepEqual(relocated.vehicles,owned.vehicles);
  assert.equal(relocated.nativeEffects,false);
  await api.domain(a,'properties.transferGarage',move,409);
  await api.domain(a,'properties.transferGarage',{...move,revision:2,catalogId:'test-garage'},403);
  const claimedByOther=await api.domain(b,'properties.claimGarage',{revision:2,catalogId:'test-garage'});
  assert.equal(claimedByOther.garage.id,'test-garage');
  await api.require('/v1/logout',{},ta);
  await api.domain(a,'properties.transferGarage',{revision:2,ownershipId:relocated.garage.ownershipId,catalogId:'test-garage'},403);
});
