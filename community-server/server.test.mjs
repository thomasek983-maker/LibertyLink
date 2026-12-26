import { test } from 'node:test';
import assert from 'node:assert/strict';
import { once } from 'node:events';
import { access, chmod, mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { cleanup, trackServer } from './fixture-cleanup.mjs';
import { createCommunity } from './server.mjs';
const key='independent-test-secret-not-for-production-12345';
async function api(t,options={}){
 const s=createCommunity({adminKey:key,...options}); const close=trackServer(t,s); s.listen(0,'127.0.0.1');await once(s,'listening');
 const root=`http://127.0.0.1:${s.address().port}`;
 const call=async(path,{method='GET',body,bearer}={})=>{
  const res=await fetch(root+path,{method,headers:{...(body===undefined?{}:{'content-type':'application/json'}),...(bearer?{authorization:`Bearer ${bearer}`}:{})},body:body===undefined?undefined:JSON.stringify(body)});
  return [res.status,await res.json()];
 };
 return Object.assign(call,{close});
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
 const dir=await mkdtemp(join(tmpdir(),'ll-community-'));cleanup(t,()=>rm(dir,{recursive:true,force:true}));let time=100000;
 const disk=join(dir,'community.sqlite');let call=await api(t,{database:disk,now:()=>time});
 const [,registered]=await call('/v1/accounts',{method:'POST',body:creds});
 await call.close();
 call=await api(t,{database:disk,now:()=>time});assert.equal((await call('/v1/me',{bearer:registered.token}))[0],200);
 time+=8*86400000;assert.equal((await call('/v1/me',{bearer:registered.token}))[0],401);
});
test('rejects invalid registration data and rate limits authentication',async t=>{
 const call=await api(t);for(let i=0;i<10;i++) assert.equal((await call('/v1/accounts',{method:'POST',body:{username:'x',password:'short'}}))[0],400);
 assert.equal((await call('/v1/accounts',{method:'POST',body:creds}))[0],429);
});
test('serves real portal, disallows arbitrary asset paths, and permits only configured CORS origin',async t=>{
 const s=createCommunity({adminKey:key,publicOrigin:'https://example.test'});trackServer(t,s);s.listen(0,'127.0.0.1');await once(s,'listening');
 const root=`http://127.0.0.1:${s.address().port}`;
 const portal=await fetch(root+'/community.html');assert.equal(portal.status,200);assert.match(await portal.text(),/Create account/);assert.match(portal.headers.get('content-security-policy'),/script-src 'self'/);
 assert.equal((await fetch(root+'/community.js')).status,200);assert.equal((await fetch(root+'/server.mjs')).status,404);
 const approved=await fetch(root+'/v1/accounts',{method:'OPTIONS',headers:{Origin:'https://example.test'}});assert.equal(approved.status,204);assert.equal(approved.headers.get('access-control-allow-origin'),'https://example.test');
 const denied=await fetch(root+'/v1/accounts',{method:'OPTIONS',headers:{Origin:'https://not-approved.test'}});assert.equal(denied.status,403);assert.equal(denied.headers.get('access-control-allow-origin'),null);
});

test('preferred mode is account-specific and survives login, room disabled by default',async t=>{
  const call=await api(t);
  const [,a]=await call('/v1/accounts',{method:'POST',body:creds});
  const save=body=>call('/v1/me',{method:'PATCH',bearer:a.token,body});
  assert.equal((await save({preferredMode:'bad'}))[0],400);
  assert.equal((await save({preferredMode:'Racing',username:'x'}))[0],400);
  assert.equal((await save({preferredMode:'Racing'}))[0],200);
  assert.equal((await call('/v1/login',{method:'POST',body:creds}))[1].preferredMode,'Racing');
  assert.equal((await call('/v1/accounts',{method:'POST',body:{...creds,username:'Other'}}))[1].preferredMode,'Freeroam');
  assert.equal((await call('/v1/room/join',{method:'POST',body:{},bearer:a.token}))[0],404);
});

