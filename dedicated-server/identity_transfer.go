// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"sort"
	"time"
)

// LLW3 transfer projection: optional observation of an existing LLV3 claim.
// LLV3 remains the sole authority. Neither this packet nor its token authorizes
// allocation, seat mutation, owner migration or any other native action.
const (
	transferQuery                = "LLW3TXQ0"
	transferReply                = "LLW3TXDN"
	transferQuerySize            = 40
	transferReplySize            = 92
	relayIdentityTransfer uint32 = 8
	transferOptTTL               = 3 * time.Second
)

type identityTransferOpt struct {
	host         uint64
	epoch, nonce uint32
	seen         time.Time
}
type identityTransfer struct {
	token, oldRaw, newRaw uint64
	after                 uint32
	failed                bool
}
type identityAlias struct {
	token uint64
	after uint32
}

// The roster-pruning loop is a Go adaptation of the exact portable algorithm
// from WorldSyncService::ApplyRoster in diegoredi/iv-coop, commit
// 06741b5e0c63e21d58bf7e876d3283e82753828d, src/features/world_sync/world_sync_service.cpp.
// MIT Copyright (c) 2026 diegoredi and IV-COOP contributors; full notice in
// docs/LICENSE-diegoredi-identity-transfer-MIT.txt. The upstream loop uses
// std::ranges::binary_search(roster_ids_, it->first) and erases absent entries;
// here the sorted roster is the accepted raw token set, not untrusted positions
// or native handles. This is actual reused portable logic, no upstream ABI.
func pruneIdentityAliases(aliases map[uint64]identityAlias, active map[uint64]identityMeta) {
	roster := make([]uint64, 0, len(active))
	for id := range active {
		roster = append(roster, id)
	}
	sort.Slice(roster, func(i, j int) bool { return roster[i] < roster[j] })
	for id := range aliases {
		i := sort.Search(len(roster), func(i int) bool { return roster[i] >= id })
		if i == len(roster) || roster[i] != id {
			delete(aliases, id)
		}
	}
}
func (w *hostWorldAuthority) canonicalToken(raw uint64, cut uint32) uint64 {
	if a, ok := w.identityAliases[raw]; ok && nativeNewer(cut, a.after) {
		return a.token
	}
	return raw
}
func transferOptCurrent(p nativePeer, h storyHost, now time.Time) bool {
	o := p.transferOpt
	return returnCapCurrent(p, h, now) && o.host == h.id && o.epoch == h.epoch && o.nonce != 0 && freshReturnTime(o.seen, now, transferOptTTL)
}
func mutuallyTransfer(peers map[string]nativePeer, h storyHost, guest uint64, now time.Time) bool {
	a, ok := returnPeer(peers, h.id)
	b, yes := returnPeer(peers, guest)
	return ok && yes && guest != h.id && endpointOf(a) == h.endpoint && transferOptCurrent(a, h, now) && transferOptCurrent(b, h, now)
}
func transferQueryPeer(peers map[string]nativePeer, key string, h storyHost, b []byte, inc uint64, now time.Time) (nativePeer, bool) {
	if len(b) != transferQuerySize || string(b[:8]) != transferQuery || binary.BigEndian.Uint64(b[16:]) != inc || binary.BigEndian.Uint64(b[24:]) != h.id || binary.BigEndian.Uint32(b[32:]) != h.epoch {
		return nativePeer{}, false
	}
	p, ok := peers[key]
	nonce := binary.BigEndian.Uint32(b[36:])
	if !ok || nonce == 0 || p.id != binary.BigEndian.Uint64(b[8:]) || endpointOf(p) != key || !returnCapCurrent(p, h, now) {
		return nativePeer{}, false
	}
	old := p.transferOpt
	if old.nonce != 0 && (!nativeNewer(nonce, old.nonce) || !old.seen.IsZero() && now.Sub(old.seen) < 80*time.Millisecond) {
		return nativePeer{}, false
	}
	p.transferOpt = identityTransferOpt{h.id, h.epoch, nonce, now}
	peers[key] = p
	return p, true
}
func (w *hostWorldAuthority) identityCarToken(id uint64, model uint32, now time.Time) (uint64, uint64, bool) {
	if w.identityCommit != w.committed || !freshReturnTime(w.seen, now, hostCarReturnFresh) {
		return 0, 0, false
	}
	raw := w.identityRows[id]
	if a, ok := w.identityAliases[raw]; ok && !nativeNewer(w.committed, a.after) {
		return 0, 0, false
	}
	meta, ok := w.identityActive[raw]
	if !ok || raw == 0 || meta.kind != worldVehicle || meta.model != model {
		return 0, 0, false
	}
	return raw, w.canonicalToken(raw, w.committed), true
}
func (s *hostCarClaims) reserveIdentityTransfer(c *hostCarClaim, peers map[string]nativePeer, h storyHost, w *hostWorldAuthority, guest uint64, now time.Time) {
	if c.state != hostCarPending || !mutuallyTransfer(peers, h, guest, now) {
		return
	}
	raw, token, ok := w.identityCarToken(c.entity, c.returnProof.model, now)
	if !ok {
		return
	}
	for id, other := range s.claims {
		if id != guest && other.live() && other.returnProof.transfer.token == token {
			return
		}
	}
	c.returnProof.transfer = identityTransfer{token: token, oldRaw: raw}
}

