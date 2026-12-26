// SPDX-License-Identifier: GPL-3.0-only
// Disposable Linux acceptance drill: real SQLite snapshot and age, never a
// live deployment. All accounts, keys, routes and native evidence are local
// fixtures. No user/VPS paths, native save files, or real game are involved.
import assert from 'node:assert/strict';
import { once } from 'node:events';
import { createHash, randomBytes } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, statSync, unlinkSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { DatabaseSync } from 'node:sqlite';
import { createCommunity } from '../server.mjs';
import { createEntry } from '../entry.mjs';
import { createProperties } from '../properties.mjs';
import { createDomain } from '../domain.mjs';
import { createActivities } from '../activities.mjs';

if(process.platform!=='linux')throw Error('Encrypted Community restore drill requires a disposable Linux host');
process.umask(0o077);
const root=mkdtempSync(join(tmpdir(),'ll-community-restore-'));
const token=()=>randomBytes(32).toString('base64url');
const id=()=>randomBytes(16).toString('hex');
const digest=value=>createHash('sha256').update(value).digest('hex');
const scope={version:1,server:'official-community',context:'Community',mode:'Freeroam'};
const actor=g=>({...scope,accountId:g.accountId,binding:g.binding});
const reject=(status,message)=>{throw Object.assign(Error(message),{status});};
const routes=[{id:'restore-fixture-taxi-v1',kind:'Taxi',checkpoints:[[0,0,0],[60,0,0]],radiusM:5,timeLimitMs:30000,points:25}];
const catalog={apartments:[{id:'fixture-apt-a',label:'Fixture apartment A'},{id:'fixture-apt-b',label:'Fixture apartment B'}],
  garages:[{id:'fixture-garage-a',label:'Fixture garage A',capacity:2},{id:'fixture-garage-b',label:'Fixture garage B',capacity:1}],
  vehicleModels:[{id:'fixture-active-model',label:'Fixture active model'},{id:'fixture-retired-model',label:'Fixture retired model'}]};
const retiredCatalog={...catalog,vehicleModels:[catalog.vehicleModels[0]]};
const credentials=[{username:'FixtureAlpha',password:token()},{username:'FixtureBeta',password:token()}];
let wall=Date.now(),monotonic=1000;
const now=()=>wall,elapsed=()=>monotonic,advance=ms=>{wall+=ms;monotonic+=ms;};
const config=(key,verifiedNativeAdapter,descriptors=catalog)=>({key,routes,catalog:descriptors,verifiedNativeAdapter});
const source=join(root,'live.sqlite'),plain=join(root,'snapshot.sqlite'),encrypted=join(root,'snapshot.age'),restored=join(root,'restored.sqlite');
const childEnv={PATH:process.env.PATH??'',HOME:root,LC_ALL:'C'};
let openDb=null;
function run(label,command,args,{failure=false}={}){
  const child=spawnSync(command,args,{env:childEnv,cwd:root,encoding:'utf8',timeout:30000,maxBuffer:1024*1024});
  if(child.error)throw Error(`${label} could not execute: ${child.error.code??'process error'}`);
  if(child.signal||child.status===null)throw Error(`${label} did not exit normally`);
  if(failure?child.status===0:child.status!==0)throw Error(`${label} unexpected exit status ${child.status}`);
  return child.stdout.trim();
}
function open(path){
  const db=new DatabaseSync(path);db.exec('PRAGMA foreign_keys=ON; PRAGMA journal_mode=WAL');openDb=db;return db;
}
function closeDb(){if(openDb){openDb.close();openDb=null;}}
async function withService(database,settings,work){
  const entryKey=token(),domainKey=token();
  const server=createCommunity({database,adminKey:token(),entryKey,now,elapsed,...settings(domainKey)});
  try{
    server.listen(0,'127.0.0.1');await once(server,'listening');
    const url='http://127.0.0.1:'+server.address().port;
    async function call(method,path,{body,bearer,expected=200}={}){
      const response=await fetch(url+path,{method,signal:AbortSignal.timeout(8000),
        headers:{...(body===undefined?{}:{'content-type':'application/json'}),...(bearer?{authorization:'Bearer '+bearer}:{})},
        body:body===undefined?undefined:JSON.stringify(body)});
      // Do not log responses, credentials, binding IDs or private key material.
      assert.equal(response.status,expected,`${method} ${path} status mismatch`);
      return response.json();
    }
    async function admit(bearer){
      const request={...scope,challenge:token(),previous:null};
      const ticket=await call('POST','/v1/entry',{body:request,bearer});
      return call('POST','/internal/v1/redeem',{body:{...request,ticket:ticket.ticket},bearer:entryKey});
    }
    function domain(bound,action,payload={},expected=200,bearer=domainKey){
      return call('POST','/internal/v1/domain',{body:{actor:bound,action,payload},bearer,expected});
    }
    return await work({call,admit,domain,entryKey,domainKey});
  }finally{
    await new Promise((resolve,reject)=>{server.close(error=>error?reject(error):resolve());server.closeAllConnections();});
  }
}
function issue(entry,session,previous=null){
  const request={...scope,challenge:token(),previous};
  const ticket=entry.issue(request,{account:session.account,hashed:digest(session.token)});
  return {...request,ticket:ticket.ticket};
}
const admit=(entry,session)=>entry.redeem(issue(entry,session));
function durableRows(db){
  return {
    profiles:db.prepare('SELECT account_id,profile,world_state FROM community_profiles ORDER BY account_id').all(),
    properties:db.prepare('SELECT account_id,profile,revision,apartment_id,apartment_ownership,garage_id,garage_ownership FROM community_property_accounts ORDER BY account_id').all(),
    vehicles:db.prepare('SELECT vehicle_id,account_id,award_id,model_id FROM community_property_vehicles ORDER BY vehicle_id').all(),
    pins:db.prepare('SELECT route_id,legacy_unknown,definition,fingerprint,kind,points FROM community_activity_route_versions ORDER BY route_id').all(),
    receipts:db.prepare('SELECT run_id,account_id,profile,route_id,route_fingerprint,kind,elapsed_ms,points,completed FROM community_activity_receipts ORDER BY run_id').all(),
  };
}