test('two authenticated players, capacity, replay, identity, movement and expiry',async t=>{
  let time=100000;
  const call=await api(t,{experimentalRoom:true,now:()=>time});
  const post=async(path,body,bearer)=>call('/v1/'+path,{method:'POST',body,bearer});
  const create=async username=>(await post('accounts',{...creds,username}))[1].token;
  const [a,b,c]=await Promise.all(['First','Second','Third'].map(create));
  const join=bearer=>post('room/join',{server:'official-community'},bearer);
  const frame=(bearer,ticket,sequence,position=[1,2,3])=>post('room/frame',{ticket,sequence,position},bearer);
  assert.equal((await join())[0],401);
  assert.equal((await call('/v1/admin/settings',{method:'PATCH',body:{maxPlayers:2},bearer:key}))[0],200);
  const [,alice]=await join(a), [,bob]=await join(b);
  assert.equal((await join(c))[0],409);
  assert.equal((await frame(b,alice.ticket,1))[0],403);
  assert.equal((await frame(a,alice.ticket,1))[0],200);
  assert.equal((await frame(a,alice.ticket,1))[0],409);
  assert.equal((await frame(a,alice.ticket,2))[0],429);
  time+=100;
  assert.equal((await frame(a,alice.ticket,2,[9000,2,3]))[0],422);
  assert.equal((await frame(a,alice.ticket,2,[null,2,3]))[0],400);
  const [ok,snapshot]=await frame(b,bob.ticket,1);
  assert.equal(ok,200);
  assert.deepEqual(snapshot.players.map(p=>p.name),['First','Second']);
  assert.deepEqual(Object.keys(snapshot.players[0]).sort(),['name','position','sequence']);
  assert.equal((await call('/v1/servers'))[1].servers[0].players,null);
  await post('logout',{},a);
  assert.equal((await frame(a,alice.ticket,2))[0],401);
  assert.equal((await join(c))[0],200);
  const [,replacement]=await join(b);
  assert.equal((await frame(b,bob.ticket,2))[0],403);
  assert.equal((await post('room/leave',{ticket:replacement.ticket},b))[0],200);
  assert.equal((await frame(b,replacement.ticket,1))[0],403);
  const [,fresh]=await join(b);
  time+=10001;
  assert.equal((await frame(b,fresh.ticket,1))[0],403);
});

test('proxy mode requires an explicit valid address from the local proxy',async t=>{
  const s=createCommunity({adminKey:key,proxy:true});
  trackServer(t,s);s.listen(0,'127.0.0.1'); await once(s,'listening');
  const url='http://127.0.0.1:'+s.address().port+'/health';
  assert.equal((await fetch(url)).status,400);
  assert.equal((await fetch(url,{headers:{'X-Real-IP':'192.0.2.1'}})).status,200);
});

test('proxy defaults to closed registration and rejects foreign browser writes',async t=>{
  const trusted='https://portal.example';
  const s=createCommunity({adminKey:key,proxy:true,publicOrigin:trusted});
  trackServer(t,s);s.listen(0,'127.0.0.1'); await once(s,'listening');
  const root='http://127.0.0.1:'+s.address().port;
  const headers={'content-type':'application/json','x-real-ip':'192.0.2.2'};
  const create=origin=>fetch(root+'/v1/accounts',{method:'POST',headers:{...headers,origin},body:JSON.stringify(creds)});
  assert.equal((await create(trusted)).status,403);
  const patch=extra=>fetch(root+'/v1/admin/settings',{method:'PATCH',
    headers:{...headers,authorization:'Bearer '+key,...extra},body:'{"allowRegistration":true}'});
  assert.equal((await patch({origin:trusted})).status,403);
  assert.equal((await patch({})).status,403,'remote proxy client with operator key is still not local');
  assert.equal((await patch({'x-real-ip':'127.0.0.1','x-forwarded-for':'192.0.2.2'})).status,403);
  assert.equal((await patch({'x-real-ip':'127.0.0.1'})).status,200);
  assert.equal((await create('https://other.example')).status,403);
  assert.equal((await create(trusted)).status,201);
});

