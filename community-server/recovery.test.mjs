// SPDX-License-Identifier: GPL-3.0-only
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { once } from 'node:events';
import { createHash, randomBytes } from 'node:crypto';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import { createCommunity } from './server.mjs';
import { snapshot } from './deploy/snapshot.mjs';
import { cleanup, trackServer } from './fixture-cleanup.mjs';

const random=()=>randomBytes(32).toString('base64url');
const password='fixture original password';
const next='fixture replacement password';
const other='fixture independent password';
const digest=s=>createHash('sha256').update(s).digest('hex');
const scope={version:1,server:'official-community',context:'Community',mode:'Freeroam'};
const invalid=[403,{error:'Invalid recovery credentials'}];
async function directory(t) {
  const dir=await mkdtemp(join(tmpdir(),'ll-recovery-'));
  cleanup(t,()=>rm(dir,{recursive:true,force:true}));
  return dir;
}
async function fixture(t,options={}) {
  const adminKey=random(),entryKey=random();
  const s=createCommunity({adminKey,entryKey,recoveryEnabled:true,...options});
  const close=trackServer(t,s);
  s.listen(0,'127.0.0.1');await once(s,'listening');
  const root='http://127.0.0.1:'+s.address().port;
  async function call(path,method='GET',data,bearer,headers={},raw) {
    const request=await fetch(root+path,{method,headers:{
      ...(data===undefined&&raw===undefined?{}:{'Content-Type':'application/json'}),
      ...(bearer?{Authorization:'Bearer '+bearer}:{}),...headers},
      body:raw??(data===undefined?undefined:JSON.stringify(data))});
    assert.equal(request.headers.get('cache-control'),'no-store');
    return [request.status,await request.json()];
  }
  const post=(path,data,bearer)=>call(path,'POST',data,bearer);
  async function create(username,pw=password) {
    const [status,user]=await post('/v1/accounts',{username,password:pw});
    assert.equal(status,201);
    assert.deepEqual(Object.keys(user).sort(),['account','expiresIn','preferredMode','token']);
    return user;
  }
  const login=(username,pw=password)=>post('/v1/login',{username,password:pw});
  const generate=(bearer,pw=password)=>post('/v1/recovery/generate',{currentPassword:pw},bearer);
  const revoke=(bearer,pw=password)=>post('/v1/recovery/revoke',{currentPassword:pw},bearer);
  const reset=(username,recoveryCode,newPassword=next)=>post('/v1/recovery/reset',{username,recoveryCode,newPassword});
  const issue=(bearer,previous=null)=>post('/v1/entry',{...scope,challenge:random(),previous},bearer);
  const redeem=({challenge,ticket,previous})=>post('/internal/v1/redeem',{...scope,challenge,ticket,previous},entryKey);
  const inspect=({accountId,binding})=>post('/internal/v1/inspect',{...scope,accountId,binding},entryKey);
  const roomJoin=bearer=>post('/v1/room/join',{server:'official-community'},bearer);
  return {call,post,create,login,generate,revoke,reset,issue,redeem,inspect,roomJoin,close,adminKey};
}
const codeFrom=([status,data])=>{
  assert.equal(status,200);assert.deepEqual(Object.keys(data),['recoveryCode']);
  assert.match(data.recoveryCode,/^[A-Za-z0-9_-]{43}$/);
  assert.equal(Buffer.from(data.recoveryCode,'base64url').length,32);
  assert.equal(Buffer.from(data.recoveryCode,'base64url').toString('base64url'),data.recoveryCode);
  return data.recoveryCode;
};

test('default-off recovery routes; exact existing health and login contract',async t=>{
  const f=await fixture(t,{recoveryEnabled:undefined});
  const a=await f.create('DefaultOff');
  assert.deepEqual(await f.call('/health'),[200,{status:'ok',service:'libertylink-community',version:1,registrationOpen:true}]);
  assert.equal((await f.call('/v1/recovery'))[0],404);
  assert.equal((await f.generate(a.token))[0],404);
  assert.equal((await f.revoke(a.token))[0],404);
  assert.equal((await f.reset('DefaultOff',random()))[0],404);
  assert.throws(()=>createCommunity({adminKey:random(),recoveryEnabled:'true'}),/explicit boolean/);
});

