// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func vitalityWire(owner, inc uint64, epoch, seq uint32, index, chunks uint16, records []WorldEntity) []byte {
	b := hostWorldWire(owner, inc, epoch, seq, hostWorldPed, index, chunks, records)
	copy(b, hostWorldVitalityUp)
	return b
}
func vitalityRecord(id uint64, state, health uint16) WorldEntity {
	return WorldEntity{ID: id, Owner: 1, Kind: worldPed, Op: worldSpawn, Flags: worldHostVisualPed, Model: 42, X: 2, State: state, Health: health}
}
func TestHostWorldPedVitalityAuthority(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	p := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 7, endpoint: addr.String(), seen: now}
	w := map[uint64]WorldEntity{}
	s := hostWorldAuthority{}
	s.sync(w, h, now)
	a := vitalityRecord(100, pedVitalityAliveSource, 175)
	unknown := vitalityRecord(101, pedVitalityUnknownSource, 0)
	dead := a
	dead.State = pedVitalityDeadSource
	dead.Health = 0
	apply := func(seq uint32, recs ...WorldEntity) bool {
		v, ok := parseHostWorldChunk(vitalityWire(1, 9, 7, seq, 0, 1, recs))
		return ok && s.apply(w, nil, h, p, v, 9, false, now)
	}
	if !apply(1, a, unknown) || w[a.ID].State != pedVitalityAliveRelay || w[a.ID].Health != 175 || w[unknown.ID].State != pedVitalityUnknownRelay {
		t.Fatal("alive or unknown lost")
	}
	forged := a
	forged.State = pedVitalityAliveRelay
	if apply(2, forged, unknown) {
		t.Fatal("relay-stamp forged")
	}
	bad := a
	bad.Health = 0
	if apply(2, bad, unknown) {
		t.Fatal("alive-zero accepted")
	}
	if !apply(3, dead, unknown) || w[a.ID].Op != worldDespawn || w[a.ID].State != pedVitalityDeadRelay || w[unknown.ID].Op != worldSpawn {
		t.Fatal("terminal must withdraw only the observed ped")
	}
	if apply(4, a, unknown) {
		t.Fatal("same generation resurrected")
	}
	if !apply(5, dead, unknown) {
		t.Fatal("terminal heartbeat refused")
	}
	if binary.BigEndian.Uint16(s.status(2, 9, h, 9, now)[46:48]) != 1 {
		t.Fatal("terminal counted as live")
	}
	// Legacy source or explicit relay tags cannot regain vitality permission.
	v, ok := parseHostWorldChunk(hostWorldWire(1, 9, 7, 6, hostWorldPed, 0, 1, []WorldEntity{a, unknown}))
	if !ok || v.records[0].State != 0 || v.records[0].Health != 0 || s.apply(w, nil, h, p, v, 9, false, now) {
		t.Fatal("legacy revived terminal or retained vitality")
	}
	// Unrelated stream-out remains distinct from explicit death.
	newer := vitalityRecord(102, pedVitalityAliveSource, 90)
	if !apply(7, newer) || w[unknown.ID].Op != worldDespawn || w[unknown.ID].State == pedVitalityDeadRelay {
		t.Fatal("stream-out became death")
	}
	if apply(8, dead, newer) {
		t.Fatal("retired terminal reused")
	}
	if !apply(9, newer) || w[newer.ID].Health != 90 {
		t.Fatal("new unrelated generation stalled")
	}
	// Legacy LLW1 cannot inject a relay stamp even as a genuine owner.
	l := map[uint64]WorldEntity{}
	forged.ID = 200
	if !applyWorldEntity(l, forged, 1, now) || l[200].State != 0 || l[200].Health != 0 {
		t.Fatal("legacy forged trusted tag")
	}
}
func TestHostWorldPedVitalityActualUDP(t *testing.T) {
	relay, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	port := relay.LocalAddr().(*net.UDPAddr).Port
	if port == 27890 || port == 27891 {
		relay.Close()
		t.Fatal("fixed port refused")
	}
	done := make(chan error, 1)
	go func() { done <- nativeServe(relay) }()
	defer func() { relay.Close(); <-done }()
	dial := func() *net.UDPConn {
		p, e := net.DialUDP("udp4", nil, relay.LocalAddr().(*net.UDPAddr))
		if e != nil {
			t.Fatal(e)
		}
		t.Cleanup(func() { p.Close() })
		return p
	}
	host, guest := dial(), dial()
	send := func(p *net.UDPConn, b []byte) {
		if _, e := p.Write(b); e != nil {
			t.Fatal(e)
		}
	}
	read := func(p *net.UDPConn, magic string, match func([]byte) bool) []byte {
		p.SetReadDeadline(time.Now().Add(2 * time.Second))
		for {
			var b [1600]byte
			n, e := p.Read(b[:])
			if e != nil {
				t.Fatal(e)
			}
			if n >= 8 && string(b[:8]) == magic && (match == nil || match(b[:n])) {
				return b[:n]
			}
		}
	}
	send(host, sampleNative(1, 1, 1))
	read(host, nativeDown, nil)
	send(guest, sampleNative(2, 1, 2))
	read(guest, nativeDown, nil)
	b := make([]byte, storyPacketSize)
	copy(b, "LLS1UP01")
	binary.BigEndian.PutUint64(b[8:16], 1)
	binary.BigEndian.PutUint32(b[17:21], 1)
	send(host, b)
	inc := binary.BigEndian.Uint64(read(host, "LLR1DN00", nil)[20:28])
	epoch := binary.BigEndian.Uint32(read(host, "LLS1DN00", nil)[16:20])
	if inc == 0 || epoch == 0 {
		t.Fatal("no authority")
	}
	poll := func(p *net.UDPConn, id uint64, seq uint32, new bool) []byte {
		b := make([]byte, hostWorldPollSize)
		up, dn := hostWorldPoll, hostWorldDown
		if new {
			up, dn = hostWorldVitalityPoll, hostWorldVitalityDown
		}
		copy(b, up)
		binary.BigEndian.PutUint64(b[8:16], id)
		binary.BigEndian.PutUint64(b[16:24], inc)
		binary.BigEndian.PutUint32(b[24:28], seq)
		send(p, b)
		return read(p, dn, func(b []byte) bool { return binary.BigEndian.Uint32(b[36:40]) == seq })
	}
	poll(host, 1, 1, true)
	poll(guest, 2, 1, false)
	a := vitalityRecord(100, pedVitalityAliveSource, 150)
	u := vitalityRecord(101, pedVitalityUnknownSource, 0)
	send(host, vitalityWire(1, inc, epoch, 1, 0, 1, []WorldEntity{a, u}))
	if binary.BigEndian.Uint16(poll(host, 1, 2, true)[46:48]) != 2 {
		t.Fatal("live count")
	}
	read(guest, worldSnapshotMagic, func(b []byte) bool {
		for off := worldHeaderSize; off+worldRecordSize <= len(b); off += worldRecordSize {
			r, ok := decodeWorldRecord(b[off : off+worldRecordSize])
			if ok && r.ID == a.ID && r.State == pedVitalityAliveRelay && r.Health == 150 && r.Op == worldSpawn {
				return true
			}
		}
		return false
	})
	a.State = pedVitalityDeadSource
	a.Health = 0
	send(host, vitalityWire(1, inc, epoch, 2, 0, 1, []WorldEntity{a, u}))
	if binary.BigEndian.Uint16(poll(host, 1, 3, true)[46:48]) != 1 {
		t.Fatal("terminal count")
	}
	read(guest, worldSnapshotMagic, func(b []byte) bool {
		for off := worldHeaderSize; off+worldRecordSize <= len(b); off += worldRecordSize {
			r, ok := decodeWorldRecord(b[off : off+worldRecordSize])
			if ok && r.ID == a.ID && r.State == pedVitalityDeadRelay && r.Op == worldDespawn {
				return true
			}
		}
		return false
	})
	// Neither legacy nor new recipient counts the terminal as a live bound member.
	read(guest, hostWorldBinding, func(b []byte) bool {
		return binary.BigEndian.Uint32(b[40:44]) == 2 && binary.BigEndian.Uint16(b[44:46]) == 1 && binary.BigEndian.Uint64(b[48:56]) == u.ID
	})
	a.State = pedVitalityAliveSource
	a.Health = 150
	send(host, vitalityWire(1, inc, epoch, 3, 0, 1, []WorldEntity{a, u}))
	if binary.BigEndian.Uint32(poll(host, 1, 4, true)[40:44]) != 2 {
		t.Fatal("resurrection accepted")
	}
}
func TestHostWorldPedVitalityRegionAndMixedFragments(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	p := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 7, endpoint: addr.String(), seen: now}
	w := map[uint64]WorldEntity{}
	s := hostWorldAuthority{}
	s.sync(w, h, now)
	r := make([]WorldEntity, 15)
	for i := range r {
		r[i] = vitalityRecord(uint64(100+i), pedVitalityAliveSource, 100)
	}
	a, ok := parseHostWorldChunk(vitalityWire(1, 9, 7, 1, 0, 2, r[:14]))
	if !ok || s.apply(w, nil, h, p, a, 9, false, now) {
		t.Fatal("partial")
	}
	b, ok := parseHostWorldChunk(hostWorldWire(1, 9, 7, 1, hostWorldPed, 1, 2, r[14:]))
	if !ok || s.apply(w, nil, h, p, b, 9, false, now) || len(w) != 0 {
		t.Fatal("mixed version committed")
	}
	a, ok = parseHostWorldChunk(vitalityWire(1, 9, 7, 2, 0, 1, r[:1]))
	if !ok || !s.apply(w, nil, h, p, a, 9, false, now) {
		t.Fatal("fresh after partial")
	}
	s.regions[1] = hostWorldRegion{seq: 2, flags: hostWorldPed, omitted: 0}
	region := s.regionPacket(2, 9, h, now)
	if region == nil || binary.BigEndian.Uint16(region[42:44]) != 1 {
		t.Fatal("relay claimed unverified vitality fully rendered")
	}
}
func TestHostWorldPedVitalityAgeStatus(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	p := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 7, endpoint: addr.String(), seen: now}
	w := map[uint64]WorldEntity{}
	s := hostWorldAuthority{}
	s.sync(w, h, now)
	r := vitalityRecord(100, pedVitalityAliveSource, 175)
	v, ok := parseHostWorldChunk(vitalityWire(1, 9, 7, 1, 0, 1, []WorldEntity{r}))
	if !ok || !s.apply(w, nil, h, p, v, 9, false, now) {
		t.Fatal("commit")
	}
	old := s.status(2, 9, h, 11, now)
	if len(old) != 52 || string(old[:8]) != hostWorldDown {
		t.Fatal("legacy changed")
	}
	a := s.vitalityAgeStatus(2, 9, h, 12, now.Add(499*time.Millisecond+time.Microsecond))
	if len(a) != 54 || string(a[:8]) != hostWorldVitalityAgeDown || binary.BigEndian.Uint32(a[36:40]) != 12 || binary.BigEndian.Uint32(a[40:44]) != 1 || binary.BigEndian.Uint16(a[52:54]) != 500 || a[50] != 1 {
		t.Fatal("age rounding/commit/nonce")
	}
	a = s.vitalityAgeStatus(2, 9, h, 13, now.Add(hostWorldLease+time.Millisecond))
	if a[50] != 0 || binary.BigEndian.Uint16(a[52:54]) != 0 || binary.BigEndian.Uint32(a[40:44]) != 0 {
		t.Fatal("expired age authority")
	}
}