test('login keeps at most eight active sessions per account',async t=>{
  const call=await api(t);
  const tokens=[];
  for(let i=0;i<9;i++){
    const [,data]=await call(i?'/v1/login':'/v1/accounts',{method:'POST',body:creds});
    tokens.push(data.token);
  }
  for(const [i,bearer] of tokens.entries()) {
    assert.equal((await call('/v1/me',{bearer}))[0],i===0?401:200);
  }
});

test('official world excludes campaign, player privileges and alternate server modes',async t=>{
  const call=await api(t);
  for(const body of [{mode:'Story'},{mode:'Minigames'},{campaign:true},{playerOperators:true},{privilegedTrainer:true}]){
    assert.equal((await call('/v1/admin/settings',{method:'PATCH',body,bearer:key}))[0],400);
  }
  assert.equal((await call('/v1/accounts',{method:'POST',body:{...creds,op:true}}))[0],400);
  const [,user]=await call('/v1/accounts',{method:'POST',body:creds});
  for(const body of [{preferredMode:'Story'},{role:'admin'},{op:true}]){
    assert.equal((await call('/v1/me',{method:'PATCH',body,bearer:user.token}))[0],400);
  }
  assert.equal((await call('/v1/admin/settings',{bearer:user.token}))[0],403);
  const [world]=(await call('/v1/servers'))[1].servers;
  assert.equal(world.mode,'Freeroam');
  assert.equal(world.equalPlayerAccess,true);
  for(const field of ['campaign','playerOperators','privilegedTrainer','joinable']) assert.equal(world[field],false);
});

test('legacy official Story settings migrate while preserving other values',async t=>{
  const {DatabaseSync}=await import('node:sqlite');
  const dir=await mkdtemp(join(tmpdir(),'ll-upgrade-'));
  cleanup(t,()=>rm(dir,{recursive:true,force:true}));
  const database=join(dir,'legacy.sqlite');
  const db=new DatabaseSync(database);
  db.exec('CREATE TABLE settings (id INTEGER PRIMARY KEY, data TEXT NOT NULL)');
  db.prepare('INSERT INTO settings VALUES(1,?)').run(JSON.stringify({
    name:'Existing',description:'Local test',mode:'Story',allowRegistration:false,maxPlayers:3
  }));
  db.close();
  const call=await api(t,{database});
  const [,settings]=await call('/v1/admin/settings',{bearer:key});
  assert.deepEqual(settings,{name:'Existing',description:'Local test',mode:'Freeroam',allowRegistration:false,maxPlayers:3});
  assert.equal((await call('/v1/servers'))[1].servers[0].mode,'Freeroam');
});

test('password rotation revokes every device and rejects the previous password',async t=>{
  const call=await api(t);
  const [,a]=await call('/v1/accounts',{method:'POST',body:creds});
  const [,b]=await call('/v1/login',{method:'POST',body:creds});
  const next='next independent password';
  const change=(currentPassword,newPassword,bearer=a.token)=>call('/v1/password',{
    method:'POST',bearer,body:{currentPassword,newPassword}});
  assert.equal((await change('wrong',next))[0],403);
  assert.equal((await change(creds.password,creds.password))[0],400);
  assert.equal((await change(creds.password,'short'))[0],400);
  assert.equal((await change(creds.password,next))[0],200);
  for(const bearer of [a.token,b.token]) assert.equal((await call('/v1/me',{bearer}))[0],401);
  assert.equal((await call('/v1/login',{method:'POST',body:creds}))[0],401);
  const [,fresh]=await call('/v1/login',{method:'POST',body:{...creds,password:next}});
  assert.equal((await call('/v1/logout-all',{method:'POST',bearer:fresh.token}))[0],200);
  assert.equal((await call('/v1/me',{bearer:fresh.token}))[0],401);
});

