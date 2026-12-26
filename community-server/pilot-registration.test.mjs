// SPDX-License-Identifier: GPL-3.0-only
import {test} from 'node:test';
import assert from 'node:assert/strict';
import {once} from 'node:events';
import {mkdtemp,rm} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {createCommunity} from './server.mjs';
import {trackServer,cleanup} from './fixture-cleanup.mjs';
const key='pilot-fixture-local-operator-secret-1234567';
const allowed='192.0.2.17', outsider='192.0.2.18';
const credentials={username:'PilotPlayer',password:'unique test fixture password'};
async function setup(t,options={}){
 let wall=100000,monotonic=1000;
 const s=createCommunity({adminKey:key,proxy:true,now:()=>wall,elapsed:()=>monotonic,pilotRegistration:{addresses:[allowed],until:wall+2000},...options});
 const close=trackServer(t,s);s.listen(0,'127.0.0.1');await once(s,'listening');
 const root='http://127.0.0.1:'+s.address().port;
 const request=async(path,ip,{method='GET',body,bearer,extra}={})=>{
  const response=await fetch(root+path,{method,headers:{'X-Real-IP':ip,...(body===undefined?{}:{'content-type':'application/json'}),...(bearer?{authorization:'Bearer '+bearer}:{}),...extra},body:body===undefined?undefined:JSON.stringify(body)});
  return [response.status,await response.json()];
 };
 return {request,close,advance:(w,m)=>{wall+=w;monotonic+=m;}};
}
const open={method:'PATCH',bearer:key,body:{allowRegistration:true}};
const create={method:'POST',body:credentials};
test('closed pilot permits only an approved address, no gameplay or role privileges, then expires',async t=>{
 const {request,advance}=await setup(t);
 assert.equal((await request('/health',allowed))[1].registrationOpen,false);
 assert.equal((await request('/v1/admin/settings',outsider,open))[0],403);
 assert.equal((await request('/v1/admin/settings','127.0.0.1',open))[0],200);
 assert.equal((await request('/health',allowed))[1].registrationOpen,true);
 assert.equal((await request('/health',outsider))[1].registrationOpen,false);
 assert.equal((await request('/v1/accounts',outsider,create))[0],403);
 const [created,result]=await request('/v1/accounts',allowed,create);assert.equal(created,201);
 assert.deepEqual(Object.keys(result.account).sort(),['id','username']);
 assert.equal((await request('/v1/accounts',allowed,create))[0],409);
 assert.equal((await request('/v1/admin/settings',allowed,{bearer:result.token}))[0],403);
 assert.equal((await request('/v1/entry',allowed,{method:'POST',body:{},bearer:result.token}))[0],404);
 const listed=(await request('/v1/servers',allowed))[1].servers[0];assert.equal(listed.joinable,false);assert.equal(listed.online,false);
 advance(2100,2100);
 assert.equal((await request('/health',allowed))[1].registrationOpen,false);
 assert.equal((await request('/v1/accounts',allowed,{method:'POST',body:{...credentials,username:'LatePlayer'}}))[0],403);
 assert.equal((await request('/v1/admin/settings','127.0.0.1',open))[0],403);
 assert.equal((await request('/v1/login',outsider,create))[0],200,'existing ordinary account works after rehearsal closes');
});
test('monotonic expiry and clock rollback cannot reopen signup',async t=>{
 const {request,advance}=await setup(t);await request('/v1/admin/settings','127.0.0.1',open);
 assert.equal((await request('/health',allowed))[1].registrationOpen,true);advance(-10,30);
 assert.equal((await request('/health',allowed))[1].registrationOpen,false);advance(100,30);
 assert.equal((await request('/health',allowed))[1].registrationOpen,false);
});
test('no pilot can override a production registration lock or invalid configuration',async t=>{
 const {request}=await setup(t,{registrationLocked:true});assert.equal((await request('/v1/admin/settings','127.0.0.1',open))[0],403);
 assert.equal((await request('/v1/accounts',allowed,create))[0],403);
 for(const pilotRegistration of [{addresses:[],until:1000},{addresses:['127.0.0.1'],until:1000},{addresses:[allowed,allowed],until:1000},{addresses:[allowed],until:Infinity}])
  assert.throws(()=>createCommunity({adminKey:key,proxy:true,now:()=>1000,pilotRegistration}),/Invalid restricted/);
 assert.throws(()=>createCommunity({adminKey:key,proxy:false,now:()=>1000,pilotRegistration:{addresses:[allowed],until:1000}}),/Invalid restricted/);
});

test('removing the pilot after restart never turns a temporary approval into open signup',async t=>{
 const dir=await mkdtemp(join(tmpdir(),'ll-pilot-'));cleanup(t,()=>rm(dir,{recursive:true,force:true}));
 const database=join(dir,'db.sqlite');
 let first=await setup(t,{database,pilotRegistration:undefined});
 assert.equal((await first.request('/v1/admin/settings','127.0.0.1',open))[0],200);
 await first.close();
 let trial=await setup(t,{database});
 assert.equal((await trial.request('/health',allowed))[1].registrationOpen,false,'pilot startup clears old stored public gate');
 await trial.request('/v1/admin/settings','127.0.0.1',open);
 assert.equal((await trial.request('/health',allowed))[1].registrationOpen,true);
 await trial.close();
 const restarted=await setup(t,{database,pilotRegistration:undefined});
 assert.equal((await restarted.request('/health',allowed))[1].registrationOpen,false);
 assert.equal((await restarted.request('/v1/accounts',allowed,create))[0],403);
});
