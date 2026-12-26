// SPDX-License-Identifier: GPL-3.0-only
// Durable, account-owned virtual property records; no native game effects.
import { randomBytes } from 'node:crypto';

const scope = Object.freeze({version:1, server:'official-community', context:'Community', mode:'Freeroam'});
const permissionKeys = ['lanHost','trainer','admin','op','campaign'];
const recordId = value => typeof value === 'string' && /^[0-9a-f]{32}$/.test(value);
const bindingId = value => typeof value === 'string' && /^[A-Za-z0-9_-]{43}$/.test(value);
const catalogId = value => typeof value === 'string' && /^[a-z0-9][a-z0-9_-]{0,47}$/.test(value);
const exact = (data, keys) => data !== null && typeof data === 'object' && !Array.isArray(data) &&
  Object.keys(data).length === keys.length && keys.every(key => Object.hasOwn(data,key));
const matchesScope = data => data !== null && typeof data === 'object' &&
  Object.entries(scope).every(([key,value]) => data[key] === value);
const newId = () => randomBytes(16).toString('hex');
const maxRevision = Number.MAX_SAFE_INTEGER-1;
const denied = (status, message) => { throw Object.assign(new Error(message), {status}); };

function catalogMap(entries, fields, max, validate) {
  if (!Array.isArray(entries) || entries.length > max) throw new TypeError('Invalid property catalog');
  const map = new Map();
  for (const entry of entries) {
    if (!exact(entry,fields) || !catalogId(entry.id) || typeof entry.label !== 'string' ||
        !entry.label.trim() || entry.label.length > 64 || !validate(entry) || map.has(entry.id))
      throw new TypeError('Invalid property catalog entry');
    map.set(entry.id,Object.freeze({...entry}));
  }
  return map;
}

/**
 * Internal Community service only. `authorize` is the synchronous, trusted
 * Entry-v1 non-renewing live-binding verifier (e.g. data => entry.inspect(data)).
 * `verifyAward`, if configured, is a server-owned entitlement ledger lookup;
 * it must not treat a client's claimed purchase/job reward as proof.
 * Nothing here enters an interior, stores a physical entity, spawns a car,
 * reads story saves, or confers LAN/host/trainer/admin permissions.
 */
