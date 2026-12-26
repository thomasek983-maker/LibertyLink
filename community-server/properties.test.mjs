// SPDX-License-Identifier: GPL-3.0-only
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { DatabaseSync } from 'node:sqlite';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { createEntry } from './entry.mjs';
import { createProperties } from './properties.mjs';

const scope={version:1,server:'official-community',context:'Community',mode:'Freeroam'};
const catalog={
  apartments:[{id:'apt-a',label:'Fixture apartment A'},{id:'apt-b',label:'Fixture apartment B'}],
  garages:[{id:'garage-a',label:'Fixture garage A',capacity:2},{id:'garage-b',label:'Fixture garage B',capacity:1}],
  vehicleModels:[{id:'model-a',label:'Fixture vehicle A'}],
};
const accountA='a'.repeat(32), accountB='b'.repeat(32);
const hashA='1'.repeat(64), hashB='2'.repeat(64);
const reject=(status,message)=>{throw Object.assign(new Error(message),{status});};
const status=n=>({status:n});
const actor=g=>({...scope,accountId:g.accountId,binding:g.binding});
const claim=(revision,catalogId)=>({revision,catalogId});
const release=(revision,ownershipId)=>({revision,ownershipId});

function database(path=':memory:') {
  const db=new DatabaseSync(path);
  db.exec(`PRAGMA foreign_keys=ON;
    CREATE TABLE IF NOT EXISTS accounts (id TEXT PRIMARY KEY, username TEXT NOT NULL);
    CREATE TABLE IF NOT EXISTS sessions (hash TEXT PRIMARY KEY, account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE, expires INTEGER NOT NULL);`);
  return db;
}
function createFixture(db,options={}) {
  let time=1000, elapsed=0, nonce=0;
  db.prepare('INSERT OR IGNORE INTO accounts VALUES (?,?)').run(accountA,'Alpha');
  db.prepare('INSERT OR IGNORE INTO accounts VALUES (?,?)').run(accountB,'Beta');
  db.prepare('INSERT OR IGNORE INTO sessions VALUES (?,?,?)').run(hashA,accountA,time+1000000);
  db.prepare('INSERT OR IGNORE INTO sessions VALUES (?,?,?)').run(hashB,accountB,time+1000000);
  const entry=createEntry(db,()=>time,reject,()=>elapsed);
  const authorize=data=>entry.verify(data,false);
  const properties=createProperties(db,{authorize,catalog,reject,...options});
  function admit(id=accountA,previous=null) {
    const data={...scope,challenge:Buffer.alloc(32,++nonce).toString('base64url'),previous};
    const ticket=entry.issue(data,{account:{id},hashed:id===accountA?hashA:hashB});
    return entry.redeem({...data,ticket:ticket.ticket});
  }
  return {properties,entry,authorize,admit,advance(ms){time+=ms;elapsed+=ms;}};
}

test('unique private apartment/garage ownership and replay-safe release',()=>{
  const db=database();
  try {
    const {properties:p,admit}=createFixture(db);
    const a=actor(admit()),b=actor(admit(accountB));
    assert.deepEqual(p.view(a),{revision:0,apartment:null,garage:null,vehicles:[],nativeEffects:false});
    const ap=p.command(a,'claimApartment',claim(0,'apt-a'));
    assert.equal(ap.apartment.id,'apt-a');
    assert.match(ap.apartment.ownershipId,/^[0-9a-f]{32}$/);
    assert.equal(ap.revision,1);
    assert.throws(()=>p.command(a,'claimApartment',claim(0,'apt-b')),status(409));
    assert.throws(()=>p.command(a,'claimApartment',{...claim(1,'apt-b'),accountId:accountB}),status(400));
    assert.throws(()=>p.command(b,'claimApartment',claim(0,'apt-a')),status(409));
    assert.throws(()=>p.command(b,'releaseApartment',release(0,ap.apartment.ownershipId)),status(403));
    assert.equal(p.view(b).apartment,null);
    assert.deepEqual(p.catalog(b).apartments,[{id:'apt-a',label:'Fixture apartment A',available:false},{id:'apt-b',label:'Fixture apartment B',available:true}]);
    const g=p.command(a,'claimGarage',claim(1,'garage-a'));
    assert.equal(g.garage.id,'garage-a');
    assert.equal(g.revision,2);
    assert.throws(()=>p.command(b,'claimGarage',claim(0,'garage-a')),status(409));
    const r=p.command(a,'releaseApartment',release(2,ap.apartment.ownershipId));
    assert.equal(r.apartment,null);
    const bp=p.command(b,'claimApartment',claim(0,'apt-a'));
    assert.notEqual(bp.apartment.ownershipId,ap.apartment.ownershipId);
    assert.throws(()=>p.command(b,'releaseApartment',release(1,ap.apartment.ownershipId)),status(403));
    assert.throws(()=>p.command(a,'releaseApartment',release(2,ap.apartment.ownershipId)),status(409));
    const bg=p.command(b,'claimGarage',claim(1,'garage-b'));
    assert.equal(bg.garage.id,'garage-b');
    assert.throws(()=>p.command(a,'releaseGarage',release(3,bg.garage.ownershipId)),status(403));
    assert.equal(p.command(a,'releaseGarage',release(3,g.garage.ownershipId)).garage,null);
    assert.equal(p.catalog(b).garages[0].available,true);
  } finally {db.close();}
});

