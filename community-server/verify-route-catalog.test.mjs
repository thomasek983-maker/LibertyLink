// SPDX-License-Identifier: GPL-3.0-only
import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';

const cli=fileURLToPath(new URL('./verify-route-catalog.mjs',import.meta.url));
// Artificial test geometry, NOT recorded or deployable GTA coordinates.
const route=(id='fixture-race')=>({id,kind:'Race',checkpoints:[[12345,0,0],[12445,0,0],[12545,0,0]],radiusM:8,timeLimitMs:60000,points:20});
function files(t){
  const dir=mkdtempSync(join(tmpdir(),'ll-route-catalog-'));
  t.after(()=>rmSync(dir,{recursive:true,force:true}));
  const put=(name,value,raw=false)=>{
    const path=join(dir,name+'.json');
    writeFileSync(path,raw?value:JSON.stringify(value));return path;
  };
  const run=(...args)=>spawnSync(process.execPath,[cli,...args],{encoding:'utf8',timeout:10000});
  const reject=(code,...args)=>{
    const r=run(...args);assert.equal(r.status,1,r.stderr);assert.equal(r.stdout,'');
    const lines=r.stderr.trim().split(/\r?\n/);
    assert.deepEqual(JSON.parse(lines.at(-1)),{status:'rejected',code});
    assert.ok(!r.stderr.includes(dir));assert.ok(!r.stderr.includes('12345'));
  };
  return {put,run,reject};
}

test('offline CLI uses durable canonical fingerprints, only summaries and never claims native play',t=>{
  const {put,run}=files(t);
  const a=route(),b={...route('fixture-taxi'),kind:'Taxi',checkpoints:a.checkpoints.slice(0,2)};
  const r=run('--catalog',put('current',[b,a]));
  assert.equal(r.status,0,r.stderr);
  const result=JSON.parse(r.stdout);
  const canonical={version:1,id:a.id,kind:a.kind,radiusM:a.radiusM,timeLimitMs:a.timeLimitMs,points:a.points,checkpoints:a.checkpoints};
  assert.deepEqual(result,{status:'validated-offline',nativeGameplayVerified:false,previousCatalogs:0,routes:[
    {id:a.id,kind:a.kind,checkpointCount:3,fingerprint:createHash('sha256').update(JSON.stringify(canonical)).digest('hex')},
    {id:b.id,kind:b.kind,checkpointCount:2,fingerprint:result.routes[1].fingerprint}
  ]});
  assert.match(result.routes[1].fingerprint,/^[a-f0-9]{64}$/);
  assert.ok(!r.stdout.includes('12345'));assert.ok(!r.stdout.includes('points'));
});

test('malformed, empty, invalid, duplicate and overlapping inputs are rejected with sanitized codes',t=>{
  const {put,reject}=files(t),a=route();
  reject('invalid-arguments');
  reject('invalid-arguments','--catalog','production.sqlite');
  reject('catalog-file-invalid','--catalog',put('oversized',Buffer.alloc(512*1024+1),true));
  reject('catalog-json-invalid','--catalog',put('malformed','{"12345":',true));
  reject('catalog-json-invalid','--catalog',put('encoding',Buffer.from([0xff]),true));
  reject('invalid-config','--catalog',put('empty',[]));
  reject('invalid-route','--catalog',put('malicious',[{...a,id:'secret/input'}]));
  reject('invalid-route','--catalog',put('nonfinite',[{...a,checkpoints:[[null,0,0],[100,0,0]]}]));
  reject('duplicate-route','--catalog',put('duplicate',[a,a]));
  reject('overlapping-checkpoints','--catalog',put('overlap',[{...a,checkpoints:[[0,0,0],[10,0,0]]}]));
  reject('route-too-long','--catalog',put('length',[{...a,checkpoints:[[0,0,0],[7000,0,0]]}]));
});

test('history pin survives retirement, accepts reordered catalog/key order, rejects changed course and scoring under same ID',t=>{
  const {put,run,reject}=files(t),a=route(),b=route('other-fixture');
  const prior=put('previous',[a,b]);
  const retirement=put('retired',[b]);
  const args=['--previous',prior,'--previous',retirement];
  const equivalent=Object.fromEntries(Object.entries(a).reverse());
  const accepted=run(...args,'--catalog',put('equivalent',[b,equivalent]));
  assert.equal(accepted.status,0,accepted.stderr);
  assert.equal(JSON.parse(accepted.stdout).previousCatalogs,2);
  for(const [name,changed] of [
    ['reordered',{...a,checkpoints:[...a.checkpoints].reverse()}],
    ['changed',{...a,checkpoints:[[12345,0,1],...a.checkpoints.slice(1)]}],
    ['points',{...a,points:21}],
    ['kind',{...a,kind:'CheckpointSprint'}],
    ['radius',{...a,radiusM:9}],
    ['budget',{...a,timeLimitMs:61000}]
  ])reject('route-definition-changed',...args,'--catalog',put(name,[changed]));
  const newVersion=run(...args,'--catalog',put('new-id',[{...a,id:'fixture-race-v2',points:21}]));
  assert.equal(newVersion.status,0,newVersion.stderr);
  assert.equal(JSON.parse(newVersion.stdout).routes[0].id,'fixture-race-v2');
  reject('route-definition-changed','--previous',prior,'--previous',put('bad-history',[{...a,points:21}]),'--catalog',retirement);
});
