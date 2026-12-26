// SPDX-License-Identifier: GPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import { DatabaseSync } from 'node:sqlite';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { randomBytes } from 'node:crypto';
import { createEntry } from './entry.mjs';
import { createActivities, ActivityError } from './activities.mjs';

const scope={version:1,server:'official-community',context:'Community',mode:'Freeroam'};
const token=()=>randomBytes(32).toString('base64url');
const accountId=i=>i.toString(16).padStart(32,'0');
const route=(id,kind,points=125,checkpoints=[[50,0,0],[150,0,0]])=>({id,kind,points,checkpoints,radiusM:8,timeLimitMs:30000});
const routes=[route('taxi-v1','Taxi'),route('cargo-v1','Cargo',175),route('race-v1','Race',220,[[50,0,0],[150,0,0],[250,0,0]]),route('sprint-v1','CheckpointSprint',80,[[50,0,0],[100,0,0]])];
const rejects=(fn,code)=>assert.throws(fn,error=>error instanceof ActivityError&&error.code===code);

function fixture(t,{database=':memory:',existing=false,enabled=true,maxTracked=4,clockState={t:1000,wall:1700000000000}}={}){
  const db=new DatabaseSync(database);
  t.after(()=>db.close());
  db.exec(`PRAGMA foreign_keys=ON; CREATE TABLE IF NOT EXISTS accounts (id TEXT PRIMARY KEY, username TEXT NOT NULL, salt TEXT NOT NULL, hash TEXT NOT NULL, created INTEGER NOT NULL);
  CREATE TABLE IF NOT EXISTS sessions (hash TEXT PRIMARY KEY,account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,expires INTEGER NOT NULL);`);
  const entry=createEntry(db,()=>clockState.wall,(status,message)=>{throw Error(`${status} ${message}`);},()=>clockState.t);
  if(!existing) for(let i=1;i<=6;i++){
    db.prepare('INSERT INTO accounts VALUES (?,?,?,?,?)').run(accountId(i),`user${i}`,'salt','hash',clockState.wall);
    db.prepare('INSERT INTO sessions VALUES (?,?,?)').run(`session-${i}`,accountId(i),clockState.wall+10000000);
  }
  function join(i,previous=null){
    const challenge=token();
    const issued=entry.issue({...scope,challenge,previous},{account:{id:accountId(i)},hashed:`session-${i}`});
    return entry.redeem({...scope,ticket:issued.ticket,challenge,previous});
  }
  const engine=createActivities(db,{enabled,routes,maxTracked,verifyCurrent:body=>entry.verify(body,false),clock:()=>clockState.t,wallClock:()=>clockState.wall});
  function advance(ms){clockState.t+=ms;clockState.wall+=ms;}
  function sample(sequence,x,extra={}){return {sequence,observedAtMs:clockState.t,position:[x,0,0],freeRoam:true,role:'driver',vehicleId:'vehicle-1',vehicleKind:'Taxi',...extra};}
  function observe(g,seq,x,extra={},delta=1000){advance(delta);return engine.observe(g,sample(seq,x,extra));}
  function finishTaxi(g,seq=1){observe(g,seq,0);engine.start(g,'taxi-v1');observe(g,seq+1,50);observe(g,seq+2,100);return observe(g,seq+3,150);}
  return {db,entry,engine,join,advance,sample,observe,finishTaxi,clockState};
}

test('activities disabled by default, invalid configuration or duplicate/overlap routes rejected',t=>{
  const {db,join,engine}=fixture(t,{enabled:false});const g=join(1);
  rejects(()=>engine.list(g),'activities-disabled');
  assert.equal(db.prepare("SELECT name FROM sqlite_master WHERE name='community_activity_receipts'").get(),undefined);
  rejects(()=>createActivities(db,{enabled:true,routes}),'invalid-config');
  rejects(()=>createActivities(db,{routes:[route('x','Taxi',0)]}),'invalid-route');
  rejects(()=>createActivities(db,{routes:[routes[0],routes[0]]}),'duplicate-route');
  rejects(()=>createActivities(db,{routes:[route('x','Race',100,[[0,0,0],[10,0,0]])]}),'overlapping-checkpoints');
  rejects(()=>createActivities(db,{routes:[route('x','Taxi',100,[[0,0,0],[7000,0,0]])]}),'route-too-long');
});