test('real Entry reconnect rotation, revoked and expired bindings cannot read or mutate',()=>{
  const db=database();
  try {
    const f=createFixture(db),p=f.properties;
    const grant=f.admit(),a=actor(grant);
    p.command(a,'claimApartment',claim(0,'apt-a'));
    const next=f.admit(accountA,grant.binding),b=actor(next);
    assert.equal(next.profile,grant.profile);
    assert.throws(()=>p.view(a),status(403));
    assert.equal(p.view(b).apartment.id,'apt-a');
    f.entry.revoke(hashA);
    assert.throws(()=>p.view(b),status(403));
    assert.throws(()=>p.command(b,'claimGarage',claim(1,'garage-a')),status(403));
    const c=actor(f.admit());
    assert.equal(p.view(c).revision,1);
    f.advance(90001);
    assert.throws(()=>p.view(c),status(403));
    const d=actor(f.admit());
    db.prepare('DELETE FROM sessions WHERE hash=?').run(hashA);
    assert.throws(()=>p.command(d,'claimGarage',claim(1,'garage-a')),status(403));
  } finally {db.close();}
});

test('persistence survives issuer restart, profile and revision remain stable',()=>{
  const dir=mkdtempSync(join(tmpdir(),'ll-properties-'));
  const path=join(dir,'community.sqlite');
  let db;
  try {
    db=database(path);
    let f=createFixture(db),grant=f.admit(),a=actor(grant);
    const ap=f.properties.command(a,'claimApartment',claim(0,'apt-a')).apartment;
    const garage=f.properties.command(a,'claimGarage',claim(1,'garage-a')).garage;
    db.close(); db=null;
    db=database(path); f=createFixture(db);
    assert.throws(()=>f.properties.view(a),status(403));
    const fresh=f.admit();
    assert.equal(fresh.profile,grant.profile);
    assert.notEqual(fresh.binding,grant.binding);
    const b=actor(fresh);
    assert.deepEqual(f.properties.view(b),{revision:2,apartment:ap,garage,vehicles:[],nativeEffects:false});
    assert.throws(()=>f.properties.command(b,'releaseGarage',release(1,garage.ownershipId)),status(409));
    const other=actor(f.admit(accountB));
    assert.equal(f.properties.view(other).apartment,null);
    assert.throws(()=>f.properties.command(other,'claimApartment',claim(0,'apt-a')),status(409));
  } finally {if(db) db.close(); rmSync(dir,{recursive:true,force:true});}
});

test('scope, privilege and identity forgery fail closed',()=>{
  const db=database();
  try {
    const f=createFixture(db),g=f.admit(),a=actor(g),p=f.properties;
    for(const bad of [{...a,context:'LAN'},{...a,mode:'Story'},{...a,accountId:accountB},{...a,host:true},{...a,profile:g.profile},{...a,binding:'b'.repeat(43)},{...a,server:'other'}])
      assert.throws(()=>p.view(bad),status(403));
    for(const extra of ['lanHost','trainer','admin','op','campaign']) {
      const bad=createProperties(db,{authorize:()=>({...g,permissions:{...g.permissions,[extra]:true}}),catalog,reject});
      assert.throws(()=>bad.view(a),status(403));
    }
    const badProperty=createProperties(db,{authorize:()=>({...g,profile:'f'.repeat(32),saveKey:'community/v1/'+'f'.repeat(32)+'/world'}),catalog,reject});
    assert.throws(()=>badProperty.view(a),status(403));
    const badSave=createProperties(db,{authorize:()=>({...g,saveKey:'story'}),catalog,reject});
    assert.throws(()=>badSave.view(a),status(403));
    assert.throws(()=>p.command(a,'claimApartment',{revision:0,catalogId:'apt-a',op:true}),status(400));
    assert.throws(()=>p.command(a,'claimGarage',claim(0,'../garage-a')),status(400));
    assert.throws(()=>p.command(a,'claimGarage',claim(0,'not-in-catalog')),status(404));
    assert.equal(p.view(a).revision,0);
  } finally {db.close();}
});