test('strict recovery requests, no secret delivery through profile, digest-only persistence and rotation/revoke',async t=>{
  const dir=await directory(t),database=join(dir,'accounts.sqlite');
  const f=await fixture(t,{database});
  assert.deepEqual(await f.call('/v1/recovery'),[200,{enabled:true}]);
  const a=await f.create('RecoveryOwner'),b=await f.create('NoCode');
  assert.equal((await f.generate(undefined))[0],401);
  assert.equal((await f.generate(a.token,'incorrect fixture password'))[0],403);
  assert.equal((await f.generate(a.token,'short'))[0],400);
  assert.equal((await f.post('/v1/recovery/generate',{currentPassword:password,username:'NoCode'},a.token))[0],400);
  assert.equal((await f.call('/v1/recovery/generate','POST',undefined,a.token,{},
    '{"currentPassword":"incorrect fixture password","currentPass\\u0077ord":"'+password+'"}'))[0],400);
  const code=codeFrom(await f.generate(a.token));
  assert.deepEqual(await f.call('/v1/me','GET',undefined,a.token),[200,{...a.account,preferredMode:'Freeroam'}]);
  assert.deepEqual(await f.call('/v1/recovery'),[200,{enabled:true}]);
  const db=new DatabaseSync(database,{readOnly:true});
  try {
    const row=db.prepare('SELECT * FROM account_recovery_codes').get();
    assert.deepEqual({...row},{account_id:a.account.id,digest:digest(code)});
    assert.equal(db.prepare('SELECT COUNT(*) AS n FROM account_recovery_codes').get().n,1);
  } finally {db.close();}
  for(const file of [database,database+'-wal']){
    const bytes=await readFile(file);
    assert.equal(bytes.includes(Buffer.from(code)),false);
  }
  // Uniform errors for correct shape, no account or wrong/no stored code.
  assert.deepEqual(await f.reset('UnknownAccount',code),invalid);
  assert.deepEqual(await f.reset('NoCode',code),invalid);
  assert.deepEqual(await f.reset('RecoveryOwner',random()),invalid);
  assert.equal((await f.post('/v1/recovery/reset',{username:'RecoveryOwner',recoveryCode:code+'=',newPassword:next}))[0],400);
  assert.equal((await f.post('/v1/recovery/reset',{username:'RecoveryOwner',recoveryCode:code,newPassword:'short'}))[0],400);
  // Reopen with persistent records to prove digest rotation survives restart.
  await f.close();
  const second=await fixture(t,{database});
  const rotated=codeFrom(await second.generate(a.token));
  assert.notEqual(rotated,code);
  assert.deepEqual(await second.reset('RecoveryOwner',code),invalid);
  assert.equal((await second.revoke(b.token,'incorrect fixture password'))[0],403);
  assert.deepEqual(await second.revoke(b.token),[200,{revoked:true}]);
  assert.deepEqual(await second.revoke(a.token),[200,{revoked:true}]);
  assert.deepEqual(await second.revoke(a.token),[200,{revoked:true}]);
  assert.deepEqual(await second.reset('RecoveryOwner',rotated),invalid);
  assert.equal((await second.call('/v1/me','GET',undefined,a.token))[0],200);
});

