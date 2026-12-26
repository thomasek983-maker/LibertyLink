// SPDX-License-Identifier: GPL-3.0-only
// Official Community activity engine. In-process trusted adapter interface ONLY.
// This module opens no listener and implements no GTA native, LAN or Story path.
import { createHash, randomBytes } from 'node:crypto';

const scope = Object.freeze({version:1, server:'official-community', context:'Community', mode:'Freeroam'});
const permissions = Object.freeze({lanHost:false,trainer:false,admin:false,op:false,campaign:false});
const kinds = Object.freeze({Taxi:'driver',Cargo:'driver',Race:'driver',CheckpointSprint:'runner'});
const sameKeys=(value, keys)=>value!==null && typeof value==='object' && !Array.isArray(value) &&
  Object.keys(value).length===keys.length && keys.every(k=>Object.hasOwn(value,k));
const same=(a,b)=>Object.entries(b).every(([k,v])=>a[k]===v);
const hex=value=>typeof value==='string' && /^[a-f0-9]{32}$/.test(value);
const opaque=value=>typeof value==='string' && /^[A-Za-z0-9_-]{43}$/.test(value) &&
  Buffer.from(value,'base64url').toString('base64url')===value;
const id=value=>typeof value==='string' && /^[A-Za-z0-9_-]{1,48}$/.test(value);
const point=value=>Array.isArray(value) && value.length===3 && [0,1,2].every(i=>Number.isFinite(value[i])&&Math.abs(value[i])<=100000);
const distance=(a,b)=>Math.hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
const bounded=(n,min,max)=>Number.isSafeInteger(n)&&n>=min&&n<=max;
const grantKeys=[...Object.keys(scope),'accountId','profile','binding','saveKey','leaseMs','permissions'];
const evidenceKeys=['sequence','observedAtMs','position','freeRoam','role','vehicleId','vehicleKind'];
const MAX_SAMPLE_AGE_MS=2000;
const MAX_HISTORY=2048;
const COOLDOWN_MS=5000;

export class ActivityError extends Error {
  constructor(code){super(code);this.name='ActivityError';this.code=code;}
}
const fail=code=>{throw new ActivityError(code);};
function validGrant(g){return sameKeys(g,grantKeys)&&same(g,scope)&&hex(g.accountId)&&hex(g.profile)&&opaque(g.binding)&&
  g.saveKey===`community/v1/${g.profile}/world`&&g.leaseMs===90000&&sameKeys(g.permissions,Object.keys(permissions))&&same(g.permissions,permissions);}
function sameGrant(a,b){return validGrant(a)&&validGrant(b)&&a.accountId===b.accountId&&a.profile===b.profile&&a.binding===b.binding;}
function routeConfig(raw){
  if(!sameKeys(raw,['id','kind','checkpoints','radiusM','timeLimitMs','points'])||!id(raw.id)||!Object.hasOwn(kinds,raw.kind)||
    !Array.isArray(raw.checkpoints)||raw.checkpoints.length<2||raw.checkpoints.length>16||
    (['Taxi','Cargo'].includes(raw.kind)&&raw.checkpoints.length!==2)||!Array.from(raw.checkpoints).every(point)||
    !bounded(raw.radiusM,4,30)||!bounded(raw.timeLimitMs,30000,1800000)||!bounded(raw.points,1,100000)) fail('invalid-route');
  for(let i=0;i<raw.checkpoints.length;i++){
    const p=raw.checkpoints[i];
    for(let j=0;j<i;j++) if(distance(p,raw.checkpoints[j])<Math.max(50,raw.radiusM*2+1)) fail('overlapping-checkpoints');
    if(i>0&&distance(p,raw.checkpoints[i-1])>6000) fail('route-too-long');
  }
  return Object.freeze({...raw,checkpoints:Object.freeze(raw.checkpoints.map(p=>Object.freeze([...p])))});
}
function evidenceValid(e,time){return sameKeys(e,evidenceKeys)&&bounded(e.sequence,1,0xffffffff)&&
  Number.isFinite(e.observedAtMs)&&e.observedAtMs>=0&&e.observedAtMs<=time&&time-e.observedAtMs<=MAX_SAMPLE_AGE_MS&&
  point(e.position)&&e.freeRoam===true&&
  ((e.role==='runner'&&e.vehicleId===null&&e.vehicleKind===null)||
  (e.role==='driver'&&id(e.vehicleId)&&['Taxi','Cargo','Car'].includes(e.vehicleKind)));}