test('only one simultaneous password change can commit',async t=>{
  const call=await api(t);
  const [,a]=await call('/v1/accounts',{method:'POST',body:creds});
  const results=await Promise.all(['different password A','different password B'].map(newPassword=>
    call('/v1/password',{method:'POST',bearer:a.token,body:{currentPassword:creds.password,newPassword}})));
  assert.deepEqual(results.map(([status])=>status).sort(),[200,401]);
});

const supportsPosixSnapshot=typeof process.getuid==='function';
test(supportsPosixSnapshot ? 'live WAL snapshot restores preferences but no sessions or open registration' :
  'snapshot rejects non-POSIX host without writing an output',async t=>{
  const {snapshot}=await import('./deploy/snapshot.mjs');
  const dir=await mkdtemp(join(tmpdir(),'ll-restore-'));
  cleanup(t,()=>rm(dir,{recursive:true,force:true}));
  const database=join(dir,'source.sqlite'),target=join(dir,'restored.sqlite');
  const original=await api(t,{database});
  const [,a]=await original('/v1/accounts',{method:'POST',body:creds});
  assert.equal((await original('/v1/me',{method:'PATCH',bearer:a.token,body:{preferredMode:'Jobs'}}))[0],200);
  if(!supportsPosixSnapshot) {
    await assert.rejects(snapshot(database,target),/requires POSIX ownership and permissions/);
    await assert.rejects(access(target),{code:'ENOENT'});
    assert.equal((await original('/v1/me',{bearer:a.token}))[0],200);
    return;
  }
  await chmod(dir,0o755);
  try {
    await assert.rejects(snapshot(database,target),/private output directory/);
    await assert.rejects(access(target),{code:'ENOENT'});
  } finally { await chmod(dir,0o700); }
  await snapshot(database,target);
  await assert.rejects(snapshot(database,target),{code:'EEXIST'});
  const restored=await api(t,{database:target});
  assert.equal((await restored('/health'))[1].registrationOpen,false);
  assert.equal((await restored('/v1/me',{bearer:a.token}))[0],401);
  assert.equal((await original('/v1/me',{bearer:a.token}))[0],200);
  const [,login]=await restored('/v1/login',{method:'POST',body:creds});
  assert.equal(login.preferredMode,'Jobs');
  assert.equal(login.account.id,a.account.id);
});

test('operator registration lock takes precedence over previously open settings',async t=>{
  const call=await api(t,{registrationLocked:true});
  assert.equal((await call('/health'))[1].registrationOpen,false);
  assert.equal((await call('/v1/admin/settings',{method:'PATCH',bearer:key,body:{allowRegistration:true}}))[0],403);
  const [changed,settings]=await call('/v1/admin/settings',{method:'PATCH',bearer:key,body:{name:'Closed test city'}});
  assert.equal(changed,200,'stored prior open flag must not block unrelated maintenance');
  assert.equal(settings.allowRegistration,false,'response reflects effective closure, never stored hidden open flag');
  assert.equal((await call('/v1/accounts',{method:'POST',body:creds}))[0],403);
});

