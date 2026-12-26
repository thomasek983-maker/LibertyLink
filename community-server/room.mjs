// SPDX-License-Identifier: GPL-3.0-only
// One experimental room, no bridge to LLN3. Caller supplies a verified session.
import { randomBytes, createHash } from 'node:crypto';
const hash = key => createHash('sha256').update(key).digest('hex');
const roomID = 'official-community';
const lifetime = 60_000;
const idle = 10_000;

export function createRoom(now, reject) {
  const members = new Map();
  function revoke(session) {
    for (const [id, player] of members) if (player.session === session) members.delete(id);
  }
  function exchange(action, data, { account, hashed }, capacity) {
    const time = now();
    for (const [id, p] of members) {
      if (p.until <= time || p.last + idle <= time) members.delete(id);
    }
    const exact = keys => Object.keys(data).length === keys.length && keys.every(k => Object.hasOwn(data,k));
    if (action === 'join') {
      if (!exact(['server']) || data.server !== roomID) reject(400,'Unknown room');
      if (!members.has(account.id) && members.size >= capacity) reject(409,'Full');
      const ticket = randomBytes(32).toString('base64url');
      members.set(account.id, {
        name: account.username, session: hashed, key: hash(ticket), until: time + lifetime,
        last: time, sequence: 0, position: null
      });
      return {server: roomID, ticket, expiresInMs: lifetime, idleMs: idle};
    }
    const player = members.get(account.id);
    if (!player || player.session !== hashed || typeof data.ticket !== 'string' ||
        hash(data.ticket) !== player.key) reject(403,'Join required');
    if (action === 'leave') {
      if (!exact(['ticket'])) reject(400,'Invalid leave');
      members.delete(account.id);
      return {ok: true};
    }
    const {sequence,position} = data;
    if (!exact(['ticket','sequence','position']) || !Number.isSafeInteger(sequence) ||
        !Array.isArray(position) || position.length !== 3 ||
        !position.every(v => Number.isFinite(v) && Math.abs(v) <= 10000)) reject(400,'Invalid frame');
    if (sequence <= player.sequence) reject(409,'Stale frame');
    const elapsed = time - player.last;
    if (player.position) {
      if (elapsed < 50) reject(429,'Too fast');
      const displacement = Math.hypot(...position.map((v,i) => v - player.position[i]));
      if (displacement > elapsed * 0.15) reject(422,'Movement out of range');
    }
    Object.assign(player, {last: time, position, sequence});
    return {server: roomID, sequence, players: [...members.values()]
      .filter(p => p.position)
      .map(p => ({name:p.name, position:p.position, sequence:p.sequence}))};
  }
  return {exchange, revoke, revokeAccount: accountId=>members.delete(accountId), reset: () => members.clear()};
}
