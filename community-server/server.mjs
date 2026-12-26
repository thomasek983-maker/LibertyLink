// SPDX-License-Identifier: GPL-3.0-only
import { isIP } from 'node:net';
import { createEntry } from './entry.mjs';
import { createRoom } from './room.mjs';
import { createDomain } from './domain.mjs';
import { createServer } from 'node:http';
import { createHash, randomBytes, scrypt, timingSafeEqual } from 'node:crypto';
import { promisify } from 'node:util';
import { DatabaseSync } from 'node:sqlite';
import { pathToFileURL, fileURLToPath } from 'node:url';
import { chmodSync, mkdirSync, readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
const derive = promisify(scrypt);
const digest = value => createHash('sha256').update(value).digest('hex');
const token = () => randomBytes(32).toString('base64url');
const validName = value => typeof value === 'string' && /^[a-zA-Z0-9_-]{3,24}$/.test(value);
const validPassword = value => typeof value === 'string' && value.isWellFormed() && [...value].length >= 12 && Buffer.byteLength(value) <= 128;
const json = (res, status, data) => {
  res.writeHead(status, {'Content-Type':'application/json; charset=utf-8','Cache-Control':'no-store','X-Content-Type-Options':'nosniff'});
  res.end(JSON.stringify(data));
};
class HttpError extends Error { constructor(status, message){ super(message); this.status=status; } }
const reject = (status, message) => { throw new HttpError(status,message); };
async function body(req, {uniqueStrings=false}={}) {
  if ((req.headers['content-type'] ?? '').split(';')[0] !== 'application/json') reject(415,'JSON required');
  let size=0; const chunks=[];
  for await (const chunk of req) { size += chunk.length; if (size>8192) reject(413,'Request too large'); chunks.push(chunk); }
  let value, raw; try { raw=new TextDecoder('utf-8',{fatal:true,ignoreBOM:true}).decode(Buffer.concat(chunks)); value=JSON.parse(raw); } catch { reject(400,'Invalid JSON'); }
  if (!value || Array.isArray(value) || typeof value !== 'object') reject(400,'Expected JSON object');
  // Recovery messages consist only of string keys and values. JSON.parse
  // already checked syntax; count lexical JSON strings to reject duplicate
  // keys (including equivalent escaped names) instead of accepting last-wins.
  if (uniqueStrings && (Object.values(value).some(v=>typeof v!=='string') ||
      (raw.match(/"(?:[^"\\\u0000-\u001f]|\\(?:["\\/bfnrt]|u[0-9a-fA-F]{4}))*"/g)?.length??0)!==2*Object.keys(value).length)) reject(400,'Invalid recovery request');
  return value;
}
const recoveryCode=value=>typeof value==='string' && /^[A-Za-z0-9_-]{43}$/.test(value) && Buffer.from(value,'base64url').toString('base64url')===value;
const exactFields=(value,keys)=>Object.keys(value).length===keys.length && keys.every(k=>Object.hasOwn(value,k));
const sameToken=(a,b)=>typeof a==='string' && typeof b==='string' && timingSafeEqual(Buffer.from(digest(a),'hex'),Buffer.from(digest(b),'hex'));
const valueFields=['name','description','mode','maxPlayers','allowRegistration'];
const activities = ['Freeroam','Jobs','Racing','Minigames'];
const officialWorld = {
  mode:'Freeroam', persistent:true, campaign:false, equalPlayerAccess:true,
  playerOperators:false, privilegedTrainer:false,
  plannedActivities:['Jobs','Apartments','Garages','Racing','Minigames']
};
const defaultSettings = {name:'LibertyLink Community',description:'Official community server',mode:'Freeroam',maxPlayers:4,allowRegistration:true};
function validateSettings(input, existing) {
  if (Object.keys(input).some(k=>!valueFields.includes(k))) reject(400,'Unknown settings field');
  const next={...existing,...input};
  if(typeof next.name!=='string'||!next.name.trim()||next.name.length>64||typeof next.description!=='string'||next.description.length>280||next.mode!=='Freeroam'||!Number.isInteger(next.maxPlayers)||next.maxPlayers<1||next.maxPlayers>4||typeof next.allowRegistration!=='boolean') reject(400,'Invalid settings');
  return next;
}
const assets = new Map([['index.html','text/html'],['community.html','text/html'],['getting-started.html','text/html'],['server-guide.html','text/html'],['styles.css','text/css'],['experience.css','text/css'],['app.js','text/javascript'],['experience.js','text/javascript'],['community.js','text/javascript'],['community-config.js','text/javascript'],['assets/liberty-city.svg','image/svg+xml'],['libertylink-identity.css','text/css'],['libertylink-redesign.css','text/css'],['fonts/Barlow-Regular.ttf','font/ttf'],['fonts/BarlowCondensed-Black.ttf','font/ttf'],['fonts/OFL.txt','text/plain']]);
const webRoot=fileURLToPath(new URL('../website/',import.meta.url));
export function createCommunity({database=':memory:', adminKey, now=Date.now, publicOrigin='', experimentalRoom=false, proxy=false, registrationLocked=false, entryKey, elapsed=()=>performance.now(), domainConfig, recoveryEnabled=false, pilotRegistration}={}) {
  if(typeof recoveryEnabled!=='boolean') throw new Error('Recovery requires explicit boolean opt-in');
  // Optional restricted signup rehearsal. Exact external IPv4 addresses are
  // accepted only through the already trusted local proxy; the absolute and
  // monotonic deadlines cannot extend signup on clock rollback or restart.
  let pilot=null, pilotApproved=false;
  if(pilotRegistration!==undefined){
    const {addresses,until}=pilotRegistration??{};
    if(!proxy||!Array.isArray(addresses)||addresses.length<1||addresses.length>4||new Set(addresses).size!==addresses.length||
       addresses.some(ip=>typeof ip!=='string'||isIP(ip)!==4||ip.startsWith('127.')||ip.startsWith('0.'))||
       !Number.isSafeInteger(until)||until<0||until>now()+15*60000)throw new Error('Invalid restricted registration rehearsal');
    pilot={addresses:new Set(addresses),until,elapsedDeadline:elapsed()+Math.max(0,until-now()),lastWall:now(),lastElapsed:elapsed(),retired:false};
  }
  function pilotActive(){
    if(!pilot)return true;
    const wall=now(),monotonic=elapsed();
    if(!Number.isFinite(wall)||!Number.isFinite(monotonic)||wall<pilot.lastWall||monotonic<pilot.lastElapsed||wall>=pilot.until||monotonic>=pilot.elapsedDeadline)pilot.retired=true;
    pilot.lastWall=wall;pilot.lastElapsed=monotonic;
    return !pilot.retired;
  }

  if(publicOrigin && (new URL(publicOrigin).protocol!=='https:' || new URL(publicOrigin).origin!==publicOrigin)) throw new Error('Public Origin must be an HTTPS origin');
  if(typeof adminKey!=='string'||adminKey.length<32) throw new Error('Provide a randomly generated admin key of at least 32 characters');
  if(entryKey!==undefined && (typeof entryKey!=='string' || !/^[A-Za-z0-9_-]{43}$/.test(entryKey) || sameToken(entryKey,adminKey)))
    throw new Error('Use a separate random 32-byte base64url entry key');
  if(domainConfig!==undefined&&(!entryKey||typeof domainConfig?.key!=='string'||!(/^[A-Za-z0-9_-]{43}$/).test(domainConfig.key)||
    sameToken(domainConfig.key,adminKey)||sameToken(domainConfig.key,entryKey)))
    throw new Error('A separate domain service key and Entry service are required');
  if(database!==':memory:') mkdirSync(dirname(resolve(database)), {recursive:true, mode:0o700});
  const room=createRoom(now,reject);
  const db=new DatabaseSync(database);
  if(database!==':memory:') chmodSync(database,0o600);
  db.exec(`PRAGMA journal_mode=WAL; PRAGMA foreign_keys=ON;
    CREATE TABLE IF NOT EXISTS accounts (id TEXT PRIMARY KEY, username TEXT NOT NULL UNIQUE COLLATE NOCASE, salt TEXT NOT NULL, hash TEXT NOT NULL, created INTEGER NOT NULL);
    CREATE TABLE IF NOT EXISTS sessions (hash TEXT PRIMARY KEY, account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE, expires INTEGER NOT NULL);
    CREATE INDEX IF NOT EXISTS session_expiry ON sessions(expires);
    CREATE INDEX IF NOT EXISTS session_owner ON sessions(account_id);
    CREATE TABLE IF NOT EXISTS account_recovery_codes (account_id TEXT PRIMARY KEY NOT NULL REFERENCES accounts(id) ON DELETE CASCADE, digest TEXT NOT NULL UNIQUE CHECK(length(digest)=64 AND digest NOT GLOB '*[^0-9a-f]*')) STRICT;
    CREATE TABLE IF NOT EXISTS preferences (account_id TEXT PRIMARY KEY REFERENCES accounts(id) ON DELETE CASCADE, mode TEXT NOT NULL);
    CREATE TABLE IF NOT EXISTS settings (id INTEGER PRIMARY KEY CHECK(id=1), data TEXT NOT NULL);`);
  db.prepare('INSERT OR IGNORE INTO settings VALUES (1,?)').run(JSON.stringify({...defaultSettings,allowRegistration:!proxy}));
  const entry=entryKey ? createEntry(db,now,reject,elapsed,()=>settings().maxPlayers) : null;
  const domainKey=domainConfig?.key;
  let domain=null;
  try { if(domainConfig!==undefined)domain=createDomain(db,entry,domainConfig,{now,elapsed,reject}); }
  catch(error) { db.close();throw error; }
  const settings=()=>JSON.parse(db.prepare('SELECT data FROM settings WHERE id=1').get().data);
  // This database stores only the official community listing and its account preferences.
  const previous=settings();
  if(previous.mode !== 'Freeroam'||(pilot&&previous.allowRegistration!==false)){
    db.prepare('UPDATE settings SET data=? WHERE id=1').run(JSON.stringify({...previous,mode:'Freeroam',...(pilot?{allowRegistration:false}:{})}));
  }
  db.prepare("UPDATE preferences SET mode='Freeroam' WHERE mode='Story'").run();
  const registrationOpen=ip=>!registrationLocked && (pilot?pilotApproved:settings().allowRegistration===true) && pilotActive() &&
    (!pilot||ip==='127.0.0.1'||pilot.addresses.has(ip));
  const revokeSessions=hashes=>{
    for(const {hash} of hashes){room.revoke(hash);entry?.revoke(hash);}
  };
  const revokeAccount=(id,hashes)=>{
    revokeSessions(hashes);
    // Also clear previously removed/expired session reservations that may
    // still be in the single issuer's in-memory room/Entry maps.
    room.revokeAccount(id);entry?.revokeAccount(id);
  };
  function invalidateAccount(req, replacement) {
    // Recheck the session inside the transaction, after any asynchronous scrypt work.
    db.exec('BEGIN IMMEDIATE');
    let revoked, accountId;
    try {
      const {account}=getAccount(req);
      accountId=account.id;
      if(replacement){
        const {salt,hash,oldHash}=replacement;
        const result=db.prepare('UPDATE accounts SET salt=?,hash=? WHERE id=? AND hash=?')
          .run(salt,hash,account.id,oldHash);
        if(result.changes!==1) reject(401,'Sign in again');
        // Normal password changes also revoke stored recovery codes even if
        // recovery routes are currently disabled.
        db.prepare('DELETE FROM account_recovery_codes WHERE account_id=?').run(account.id);
      }
      revoked=db.prepare('DELETE FROM sessions WHERE account_id=? RETURNING hash').all(account.id);
      db.exec('COMMIT');
    } catch(error) {
      db.exec('ROLLBACK');
      throw error;
    }
    revokeAccount(accountId,revoked);
  }
  const getAccount=req=>{
    const auth=req.headers.authorization;
    if(typeof auth!=='string'||!/^Bearer [A-Za-z0-9_-]{43}$/.test(auth)) reject(401,'Authentication required');
    const hashed=digest(auth.slice(7));
    const account=db.prepare('SELECT a.id,a.username FROM sessions s JOIN accounts a ON a.id=s.account_id WHERE s.hash=? AND s.expires>?').get(hashed,now());
    if(!account) reject(401,'Authentication required'); return {account,hashed};
  };
  const directService=(req,ip)=>req.socket.remoteAddress==='127.0.0.1' &&
    req.headers['x-forwarded-for']===undefined && (!proxy||ip==='127.0.0.1');
  const requireAdmin=(req,ip)=>{if(!directService(req,ip)||!sameToken(req.headers.authorization,`Bearer ${adminKey}`)) reject(403,'Local admin credentials required');};
  const preferredMode=id=>db.prepare('SELECT mode FROM preferences WHERE account_id=?').get(id)?.mode ?? 'Freeroam';
  const issueSession=account=>{
    const sessionToken=token(); db.prepare('DELETE FROM sessions WHERE expires<=?').run(now());
    // Bound storage and invalidate the oldest sessions on repeated logins.
    revokeSessions(db.prepare('DELETE FROM sessions WHERE rowid IN (SELECT rowid FROM sessions WHERE account_id=? ORDER BY rowid DESC LIMIT -1 OFFSET 7) RETURNING hash').all(account.id));
    db.prepare('INSERT INTO sessions VALUES (?,?,?)').run(digest(sessionToken),account.id,now()+7*86400000);
    return {account,preferredMode:preferredMode(account.id),token:sessionToken,expiresIn:604800};
  };
  const rate=new Map(); let ongoing=0;
  function limit(key,max,interval) {
    const time=now();
    for (const [k,v] of rate) if(v.reset<=time) rate.delete(k);
    const entry=rate.get(key);
    if(entry){if(entry.count>=max) reject(429,'Too many requests');entry.count++;}
    else { if(rate.size>=4096) reject(429,'Try later'); rate.set(key,{count:1,reset:time+interval}); }
  }
  async function passwordHash(password,salt){
    if(ongoing>=4) reject(429,'Try later'); ongoing++;
    try{return Buffer.from(await derive(password,Buffer.from(salt,'hex'),64,{N:32768,r:8,p:1,maxmem:64*1024*1024})).toString('hex');}finally{ongoing--;}
  }
  const recoveryDigest=id=>db.prepare('SELECT digest FROM account_recovery_codes WHERE account_id=?').get(id)?.digest??null;
  const invalidRecovery=()=>reject(403,'Invalid recovery credentials');
  async function manageRecovery(req,res,ip,generate) {
    limit('recovery-manage:'+ip,8,60000);
    const {account}=getAccount(req);
    limit('recovery-manage-account:'+account.id,5,60000);
    const data=await body(req,{uniqueStrings:true});
    if(!exactFields(data,['currentPassword']) || !validPassword(data.currentPassword))
      reject(400,'Valid current password required');
    const initial=db.prepare('SELECT salt,hash FROM accounts WHERE id=?').get(account.id);
    const oldCode=recoveryDigest(account.id);
    if(!initial || !sameToken(await passwordHash(data.currentPassword,initial.salt),initial.hash))
      reject(403,'Current password incorrect');
    const code=generate?token():null;
    db.exec('BEGIN IMMEDIATE');
    try {
      // Scrypt yields: a concurrent password/reset or logout must invalidate
      // this authorization. A competing code change must not be overwritten.
      const current=getAccount(req).account;
      if(current.id!==account.id || !db.prepare('SELECT 1 FROM accounts WHERE id=? AND hash=?').get(account.id,initial.hash))
        reject(401,'Sign in again');
      if(recoveryDigest(account.id)!==oldCode) reject(409,'Recovery code changed; try again');
      if(generate) db.prepare('INSERT INTO account_recovery_codes VALUES (?,?) ON CONFLICT(account_id) DO UPDATE SET digest=excluded.digest')
        .run(account.id,digest(code));
      else db.prepare('DELETE FROM account_recovery_codes WHERE account_id=?').run(account.id);
      db.exec('COMMIT');
    } catch(error) {
      db.exec('ROLLBACK');
      throw error;
    }
    // Never expose the digest or return a previously generated code.
    return json(res,200,generate?{recoveryCode:code}:{revoked:true});
  }
  async function resetRecovery(req,res,ip) {
    limit('recovery-reset:'+ip,8,60000);
    const data=await body(req,{uniqueStrings:true});
    if(!exactFields(data,['username','recoveryCode','newPassword']) || !validName(data.username) ||
        !recoveryCode(data.recoveryCode) || !validPassword(data.newPassword))
      reject(400,'Invalid recovery request');
    limit('recovery-reset-name:'+digest(data.username.toLowerCase()),5,60000);
    const supplied=digest(data.recoveryCode);
    const record=db.prepare('SELECT a.id,a.salt,a.hash,r.digest FROM accounts a LEFT JOIN account_recovery_codes r ON r.account_id=a.id WHERE a.username=? COLLATE NOCASE')
      .get(data.username);
    // Unknown account, missing code and incorrect code take the same
    // constant-time digest comparison and return the same error. Do not run
    // expensive scrypt for arbitrary guesses; only a matching secret may
    // reach the existing bounded password-hash worker.
    const matches=sameToken(supplied,record?.digest??'0'.repeat(64));
    if(!record || !record.digest || !matches) invalidRecovery();
    if(sameToken(await passwordHash(data.newPassword,record.salt),record.hash)) reject(400,'Choose a different password');
    const salt=randomBytes(16).toString('hex'), hash=await passwordHash(data.newPassword,salt);
    db.exec('BEGIN IMMEDIATE');
    let revoked;
    try {
      // Consume exactly the verified code and update exactly the original
      // password in the same transaction. Rotation or a concurrent reset
      // cannot succeed against the stale record read before asynchronous work.
      const consumed=db.prepare('DELETE FROM account_recovery_codes WHERE account_id=? AND digest=?').run(record.id,supplied);
      if(consumed.changes!==1) invalidRecovery();
      const changed=db.prepare('UPDATE accounts SET salt=?,hash=? WHERE id=? AND hash=?').run(salt,hash,record.id,record.hash);
      if(changed.changes!==1) invalidRecovery();
      revoked=db.prepare('DELETE FROM sessions WHERE account_id=? RETURNING hash').all(record.id);
      db.exec('COMMIT');
    } catch(error) {
      db.exec('ROLLBACK');
      throw error;
    }
    // Same synchronous post-commit path as ordinary password rotation: no
    // asynchronous gap in which an old ticket or room lease can survive.
    revokeAccount(record.id,revoked);
    return json(res,200,{signedOut:true});
  }
  const server=createServer({requestTimeout:10000,headersTimeout:5000,maxHeaderSize:8192},async(req,res)=>{
    try {
      const path=new URL(req.url,'http://localhost').pathname;
      const verb=req.method;
      if(req.headers.origin!==undefined && (path==='/v1/entry'||path.startsWith('/internal/')))
        reject(403,'Native clients only');
      if(proxy && req.headers.origin !== undefined &&
          (!publicOrigin || req.headers.origin !== publicOrigin || path.startsWith('/v1/admin/'))) {
        reject(403,'Origin not allowed');
      }
      if(publicOrigin&&req.headers.origin===publicOrigin){
        res.setHeader('Access-Control-Allow-Origin',publicOrigin);res.setHeader('Vary','Origin');
        res.setHeader('Access-Control-Allow-Methods','GET, POST, PATCH, OPTIONS');res.setHeader('Access-Control-Allow-Headers','Content-Type, Authorization');
      }
      if(verb==='OPTIONS') {if(!publicOrigin||req.headers.origin!==publicOrigin) return json(res,403,{error:'Origin not allowed'});res.writeHead(204);return res.end();}
      if(verb==='GET'&&(path==='/'||assets.has(path.slice(1)))){
        const asset=path==='/'?'index.html':path.slice(1);const mime=assets.get(asset);
        let content;try{content=readFileSync(resolve(webRoot,asset));}catch{return json(res,404,{error:'Asset missing'});}
        res.writeHead(200,{'Content-Type':mime.startsWith('font/')?mime:mime+'; charset=utf-8','Cache-Control':'no-cache','X-Content-Type-Options':'nosniff','Content-Security-Policy':"default-src 'self'; img-src 'self' https://shared.akamai.steamstatic.com; style-src 'self'; script-src 'self'; connect-src 'self'; frame-ancestors 'none'; base-uri 'self'; form-action 'self'"});return res.end(content);
      }
      const ip=proxy ? req.headers['x-real-ip'] : req.socket.remoteAddress;
      if(!isIP(ip ?? '')) reject(400,'Client address required');
      if(experimentalRoom && verb==='POST' && ['/v1/room/join','/v1/room/frame','/v1/room/leave'].includes(path)){
        limit('room:'+ip,120,1000);
        const data=await body(req);
        const session=getAccount(req);
        const action=path.split('/').pop();
        limit('player:'+session.account.id,25,1000);
        if(action==='join') limit('join:'+session.account.id,6,60000);
        return json(res,200,room.exchange(action,data,session,settings().maxPlayers));
      }
      if(entry && verb==='POST' && ['/v1/entry','/internal/v1/redeem','/internal/v1/check','/internal/v1/inspect','/internal/v1/close'].includes(path)){
        if(path==='/v1/entry'){
          limit('entry:'+ip,60,60000);
          const data=await body(req);
          const session=getAccount(req);
          limit('entry-user:'+session.account.id,10,60000);
          return json(res,200,entry.issue(data,session));
        }
        if(!directService(req,ip) || !sameToken(req.headers.authorization,'Bearer '+entryKey))
          reject(403,'Game service required');
        const data=await body(req);
        return json(res,200,path==='/internal/v1/redeem'?entry.redeem(data):path==='/internal/v1/inspect'?entry.inspect(data):entry.verify(data,path==='/internal/v1/close'));
      }
      if(domain&&verb==='POST'&&path==='/internal/v1/domain'){
        if(!directService(req,ip)||!sameToken(req.headers.authorization,'Bearer '+domainKey))
          reject(403,'Trusted game domain service required');
        limit('domain:'+ip,120,1000);
        const data=await body(req);
        if(Object.keys(data).length!==3||!['actor','action','payload'].every(k=>Object.hasOwn(data,k)))reject(400,'Invalid domain envelope');
        return json(res,200,domain(data));
      }
      limit(`api:${ip}`,120,60000);
      if(recoveryEnabled) {
        if(verb==='GET'&&path==='/v1/recovery') return json(res,200,{enabled:true});
        if(verb==='POST'&&path==='/v1/recovery/generate') return await manageRecovery(req,res,ip,true);
        if(verb==='POST'&&path==='/v1/recovery/revoke') return await manageRecovery(req,res,ip,false);
        if(verb==='POST'&&path==='/v1/recovery/reset') return await resetRecovery(req,res,ip);
      }
      if(verb==='GET'&&path==='/health') return json(res,200,{status:'ok',service:'libertylink-community',version:1,registrationOpen:registrationOpen(ip)});
      if(verb==='GET'&&path==='/v1/servers') {
        const s=settings(); return json(res,200,{servers:[{id:'official-community',name:s.name,description:s.description,...officialWorld,maxPlayers:s.maxPlayers,online:false,players:null,joinable:false,reason:'Public gameplay transport is not yet verified'}]});
      }
      if(verb==='POST'&&(path==='/v1/accounts'||path==='/v1/login')) {
        limit(`auth:${ip}`,10,60000);
        const credentials=await body(req);
        if(Object.keys(credentials).some(k=>!['username','password'].includes(k))) reject(400,'Unexpected account field');
        const {username,password}=credentials;
        if(!validName(username)||(path==='/v1/accounts'?!validPassword(password):typeof password!=='string'||!password.isWellFormed()||password.length<12||Buffer.byteLength(password)>128)) reject(400,'Username 3–24 letters, numbers, _ or -; password at least 12 characters');
        limit('identity:'+digest(username.toLowerCase()),20,60000);
        if(path==='/v1/accounts') {
          if(!registrationOpen(ip)) reject(403,'Registration closed');
          const salt=randomBytes(16).toString('hex'); const hash=await passwordHash(password,salt);
          if(!registrationOpen(ip)) reject(403,'Registration closed');
          const account={id:randomBytes(16).toString('hex'),username};
          try {db.prepare('INSERT INTO accounts VALUES (?,?,?,?,?)').run(account.id,username,salt,hash,now());} catch(e) {if(String(e.message).includes('UNIQUE constraint')) reject(409,'Username unavailable');throw e;}
          return json(res,201,issueSession(account));
        }
        const found=db.prepare('SELECT * FROM accounts WHERE username=? COLLATE NOCASE').get(username);
        const computed=await passwordHash(password,found?.salt??'00000000000000000000000000000000');
        // A concurrent password rotation must invalidate a login that started with the old hash.
        if(!found||!sameToken(computed,found.hash)||
            !db.prepare('SELECT 1 FROM accounts WHERE id=? AND hash=?').get(found.id,found.hash)) reject(401,'Invalid login');
        return json(res,200,issueSession({id:found.id,username:found.username}));
      }
      if(verb==='POST'&&path==='/v1/password'){
        limit('password:'+ip,8,60000);
        const {account}=getAccount(req);
        limit('password-account:'+account.id,5,60000);
        const input=await body(req);
        const {currentPassword,newPassword}=input;
        if(Object.keys(input).length!==2 || !validPassword(newPassword) ||
            typeof currentPassword!=='string'||!currentPassword.isWellFormed()||Buffer.byteLength(currentPassword)>128||
            currentPassword===newPassword) reject(400,'Choose a different password, 12+ characters, at most 128 bytes');
        const record=db.prepare('SELECT salt,hash FROM accounts WHERE id=?').get(account.id);
        const current=await passwordHash(currentPassword,record.salt);
        if(!sameToken(current,record.hash)) reject(403,'Current password incorrect');
        const salt=randomBytes(16).toString('hex');
        const hash=await passwordHash(newPassword,salt);
        invalidateAccount(req,{salt,hash,oldHash:record.hash});
        return json(res,200,{signedOut:true});
      }
      if(verb==='POST'&&path==='/v1/logout-all'){
        invalidateAccount(req);
        return json(res,200,{signedOut:true});
      }
      if(verb==='PATCH'&&path==='/v1/me'){
        const data=await body(req);
        const {account}=getAccount(req);
        if(Object.keys(data).length!==1 || !activities.includes(data.preferredMode)) reject(400,'Invalid mode');
        db.prepare('INSERT OR REPLACE INTO preferences VALUES (?,?)').run(account.id,data.preferredMode);
        return json(res,200,data);
      }
      if(verb==='GET'&&path==='/v1/me'){
        const {account}=getAccount(req);
        return json(res,200,{...account,preferredMode:preferredMode(account.id)});
      }
      if(verb==='POST'&&path==='/v1/logout') {const {hashed}=getAccount(req);db.prepare('DELETE FROM sessions WHERE hash=?').run(hashed);room.revoke(hashed);entry?.revoke(hashed);return json(res,200,{ok:true});}
      if(path==='/v1/admin/settings') {
        requireAdmin(req,ip);
        if(verb==='GET') return json(res,200,{...settings(),allowRegistration:registrationOpen(ip)});
        if(verb==='PATCH'){
          const input=await body(req),next=validateSettings(input,settings());
          // A stored open flag can predate today's environment lock. Unrelated
          // maintenance must work, but only an explicit operator approval can
          // reopen registration; the response always reflects the effective gate.
          if((registrationLocked||!pilotActive())&&input.allowRegistration===true) reject(403,'Registration locked by operator');
          // The restricted trial authorization is process-local only. A
          // restart or removal of the temporary env cannot carry a previous
          // trial's approval into unrestricted public registration.
          if(pilot&&Object.hasOwn(input,'allowRegistration'))pilotApproved=input.allowRegistration;
          db.prepare('UPDATE settings SET data=? WHERE id=1').run(JSON.stringify(pilot?{...next,allowRegistration:false}:next));
          room.reset();return json(res,200,{...next,allowRegistration:registrationOpen(ip)});
        }
      }
      return json(res,404,{error:'Not found'});
    } catch(e) {
      if(!res.headersSent&&!res.destroyed) json(res,e instanceof HttpError?e.status:500,{error:e instanceof HttpError?e.message:'Internal error'});
    }
  });
  server.on('close',()=>db.close());
  return server;
}
if(process.argv[1]&&pathToFileURL(resolve(process.argv[1])).href===import.meta.url){
  const port=Number(process.env.LL_COMMUNITY_PORT??8080);
  if(!Number.isInteger(port)||port<1024||port>65535) throw new Error('Invalid port');
  if(process.env.LL_TRUST_LOCAL_PROXY==='1' && (!process.env.LL_COMMUNITY_DATABASE ||
      !process.env.LL_COMMUNITY_DATABASE.startsWith('/'))) throw new Error('Absolute persistent SQLite path required in proxy mode');
  const pilotAddresses=process.env.LL_COMMUNITY_REGISTRATION_TEST_IPV4;
  const pilotUntil=process.env.LL_COMMUNITY_REGISTRATION_TEST_UNTIL;
  const pilotRegistration=pilotAddresses!==undefined||pilotUntil!==undefined
    ? {addresses:pilotAddresses?.split(','),until:pilotUntil!==undefined&&/^\d+$/.test(pilotUntil)?Number(pilotUntil):NaN}:undefined;
  const server=createCommunity({pilotRegistration,database:process.env.LL_COMMUNITY_DATABASE??'./data/community.sqlite',adminKey:process.env.LL_COMMUNITY_ADMIN_KEY,entryKey:process.env.LL_COMMUNITY_ENTRY_KEY,proxy:process.env.LL_TRUST_LOCAL_PROXY==='1',registrationLocked:process.env.LL_TRUST_LOCAL_PROXY==='1'&&process.env.LL_ENABLE_REGISTRATION!=='1',publicOrigin:process.env.LL_COMMUNITY_PUBLIC_ORIGIN??''});
  server.listen(port,'127.0.0.1',()=>console.log(`LibertyLink community control plane on 127.0.0.1:${port}`));
}
