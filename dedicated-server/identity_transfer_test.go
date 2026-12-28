// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"testing"
	"time"
)

// The same production LLV3 state transitions, with exact current identity rows.
// A capability timeout affects only continuity, never the existing LLV3 grant.
func TestIdentityTransferOptInAndScope(t *testing.T) {
	fixture := func() *returnFixture {
		f := newReturnFixture(t)
		f.allCaps()
		f.w.identityCommit = f.w.committed
		f.w.identityActive = map[uint64]identityMeta{1: {worldVehicle, f.model}, 2: {worldVehicle, f.model}}
		f.w.identityRows = map[uint64]uint64{100: 1, 101: 2}
		return f
	}
	opt := func(f *returnFixture, i int, nonce uint32) bool {
		b := make([]byte, transferQuerySize)
		copy(b, transferQuery)
		binary.BigEndian.PutUint64(b[8:], uint64(i+1))
		binary.BigEndian.PutUint64(b[16:], 9)
		binary.BigEndian.PutUint64(b[24:], f.h.id)
		binary.BigEndian.PutUint32(b[32:], f.h.epoch)
		binary.BigEndian.PutUint32(b[36:], nonce)
		_, ok := transferQueryPeer(f.peers, f.keys[i], f.h, b, 9, f.now)
		return ok
	}
	f := fixture()
	if !opt(f, 1, 1) || !f.ask(1, 1, 100, hostCarAsk) || f.s.claims[2].returnProof.transfer.token != 0 || !f.say(0, 1, 1, 100, hostCarGranted) {
		t.Fatal("unilateral projection granted or LLV3 changed")
	}
	f = fixture()
	if !opt(f, 0, 1) || !opt(f, 1, 1) || opt(f, 1, 1) {
		t.Fatal("explicit capability")
	}
	f.take(1, 100)
	c := f.s.claims[2]
	if c.returnProof.transfer.token != 1 || c.returnProof.transfer.oldRaw != 1 || c.returnProof.instance != 41 {
		t.Fatal("exact claim reservation")
	}
	// The borrowed vehicle temporarily leaves the host cut. No hidden remap.
	f.commit(101)
	f.w.identityCommit = f.w.committed
	f.w.identityRows = map[uint64]uint64{101: 2}
	f.w.identityActive = map[uint64]identityMeta{2: {worldVehicle, f.model}}
	if len(f.w.identityAliases) != 0 || len(f.s.transferPackets(f.peer(1), f.peers, f.h, 9, f.now)) != 1 {
		t.Fatal("missing active claim projection")
	}
	// New optional capability expires while the independent LLV3 opt-in renews.
	for i := uint32(2); i <= 5; i++ {
		f.step(time.Second)
		f.cap(0, i)
		f.cap(1, i)
		f.pose(1, 5, 2, 0, 41, true, false)
	}
	c = f.s.claims[2]
	if !c.returnProof.transfer.failed {
		t.Fatal("stale optional capability survived")
	}
	if c.state != hostCarTaken {
		t.Fatal("optional timeout changed old LLV3 state")
	}
	if !opt(f, 0, 2) || !opt(f, 1, 2) || !f.s.claims[2].returnProof.transfer.failed {
		t.Fatal("late opt-in restored continuity")
	}
	// Drop the exact owner scope; old alias, claim and opt-in cannot survive.
	f.w.identityAliases = map[uint64]identityAlias{3: {1, f.cut}}
	f.h.epoch++
	f.s.sync(f.peers, f.h, f.now)
	f.w.sync(f.world, f.h, f.now)
	if len(f.s.claims) != 0 || len(f.w.identityAliases) != 0 || len(f.s.transferPackets(f.peer(1), f.peers, f.h, 9, f.now)) != 0 {
		t.Fatal("old scope survived")
	}
}
func TestIdentityTransferAliasPruneNoReactivation(t *testing.T) {
	aliases := map[uint64]identityAlias{3: {1, 8}, 5: {4, 9}}
	active := map[uint64]identityMeta{3: {worldVehicle, 123}, 10: {worldPed, 456}}
	pruneIdentityAliases(aliases, active)
	if len(aliases) != 1 || aliases[3].token != 1 {
		t.Fatal("absent raw token not pruned")
	}
	w := hostWorldAuthority{identityAliases: aliases, identityCommit: 8, committed: 8, seen: time.Unix(1, 0), identityRows: map[uint64]uint64{100: 3}, identityActive: active}
	if _, _, ok := w.identityCarToken(100, 123, w.seen); ok {
		t.Fatal("pending alias accepted second claim")
	}
	if w.canonicalToken(3, 8) != 3 || w.canonicalToken(3, 9) != 1 {
		t.Fatal("immutable old cut")
	}
	w.committed = 9
	w.identityCommit = 9
	if raw, canonical, ok := w.identityCarToken(100, 123, w.seen); !ok || raw != 3 || canonical != 1 {
		t.Fatal("second explicit claim lost original canonical token")
	}
	pruneIdentityAliases(aliases, map[uint64]identityMeta{10: {worldPed, 456}})
	if len(aliases) != 0 || w.canonicalToken(3, 10) != 3 {
		t.Fatal("absent alias reactivated")
	}
}
