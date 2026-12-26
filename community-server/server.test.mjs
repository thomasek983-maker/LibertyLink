import { test } from 'node:test';
import assert from 'node:assert/strict';
import { once } from 'node:events';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { createCommunity } from './server.mjs';
const key='independent-test-secret-not-for-production-12345';
async function api(t,options={}){
 const s=createCommunity({adminKey:key,...options}); s.listen(0,'127.0.0.1');await once(s,'listening');
 t.after(()=>new Promise(r=>s.close(r)));
 const root=`http://127.0.0.1:${s.address().port}`;
 return async(path,{method='GET',body,bearer}={})=>{
  const res=await fetch(root+path,{method,headers:{...(body===undefined?{}:{'content-type':'application/json'}),...(bearer?{authorization:`Bearer ${bearer}`}:{})},body:body===undefined?undefined:JSON.stringify(body)});
  return [res.status,await res.json()];
 };
}
const creds={username:'TestPlayer',password:'some long test password'};
test('account registration, case-insensitive uniqueness, login, logout and no secret in profile',async t=>{
 const call=await api(t);
 const [status,created]=await call('/v1/accounts',{method:'POST',body:creds});assert.equal(status,201);assert.match(created.token,/^[A-Za-z0-9_-]{43}$/);
 assert.deepEqual(Object.keys(created.account).sort(),['id','username']);
 assert.equal((await call('/v1/accounts',{method:'POST',body:{...creds,username:'testplayer'}}))[0],409);
 assert.equal((await call('/v1/login',{method:'POST',body:{...creds,password:'different password'}}))[0],401);
 const [ok,login]=await call('/v1/login',{method:'POST',body:{...creds,username:'TESTPLAYER'}});assert.equal(ok,200);assert.equal(login.account.id,created.account.id);
 assert.equal((await call('/v1/me'))[0],401);assert.equal((await call('/v1/me',{bearer:login.token}))[1].username,creds.username);
 assert.equal((await call('/v1/logout',{method:'POST',bearer:login.token}))[0],200);assert.equal((await call('/v1/me',{bearer:login.token}))[0],401);
});
test('admin settings are guarded and directory honestly remains offline',async t=>{
 const call=await api(t);const [,data]=await call('/v1/servers');assert.equal(data.servers[0].joinable,false);assert.equal(data.servers[0].players,null);
 assert.equal((await call('/v1/admin/settings',{method:'PATCH',body:{name:'bad'}}))[0],403);
 assert.equal((await call('/v1/admin/settings',{method:'PATCH',bearer:key,body:{maxPlayers:999}}))[0],400);
 assert.equal((await call('/v1/admin/settings',{method:'PATCH',bearer:key,body:{address:'evil'}}))[0],400);
 const [status]=await call('/v1/admin/settings',{method:'PATCH',bearer:key,body:{name:'LibertyLink CZ',allowRegistration:false}});assert.equal(status,200);
 assert.equal((await call('/v1/servers'))[1].servers[0].name,'LibertyLink CZ');assert.equal((await call('/v1/accounts',{method:'POST',body:creds}))[0],403);
});
test('session expiry and SQLite persistence',async t=>{
 const dir=await mkdtemp(join(tmpdir(),'ll-community-'));t.after(()=>rm(dir,{recursive:true,force:true}));let time=100000;
 const disk=join(dir,'community.sqlite');let call=await api(t,{database:disk,now:()=>time});
 const [,registered]=await call('/v1/accounts',{method:'POST',body:creds});
 call=await api(t,{database:disk,now:()=>time});assert.equal((await call('/v1/me',{bearer:registered.token}))[0],200);
 time+=8*86400000;assert.equal((await call('/v1/me',{bearer:registered.token}))[0],401);
});
test('rejects invalid registration data and rate limits authentication',async t=>{
 const call=await api(t);for(let i=0;i<10;i++) assert.equal((await call('/v1/accounts',{method:'POST',body:{username:'x',password:'short'}}))[0],400);
 assert.equal((await call('/v1/accounts',{method:'POST',body:creds}))[0],429);
});
test('serves real portal, disallows arbitrary asset paths, and permits only configured CORS origin',async t=>{
 const s=createCommunity({adminKey:key,publicOrigin:'https://example.test'});s.listen(0,'127.0.0.1');await once(s,'listening');t.after(()=>new Promise(r=>s.close(r)));
 const root=`http://127.0.0.1:${s.address().port}`;
 const portal=await fetch(root+'/community.html');assert.equal(portal.status,200);assert.match(await portal.text(),/Create account/);assert.match(portal.headers.get('content-security-policy'),/script-src 'self'/);
 assert.equal((await fetch(root+'/community.js')).status,200);assert.equal((await fetch(root+'/server.mjs')).status,404);
 const approved=await fetch(root+'/v1/accounts',{method:'OPTIONS',headers:{Origin:'https://example.test'}});assert.equal(approved.status,204);assert.equal(approved.headers.get('access-control-allow-origin'),'https://example.test');
 const denied=await fetch(root+'/v1/accounts',{method:'OPTIONS',headers:{Origin:'https://not-approved.test'}});assert.equal(denied.status,403);assert.equal(denied.headers.get('access-control-allow-origin'),null);
});