test('successful reset consumes code atomically and revokes every device, Entry and room grant, preserving private account',async t=>{
  const f=await fixture(t,{experimentalRoom:true});
  const a=await f.create('ResetOwner'),b=(await f.login('resetowner'))[1],foreign=await f.create('OtherOwner');
  const code=codeFrom(await f.generate(a.token));
  assert.deepEqual(await f.call('/v1/me','PATCH',{preferredMode:'Jobs'},a.token),[200,{preferredMode:'Jobs'}]);
  const [,ticket]=await f.issue(a.token),[,grant]=await f.redeem(ticket);
  const [,pending]=await f.issue(a.token,grant.binding);
  assert.equal((await f.inspect(grant))[0],200);
  const [,foreignTicket]=await f.issue(foreign.token),[,foreignGrant]=await f.redeem(foreignTicket);
  const [,room]=await f.roomJoin(b.token);
  assert.equal((await f.post('/v1/room/frame',{ticket:room.ticket,sequence:1,position:[0,0,0]},b.token))[0],200);
  assert.deepEqual(await f.reset('RESETOWNER',code),[200,{signedOut:true}]);
  assert.deepEqual(await f.reset('ResetOwner',code),invalid);
  for(const token of [a.token,b.token]) {
    assert.equal((await f.call('/v1/me','GET',undefined,token))[0],401);
    assert.equal((await f.issue(token))[0],401);
  }
  assert.equal((await f.redeem(pending))[0],403);
  assert.equal((await f.inspect(grant))[0],403);
  assert.equal((await f.inspect(foreignGrant))[0],200);
  assert.equal((await f.call('/v1/me','GET',undefined,foreign.token))[0],200);
  assert.equal((await f.login('ResetOwner'))[0],401);
  const [status,fresh]=await f.login('ResetOwner',next);
  assert.equal(status,200);assert.equal(fresh.account.id,a.account.id);assert.equal(fresh.preferredMode,'Jobs');
  assert.equal((await f.post('/v1/room/frame',{ticket:room.ticket,sequence:2,position:[0,0,0]},fresh.token))[0],403);
  const [,newTicket]=await f.issue(fresh.token),[,newGrant]=await f.redeem(newTicket);
  assert.equal(newGrant.profile,grant.profile);assert.notEqual(newGrant.binding,grant.binding);
  assert.equal((await f.inspect(newGrant))[0],200);
  assert.equal((await f.roomJoin(fresh.token))[0],200);
});

test('concurrent duplicate reset has a single winner; no second session or code survives',async t=>{
  const f=await fixture(t);const a=await f.create('ResetRace');
  const code=codeFrom(await f.generate(a.token));
  const attempts=await Promise.all([f.reset('ResetRace',code,next),f.reset('resetRACE',code,other)]);
  assert.deepEqual(attempts.map(x=>x[0]).sort(),[200,403]);
  assert.deepEqual(attempts.find(x=>x[0]===403),invalid);
  const winner=attempts[0][0]===200?next:other,loser=winner===next?other:next;
  assert.equal((await f.login('ResetRace',winner))[0],200);
  assert.equal((await f.login('ResetRace',loser))[0],401);
  assert.deepEqual(await f.reset('ResetRace',code),invalid);
  assert.equal((await f.call('/v1/me','GET',undefined,a.token))[0],401);
});

test('concurrent code rotation/revoke cannot overwrite newer state; password change consumes existing code even disabled',async t=>{
  const dir=await directory(t),database=join(dir,'accounts.sqlite');
  const f=await fixture(t,{database});const a=await f.create('CodeRace');
  const old=codeFrom(await f.generate(a.token));
  const rotations=await Promise.all([f.generate(a.token),f.generate(a.token)]);
  assert.deepEqual(rotations.map(x=>x[0]).sort(),[200,409]);
  const rotated=codeFrom(rotations.find(x=>x[0]===200));
  assert.deepEqual(await f.reset('CodeRace',old),invalid);
  const competing=await Promise.all([f.generate(a.token),f.revoke(a.token)]);
  assert.deepEqual(competing.map(x=>x[0]).sort(),[200,409]);
  const remaining=competing[0][0]===200?codeFrom(competing[0]):null;
  assert.deepEqual(await f.reset('CodeRace',rotated),invalid);
  await f.close();
  const disabled=await fixture(t,{database,recoveryEnabled:false});
  assert.equal((await disabled.post('/v1/password',{currentPassword:password,newPassword:next},a.token))[0],200);
  await disabled.close();
  const after=await fixture(t,{database});
  const db=new DatabaseSync(database,{readOnly:true});
  try{assert.equal(db.prepare('SELECT COUNT(*) AS n FROM account_recovery_codes').get().n,0);}finally{db.close();}
  if(remaining)assert.deepEqual(await after.reset('CodeRace',remaining),invalid);
  assert.equal((await after.login('CodeRace',next))[0],200);
});