try{
  const ageVersion=run('age version','age',['--version']);
  const identity=join(root,'disposable.key'),wrongIdentity=join(root,'disposable-wrong.key');
  run('fixture age identity generation','age-keygen',['-o',identity]);
  run('wrong fixture age identity generation','age-keygen',['-o',wrongIdentity]);
  assert.equal(statSync(identity).mode&0o077,0);assert.equal(statSync(wrongIdentity).mode&0o077,0);
  const recipient=run('fixture age recipient','age-keygen',['-y',identity]);

  // Actual account lifecycle seeds real session hashes. Stop this local HTTP
  // service before opening the trusted in-process fixture issuer/writer.
  const sessions=await withService(source,()=>({}),async ({call})=>{
    const result=[];
    for(const body of credentials)result.push(await call('POST','/v1/accounts',{body,expected:201}));
    await call('PATCH','/v1/me',{body:{preferredMode:'Jobs'},bearer:result[0].token});
    assert.equal((await call('GET','/v1/me',{bearer:result[0].token})).preferredMode,'Jobs');
    return result;
  });
  const db=open(source),entry=createEntry(db,now,reject,elapsed);
  const grants=sessions.map(s=>admit(entry,s)),bound=grants.map(actor),[a,b]=bound;
  assert.ok(grants[0].profile!==grants[1].profile);
  assert.equal(grants[0].saveKey,`community/v1/${grants[0].profile}/world`);
  const authorize=data=>entry.inspect(data);
  const awards=new Map();
  const makeAward=(owner,modelId)=>{const record=Object.freeze({awardId:id(),accountId:owner.accountId,profile:owner.profile,modelId});awards.set(record.awardId,record);return record.awardId;};
  const verifyAward=query=>{const found=awards.get(query.awardId);return found?.accountId===query.accountId&&found?.profile===query.profile?found:undefined;};
  const props=createProperties(db,{authorize,catalog,verifyAward,reject});
  props.command(a,'claimApartment',{revision:0,catalogId:'fixture-apt-a'});
  props.command(a,'claimGarage',{revision:1,catalogId:'fixture-garage-a'});
  props.command(b,'claimApartment',{revision:0,catalogId:'fixture-apt-b'});
  props.command(b,'claimGarage',{revision:1,catalogId:'fixture-garage-b'});
  const activeAward=makeAward(grants[0],'fixture-active-model'),retiredAward=makeAward(grants[0],'fixture-retired-model');
  props.awardVehicle(a,{revision:2,awardId:activeAward});
  props.awardVehicle(a,{revision:3,awardId:retiredAward});
  assert.throws(()=>props.awardVehicle(b,{revision:2,awardId:activeAward}),{status:409});
  const retired=createProperties(db,{authorize,catalog:retiredCatalog,verifyAward,reject});
  const expectedProperties=bound.map(x=>retired.view(x));
  assert.equal(expectedProperties[0].vehicles.length,2);assert.equal(expectedProperties[1].vehicles.length,0);
  assert.equal(expectedProperties[0].vehicles.find(v=>v.model.id==='fixture-retired-model').model.available,false);
  assert.equal(expectedProperties[0].nativeEffects,false);

  // The only reward-producing path is this explicitly trusted in-process
  // synthetic authority fixture. No raw pose/player endpoint is trusted.
  const domain=createDomain(db,entry,config(token(),true,retiredCatalog),{now,elapsed,reject});
  const perform=(action,payload={})=>domain({actor:a,action,payload});
  const sample=(sequence,x)=>({sequence,position:[x,0,0],freeRoam:true,role:'driver',vehicleId:'fixture-verified-car',vehicleKind:'Taxi'});
  perform('activities.observe',sample(1,0));perform('activities.start',{routeId:routes[0].id});
  advance(1000);perform('activities.observe',sample(2,0));advance(1000);
  const completed=perform('activities.observe',sample(3,60)).lastResult;
  assert.equal(completed.status,'completed');assert.equal(completed.points,25);
  assert.throws(()=>perform('activities.observe',sample(3,60)),{status:409});
  assert.deepEqual(perform('activities.profile'),{points:25,completions:1,best:[{routeId:routes[0].id,bestMs:2000,completions:1}]});
  assert.equal(domain({actor:b,action:'activities.profile',payload:{}}).completions,0);
  // Leave a genuinely active, uncommitted attempt plus live Entry grants and
  // a pending (not consumed) reconnect ticket at snapshot time.
  advance(6000);perform('activities.observe',sample(4,0));
  const unfinished=perform('activities.start',{routeId:routes[0].id}).active.runId;
  const pending=issue(entry,sessions[0],grants[0].binding);
  assert.ok(perform('activities.status').active);
  assert.equal(entry.inspect(a).binding,grants[0].binding);assert.equal(entry.inspect(b).binding,grants[1].binding);
  assert.equal(db.prepare('SELECT COUNT(*) AS n FROM sessions').get().n,2);
  const expected=durableRows(db);
  assert.equal(expected.profiles.length,2);assert.ok(expected.profiles.every(p=>p.world_state===null));
  assert.equal(expected.pins.length,1);assert.match(expected.pins[0].fingerprint,/^[0-9a-f]{64}$/);
  assert.equal(digest(expected.pins[0].definition),expected.pins[0].fingerprint);
  assert.equal(expected.receipts.length,1);assert.equal(expected.receipts[0].run_id,completed.runId);
  assert.equal(expected.receipts[0].account_id,grants[0].accountId);assert.equal(expected.receipts[0].profile,grants[0].profile);
  assert.equal(expected.receipts[0].route_fingerprint,expected.pins[0].fingerprint);
  assert.notEqual(expected.receipts[0].run_id,unfinished);
  assert.ok(statSync(source+'-wal').size>0,'source must have live WAL changes');

  run('live WAL SQLite snapshot',process.execPath,[fileURLToPath(new URL('snapshot.mjs',import.meta.url)),source,plain]);
  const expectedHash=digest(readFileSync(plain));
  assert.equal(statSync(plain).mode&0o077,0);
  run('age encryption','age',['-r',recipient,'-o',encrypted,plain]);
  assert.ok(!readFileSync(encrypted).subarray(0,16).equals(Buffer.from('SQLite format 3\0')));
  unlinkSync(plain);
  assert.equal(db.prepare('SELECT COUNT(*) AS n FROM sessions').get().n,2,'snapshot must not mutate source sessions');
  assert.ok(perform('activities.status').active,'snapshot must not terminate source attempt');
  // Prove the pending R ticket really was live at snapshot time. Consume it
  // only in the original issuer after the snapshot; the restore must deny it.
  const sourceRotation=entry.redeem(pending);
  assert.equal(sourceRotation.profile,grants[0].profile);assert.ok(sourceRotation.binding!==grants[0].binding);
  closeDb();
  run('wrong-key age decryption','age',['-d','-i',wrongIdentity,'-o',join(root,'wrong.sqlite'),encrypted],{failure:true});
  run('age fresh restore','age',['-d','-i',identity,'-o',restored,encrypted]);
  assert.equal(digest(readFileSync(restored)),expectedHash,'decrypted bytes must match the snapshot exactly');
  assert.equal(statSync(restored).mode&0o077,0);
  const check=open(restored);
  assert.equal(check.prepare('PRAGMA integrity_check').get().integrity_check,'ok');
  assert.equal(check.prepare('PRAGMA foreign_key_check').get(),undefined);
  assert.equal(check.prepare('SELECT COUNT(*) AS n FROM sessions').get().n,0);
  assert.deepEqual(durableRows(check),expected);
  closeDb();

  // Fresh actual service, public gameplay still disabled. Intentionally enable
  // only the disposable raw HTTP room to prove that accepted synthetic visual
  // observations and even service-shaped pose claims cannot award anything.
  const renewedSessions=await withService(restored,key=>({experimentalRoom:true,domainConfig:config(key,false,retiredCatalog)}),async ({call,admit:admitHTTP,domain,entryKey})=>{
    assert.equal((await call('GET','/health')).registrationOpen,false);
    await call('POST','/v1/accounts',{body:{username:'NoRegistration',password:token()},expected:403});
    for(const s of sessions){
      await call('GET','/v1/me',{bearer:s.token,expected:401});
      await call('POST','/v1/entry',{body:{...scope,challenge:token(),previous:null},bearer:s.token,expected:401});
    }
    for(const old of bound)await call('POST','/internal/v1/inspect',{body:old,bearer:entryKey,expected:403});
    await call('POST','/internal/v1/redeem',{body:pending,bearer:entryKey,expected:403});
    const fresh=[];
    for(let i=0;i<credentials.length;i++){
      const session=await call('POST','/v1/login',{body:credentials[i]});fresh.push(session);
      assert.deepEqual(session.account,sessions[i].account);
      assert.ok(session.token!==sessions[i].token,'login must issue a fresh session');
    }
    assert.equal(fresh[0].preferredMode,'Jobs');
    const freshGrants=await Promise.all(fresh.map(s=>admitHTTP(s.token))),actors=freshGrants.map(actor);
    for(let i=0;i<freshGrants.length;i++){
      assert.equal(freshGrants[i].profile,grants[i].profile);assert.equal(freshGrants[i].saveKey,grants[i].saveKey);
      assert.ok(freshGrants[i].binding!==grants[i].binding,'Entry must rotate binding');
      assert.deepEqual(await domain(actors[i],'properties.view'),expectedProperties[i]);
    }
    await domain({...actors[0],accountId:actors[1].accountId},'properties.view',{},403);
    await domain(actors[1],'properties.releaseApartment',{revision:2,ownershipId:expectedProperties[0].apartment.ownershipId},403);
    const room=await call('POST','/v1/room/join',{body:{server:'official-community'},bearer:fresh[1].token});
    for(let sequence=1;sequence<=2;sequence++){
      advance(1000);
      const observed=await call('POST','/v1/room/frame',{body:{ticket:room.ticket,sequence,position:[(sequence-1)*60,0,0]},bearer:fresh[1].token});
      assert.equal(observed.sequence,sequence);
    }
    await domain(actors[1],'activities.observe',{sequence:1,position:[0,0,0]},403,fresh[1].token);
    await domain(actors[1],'activities.observe',{sequence:1,position:[0,0,0]},400); // raw pose is never native proof
    await domain(actors[1],'activities.observe',sample(1,0),503); // capability off even with trusted service credential
    await domain(actors[1],'activities.complete',{points:999999},400);
    const listing=await call('GET','/v1/servers');assert.equal(listing.servers[0].online,false);assert.equal(listing.servers[0].joinable,false);
    return fresh;
  });

  // Even when the activity capability is present in a disposable trusted
  // service fixture, ordinary accepted HTTP-room poses do not enter that
  // authority. This is stronger than only testing the production-off gate.
  await withService(restored,key=>({experimentalRoom:true,domainConfig:config(key,true,retiredCatalog)}),async ({call,admit:admitHTTP,domain})=>{
    const owner=actor(await admitHTTP(renewedSessions[0].token));
    const peer=actor(await admitHTTP(renewedSessions[1].token));
    const room=await call('POST','/v1/room/join',{body:{server:'official-community'},bearer:renewedSessions[1].token});
    for(let sequence=1;sequence<=3;sequence++){
      advance(1000);
      const observed=await call('POST','/v1/room/frame',{body:{ticket:room.ticket,sequence,position:[Math.min(sequence-1,1)*60,0,0]},bearer:renewedSessions[1].token});
      assert.equal(observed.sequence,sequence);
    }
    await domain(peer,'activities.observe',sample(1,0),403,renewedSessions[1].token);
    await domain(peer,'activities.observe',{sequence:1,position:[0,0,0]},400);
    await domain(peer,'activities.start',{routeId:routes[0].id},409); // no trusted evidence
    assert.deepEqual(await domain(peer,'activities.status'),{active:null,lastResult:null});
    assert.equal((await domain(peer,'activities.profile')).completions,0);
    assert.deepEqual((await domain(owner,'activities.status')).lastResult,completed);
    assert.equal((await domain(owner,'activities.profile')).points,25);
  });

  // Inspect the persisted state through the actual modules with another fresh
  // private fixture issuer. No previous bindings/activities may resume.
  const finalDb=open(restored),finalEntry=createEntry(finalDb,now,reject,elapsed);
  const freshGrants=renewedSessions.map(s=>admit(finalEntry,s)),freshActors=freshGrants.map(actor);
  for(let i=0;i<freshGrants.length;i++){
    assert.equal(freshGrants[i].profile,grants[i].profile);assert.equal(freshGrants[i].saveKey,grants[i].saveKey);
    assert.throws(()=>finalEntry.inspect(bound[i]),{status:403});
  }
  assert.throws(()=>finalEntry.redeem(pending),{status:403});
  const restoredAuthorize=data=>finalEntry.inspect(data);
  const restoredProps=createProperties(finalDb,{authorize:restoredAuthorize,catalog:retiredCatalog,verifyAward,reject});
  for(let i=0;i<freshActors.length;i++)assert.deepEqual(restoredProps.view(freshActors[i]),expectedProperties[i]);
  assert.throws(()=>restoredProps.awardVehicle(freshActors[0],{revision:4,awardId:retiredAward}),{status:409});
  const retiredNewAward=makeAward(freshGrants[0],'fixture-retired-model');
  assert.throws(()=>restoredProps.awardVehicle(freshActors[0],{revision:4,awardId:retiredNewAward}),{status:403});
  const activities=createActivities(finalDb,{enabled:true,routes,verifyCurrent:restoredAuthorize,clock:elapsed,wallClock:now});
  assert.deepEqual(activities.status(freshGrants[0]),{active:null,lastResult:completed});
  assert.deepEqual(activities.status(freshGrants[1]),{active:null,lastResult:null});
  assert.throws(()=>activities.start(freshGrants[0],routes[0].id),{code:'fresh-native-evidence-required'});
  assert.throws(()=>activities.observe(freshGrants[1],{sequence:1,observedAtMs:elapsed(),position:[0,0,0]}),{code:'unsafe-evidence'});
  assert.equal(activities.profile(freshGrants[0]).points,25);assert.equal(activities.profile(freshGrants[1]).points,0);
  assert.throws(()=>createActivities(finalDb,{enabled:true,routes:[{...routes[0],points:99}],verifyCurrent:restoredAuthorize,clock:elapsed,wallClock:now}),{code:'route-definition-changed'});
  assert.deepEqual(durableRows(finalDb),expected,'all ownership, pins and exactly one receipt must survive unchanged; raw poses earn zero');
  closeDb();
  console.log(`Encrypted Community domain restore passed (${ageVersion}): profile, two-account property/retired vehicle and route/receipt ownership, wrong key, old sessions/tickets/leases rejected, unfinished attempt not restored, zero raw-pose reward.`);
}finally{
  closeDb();rmSync(root,{recursive:true,force:true});
}