test('taxi checkpoints completed in order; one persistent receipt and no client reward operation',t=>{
  const f=fixture(t),g=f.join(1),{engine}=f;
  assert.equal(engine.complete,undefined);
  rejects(()=>engine.start(g,'taxi-v1'),'fresh-native-evidence-required');
  f.observe(g,1,100);const start=engine.start(g,'taxi-v1');assert.equal(start.active.nextCheckpoint,0);
  rejects(()=>engine.start(g,'taxi-v1'),'already-active');
  assert.equal(f.observe(g,2,150).active.nextCheckpoint,0); // destination first is not completion
  assert.equal(f.observe(g,3,100).active.nextCheckpoint,0);
  assert.equal(f.observe(g,4,50).active.nextCheckpoint,1);
  assert.equal(f.observe(g,5,100).active.nextCheckpoint,1);
  const done=f.observe(g,6,150);
  assert.equal(done.active,null);assert.equal(done.lastResult.status,'completed');assert.equal(done.lastResult.points,125);
  assert.equal(done.lastResult.elapsedMs,5000);
  assert.deepEqual(engine.profile(g),{points:125,completions:1,best:[{routeId:'taxi-v1',bestMs:5000,completions:1}]});
  rejects(()=>engine.observe(g,f.sample(6,150)),'stale-sequence');
  f.observe(g,7,150);assert.equal(engine.profile(g).completions,1);
  rejects(()=>engine.start(g,'taxi-v1'),'cooldown');
  const other=f.join(2);assert.equal(engine.profile(other).points,0);
  assert.equal(JSON.stringify(done).includes(g.binding),false);assert.equal(JSON.stringify(engine.list(g)).includes(g.profile),false);
  assert.equal(f.db.prepare('SELECT COUNT(*) AS n FROM community_activity_receipts').get().n,1);
});

test('cargo and race require independently verified compatible driver; vehicle continuity enforced',t=>{
  const f=fixture(t),g=f.join(1),{engine}=f;
  f.observe(g,1,0);rejects(()=>engine.start(g,'cargo-v1'),'wrong-role-or-vehicle');
  f.observe(g,2,0,{vehicleKind:'Cargo'});engine.start(g,'cargo-v1');
  f.observe(g,3,50,{vehicleKind:'Cargo'});
  const stopped=f.observe(g,4,100,{vehicleKind:'Cargo',vehicleId:'other-truck'});
  assert.equal(stopped.lastResult.status,'vehicle-or-role-changed');assert.equal(engine.profile(g).points,0);
  engine.start(g,'race-v1'); // any accepted owning driver, including cargo
  f.observe(g,5,50,{vehicleKind:'Cargo',vehicleId:'other-truck'});
  f.observe(g,6,100,{vehicleKind:'Cargo',vehicleId:'other-truck'});
  f.observe(g,7,150,{vehicleKind:'Cargo',vehicleId:'other-truck'});
  f.observe(g,8,200,{vehicleKind:'Cargo',vehicleId:'other-truck'});
  const done=f.observe(g,9,250,{vehicleKind:'Cargo',vehicleId:'other-truck'});
  assert.equal(done.lastResult.points,220);assert.equal(engine.profile(g).completions,1);
});

test('checkpoint sprint requires on-foot verified evidence and records best elapsed time',t=>{
  const f=fixture(t),g=f.join(1),{engine}=f;
  f.observe(g,1,0);rejects(()=>engine.start(g,'sprint-v1'),'wrong-role-or-vehicle');
  const runner={role:'runner',vehicleId:null,vehicleKind:null};
  f.observe(g,2,0,runner);engine.start(g,'sprint-v1');
  let done;for(let i=1;i<=10;i++)done=f.observe(g,i+2,i*10,runner);
  assert.equal(done.lastResult.status,'completed');assert.deepEqual(engine.profile(g),{points:80,completions:1,best:[{routeId:'sprint-v1',bestMs:10000,completions:1}]});
});

test('grant scope/privileges, foreign profile and superseded bindings fail closed',t=>{
  const f=fixture(t),a=f.join(1),b=f.join(2),{engine}=f;
  rejects(()=>engine.profile({...a,mode:'Story'}),'invalid-grant');
  rejects(()=>engine.profile({...a,permissions:{...a.permissions,admin:true}}),'invalid-grant');
  rejects(()=>engine.profile({...a,profile:b.profile,saveKey:b.saveKey}),'binding-not-current');
  f.observe(a,1,0);engine.start(a,'taxi-v1');f.observe(a,2,50);
  const renewed=f.join(1,a.binding);assert.equal(renewed.profile,a.profile);
  rejects(()=>engine.status(a),'binding-not-current');
  assert.equal(engine.status(renewed).active,null);
  f.observe(renewed,1,0);engine.start(renewed,'taxi-v1');
  engine.invalidate(a);assert.ok(engine.status(renewed).active); // old binding cannot cancel new one
  f.entry.revoke('session-1');rejects(()=>engine.observe(renewed,f.sample(2,50)),'binding-not-current');
  rejects(()=>engine.profile(renewed),'binding-not-current');
  assert.equal(f.db.prepare('SELECT COUNT(*) AS n FROM community_activity_receipts').get().n,0);
});