test('normal password change and reset racing cannot both commit',async t=>{
  const f=await fixture(t);const a=await f.create('PasswordRace');
  const code=codeFrom(await f.generate(a.token));
  const [reset,change]=await Promise.all([f.reset('PasswordRace',code,next),
    f.post('/v1/password',{currentPassword:password,newPassword:other},a.token)]);
  assert.equal(Number(reset[0]===200)+Number(change[0]===200),1);
  if(reset[0]===200)assert.equal(change[0],401);
  else assert.deepEqual(reset,invalid);
  assert.equal((await f.login('PasswordRace',reset[0]===200?next:other))[0],200);
  assert.deepEqual(await f.reset('PasswordRace',code),invalid);
});

test('recovery rate limits by account and case-normalized username, then source IP',async t=>{
  const f=await fixture(t);const a=await f.create('RateOwner');
  for(let i=0;i<5;i++) assert.deepEqual(await f.reset(i%2?'rateowner':'RATEOWNER',random()),invalid);
  assert.equal((await f.reset('RateOwner',random()))[0],429);
  for(let i=0;i<2;i++)assert.deepEqual(await f.reset('Unknown'+i,random()),invalid);
  assert.equal((await f.reset('Unrelated',random()))[0],429);
  for(let i=0;i<5;i++)assert.equal((await f.revoke(a.token))[0],200);
  assert.equal((await f.generate(a.token))[0],429);
});

test('sanitized backup removes recovery digests without touching source; restore cannot resurrect code',async t=>{
  const dir=await directory(t),database=join(dir,'source.sqlite'),target=join(dir,'snapshot.sqlite');
  const f=await fixture(t,{database});const a=await f.create('BackupOwner');
  const code=codeFrom(await f.generate(a.token));
  if(typeof process.getuid!=='function'){
    await assert.rejects(snapshot(database,target),/POSIX ownership and permissions/);
    return;
  }
  await snapshot(database,target);
  for(const [file,count] of [[database,1],[target,0]]){
    const db=new DatabaseSync(file,{readOnly:true});
    try{assert.equal(db.prepare('SELECT COUNT(*) AS n FROM account_recovery_codes').get().n,count);}finally{db.close();}
  }
  assert.deepEqual(await f.reset('BackupOwner',code),[200,{signedOut:true}]);
  const restored=await fixture(t,{database:target});
  assert.deepEqual(await restored.reset('BackupOwner',code),invalid);
  assert.equal((await restored.call('/v1/me','GET',undefined,a.token))[0],401);
  // Password hashes inherently roll back to snapshot time; a sanitized backup
  // is not a revocation journal for ordinary passwords.
  const [status,owner]=await restored.login('BackupOwner',password);
  assert.equal(status,200);assert.equal(owner.account.id,a.account.id);
  assert.equal((await restored.call('/health'))[1].registrationOpen,false);
});

test('reset frees reservations of a pruned session even when no session row remains',async t=>{
  const dir=await directory(t),database=join(dir,'accounts.sqlite');
  const f=await fixture(t,{database,experimentalRoom:true});
  const a=await f.create('PrunedOwner'),b=await f.create('WaitingOwner');
  const code=codeFrom(await f.generate(a.token));
  assert.equal((await f.call('/v1/admin/settings','PATCH',{maxPlayers:1},f.adminKey))[0],200);
  const [,ticket]=await f.issue(a.token),[,grant]=await f.redeem(ticket);
  const [,pending]=await f.issue(a.token,grant.binding);
  assert.equal((await f.roomJoin(a.token))[0],200);
  // Simulate the existing expired-session cleanup deleting a row before the
  // in-memory reservation expires. A mere DELETE ... RETURNING cannot identify
  // this old session during reset: account-level revocation is necessary.
  const db=new DatabaseSync(database);
  try{assert.equal(db.prepare('DELETE FROM sessions WHERE account_id=?').run(a.account.id).changes,1);}
  finally{db.close();}
  assert.equal((await f.inspect(grant))[0],403);
  const [,waiting]=await f.issue(b.token);
  assert.equal((await f.redeem(waiting))[0],409);
  assert.equal((await f.roomJoin(b.token))[0],409);
  assert.deepEqual(await f.reset('PrunedOwner',code),[200,{signedOut:true}]);
  assert.equal((await f.redeem(pending))[0],403);
  const [,fresh]=await f.issue(b.token);
  assert.equal((await f.redeem(fresh))[0],200);
  assert.equal((await f.roomJoin(b.token))[0],200);
});