function suitable(e,route){return e.role===kinds[route.kind]&&
  (!['Taxi','Cargo'].includes(route.kind)||e.vehicleKind===route.kind);}
function evidenceCopy(e){return {...e,position:[...e.position]};}
function routeView(route){return {id:route.id,kind:route.kind,radiusM:route.radiusM,timeLimitMs:route.timeLimitMs,
  points:route.points,checkpoints:route.checkpoints.map(p=>[...p])};}

// Durable route IDs are version identifiers, not mutable names. Canonical
// field order is fixed by routeView; JSON normalizes equivalent finite numbers
// (including -0), but retains ordered checkpoints and all scoring parameters.
function routeDefinition(route){
  const definition=JSON.stringify({version:1,...routeView(route)});
  return {definition,fingerprint:createHash('sha256').update(definition,'utf8').digest('hex')};
}
function ownTransaction(db,work){
  // BEGIN outside catch: never roll back a transaction owned by the caller.
  db.exec('BEGIN IMMEDIATE');
  try{const result=work();db.exec('COMMIT');return result;}
  catch(error){if(db.isTransaction!==false)try{db.exec('ROLLBACK');}catch{}throw error;}
}
function migrateActivitySchema(db){
  ownTransaction(db,()=>{
    db.exec(`CREATE TABLE IF NOT EXISTS community_activity_receipts (
      run_id TEXT PRIMARY KEY NOT NULL,
      account_id TEXT NOT NULL REFERENCES community_profiles(account_id) ON DELETE CASCADE,
      profile TEXT NOT NULL REFERENCES community_profiles(profile) ON DELETE CASCADE,
      route_id TEXT NOT NULL,
      kind TEXT NOT NULL CHECK(kind IN ('Taxi','Cargo','Race','CheckpointSprint')),
      elapsed_ms INTEGER NOT NULL CHECK(elapsed_ms>=0 AND elapsed_ms<=1800000),
      points INTEGER NOT NULL CHECK(points>0 AND points<=100000),
      completed INTEGER NOT NULL CHECK(completed>=0),
      route_fingerprint TEXT CHECK(route_fingerprint IS NULL OR length(route_fingerprint)=64)
    );
    CREATE INDEX IF NOT EXISTS community_activity_owner ON community_activity_receipts(account_id,profile,completed);
    CREATE INDEX IF NOT EXISTS community_activity_best ON community_activity_receipts(account_id,profile,route_id,elapsed_ms);
    CREATE INDEX IF NOT EXISTS community_activity_receipt_route ON community_activity_receipts(route_id);`);
    if(!db.prepare('PRAGMA table_info(community_activity_receipts)').all().some(c=>c.name==='route_fingerprint')){
      // Old receipts never stored the route geometry. Preserve them verbatim;
      // NULL explicitly means the historical definition is unknown.
      db.exec('ALTER TABLE community_activity_receipts ADD COLUMN route_fingerprint TEXT CHECK(route_fingerprint IS NULL OR length(route_fingerprint)=64)');
    }
    db.exec(`CREATE TABLE IF NOT EXISTS community_activity_route_versions (
      route_id TEXT PRIMARY KEY NOT NULL,
      legacy_unknown INTEGER NOT NULL CHECK(legacy_unknown IN (0,1)),
      definition TEXT,
      fingerprint TEXT,
      kind TEXT,
      points INTEGER,
      CHECK((legacy_unknown=1 AND definition IS NULL AND fingerprint IS NULL AND kind IS NULL AND points IS NULL) OR
        (legacy_unknown=0 AND definition IS NOT NULL AND fingerprint IS NOT NULL AND length(fingerprint)=64 AND
          fingerprint NOT GLOB '*[^0-9a-f]*' AND kind IS NOT NULL AND kind IN ('Taxi','Cargo','Race','CheckpointSprint') AND
          points IS NOT NULL AND typeof(points)='integer' AND points>=1 AND points<=100000))
    );
    INSERT INTO community_activity_route_versions(route_id,legacy_unknown)
      SELECT DISTINCT r.route_id,1 FROM community_activity_receipts r
      WHERE NOT EXISTS(SELECT 1 FROM community_activity_route_versions v WHERE v.route_id=r.route_id);`);
    // A known definition can never legitimately have a pre-pin/different
    // receipt. Refuse a corrupted or downgraded ledger rather than grouping
    // incompatible records under an apparently valid best-time route ID.
    if(db.prepare(`SELECT 1 FROM community_activity_receipts r JOIN community_activity_route_versions v ON v.route_id=r.route_id
      WHERE v.legacy_unknown=0 AND (r.route_fingerprint IS NOT v.fingerprint OR r.kind IS NOT v.kind OR r.points IS NOT v.points) LIMIT 1`).get())
      fail('receipt-route-version-invalid');
    db.exec(`CREATE TRIGGER IF NOT EXISTS community_activity_route_version_no_update BEFORE UPDATE ON community_activity_route_versions
      BEGIN SELECT RAISE(ABORT,'activity route version immutable'); END;
    CREATE TRIGGER IF NOT EXISTS community_activity_route_version_no_delete BEFORE DELETE ON community_activity_route_versions
      BEGIN SELECT RAISE(ABORT,'activity route version immutable'); END;
    CREATE TRIGGER IF NOT EXISTS community_activity_route_version_no_replace BEFORE INSERT ON community_activity_route_versions
      WHEN EXISTS(SELECT 1 FROM community_activity_route_versions v WHERE v.route_id=NEW.route_id)
      BEGIN SELECT RAISE(ABORT,'activity route version immutable'); END;
    CREATE TRIGGER IF NOT EXISTS community_activity_receipt_pin_required BEFORE INSERT ON community_activity_receipts
      WHEN NEW.route_fingerprint IS NULL OR NOT EXISTS(SELECT 1 FROM community_activity_route_versions v WHERE
        v.route_id=NEW.route_id AND v.legacy_unknown=0 AND v.fingerprint=NEW.route_fingerprint AND v.kind=NEW.kind AND v.points=NEW.points)
      BEGIN SELECT RAISE(ABORT,'activity receipt route pin required'); END;
    CREATE TRIGGER IF NOT EXISTS community_activity_receipt_no_update BEFORE UPDATE ON community_activity_receipts
      BEGIN SELECT RAISE(ABORT,'activity receipt immutable'); END;
    CREATE TRIGGER IF NOT EXISTS community_activity_receipt_no_replace BEFORE INSERT ON community_activity_receipts
      WHEN EXISTS(SELECT 1 FROM community_activity_receipts r WHERE r.run_id=NEW.run_id)
      BEGIN SELECT RAISE(ABORT,'activity receipt immutable'); END;`);
  });
}
function pinActivityCatalog(db,catalog){
  return ownTransaction(db,()=>{
    const pins=new Map(),newRoutes=[];
    const lookup=db.prepare('SELECT legacy_unknown,definition,fingerprint,kind,points FROM community_activity_route_versions WHERE route_id=?');
    for(const route of catalog.values()){
      const pin=routeDefinition(route),current=lookup.get(route.id);
      if(current){
        if(current.legacy_unknown===1)fail('legacy-route-definition-unknown');
        if(current.legacy_unknown!==0||current.definition!==pin.definition||current.fingerprint!==pin.fingerprint||
          current.kind!==route.kind||current.points!==route.points)fail('route-definition-changed');
      }else newRoutes.push({route,...pin});
      pins.set(route.id,pin.fingerprint);
    }
    const insert=db.prepare('INSERT INTO community_activity_route_versions(route_id,legacy_unknown,definition,fingerprint,kind,points) VALUES (?,0,?,?,?,?)');
    for(const {route,definition,fingerprint} of newRoutes)insert.run(route.id,definition,fingerprint,route.kind,route.points);
    return pins;
  });
}