test('one portal identity across Windows and Mac sessions, selective and global revocation',async t=>{
  const portal='https://portal.example';
  const s=createCommunity({adminKey:key,proxy:true,publicOrigin:portal});trackServer(t,s);
  s.listen(0,'127.0.0.1');await once(s,'listening');
  const root='http://127.0.0.1:'+s.address().port;
  const call=async(path,{method='GET',origin,bearer,body,ip='192.0.2.10',expect=200}={})=>{
    const response=await fetch(root+path,{method,headers:{'X-Real-IP':ip,
      ...(origin?{Origin:origin}:{}),...(bearer?{Authorization:'Bearer '+bearer}:{}),
      ...(body===undefined?{}:{'Content-Type':'application/json'})},
      body:body===undefined?undefined:JSON.stringify(body)});
    assert.equal(response.status,expect,path);
    assert.equal(response.headers.get('access-control-allow-origin'),origin===portal&&path!=='/v1/entry'?portal:null,path);
    return expect===204?null:response.json();
  };
  await call('/v1/accounts',{method:'OPTIONS',origin:portal,expect:204});
  await call('/v1/accounts',{method:'OPTIONS',origin:'https://foreign.example',expect:403});
  await call('/v1/accounts',{method:'POST',origin:portal,body:creds,expect:403});
  await call('/v1/admin/settings',{method:'PATCH',bearer:key,body:{allowRegistration:true},ip:'127.0.0.1'});
  const web=await call('/v1/accounts',{method:'POST',origin:portal,body:creds,expect:201});
  // Browser, Windows and Mac are independent sessions of one account, never three profiles.
  const win=await call('/v1/login',{method:'POST',body:creds,ip:'192.0.2.11'});
  const mac=await call('/v1/login',{method:'POST',body:{...creds,username:creds.username.toUpperCase()},ip:'192.0.2.12'});
  assert.equal(new Set([web.token,win.token,mac.token]).size,3);
  assert.equal(win.account.id,web.account.id);assert.equal(mac.account.id,web.account.id);
  await call('/v1/me',{method:'PATCH',bearer:win.token,body:{preferredMode:'Jobs'},ip:'192.0.2.11'});
  assert.deepEqual(await call('/v1/me',{bearer:web.token,origin:portal}),{...web.account,preferredMode:'Jobs'});
  assert.deepEqual(await call('/v1/me',{bearer:mac.token,ip:'192.0.2.12'}),{...web.account,preferredMode:'Jobs'});
  await call('/v1/me',{method:'PATCH',bearer:web.token,origin:'https://foreign.example',body:{preferredMode:'Racing'},expect:403});
  await call('/v1/entry',{method:'POST',bearer:web.token,origin:portal,body:{},expect:403});
  await call('/v1/logout',{method:'POST',bearer:win.token,ip:'192.0.2.11'});
  await call('/v1/me',{bearer:win.token,expect:401});
  assert.equal((await call('/v1/me',{bearer:mac.token})).preferredMode,'Jobs');
  assert.equal((await call('/v1/me',{bearer:web.token,origin:portal})).preferredMode,'Jobs');
  await call('/v1/logout-all',{method:'POST',bearer:web.token,origin:portal});
  for(const session of [web,win,mac])await call('/v1/me',{bearer:session.token,expect:401});
  const fresh=await call('/v1/login',{method:'POST',body:creds,ip:'192.0.2.12'});
  assert.equal(fresh.account.id,web.account.id);assert.equal(fresh.preferredMode,'Jobs');
  const newPassword='another fixture password';
  const web2=await call('/v1/login',{method:'POST',origin:portal,body:creds});
  await call('/v1/password',{method:'POST',bearer:web2.token,origin:portal,body:{currentPassword:creds.password,newPassword}});
  await call('/v1/me',{bearer:fresh.token,expect:401});
  await call('/v1/login',{method:'POST',body:creds,expect:401});
  const restored=await call('/v1/login',{method:'POST',body:{...creds,password:newPassword}});
  assert.equal(restored.account.id,web.account.id);assert.equal(restored.preferredMode,'Jobs');
  await call('/v1/admin/settings',{method:'PATCH',bearer:key,body:{allowRegistration:false},ip:'127.0.0.1'});
  assert.equal((await call('/health')).registrationOpen,false);
  const world=(await call('/v1/servers')).servers[0];assert.equal(world.joinable,false);assert.equal(world.online,false);
});