export function createProperties(db, {
  authorize,
  catalog = {apartments:[],garages:[],vehicleModels:[]},
  verifyAward,
  reject = denied,
} = {}) {
  if (typeof authorize !== 'function' || typeof reject !== 'function' ||
      (verifyAward !== undefined && typeof verifyAward !== 'function'))
    throw new TypeError('Trusted live-binding verifier required');
  if (!exact(catalog,['apartments','garages','vehicleModels'])) throw new TypeError('Invalid property catalog');
  const apartments = catalogMap(catalog.apartments,['id','label'],128,()=>true);
  const garages = catalogMap(catalog.garages,['id','label','capacity'],128,
    entry=>Number.isSafeInteger(entry.capacity)&&entry.capacity>=1&&entry.capacity<=16);
  const models = catalogMap(catalog.vehicleModels,['id','label'],128,()=>true);
  // A separate schema, keyed only by immutable Community identity. SQLite's
  // unique slot indexes and BEGIN IMMEDIATE serialize competing grants.
  if (db.prepare('PRAGMA foreign_keys').get().foreign_keys !== 1)
    throw new Error('Properties requires SQLite foreign key enforcement');
  db.exec(`
    CREATE TABLE IF NOT EXISTS community_property_accounts (
      account_id TEXT PRIMARY KEY REFERENCES community_profiles(account_id) ON DELETE CASCADE,
      profile TEXT NOT NULL UNIQUE,
      revision INTEGER NOT NULL DEFAULT 0 CHECK(revision>=0 AND revision<=9007199254740990),
      apartment_id TEXT UNIQUE,
      apartment_ownership TEXT UNIQUE,
      garage_id TEXT UNIQUE,
      garage_ownership TEXT UNIQUE,
      CHECK((apartment_id IS NULL)=(apartment_ownership IS NULL)),
      CHECK((garage_id IS NULL)=(garage_ownership IS NULL))
    ) STRICT;
    CREATE TABLE IF NOT EXISTS community_property_vehicles (
      vehicle_id TEXT PRIMARY KEY,
      account_id TEXT NOT NULL REFERENCES community_property_accounts(account_id) ON DELETE CASCADE,
      award_id TEXT NOT NULL UNIQUE,
      model_id TEXT NOT NULL
    ) STRICT;
    CREATE INDEX IF NOT EXISTS community_property_vehicle_owner ON community_property_vehicles(account_id);
  `);
  const statements = Object.freeze({
    profile: db.prepare('SELECT profile FROM community_profiles WHERE account_id=?'),
    provision: db.prepare('INSERT OR IGNORE INTO community_property_accounts(account_id,profile) VALUES (?,?)'),
    account: db.prepare('SELECT * FROM community_property_accounts WHERE account_id=?'),
    apartmentUsed: db.prepare('SELECT 1 FROM community_property_accounts WHERE apartment_id=?'),
    garageUsed: db.prepare('SELECT 1 FROM community_property_accounts WHERE garage_id=?'),
    setApartment: db.prepare('UPDATE community_property_accounts SET apartment_id=?,apartment_ownership=?,revision=revision+1 WHERE account_id=? AND revision=?'),
    setGarage: db.prepare('UPDATE community_property_accounts SET garage_id=?,garage_ownership=?,revision=revision+1 WHERE account_id=? AND revision=?'),
    bump: db.prepare('UPDATE community_property_accounts SET revision=revision+1 WHERE account_id=? AND revision=?'),
    vehicles: db.prepare('SELECT vehicle_id,model_id FROM community_property_vehicles WHERE account_id=? ORDER BY vehicle_id'),
    award: db.prepare('SELECT account_id,model_id FROM community_property_vehicles WHERE award_id=?'),
    insertVehicle: db.prepare('INSERT INTO community_property_vehicles(vehicle_id,account_id,award_id,model_id) VALUES (?,?,?,?)'),
  });

  function authenticated(actor) {
    if (!exact(actor,[...Object.keys(scope),'accountId','binding']) || !matchesScope(actor) ||
        !recordId(actor.accountId) || !bindingId(actor.binding)) reject(403,'Invalid Community binding');
    // Reverify for every command, including reads; never trust a cached grant
    // or a request's username/profile/host flag.
    const grant = authorize({...actor});
    if (!matchesScope(grant) || grant.accountId !== actor.accountId || grant.binding !== actor.binding ||
        !recordId(grant.profile) || grant.saveKey !== 'community/v1/'+grant.profile+'/world' ||
        !exact(grant.permissions,permissionKeys) || permissionKeys.some(key=>grant.permissions[key]!==false) ||
        statements.profile.get(grant.accountId)?.profile !== grant.profile)
      reject(403,'Invalid Community grant');
    statements.provision.run(grant.accountId,grant.profile);
    const state = statements.account.get(grant.accountId);
    if (!state || state.profile !== grant.profile) reject(403,'Community property identity changed');
    return {grant,state};
  }

  function transaction(actor, action) {
    db.exec('BEGIN IMMEDIATE');
    try {
      const current = authenticated(actor);
      const result = action(current);
      db.exec('COMMIT');
      return result;
    } catch (error) {
      db.exec('ROLLBACK');
      throw error;
    }
  }

  function descriptor(map,id) {
    return id === null ? null : map.get(id) ?? {id,label:'Unavailable catalog entry',available:false};
  }
  function snapshot(accountId) {
    const row = statements.account.get(accountId);
    return {
      revision:row.revision,
      apartment:row.apartment_id === null ? null : {ownershipId:row.apartment_ownership,...descriptor(apartments,row.apartment_id)},
      garage:row.garage_id === null ? null : {ownershipId:row.garage_ownership,...descriptor(garages,row.garage_id)},
      vehicles:statements.vehicles.all(accountId).map(row=>({
        vehicleId:row.vehicle_id, model:descriptor(models,row.model_id), status:'virtual-entitlement'
      })),
      // Neither ownership nor an entitlement grants access to the live game world.
      nativeEffects:false,
    };
  }
  function revision(state, expected) {
    if (!Number.isSafeInteger(expected) || expected < 0) reject(400,'Expected property revision');
    if (expected !== state.revision) reject(409,'Property state changed; refresh');
    if (state.revision>=maxRevision) reject(409,'Property revision exhausted');
  }
  function update(statement,...args) {
    if (statement.run(...args).changes!==1) reject(409,'Property state changed; refresh');
  }

  function view(actor) {
    return transaction(actor,({grant})=>snapshot(grant.accountId));
  }

  // This method is eligible for a future authenticated player-command adapter.
  // It owns virtual records only. No account IDs, prices, coordinates, vehicle
  // IDs or privileged roles from request bodies can affect ownership.
  function command(actor, action, data) {
    const claim = action==='claimApartment' || action==='claimGarage';
    const release = action==='releaseApartment' || action==='releaseGarage';
    const transfer = action==='transferGarage';
    if (!claim && !release && !transfer) reject(400,'Unknown property command');
    const keys=transfer?['revision','ownershipId','catalogId']:claim?['revision','catalogId']:['revision','ownershipId'];
    if (!exact(data,keys) || ((claim||transfer)&&!catalogId(data.catalogId)) ||
        ((release||transfer)&&!recordId(data.ownershipId))) reject(400,'Invalid property command');
    return transaction(actor,({grant,state})=>{
      revision(state,data.revision);
      const accountId=grant.accountId;
      if (action==='claimApartment') {
        if (!apartments.has(data.catalogId)) reject(404,'Unknown apartment');
        if (state.apartment_id!==null || statements.apartmentUsed.get(data.catalogId))
          reject(409,'Apartment unavailable');
        update(statements.setApartment,data.catalogId,newId(),accountId,state.revision);
      } else if (action==='claimGarage') {
        if (!garages.has(data.catalogId)) reject(404,'Unknown garage');
        if (state.garage_id!==null || statements.garageUsed.get(data.catalogId))
          reject(409,'Garage unavailable');
        update(statements.setGarage,data.catalogId,newId(),accountId,state.revision);
      } else if (transfer) {
        // Explicit atomic relocation of a VIRTUAL entitlement collection.
        // A catalog retirement (or capacity reduction) must not strand a
        // nonempty garage forever or silently discard its account-owned
        // vehicles. The caller must present the exact current ownership ID
        // and revision. Vehicle/award rows stay immutable; no native
        // movement, spawn, parking or economy operation is authorized.
        if (state.garage_ownership!==data.ownershipId) reject(403,'Garage ownership required');
        const next=garages.get(data.catalogId);
        if (!next) reject(404,'Unknown garage');
        if (state.garage_id===data.catalogId || statements.garageUsed.get(data.catalogId))
          reject(409,'Garage unavailable');
        if (statements.vehicles.all(accountId).length>next.capacity)
          reject(409,'Replacement garage capacity insufficient');
        update(statements.setGarage,data.catalogId,newId(),accountId,state.revision);
      } else if (action==='releaseApartment') {
        if (state.apartment_ownership!==data.ownershipId) reject(403,'Apartment ownership required');
        update(statements.setApartment,null,null,accountId,state.revision);
      } else {
        if (state.garage_ownership!==data.ownershipId) reject(403,'Garage ownership required');
        if (statements.vehicles.all(accountId).length) reject(409,'Garage contains vehicle entitlements');
        update(statements.setGarage,null,null,accountId,state.revision);
      }
      return snapshot(accountId);
    });
  }

  // Trusted service-only, never a player-command route. The ledger lookup
  // receives the verified account/profile and a server-generated award ID.
  // A validated entitlement is NOT proof that any native vehicle exists.
  function awardVehicle(actor, data) {
    if (typeof verifyAward!=='function') reject(403,'Vehicle awards disabled');
    if (!exact(data,['revision','awardId']) || !recordId(data.awardId)) reject(400,'Invalid award request');
    const {revision:expected,awardId}=data;
    return transaction(actor,({grant,state})=>{
      revision(state,expected);
      const garage=garages.get(state.garage_id);
      if (!garage) reject(409,'Garage ownership required');
      if (statements.award.get(awardId)) reject(409,'Award already consumed');
      const award=verifyAward({awardId,accountId:grant.accountId,profile:grant.profile});
      if (!exact(award,['awardId','accountId','profile','modelId']) ||
          award.awardId!==awardId || award.accountId!==grant.accountId ||
          award.profile!==grant.profile || !models.has(award.modelId))
        reject(403,'Unverified vehicle award');
      if (statements.vehicles.all(grant.accountId).length>=garage.capacity)
        reject(409,'Garage capacity reached');
      statements.insertVehicle.run(newId(),grant.accountId,awardId,award.modelId);
      update(statements.bump,grant.accountId,state.revision);
      return snapshot(grant.accountId);
    });
  }

  // Private catalog IDs are configuration, not actual GTA coordinates.
  // No enumeration of others' owners, vehicle IDs or occupancy.
  function catalogView(actor) {
    return transaction(actor,()=>({
      apartments:[...apartments.values()].map(item=>({...item,available:!statements.apartmentUsed.get(item.id)})),
      garages:[...garages.values()].map(item=>({...item,available:!statements.garageUsed.get(item.id)})),
      vehicleModels:[...models.values()].map(item=>({...item})),
    }));
  }
  return Object.freeze({view,command,awardVehicle,catalog:catalogView});
}