/**
 * `verifyCurrent` must synchronously return the current Entry v1 grant using
 * the *trusted adapter's* bound account + binding. Use non-renewing validation, e.g. b=>entry.inspect(b).
 * It may not read identity, vehicle, pose or privilege data from a client command.
 * `observe` is called only by a proven authoritative native adapter after accepting
 * a fresh owning-player sample. No current LCT1 or HTTP room frame qualifies.
 */
export function createActivities(db,{enabled=false,routes=[],verifyCurrent,clock=()=>performance.now(),wallClock=Date.now,maxTracked=4}={}){
  if(typeof enabled!=='boolean'||!bounded(maxTracked,1,4)||!Array.isArray(routes)||routes.length>128||
    typeof clock!=='function'||typeof wallClock!=='function'||(enabled&&(typeof verifyCurrent!=='function'||routes.length===0))) fail('invalid-config');
  const catalog=new Map();
  for(const raw of routes){const route=routeConfig(raw);if(catalog.has(route.id))fail('duplicate-route');catalog.set(route.id,route);}
  // Active attempts are intentionally not saved. A restart, disconnect, or
  // binding replacement does not resume a job or double-credit a checkpoint.
  const states=new Map();
  let lastTime=-1;
  let clockFault=false;
  let routePins=new Map();
  if(enabled){
    if(db.prepare('PRAGMA foreign_keys').get().foreign_keys!==1) fail('foreign-keys-required');
    // Persist legacy-unknown tombstones even when a supplied catalogue is
    // rejected. A later account deletion must not make old IDs reusable.
    migrateActivitySchema(db);
    routePins=pinActivityCatalog(db,catalog);
  }
  function ready(){if(!enabled)fail('activities-disabled');}
  function timeNow(){
    const t=clock();
    if(clockFault||!Number.isFinite(t)||t<0||t<lastTime){states.clear();clockFault=true;fail('clock-invalid');}
    lastTime=t;return t;
  }
  function wallNow(){const t=wallClock();if(!bounded(t,0,Number.MAX_SAFE_INTEGER-COOLDOWN_MS))fail('clock-invalid');return t;}
  function erase(grant){const state=states.get(grant.accountId);if(state?.grant.binding===grant.binding&&state.grant.profile===grant.profile)states.delete(grant.accountId);}
  function authorize(grant){
    ready();
    if(!validGrant(grant))fail('invalid-grant');
    const prior=states.get(grant.accountId);
    if(prior?.closedAt!==null&&prior?.closedAt!==undefined&&sameGrant(prior.grant,grant))fail('binding-disconnected');
    let current;
    try{current=verifyCurrent({...scope,accountId:grant.accountId,binding:grant.binding});}catch{erase(grant);fail('binding-not-current');}
    if(!sameGrant(grant,current)||db.prepare('SELECT 1 FROM community_profiles WHERE account_id=? AND profile=?').get(grant.accountId,grant.profile)===undefined){erase(grant);fail('binding-not-current');}
    return {...current,permissions:{...permissions}};
  }
  function ensureState(grant,time,allocate=false){
    let state=states.get(grant.accountId);
    if(state&&!sameGrant(state.grant,grant)){states.delete(grant.accountId);state=undefined;}
    if(!state&&allocate){
      // Reap revoked bindings before capacity check. Preserve sequence cursors
      // for still-current bindings even after scene changes or stale evidence.
      for(const owned of states.values())if(owned.closedAt===null)try{authorize(owned.grant);}catch(error){if(!(error instanceof ActivityError))throw error;}
      prune(time);
      if(states.size>=maxTracked)fail('capacity');
      state={grant,latest:null,lastSequence:0,lastObservedAtMs:-1,run:null,lastResult:null,pendingReceipt:null,closedAt:null};states.set(grant.accountId,state);
    }
    return state;
  }
  function prune(t){for(const [account,state] of states){
    if(state.closedAt!==null&&t-state.closedAt>=90000){states.delete(account);continue;}
    if(!state.latest||t-state.latest.observedAtMs>MAX_SAMPLE_AGE_MS){if(state.run)terminate(state,'sample-gap');state.latest=null;}
    else if(state.run&&t-state.run.started>=state.run.route.timeLimitMs){state.run=null;state.lastResult={status:'expired'};}
  }}
  function resultView(state,t){
    if(!state?.run){recoverPendingReceipt(state);return {active:null,lastResult:state?.lastResult?{...state.lastResult}:null};}
    const run=state.run;
    return {active:{runId:run.id,routeId:run.route.id,kind:run.route.kind,nextCheckpoint:run.next,
      checkpoints:run.route.checkpoints.length,remainingMs:Math.max(0,Math.floor(run.route.timeLimitMs-t+run.started))},lastResult:null};
  }
  function receiptTotals(grant){return db.prepare(`SELECT COUNT(*) AS completions, COALESCE(SUM(points),0) AS points,
    MAX(completed) AS latest FROM community_activity_receipts WHERE account_id=? AND profile=?`).get(grant.accountId,grant.profile);}
  // Never present an uncommitted value as a durable receipt, including when
  // BEGIN failed because the caller already owns a SQLite transaction.
  function requireCommittedReceipts(){if(db.isTransaction===true)fail('receipt-unavailable');}
  function receiptView(row){
    if(!row)return null;
    if(!hex(row.run_id)||!id(row.route_id)||!Object.hasOwn(kinds,row.kind)||
      !bounded(row.elapsed_ms,0,1800000)||!bounded(row.points,1,100000))fail('receipt-invalid');
    return {status:'completed',runId:row.run_id,routeId:row.route_id,kind:row.kind,elapsedMs:row.elapsed_ms,points:row.points};
  }
  function lastCommittedReceipt(grant,runId=null){
    requireCommittedReceipts();
    const sql=`SELECT run_id,route_id,kind,elapsed_ms,points FROM community_activity_receipts WHERE account_id=? AND profile=?`;
    const row=runId===null?db.prepare(sql+' ORDER BY completed DESC,run_id DESC LIMIT 1').get(grant.accountId,grant.profile):
      db.prepare(sql+' AND run_id=?').get(grant.accountId,grant.profile,runId);
    return receiptView(row);
  }
  function recoverPendingReceipt(state){
    if(!state?.pendingReceipt)return;
    // An exception can happen after the durable COMMIT but before a response.
    // Look up only this exact server-generated run ID for this account/profile;
    // never retry an INSERT or mistake an older award for this attempt.
    const receipt=lastCommittedReceipt(state.grant,state.pendingReceipt);
    state.pendingReceipt=null;
    if(receipt)state.lastResult=receipt;
  }
  function terminate(state,status){state.run=null;state.lastResult={status};state.pendingReceipt=null;}
  // Evidence/scene lifecycle is independent of the last activity outcome.
  // Only an active attempt can be interrupted; idle events must not erase a
  // completed/aborted result or an exact receipt whose commit is unresolved.
  function interruptActive(state,status){if(state.run)terminate(state,status);}
  function complete(state,time){
    // Advancing the final checkpoint consumed the attempt, even if auth,
    // the wall clock or BEGIN fails. Never leave an active cursor pointing
    // past the route. Only an exact durable receipt may change this outcome.
    const run=state.run;
    terminate(state,'not-credited');state.pendingReceipt=run.id;
    let ownsTransaction=false;
    try{
      // Reverify immediately before the single atomic reward insert.
      const g=authorize(state.grant),completed=wallNow();
      const elapsed=Math.floor(time-run.started),points=run.route.points;
      db.exec('BEGIN IMMEDIATE');ownsTransaction=true;
      const totals=receiptTotals(g);
      if(totals.completions>=MAX_HISTORY)fail('history-full');
      if(totals.latest!==null&&completed-totals.latest<COOLDOWN_MS)fail('cooldown');
      const r=db.prepare(`INSERT INTO community_activity_receipts
         (run_id,account_id,profile,route_id,kind,elapsed_ms,points,completed,route_fingerprint) VALUES (?,?,?,?,?,?,?,?,?)`)
        .run(run.id,g.accountId,g.profile,run.route.id,run.route.kind,elapsed,points,completed,routePins.get(run.route.id));
      if(r.changes!==1)fail('receipt-failed');
      db.exec('COMMIT');ownsTransaction=false;
      state.lastResult={status:'completed',runId:run.id,routeId:run.route.id,kind:run.route.kind,elapsedMs:elapsed,points};
      state.pendingReceipt=null;
    }catch(error){
      // If BEGIN failed we do not own the caller's transaction. If COMMIT
      // succeeded but its acknowledgement was lost, there is no transaction
      // to roll back. Keep the exact receipt ID for committed-state recovery.
      if(ownsTransaction&&db.isTransaction!==false)try{db.exec('ROLLBACK');}catch{}
      throw error;
    }
    return resultView(state,time);
  }
  function observe(grant,e){
    const t=timeNow();const current=authorize(grant);const state=ensureState(current,t,true);
    recoverPendingReceipt(state);
    if(!evidenceValid(e,t)){
      state.latest=null;interruptActive(state,'unsafe-or-stale');fail('unsafe-evidence');
    }
    const old=state.latest;
    if(e.sequence<=state.lastSequence||e.observedAtMs<=state.lastObservedAtMs)fail('stale-sequence');
    state.lastSequence=e.sequence;state.lastObservedAtMs=e.observedAtMs;
    // Receiving a new packet after a freshness gap is not continuity proof.
    if(old&&e.observedAtMs-old.observedAtMs>MAX_SAMPLE_AGE_MS){interruptActive(state,'sample-gap');state.latest=evidenceCopy(e);return resultView(state,t);}
    const run=state.run;
    if(run){
      if(t-run.started>=run.route.timeLimitMs){terminate(state,'expired');}
      else if(!old||!suitable(e,run.route)||e.vehicleId!==run.vehicleId||e.vehicleKind!==run.vehicleKind){terminate(state,'vehicle-or-role-changed');}
      else{
        // Bounded replenishing movement slack; never grant a new teleport
        // allowance per packet. Plausible movement is not anti-cheat proof.
        const dt=(e.observedAtMs-old.observedAtMs)/1000;
        const speed=e.role==='runner'?14:90;
        const travelled=distance(old.position,e.position);
        const available=speed*dt+run.slack;
        if(travelled>available){terminate(state,'movement-discontinuity');state.latest=null;fail('impossible-movement');}
        run.slack=Math.min(15,available-travelled);
        if(e.observedAtMs>=run.started&&distance(e.position,run.route.checkpoints[run.next])<=run.route.radiusM){
          run.next++;
          if(run.next===run.route.checkpoints.length){state.latest=evidenceCopy(e);return complete(state,t);}
        }
      }
    }
    state.latest=evidenceCopy(e);
    return resultView(state,t);
  }
  function start(grant,routeId){
    const t=timeNow();const current=authorize(grant);prune(t);const state=ensureState(current,t);
    if(!id(routeId)||!catalog.has(routeId))fail('unknown-route');
    if(state?.run)fail('already-active');
    if(!state?.latest||!evidenceValid(state.latest,t))fail('fresh-native-evidence-required');
    const route=catalog.get(routeId);
    if(!suitable(state.latest,route))fail('wrong-role-or-vehicle');
    recoverPendingReceipt(state);requireCommittedReceipts();
    const totals=receiptTotals(current);
    if(totals.completions>=MAX_HISTORY)fail('history-full');
    if(totals.latest!==null&&wallNow()-totals.latest<COOLDOWN_MS)fail('cooldown');
    state.run={id:randomBytes(16).toString('hex'),route,started:t,next:0,slack:15,
      vehicleId:state.latest.vehicleId,vehicleKind:state.latest.vehicleKind};
    state.lastResult=null;state.pendingReceipt=null;
    return resultView(state,t);
  }
  function abort(grant){const t=timeNow();const current=authorize(grant);const state=ensureState(current,t);if(state?.run)terminate(state,'aborted');return resultView(state,t);}
  // Trusted adapter on any disconnect, unsafe scene, revoked/current binding
  // replacement. An obsolete binding cannot cancel the replacement's run.
  function invalidate(grant){
    ready();if(!validGrant(grant))fail('invalid-grant');const state=states.get(grant.accountId);
    if(state&&sameGrant(state.grant,grant)){state.latest=null;interruptActive(state,'adapter-invalidated');}
  }
  // A transport disconnect is terminal for this attempt. A later socket must
  // complete Entry reconnect (and rotate binding) before submitting evidence.
  function disconnect(grant){
    ready();if(!validGrant(grant))fail('invalid-grant');const state=states.get(grant.accountId);
    if(state&&sameGrant(state.grant,grant)&&state.closedAt===null){state.closedAt=timeNow();state.latest=null;interruptActive(state,'disconnected');}
  }
  function sweep(){
    ready();const t=timeNow();prune(t);
    // Do not renew a disconnected/stale lease forever just because a sequence
    // cursor remains. The transport must close or rotate that binding itself.
    for(const state of states.values())if(state.latest)try{authorize(state.grant);}catch(error){if(!(error instanceof ActivityError))throw error;}
  }
  function status(grant){
    const t=timeNow(),current=authorize(grant);prune(t);
    const view=resultView(ensureState(current,t),t);
    // A lost response, disconnect or process restart cannot hide a committed
    // award. Preserve explicit in-memory active/terminal state when available.
    return view.active||view.lastResult?view:{active:null,lastResult:lastCommittedReceipt(current)};
  }
  function list(grant){authorize(grant);return [...catalog.values()].map(routeView);}
  function profile(grant){
    const current=authorize(grant);requireCommittedReceipts();const totals=receiptTotals(current);
    const best=db.prepare(`SELECT route_id AS routeId, MIN(elapsed_ms) AS bestMs, COUNT(*) AS completions
      FROM community_activity_receipts WHERE account_id=? AND profile=? GROUP BY route_id ORDER BY route_id`).all(current.accountId,current.profile);
    return {points:totals.points,completions:totals.completions,best:best.map(row=>({...row}))};
  }
  return Object.freeze({list,start,observe,abort,invalidate,disconnect,sweep,status,profile});
}