test('unsafe mode, future/stale samples, replay, client-shaped extra fields never earn points',t=>{
  const f=fixture(t),g=f.join(1),{engine}=f;
  f.observe(g,1,0);engine.start(g,'taxi-v1');
  rejects(()=>engine.observe(g,f.sample(1,50)),'stale-sequence');
  rejects(()=>f.observe(g,2,50,{freeRoam:false}),'unsafe-evidence');
  assert.equal(engine.status(g).active,null);
  f.observe(g,3,50);engine.start(g,'taxi-v1');
  rejects(()=>f.observe(g,4,150,{observedAtMs:f.clockState.t+10000}),'unsafe-evidence');
  assert.equal(engine.status(g).active,null);
  f.observe(g,5,0);engine.start(g,'taxi-v1');
  rejects(()=>f.observe(g,6,50,{points:999999}),'unsafe-evidence');
  assert.equal(engine.profile(g).points,0);
  f.observe(g,7,0);engine.start(g,'taxi-v1');engine.invalidate(g);
  rejects(()=>engine.observe(g,f.sample(7,50)),'stale-sequence');
  rejects(()=>engine.start(g,'taxi-v1'),'fresh-native-evidence-required');
  assert.equal(engine.profile(g).completions,0);
});

test('sample gap and impossible cumulative movement abort; no scoring on expired or aborted work',t=>{
  const f=fixture(t),g=f.join(1),{engine}=f;
  f.observe(g,1,0);engine.start(g,'taxi-v1');
  const gap=f.observe(g,2,50,{},2100);assert.equal(gap.lastResult.status,'sample-gap');
  engine.start(g,'taxi-v1');
  f.observe(g,3,64,{},10); // consumes almost all initial movement slack
  rejects(()=>f.observe(g,4,78,{},10),'impossible-movement');
  assert.equal(engine.status(g).active,null);
  f.observe(g,5,0);engine.start(g,'taxi-v1');engine.abort(g);assert.equal(engine.profile(g).points,0);
  f.observe(g,6,0);engine.start(g,'taxi-v1');
  for(let i=7;i<=36;i++)f.observe(g,i,0);
  assert.equal(engine.status(g).lastResult.status,'expired');assert.equal(engine.profile(g).points,0);
});

test('capacity bounded and revoked binding reaped; monotonic clock rollback latches fail-closed',t=>{
  const f=fixture(t,{maxTracked:1}),a=f.join(1),b=f.join(2),{engine}=f;
  f.observe(a,1,0);rejects(()=>f.observe(b,1,0),'capacity');
  f.entry.revoke('session-1');f.observe(b,2,0);engine.start(b,'taxi-v1');
  f.clockState.t-=10;rejects(()=>engine.status(b),'clock-invalid');f.advance(1000);
  rejects(()=>engine.status(b),'clock-invalid');
});

test('receipt insertion failure aborts run with zero credit; repeat delivery cannot pay twice',t=>{
  const f=fixture(t),g=f.join(1),{engine,db}=f;
  db.exec("CREATE TRIGGER reject_receipt BEFORE INSERT ON community_activity_receipts BEGIN SELECT RAISE(ABORT,'fixture failure'); END;");
  f.observe(g,1,0);engine.start(g,'taxi-v1');f.observe(g,2,50);f.observe(g,3,100);
  assert.throws(()=>f.observe(g,4,150),/fixture failure/);
  assert.equal(engine.status(g).lastResult.status,'not-credited');assert.equal(engine.profile(g).points,0);
  db.exec('DROP TRIGGER reject_receipt');f.finishTaxi(g,5);
  assert.equal(engine.profile(g).points,125);rejects(()=>engine.observe(g,f.sample(8,150)),'stale-sequence');
  assert.equal(engine.profile(g).completions,1);
});

