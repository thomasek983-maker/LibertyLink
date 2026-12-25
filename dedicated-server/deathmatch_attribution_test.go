// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"net"
	"testing"
	"time"
)

// A WorldPlayer snapshot authenticates an owner, not the cause of the
// owner's health/death observation. The generic Target field cannot even
// identify a full 64-bit peer ID. Keep unallocated mode controls rejected.
func TestDeathmatchSnapshotsAreNotCombatAttribution(t *testing.T) {
	now := time.Now()
	const attacker uint64 = 0x100000001
	const victim uint64 = 0x200000001
	const unrelated uint64 = 0x300000001
	// All three distinct identities have the same generic 32-bit target value.
	target := uint32(attacker & 0xffffffff)
	for _, peer := range []uint64{victim, unrelated} {
		if target != uint32(peer&0xffffffff) {
			t.Fatal("fixture requires ambiguous target")
		}
	}
	world := map[uint64]WorldEntity{}
	fired := WorldEntity{ID: attacker, Owner: attacker, Kind: worldPlayer, Op: worldSpawn, Model: 1, Health: 100, State: 8, Target: target}
	dead := WorldEntity{ID: victim, Owner: victim, Kind: worldPlayer, Op: worldSpawn, Model: 1, Health: 0, State: 128, Target: target}
	// The attacker cannot write the victim's metadata, even if the alleged
	// target, death flag, and damage look convincing.
	if _, _, _, _, ok := parseWorldPacket(sampleWorldUp(attacker, 1, 0, 1, dead), attacker); ok {
		t.Fatal("foreign death accepted")
	}
	if applyWorldEntity(world, dead, attacker, now) {
		t.Fatal("foreign owner accepted")
	}
	// Self-observations are valid visual metadata only; no attacker or epoch
	// or causal death event is established from either snapshot.
	for _, e := range []WorldEntity{fired, dead} {
		_, _, _, records, ok := parseWorldPacket(sampleWorldUp(e.Owner, 1, 0, 1, e), e.Owner)
		if !ok || len(records) != 1 || !applyWorldEntity(world, records[0], e.Owner, now) {
			t.Fatal("valid player observation rejected")
		}
	}
	if world[victim].Health != 0 || world[victim].State != 128 || world[attacker].State != 8 {
		t.Fatal("fixture observations missing")
	}
	// An unallocated Deathmatch capability or action cannot negotiate, and
	// visual metadata cannot manufacture an active event or a score.
	const unsupportedDeathmatchBit uint16 = 512
	if _, ok := parseModRequest(modSample(attacker, 1, 1, modConfigure, unsupportedDeathmatchBit, 0)); ok {
		t.Fatal("unimplemented PvP advertised")
	}
	if _, ok := parseModRequest(modSample(attacker, 1, 1, modStartCargo+1, 0, 0)); ok {
		t.Fatal("unknown event started")
	}
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1001}
	p := nativePeer{id: attacker, address: addr, seen: now}
	h := storyHost{id: attacker, endpoint: addr.String(), epoch: 1, seen: now}
	var m onlineModules
	m.sync(h, map[string]nativePeer{addr.String(): p}, now)
	state := m.packet(addr.String(), now, hostWaypoint{})
	if state[9] != 0 || state[32] != 0 || state[33] != 0 || state[45] != 0 || m.job != nil || m.cops || m.vipKey != "" || m.zombieKey != "" {
		t.Fatal("metadata created an event or score")
	}
}
