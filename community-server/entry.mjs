// SPDX-License-Identifier: GPL-3.0-only
// Single issuer process. Restart deliberately discards pending tickets and live bindings.
import { randomBytes, createHash } from 'node:crypto';

const scope = Object.freeze({version:1, server:'official-community', context:'Community', mode:'Freeroam'});
const random = () => randomBytes(32).toString('base64url');
const digest = value => createHash('sha256').update(value).digest('hex');
const opaque = value => typeof value === 'string' && /^[a-zA-Z0-9_-]{43}$/.test(value);
const sameFields = (data,keys) => Object.keys(data).length === keys.length && keys.every(k=>Object.hasOwn(data,k));

export function createEntry(db, now, reject, elapsed, maxPlayers = () => 4) {
  if(typeof maxPlayers!=='function') throw new TypeError('Authoritative capacity provider required');
  db.exec(`CREATE TABLE IF NOT EXISTS community_profiles (
    account_id TEXT PRIMARY KEY REFERENCES accounts(id) ON DELETE CASCADE,
    profile TEXT UNIQUE NOT NULL, world_state BLOB
  )`);
  const pending = new Map();
  const live = new Map();
  const validSession = db.prepare('SELECT 1 FROM sessions WHERE hash=? AND account_id=? AND expires>?');
  const lookup = db.prepare('SELECT profile FROM community_profiles WHERE account_id=?');
  const insert = db.prepare('INSERT OR IGNORE INTO community_profiles(account_id,profile) VALUES (?,?)');

  function sweep(time) {
    for (const map of [pending,live]) {
      for (const [id,item] of map) if(item.expires<=time || item.deadline<=elapsed()) map.delete(id);
    }
  }
  function requireScope(data, extra) {
    if (!sameFields(data,[...Object.keys(scope),...extra]) ||
        Object.entries(scope).some(([key,value])=>data[key]!==value)) reject(400,'Invalid community scope');
  }
  function requireBinding(item, prior, time) {
    const current=live.get(item.id);
    if (prior===null) {
      if (current) reject(409,'Active community binding');
    } else if (!opaque(prior) || current?.binding!==prior || current.session!==item.session) {
      reject(403,'Invalid reconnect');
    }
    if (!validSession.get(item.session,item.id,time)) reject(403,'Session expired');
  }
  function issue(data,{account,hashed}) {
    const time=now();
    sweep(time);
    requireScope(data,['challenge','previous']);
    if (!opaque(data.challenge)) reject(400,'Invalid challenge');
    const item={id:account.id,session:hashed,challenge:data.challenge,previous:data.previous,expires:time+30000,deadline:elapsed()+30000};
    requireBinding(item,data.previous,time);
    if(live.get(item.id)?.challenge===data.challenge) reject(409,'Fresh challenge required');
    if(pending.size>=4096) reject(429,'Try later');
    const ticket=random();
    pending.set(digest(ticket),item);
    return {...scope,ticket,challenge:data.challenge,previous:data.previous,expiresInMs:30000};
  }
  function grant(item) {
    return {...scope, binding:item.binding, accountId:item.id, profile:item.profile,
      saveKey:'community/v1/'+item.profile+'/world', leaseMs:90000,
      permissions:{lanHost:false,trainer:false,admin:false,op:false,campaign:false}};
  }
  function redeem(data) {
    const time=now();
    sweep(time);
    requireScope(data,['ticket','challenge','previous']);
    if(!opaque(data.ticket)) reject(403,'Invalid ticket');
    const key=digest(data.ticket);
    const item=pending.get(key);
    if(!item) reject(403,'Invalid ticket');
    pending.delete(key);
    if(item.challenge!==data.challenge || item.previous!==data.previous) reject(403,'Connection mismatch');
    requireBinding(item,data.previous,time);
    // Admission capacity belongs to the single authoritative issuer, not a
    // particular relay. Count reserved live bindings, including disconnected
    // players until close/expiry. A reduction does not eject active players
    // or prevent their exact reconnect, but blocks every fresh admission.
    const capacity=maxPlayers();
    if(!Number.isInteger(capacity)||capacity<1||capacity>4) reject(503,'Invalid community capacity');
    if(data.previous===null&&live.size>=capacity) reject(409,'Community capacity reached');
    insert.run(item.id,randomBytes(16).toString('hex'));
    const profile=lookup.get(item.id).profile;
    if(!/^[0-9a-f]{32}$/.test(profile)) reject(500,'Invalid profile');
    const current={id:item.id,session:item.session,profile,challenge:item.challenge,binding:random(),expires:time+90000,deadline:elapsed()+90000};
    live.set(item.id,current);
    for(const [id,p] of pending) if(p.id===item.id) pending.delete(id);
    return grant(current);
  }
  function validate(data, close, renew) {
    const time=now();
    sweep(time);
    requireScope(data,['accountId','binding']);
    const current=live.get(data.accountId);
    if(!current || current.binding!==data.binding) reject(403,'Invalid binding');
    requireBinding(current,data.binding,time);
    if(close) {
      live.delete(current.id);
      for(const [id,p] of pending) if(p.id===current.id) pending.delete(id);
      return {closed:true};
    }
    if(renew) {
      current.expires=time+90000;
      current.deadline=elapsed()+90000;
    }
    return grant(current);
  }
  // Domain validation is read-only with respect to the lease: only the
  // transport check from the authenticated connection renews its own lease.
  const inspect=data=>validate(data,false,false);
  const verify=(data,close)=>validate(data,close,true);
  function revoke(session) {
    for(const map of [pending,live]) for(const [id,item] of map) if(item.session===session) map.delete(id);
  }
  function revokeAccount(accountId) {
    for(const map of [pending,live]) for(const [id,item] of map) if(item.id===accountId) map.delete(id);
  }
  return {issue,redeem,verify,inspect,revoke,revokeAccount};
}