// Called once, only inside the already accepted LLV3 applied ACK transition.
// Keep old source watermark and never reactivate a retired source token.
func (s *hostCarClaims) finishIdentityTransfer(c *hostCarClaim, peers map[string]nativePeer, h storyHost, w *hostWorldAuthority, guest uint64, now time.Time) {
	t := &c.returnProof.transfer
	if t.token == 0 || t.after != 0 || t.failed {
		return
	}
	if c.state != hostCarApplied || !mutuallyTransfer(peers, h, guest, now) {
		t.failed = true
		return
	}
	raw, _, ok := w.identityCarToken(c.returnProof.newEntity, c.returnProof.model, now)
	if !ok || raw == t.oldRaw || raw == t.token {
		t.failed = true
		return
	}
	if _, still := w.identityActive[t.oldRaw]; still {
		t.failed = true
		return
	}
	if _, exists := w.identityAliases[raw]; exists {
		t.failed = true
		return
	}
	for id := range w.identityActive {
		if id != raw && w.canonicalToken(id, w.committed) == t.token {
			t.failed = true
			return
		}
	}
	for _, a := range w.identityAliases {
		if a.token == t.token {
			t.failed = true
			return
		}
	}
	if w.identityAliases == nil {
		w.identityAliases = map[uint64]identityAlias{}
	}
	// Immutable LLW3 commit: never rewrite a sidecar the guest already received.
	// Alias becomes visible on the first *newer* complete cut, not this cut.
	t.newRaw = raw
	t.after = w.committed
	w.identityAliases[raw] = identityAlias{t.token, t.after}
}
func (s *hostCarClaims) transferPackets(p nativePeer, peers map[string]nativePeer, h storyHost, inc uint64, now time.Time) [][]byte {
	if !transferOptCurrent(p, h, now) || s.owner != h.id || s.epoch != h.epoch {
		return nil
	}
	var out [][]byte
	for guest, c := range s.claims {
		t := c.returnProof.transfer
		if !c.returnMode || t.token == 0 || p.id != guest && p.id != h.id || !mutuallyTransfer(peers, h, guest, now) {
			continue
		}
		g, ok := returnPeer(peers, guest)
		if !ok || !returnClaimEndpoints(c, g, h) {
			continue
		}
		if c.state == hostCarTaken && !rawReturnDriver(g, c.returnProof.model, c.returnProof.instance, now) {
			continue
		}
		state := c.state
		if t.failed || state == hostCarApplied && t.after == 0 {
			state = hostCarFailed
		}
		b := make([]byte, transferReplySize)
		copy(b, transferReply)
		binary.BigEndian.PutUint64(b[8:], p.id)
		binary.BigEndian.PutUint64(b[16:], inc)
		binary.BigEndian.PutUint64(b[24:], h.id)
		binary.BigEndian.PutUint64(b[32:], guest)
		binary.BigEndian.PutUint64(b[40:], c.entity)
		binary.BigEndian.PutUint64(b[48:], c.returnProof.newEntity)
		binary.BigEndian.PutUint64(b[56:], t.token)
		binary.BigEndian.PutUint32(b[64:], h.epoch)
		binary.BigEndian.PutUint32(b[68:], c.seq)
		binary.BigEndian.PutUint32(b[72:], c.returnProof.model)
		binary.BigEndian.PutUint32(b[76:], c.returnProof.instance)
		binary.BigEndian.PutUint32(b[80:], t.after)
		b[84] = state
		binary.BigEndian.PutUint32(b[88:], p.transferOpt.nonce)
		out = append(out, b)
	}
	return out
}
