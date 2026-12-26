// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"sort"
	"time"
)

// LLA1 is host-managed, endpoint-bound permissions for trusted LAN only.
// A modified client can ignore its own trainer restrictions: no anti-cheat claim.
const (
	aclSize               = 128
	aclVersion            = 2
	aclPoll        byte   = 0
	aclSetDefault  byte   = 1
	aclSetPlayer   byte   = 2
	aclClearPlayer byte   = 3
	aclHeal        uint16 = 1
	aclVehicle     uint16 = 2
	aclUnarmed     uint16 = 4
	aclAvatar      uint16 = 8
	aclLegacy             = aclHeal | aclVehicle | aclUnarmed
	aclAll                = aclLegacy | aclAvatar
)

type aclRequest struct {
	id, target uint64
	seq, epoch uint32
	action     byte
	version    byte
	rights     uint16
}
type aclPeer struct {
	id   uint64
	seq  uint32
	seen time.Time
	version byte
}
type hostPermissions struct {
	host            uint64
	epoch, revision uint32
	endpoint        string
	suspended       bool
	all             uint16
	overrides       map[uint64]uint16
	clients         map[string]aclPeer
}

func parseACL(b []byte) (aclRequest, bool) {
	var r aclRequest
	if len(b) != aclSize || string(b[:8]) != "LLA1UP00" || (b[8] != 1 && b[8] != aclVersion) || b[9] > aclClearPlayer {
		return r, false
	}
	r.action = b[9]
	r.version = b[8]
	r.rights = binary.BigEndian.Uint16(b[10:12])
	r.id = binary.BigEndian.Uint64(b[12:20])
	r.seq = binary.BigEndian.Uint32(b[20:24])
	r.epoch = binary.BigEndian.Uint32(b[24:28])
	r.target = binary.BigEndian.Uint64(b[28:36])
	if r.id == 0 || r.seq == 0 || r.rights & ^aclMask(r.version) != 0 {
		return r, false
	}
	for _, v := range b[36:] {
		if v != 0 {
			return r, false
		}
	}
	switch r.action {
	case aclPoll:
		return r, r.rights == 0 && r.target == 0
	case aclSetDefault:
		return r, r.target == 0 && r.epoch != 0
	case aclSetPlayer:
		return r, r.target != 0 && r.epoch != 0
	case aclClearPlayer:
		return r, r.target != 0 && r.epoch != 0 && r.rights == 0
	}
	return r, false
}
func aclMask(version byte) uint16 {
	if version == 1 {
		return aclLegacy
	}
	if version == aclVersion {
		return aclAll
	}
	return 0
}
func (a *hostPermissions) bump() {
	a.revision++
	if a.revision == 0 {
		a.revision = 1
	}
}
func (a *hostPermissions) sync(h storyHost, peers map[string]nativePeer, race bool, now time.Time) {
	if a.overrides == nil {
		a.overrides = map[uint64]uint16{}
	}
	if a.clients == nil {
		a.clients = map[string]aclPeer{}
	}
	if a.host != h.id || a.endpoint != h.endpoint {
		a.host, a.endpoint = h.id, h.endpoint
		a.all = 0
		clear(a.overrides)
		a.bump()
	}
	suspend := h.id == 0 || h.active || race || now.Sub(h.seen) > nativeTTL
	if a.epoch != h.epoch || a.suspended != suspend {
		a.epoch = h.epoch
		a.suspended = suspend
		a.bump()
	}
	for k, c := range a.clients {
		p, ok := peers[k]
		if !ok || p.id != c.id || now.Sub(p.seen) > nativeTTL {
			delete(a.clients, k)
			delete(a.overrides, c.id)
			a.bump()
		}
	}
	for id := range a.overrides {
		present := false
		for _, p := range peers {
			if p.id == id && now.Sub(p.seen) <= nativeTTL {
				present = true
				break
			}
		}
		if !present {
			delete(a.overrides, id)
			a.bump()
		}
	}
}
func (a *hostPermissions) requested(id uint64) uint16 {
	if v, ok := a.overrides[id]; ok {
		return v
	}
	return a.all
}
func (a *hostPermissions) effective(id uint64) uint16 {
	if a.suspended || a.host == 0 {
		return 0
	}
	return a.requested(id)
}
func (a *hostPermissions) apply(h storyHost, peers map[string]nativePeer, key string, r aclRequest, race bool, now time.Time) bool {
	a.sync(h, peers, race, now)
	p, ok := peers[key]
	if !ok || p.id != r.id || p.address == nil || p.address.String() != key || now.Sub(p.seen) > nativeTTL {
		return false
	}
	prev, found := a.clients[key]
	if found && (!nativeNewer(r.seq, prev.seq) || now.Sub(prev.seen) < 80*time.Millisecond) {
		return false
	}
	a.clients[key] = aclPeer{id:p.id, seq:r.seq, seen:now, version:r.version}
	if r.action == aclPoll {
		return true
	}
	if h.id == 0 || r.id != h.id || key != h.endpoint || r.epoch != h.epoch || now.Sub(h.seen) > nativeTTL {
		return true
	}
	// Changes may be configured while story/race is active, but effective rights
	// remain zero until both return to free roam. No game-state writes occur here.
	switch r.action {
	case aclSetDefault:
		if a.all != r.rights {
			a.all = r.rights
			a.bump()
		}
	case aclSetPlayer, aclClearPlayer:
		present := false
		for _, q := range peers {
			if q.id == r.target && now.Sub(q.seen) <= nativeTTL {
				present = true
				break
			}
		}
		if !present {
			return true
		}
		v, exists := a.overrides[r.target]
		if r.action == aclClearPlayer {
			if exists {
				delete(a.overrides, r.target)
				a.bump()
			}
		} else if !exists || v != r.rights {
			a.overrides[r.target] = r.rights
			a.bump()
		}
	}
	return true
}
func (a *hostPermissions) packet(id uint64, peers map[string]nativePeer, now time.Time, versions ...byte) []byte {
	version := byte(aclVersion)
	if len(versions) > 0 {
		version = versions[0]
	}
	mask := aclMask(version)
	b := make([]byte, aclSize)
	copy(b, "LLA1DN00")
	b[8] = version
	if a.suspended {
		b[9] = 1
	}
	binary.BigEndian.PutUint16(b[10:12], mask)
	binary.BigEndian.PutUint16(b[12:14], a.all&mask)
	binary.BigEndian.PutUint16(b[14:16], a.effective(id)&mask)
	binary.BigEndian.PutUint64(b[16:24], a.host)
	binary.BigEndian.PutUint32(b[24:28], a.epoch)
	binary.BigEndian.PutUint32(b[28:32], a.revision)
	binary.BigEndian.PutUint64(b[32:40], id)
	ids := make([]uint64, 0, nativeCap)
	for _, p := range peers {
		if now.Sub(p.seen) <= nativeTTL {
			ids = append(ids, p.id)
		}
	}
	sort.Slice(ids, func(i, j int) bool { return ids[i] < ids[j] })
	if len(ids) > nativeCap {
		ids = ids[:nativeCap]
	}
	b[40] = byte(len(ids))
	for i, x := range ids {
		o := 64 + i*16
		binary.BigEndian.PutUint64(b[o:o+8], x)
		binary.BigEndian.PutUint16(b[o+8:o+10], a.requested(x)&mask)
		binary.BigEndian.PutUint16(b[o+10:o+12], a.effective(x)&mask)
		if _, ok := a.overrides[x]; ok {
			b[o+12] = 1
		}
	}
	return b
}