test('restart preserves receipts and account profile but never resumes prior active job',()=>{
  const directory=mkdtempSync(join(tmpdir(),'ll-activity-'));const database=join(directory,'db.sqlite');
  const hooks=[];const t={after:fn=>hooks.push(fn)};
  try{
    const a=fixture(t,{database});const g=a.join(1);const completed=a.finishTaxi(g).lastResult;a.advance(6000);a.observe(g,5,0);a.engine.start(g,'taxi-v1');
    hooks.pop()();
    const b=fixture(t,{database,existing:true,clockState:{...a.clockState}}),next=b.join(1);
    assert.equal(next.profile,g.profile);assert.notEqual(next.binding,g.binding);
    assert.deepEqual(b.engine.status(next),{active:null,lastResult:completed});assert.equal(b.engine.profile(next).points,125);
    rejects(()=>b.engine.start(next,'taxi-v1'),'fresh-native-evidence-required');
    b.db.prepare('DELETE FROM accounts WHERE id=?').run(next.accountId);
    assert.equal(b.db.prepare('SELECT COUNT(*) AS n FROM community_activity_receipts').get().n,0);
  }finally{while(hooks.length)hooks.pop()();rmSync(directory,{recursive:true,force:true});}
});

test('history cap prevents unbounded per-account receipts and further reward attempts',t=>{
  const f=fixture(t),g=f.join(1),{db,engine}=f;
  const insert=db.prepare('INSERT INTO community_activity_receipts VALUES (?,?,?,?,?,?,?,?)');
  db.exec('BEGIN');for(let i=0;i<2048;i++)insert.run(accountId(i),g.accountId,g.profile,'taxi-v1','Taxi',1000,1,0);db.exec('COMMIT');
  f.observe(g,1,0);rejects(()=>engine.start(g,'taxi-v1'),'history-full');assert.equal(engine.profile(g).completions,2048);
});

test('sparse coordinates cannot poison movement slack; trusted disconnect discards attempt',t=>{
  const f=fixture(t),g=f.join(1),{engine}=f;
  f.observe(g,1,0);engine.start(g,'taxi-v1');
  rejects(()=>f.observe(g,2,50,{position:Array(3)}),'unsafe-evidence');
  assert.equal(engine.profile(g).points,0);
  f.observe(g,3,0);engine.start(g,'taxi-v1');
  engine.disconnect(g);
  rejects(()=>f.observe(g,4,50),'binding-disconnected');
  const next=f.join(1,g.binding);
  assert.equal(engine.status(next).active,null);
  rejects(()=>engine.start(next,'taxi-v1'),'fresh-native-evidence-required');
});

test('failure to acquire reward transaction terminates completed attempt without rolling back caller transaction',t=>{
  const f=fixture(t),g=f.join(1),{engine,db}=f;
  f.observe(g,1,0);engine.start(g,'taxi-v1');f.observe(g,2,50);f.observe(g,3,100);
  db.exec('BEGIN');
  assert.throws(()=>f.observe(g,4,150),/transaction/i);
  assert.equal(db.isTransaction,true); // not our transaction: never roll it back
  rejects(()=>engine.status(g),'receipt-unavailable');
  rejects(()=>engine.profile(g),'receipt-unavailable');
  db.exec('ROLLBACK');
  assert.deepEqual(engine.status(g),{active:null,lastResult:{status:'not-credited'}});
  assert.equal(f.observe(g,5,150).active,null); // never index a nonexistent next checkpoint
  assert.equal(engine.profile(g).points,0);
  f.finishTaxi(g,6);assert.equal(engine.profile(g).completions,1);
});

test('invalid reward clock on final checkpoint leaves a terminal failure, not a wedged attempt',t=>{
  const f=fixture(t),g=f.join(1);let badWall=false;
  const engine=createActivities(f.db,{enabled:true,routes,verifyCurrent:b=>f.entry.verify(b,false),
    clock:()=>f.clockState.t,wallClock:()=>badWall?NaN:f.clockState.wall});
  function observe(seq,x){f.advance(1000);return engine.observe(g,f.sample(seq,x));}
  observe(1,0);engine.start(g,'taxi-v1');observe(2,50);observe(3,100);badWall=true;
  rejects(()=>observe(4,150),'clock-invalid');badWall=false;
  assert.deepEqual(engine.status(g),{active:null,lastResult:{status:'not-credited'}});
  assert.equal(observe(5,150).active,null);assert.equal(engine.profile(g).points,0);
});

test('committed last result is recoverable after binding replacement, isolated to its account',t=>{
  const f=fixture(t),g=f.join(1),other=f.join(2);const {engine}=f;
  const done=f.finishTaxi(g).lastResult;const next=f.join(1,g.binding);
  assert.deepEqual(engine.status(next),{active:null,lastResult:done});
  assert.deepEqual(engine.status(other),{active:null,lastResult:null});
  assert.equal(JSON.stringify(engine.status(next)).includes(next.binding),false);
  f.advance(6000);f.observe(next,1,0);engine.start(next,'taxi-v1');engine.abort(next);
  assert.deepEqual(engine.status(next),{active:null,lastResult:{status:'aborted'}});
  assert.equal(engine.profile(next).completions,1);
});