test('current public site styles and licensed fonts are explicitly available in the local preview',async t=>{
  const s=createCommunity({adminKey:key});trackServer(t,s);s.listen(0,'127.0.0.1');await once(s,'listening');
  const root='http://127.0.0.1:'+s.address().port;
  for(const name of ['libertylink-identity.css','libertylink-redesign.css']){
    const r=await fetch(root+'/'+name);assert.equal(r.status,200);assert.match(r.headers.get('content-type'),/^text\/css/);assert.ok((await r.text()).length>100);
  }
  for(const name of ['Barlow-Regular.ttf','BarlowCondensed-Black.ttf']){
    const r=await fetch(root+'/fonts/'+name);assert.equal(r.status,200);assert.equal(r.headers.get('content-type'),'font/ttf');
    const b=Buffer.from(await r.arrayBuffer());assert.ok(b.length>1024);assert.ok(b.subarray(0,4).equals(Buffer.from([0,1,0,0]))||b.subarray(0,4).toString()==='OTTO');
  }
  const license=await fetch(root+'/fonts/OFL.txt');assert.equal(license.status,200);assert.match(await license.text(),/SIL OPEN FONT LICENSE/i);
  assert.equal((await fetch(root+'/fonts/private.txt')).status,404);
});

test('malformed UTF-8 and unpaired surrogate credentials cannot alias a valid replacement-character password',async t=>{
  const s=createCommunity({adminKey:key});trackServer(t,s);s.listen(0,'127.0.0.1');await once(s,'listening');
  const root='http://127.0.0.1:'+s.address().port;
  const post=(path,body,bearer)=>fetch(root+path,{method:'POST',
    headers:{'content-type':'application/json',...(bearer?{authorization:'Bearer '+bearer}:{})},body});
  const username='UnicodeFixture',password='independent fixture \ufffd';
  const registration=await post('/v1/accounts',JSON.stringify({username,password}));
  assert.equal(registration.status,201);const {token}=await registration.json();
  const valid=await post('/v1/login',JSON.stringify({username,password}));assert.equal(valid.status,200);
  const malformed=Buffer.concat([Buffer.from('{"username":"'+username+'","password":"independent fixture '),Buffer.from([0xff]),Buffer.from('"}')]);
  assert.equal((await post('/v1/login',malformed)).status,400);
  const surrogate='{"username":"'+username+'","password":"independent fixture \\ud800"}';
  assert.equal((await post('/v1/login',surrogate)).status,400);
  const change='{"currentPassword":"independent fixture \\ud800","newPassword":"another fixture password"}';
  assert.equal((await post('/v1/password',change,token)).status,400);
  assert.equal((await post('/v1/login',JSON.stringify({username,password}))).status,200);
});

test('operator and internal credentials alone cannot cross the proxy boundary',async t=>{
  const entryKey='x'.repeat(43),s=createCommunity({adminKey:key,entryKey,proxy:true});trackServer(t,s);
  s.listen(0,'127.0.0.1');await once(s,'listening');const root='http://127.0.0.1:'+s.address().port;
  const admin=(ip,extra={})=>fetch(root+'/v1/admin/settings',{headers:{authorization:'Bearer '+key,'x-real-ip':ip,...extra}});
  assert.equal((await admin('192.0.2.9')).status,403);
  assert.equal((await admin('127.0.0.1',{'x-forwarded-for':'192.0.2.9'})).status,403);
  assert.equal((await admin('127.0.0.1')).status,200);
  const internal=(ip,extra={})=>fetch(root+'/internal/v1/redeem',{method:'POST',
    headers:{authorization:'Bearer '+entryKey,'x-real-ip':ip,'content-type':'application/json',...extra},body:'{}'});
  assert.equal((await internal('192.0.2.9')).status,403);
  assert.equal((await internal('127.0.0.1',{'x-forwarded-for':'192.0.2.9'})).status,403);
  assert.notEqual((await internal('127.0.0.1')).status,403,'local service reaches request validation');
});