test('trusted server award ledger, replay/ownership/capacity checks, no native effect claims',()=>{
  const db=database();
  try {
    const awards=new Map();
    const f=createFixture(db,{verifyAward:request=>awards.get(request.awardId)}),p=f.properties;
    const g=f.admit(),other=f.admit(accountB),a=actor(g),b=actor(other);
    p.command(a,'claimGarage',claim(0,'garage-a'));
    p.command(b,'claimGarage',claim(0,'garage-b'));
    const aid='1'.repeat(32), bid='2'.repeat(32), cid='3'.repeat(32), did='4'.repeat(32);
    const award=(awardId,modelId='model-a')=>({awardId,accountId:g.accountId,profile:g.profile,modelId});
    awards.set(aid,award(aid)); awards.set(bid,award(bid)); awards.set(cid,award(cid)); awards.set(did,award(did,'unknown-model'));
    assert.throws(()=>p.awardVehicle(b,{revision:1,awardId:aid}),status(403));
    assert.throws(()=>p.awardVehicle(a,{revision:1,awardId:did}),status(403));
    assert.throws(()=>p.awardVehicle(a,{revision:1,awardId:aid,accountId:accountB}),status(400));
    assert.throws(()=>p.command(a,'awardVehicle',{revision:1,awardId:aid}),status(400));
    const disabled=createProperties(db,{authorize:f.authorize,catalog,reject});
    assert.throws(()=>disabled.awardVehicle(a,{revision:1,awardId:aid}),status(403));
    const v=p.awardVehicle(a,{revision:1,awardId:aid});
    assert.equal(v.revision,2);
    assert.deepEqual(v.vehicles,[{vehicleId:v.vehicles[0].vehicleId,model:{id:'model-a',label:'Fixture vehicle A'},status:'virtual-entitlement'}]);
    assert.match(v.vehicles[0].vehicleId,/^[0-9a-f]{32}$/);
    assert.equal(v.nativeEffects,false);
    assert.throws(()=>p.awardVehicle(a,{revision:2,awardId:aid}),status(409));
    const two=p.awardVehicle(a,{revision:2,awardId:bid});
    assert.equal(two.vehicles.length,2);
    assert.throws(()=>p.awardVehicle(a,{revision:3,awardId:cid}),status(409));
    assert.throws(()=>p.command(a,'releaseGarage',release(3,two.garage.ownershipId)),status(409));
    assert.equal(p.view(b).vehicles.length,0);
    assert.equal(p.view(a).revision,3);
  } finally {db.close();}
});

test('catalog removal never silently reallocates a persisted owner or entitlement',()=>{
  const db=database();
  try {
    const f=createFixture(db),a=actor(f.admit());
    const owned=f.properties.command(a,'claimApartment',claim(0,'apt-a')).apartment;
    const changed=createProperties(db,{authorize:f.authorize,reject,catalog:{...catalog,apartments:[]}});
    assert.equal(changed.view(a).apartment.available,false);
    assert.equal(changed.view(a).apartment.ownershipId,owned.ownershipId);
    assert.equal(changed.command(a,'releaseApartment',release(1,owned.ownershipId)).apartment,null);
  } finally {db.close();}
});

test('invalid catalog entries and disabled foreign keys rejected',()=>{
  const db=database();
  try {
    assert.throws(()=>createProperties(db,{authorize:()=>{},catalog:{...catalog,garages:[{id:'garage-a',label:'x',capacity:17}]}}),TypeError);
    assert.throws(()=>createProperties(db,{authorize:()=>{},catalog:{...catalog,apartments:[catalog.apartments[0],catalog.apartments[0]]}}),TypeError);
    db.exec('PRAGMA foreign_keys=OFF');
    assert.throws(()=>createProperties(db,{authorize:()=>{},catalog}),/foreign key/);
  } finally {db.close();}
});

test('vehicle entitlement and consumed award persist across database reopen; account cascade is isolated',()=>{
  const dir=mkdtempSync(join(tmpdir(),'ll-property-awards-'));
  const path=join(dir,'community.sqlite');
  const awardId='9'.repeat(32);
  let fixedAward,db;
  try {
    db=database(path);
    let f=createFixture(db,{verifyAward:()=>fixedAward});
    const g=f.admit(),a=actor(g);
    fixedAward={awardId,accountId:g.accountId,profile:g.profile,modelId:'model-a'};
    f.properties.command(a,'claimGarage',claim(0,'garage-a'));
    const granted=f.properties.awardVehicle(a,{revision:1,awardId});
    db.close(); db=null;
    db=database(path); f=createFixture(db,{verifyAward:()=>fixedAward});
    const newGrant=f.admit(),fresh=actor(newGrant);
    assert.deepEqual(f.properties.view(fresh),granted);
    assert.throws(()=>f.properties.awardVehicle(fresh,{revision:2,awardId}),status(409));
    const b=actor(f.admit(accountB));
    f.properties.command(b,'claimApartment',claim(0,'apt-b'));
    db.prepare('DELETE FROM accounts WHERE id=?').run(accountA);
    assert.equal(db.prepare('SELECT count(*) AS n FROM community_property_vehicles').get().n,0);
    assert.equal(db.prepare('SELECT count(*) AS n FROM community_property_accounts WHERE account_id=?').get(accountA).n,0);
    assert.equal(f.properties.view(b).apartment.id,'apt-b');
    assert.throws(()=>f.properties.view(fresh),status(403));
  } finally {if(db) db.close(); rmSync(dir,{recursive:true,force:true});}
});