test('uncertain acknowledgement after commit recovers exact durable receipt without additional credit',t=>{
  const f=fixture(t),g=f.join(1);let failAfterCommit=false;
  const wrapper={prepare:sql=>f.db.prepare(sql),get isTransaction(){return f.db.isTransaction;},exec(sql){
    f.db.exec(sql);if(failAfterCommit&&sql==='COMMIT'){failAfterCommit=false;throw Error('fixture lost commit acknowledgement');}
  }};
  const engine=createActivities(wrapper,{enabled:true,routes,verifyCurrent:b=>f.entry.verify(b,false),
    clock:()=>f.clockState.t,wallClock:()=>f.clockState.wall});
  function observe(seq,x){f.advance(1000);return engine.observe(g,f.sample(seq,x));}
  observe(1,0);const runId=engine.start(g,'taxi-v1').active.runId;observe(2,50);observe(3,100);failAfterCommit=true;
  assert.throws(()=>observe(4,150),/fixture lost commit acknowledgement/);
  assert.equal(f.db.isTransaction,false);
  engine.invalidate(g); // routine native scene reset must not discard pending exact receipt recovery
  assert.deepEqual(engine.status(g),{active:null,lastResult:{status:'completed',runId,routeId:'taxi-v1',kind:'Taxi',elapsedMs:3000,points:125}});
  rejects(()=>engine.observe(g,f.sample(4,150)),'stale-sequence');
  assert.equal(observe(5,150).active,null);assert.equal(engine.profile(g).points,125);assert.equal(engine.profile(g).completions,1);
});

for(const event of ['invalidate','sample-gap','unsafe-evidence'])test(`idle ${event} does not replace the last committed job outcome`,t=>{
  // File-backed SQLite makes the receipt path identical to persistent service use.
  // Coordinates and role here are disposable trusted-adapter fixtures only.
  const directory=mkdtempSync(join(tmpdir(),'ll-activity-idle-'));
  const hooks=[];t.after(()=>{while(hooks.length)hooks.pop()();rmSync(directory,{recursive:true,force:true});});
  const f=fixture({after:fn=>hooks.push(fn)},{database:join(directory,'db.sqlite')});
  const g=f.join(1),{engine}=f,completed=f.finishTaxi(g).lastResult;
  if(event==='invalidate')engine.invalidate(g);
  if(event==='sample-gap')assert.deepEqual(f.observe(g,5,150,{},2100).lastResult,completed);
  if(event==='unsafe-evidence')rejects(()=>f.observe(g,5,150,{freeRoam:false}),'unsafe-evidence');
  assert.deepEqual(engine.status(g),{active:null,lastResult:completed});
  if(event!=='sample-gap')rejects(()=>engine.start(g,'taxi-v1'),'fresh-native-evidence-required');
  else rejects(()=>engine.start(g,'taxi-v1'),'cooldown');
  rejects(()=>engine.observe(g,f.sample(4,150)),'stale-sequence');
  assert.equal(engine.profile(g).completions,1);assert.equal(engine.profile(g).points,125);
  assert.equal(f.db.prepare('SELECT COUNT(*) AS n FROM community_activity_receipts').get().n,1);
});

test('actual active interruption remains visible, later idle invalidation does not invent a new outcome',t=>{
  const f=fixture(t),g=f.join(1),{engine}=f;
  f.observe(g,1,0);engine.invalidate(g);assert.deepEqual(engine.status(g),{active:null,lastResult:null});
  f.observe(g,2,0);engine.start(g,'taxi-v1');f.observe(g,3,50);engine.abort(g);
  engine.invalidate(g);assert.deepEqual(engine.status(g),{active:null,lastResult:{status:'aborted'}});
  f.observe(g,4,0);engine.start(g,'taxi-v1');engine.invalidate(g);
  assert.deepEqual(engine.status(g),{active:null,lastResult:{status:'adapter-invalidated'}});
  assert.equal(engine.profile(g).points,0);rejects(()=>engine.start(g,'taxi-v1'),'fresh-native-evidence-required');
  const next=f.join(1,g.binding);f.observe(next,1,0);engine.start(next,'taxi-v1');
  engine.invalidate(g);engine.disconnect(g);assert.ok(engine.status(next).active);
});