test('reset racing recovery-code generation: only one succeeds against the old credential',async t=>{
  const f=await fixture(t);const a=await f.create('ResetRotateRace');
  const old=codeFrom(await f.generate(a.token));
  const [reset,rotate]=await Promise.all([f.reset('ResetRotateRace',old),f.generate(a.token)]);
  assert.equal(Number(reset[0]===200)+Number(rotate[0]===200),1);
  if(reset[0]===200){
    assert.equal(rotate[0],401);
    assert.equal((await f.login('ResetRotateRace',next))[0],200);
  }else{
    assert.deepEqual(reset,invalid);
    const fresh=codeFrom(rotate);
    assert.deepEqual(await f.reset('ResetRotateRace',fresh),[200,{signedOut:true}]);
  }
  assert.deepEqual(await f.reset('ResetRotateRace',old),invalid);
});

test('noncanonical code aliases, same-password reset, and escaped duplicate fields are rejected without consuming code',async t=>{
  const f=await fixture(t);const a=await f.create('StrictReset');
  const code=codeFrom(await f.generate(a.token));
  const alphabet='ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';
  const alias=code.slice(0,-1)+alphabet[alphabet.indexOf(code.at(-1))+1];
  assert.deepEqual(Buffer.from(code,'base64url'),Buffer.from(alias,'base64url'));
  assert.equal((await f.reset('StrictReset',alias))[0],400);
  assert.equal((await f.reset('StrictReset',code,password))[0],400);
  assert.equal((await f.call('/v1/recovery/reset','POST',undefined,undefined,{},
    '{"username":"Unknown","userna\\u006de":"StrictReset","recoveryCode":"'+code+'","newPassword":"'+next+'"}'))[0],400);
  assert.equal((await f.reset('StrictReset',code))[0],200);
});

test('sanitized legacy database without recovery schema still snapshots and restores closed',async t=>{
  if(typeof process.getuid!=='function')return;
  const dir=await directory(t),database=join(dir,'legacy.sqlite'),target=join(dir,'legacy-copy.sqlite');
  const db=new DatabaseSync(database);
  try {
    db.exec("CREATE TABLE sessions(hash TEXT PRIMARY KEY); CREATE TABLE settings(id INTEGER PRIMARY KEY,data TEXT NOT NULL)");
    db.prepare('INSERT INTO sessions VALUES (?)').run('synthetic-session');
    db.prepare('INSERT INTO settings VALUES (1,?)').run(JSON.stringify({allowRegistration:true}));
  }finally{db.close();}
  await snapshot(database,target);
  const copy=new DatabaseSync(target,{readOnly:true});
  try{
    assert.equal(copy.prepare('SELECT COUNT(*) AS n FROM sessions').get().n,0);
    assert.equal(JSON.parse(copy.prepare('SELECT data FROM settings').get().data).allowRegistration,false);
    assert.equal(copy.prepare("SELECT 1 FROM sqlite_schema WHERE name='account_recovery_codes'").get(),undefined);
  }finally{copy.close();}
});

test('configured proxy origin may discover recovery but another origin cannot access it',async t=>{
  const approved='https://fixture.example';
  const f=await fixture(t,{proxy:true,publicOrigin:approved});
  const headers={'X-Real-IP':'192.0.2.5',Origin:approved};
  assert.deepEqual(await f.call('/v1/recovery','GET',undefined,undefined,headers),[200,{enabled:true}]);
  assert.equal((await f.call('/v1/recovery','GET',undefined,undefined,{...headers,Origin:'https://other.example'}))[0],403);
  assert.equal((await f.call('/v1/recovery/reset','POST',{username:'Unknown',recoveryCode:random(),newPassword:next},
    undefined,{...headers,Origin:'https://other.example'}))[0],403);
});
