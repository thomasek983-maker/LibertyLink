// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func hostWorldWire(owner, inc uint64, epoch, seq uint32, flags, index, chunks uint16, records []WorldEntity) []byte {
	b := make([]byte, hostWorldHeader+len(records)*worldRecordSize)
	copy(b, hostWorldUp)
	binary.BigEndian.PutUint64(b[8:16], owner)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint32(b[24:28], epoch)
	binary.BigEndian.PutUint32(b[28:32], seq)
	binary.BigEndian.PutUint16(b[32:34], flags)
	binary.BigEndian.PutUint16(b[34:36], uint16(len(records)))
	binary.BigEndian.PutUint16(b[36:38], index)
	binary.BigEndian.PutUint16(b[38:40], chunks)
	for i, e := range records {
		copy(b[hostWorldHeader+i*worldRecordSize:], encodeWorldRecord(e))
	}
	return b
}
func hostWorldRecords(owner uint64, count int) []WorldEntity {
	r := make([]WorldEntity, count)
	for i := range r {
		r[i] = WorldEntity{ID: uint64(i + 100), Owner: owner, Kind: worldPed, Op: worldSpawn, Flags: worldHostVisualPed, Model: 1, X: float32(i + 2)}
	}
	return r
}
func TestHostWorldAtomicScope(t *testing.T) {
	now := time.Unix(100, 0)
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	p := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 7, endpoint: addr.String(), seen: now}
	s := hostWorldAuthority{}
	w := map[uint64]WorldEntity{88: {ID: 88, Owner: 2, Kind: worldPed, Op: worldSpawn, Model: 2}, 2: {ID: 2, Owner: 2, Kind: worldPlayer, Op: worldSpawn, Model: 1}}
	s.sync(w, h, now)
	r := hostWorldRecords(1, 15)
	apply := func(seq uint32, index, chunks uint16, recs []WorldEntity, at time.Time) bool {
		v, ok := parseHostWorldChunk(hostWorldWire(1, 9, 7, seq, hostWorldPed, index, chunks, recs))
		if !ok {
			t.Fatal("bad fixture")
		}
		return s.apply(w, nil, h, p, v, 9, false, at)
	}
	if apply(1, 1, 2, r[14:], now) || s.latched || len(w) != 2 {
		t.Fatal("partial mutated")
	}
	if apply(1, 1, 2, r[14:], now) || s.latched {
		t.Fatal("duplicate committed")
	}
	if !apply(1, 0, 2, r[:14], now) || !s.latched || w[88].Op != worldDespawn || w[2].Op != worldSpawn || len(s.active) != 15 {
		t.Fatal("atomic cut failed")
	}
	if apply(2, 0, 2, r[:14], now) || len(s.active) != 15 {
		t.Fatal("new partial replaced cut")
	}
	s.sync(w, h, now.Add(hostWorldPendingTTL+time.Millisecond))
	if apply(2, 1, 2, r[14:], now.Add(hostWorldPendingTTL+time.Millisecond)) {
		t.Fatal("expired partial resurrected")
	}
	if !apply(3, 0, 1, r[:1], now.Add(500*time.Millisecond)) || w[r[14].ID].Op != worldDespawn {
		t.Fatal("complete retirement failed")
	}
	if apply(4, 0, 1, r[14:], now.Add(600*time.Millisecond)) {
		t.Fatal("retired ID revived")
	}
	status := s.status(2, 9, h, 11, now.Add(700*time.Millisecond))
	if status[50] != 1 || status[51] != 1 || binary.BigEndian.Uint16(status[46:48]) != 1 {
		t.Fatal("status wrong")
	}
	s.sync(w, h, now.Add(2*time.Second))
	if s.status(2, 9, h, 12, now.Add(2*time.Second))[50] != 0 || w[r[0].ID].Op != worldDespawn || !s.latched {
		t.Fatal("lease did not retire")
	}
	h.epoch++
	s.sync(w, h, now.Add(2*time.Second))
	if apply(5, 0, 1, r[:1], now.Add(2*time.Second)) {
		t.Fatal("old epoch accepted")
	}
}
func TestHostWorldBadBatchAndOwnership(t *testing.T) {
	now := time.Unix(100, 0)
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	p := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 7, endpoint: addr.String(), seen: now}
	s := hostWorldAuthority{}
	w := map[uint64]WorldEntity{}
	s.sync(w, h, now)
	r := hostWorldRecords(1, 15)
	mk := func(seq uint32, idx, parts uint16, recs []WorldEntity) hostWorldChunk {
		v, ok := parseHostWorldChunk(hostWorldWire(1, 9, 7, seq, hostWorldPed, idx, parts, recs))
		if !ok {
			t.Fatal("fixture")
		}
		return v
	}
	v := mk(1, 0, 2, r[:14])
	wrong := p
	wrong.address = &net.UDPAddr{IP: addr.IP, Port: 12346}
	if s.apply(w, nil, h, wrong, v, 9, false, now) || s.apply(w, nil, h, p, v, 10, false, now) || s.seqSeen {
		t.Fatal("foreign endpoint/incarnation advanced")
	}
	if s.apply(w, nil, h, p, v, 9, false, now) {
		t.Fatal("partial")
	}
	changed := append([]WorldEntity(nil), r[:14]...)
	changed[0].X += 1
	if s.apply(w, nil, h, p, mk(1, 0, 2, changed), 9, false, now) || s.apply(w, nil, h, p, mk(1, 1, 2, r[14:]), 9, false, now) || s.latched {
		t.Fatal("conflicting duplicate committed")
	}
	if s.apply(w, nil, h, p, mk(2, 0, 2, r[:14]), 9, false, now) || s.apply(w, nil, h, p, mk(2, 1, 2, r[:1]), 9, false, now) || s.latched {
		t.Fatal("duplicate ID committed")
	}
	bad := r[0]
	bad.Owner = 2
	if _, ok := parseHostWorldChunk(hostWorldWire(1, 9, 7, 3, hostWorldPed, 0, 1, []WorldEntity{bad})); ok {
		t.Fatal("foreign record")
	}
	h.active = true
	s.sync(w, h, now)
	if s.apply(w, nil, h, p, mk(3, 0, 1, r[:1]), 9, false, now) {
		t.Fatal("mission scope accepted")
	}
}
func TestHostWorldActualUDP(t *testing.T) {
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
		t.Helper()
		if _, e := p.Write(b); e != nil {
			t.Fatal(e)
		}
	}
	read := func(p *net.UDPConn, want string, match func([]byte) bool) []byte {
		t.Helper()
		_ = p.SetReadDeadline(time.Now().Add(2 * time.Second))
		for {
			var b [1200]byte
			n, e := p.Read(b[:])
			if e != nil {
				t.Fatal(e)
			}
			if n >= 8 && string(b[:8]) == want && (match == nil || match(b[:n])) {
				return b[:n]
			}
		}
	}
	send(host, sampleNative(1, 1, 1))
	read(host, nativeDown, nil)
	send(guest, sampleNative(2, 1, 2))
	read(guest, nativeDown, nil)
	story := func(seq uint32, active bool) {
		b := make([]byte, storyPacketSize)
		copy(b, "LLS1UP01")
		binary.BigEndian.PutUint64(b[8:16], 1)
		binary.BigEndian.PutUint32(b[17:21], seq)
		if active {
			b[16] = 1
		}
		send(host, b)
	}
	story(1, false)
	receipt := read(host, "LLR1DN00", nil)
	inc := binary.BigEndian.Uint64(receipt[20:28])
	h := read(host, "LLS1DN00", nil)
	epoch := binary.BigEndian.Uint32(h[16:20])
	if !(inc != 0 && epoch != 0) {
		t.Fatal("authority missing")
	}
	poll := func(p *net.UDPConn, id uint64, req uint32) []byte {
		b := make([]byte, hostWorldPollSize)
		copy(b, hostWorldPoll)
		binary.BigEndian.PutUint64(b[8:16], id)
		binary.BigEndian.PutUint64(b[16:24], inc)
		binary.BigEndian.PutUint32(b[24:28], req)
		send(p, b)
		return read(p, hostWorldDown, func(b []byte) bool { return binary.BigEndian.Uint32(b[36:40]) == req })
	}
	if b := poll(guest, 2, 1); b[50] != 0 || b[51] != 0 {
		t.Fatal("old world reported negotiated")
	}
	r := hostWorldRecords(1, 15)
	// The guest cannot publish as host, and reordered partial data never reaches LLW1.
	send(guest, hostWorldWire(1, inc, epoch, 1, hostWorldPed, 0, 1, r[:1]))
	send(host, hostWorldWire(1, inc, epoch, 1, hostWorldPed, 1, 2, r[14:]))
	if b := poll(host, 1, 2); b[50] != 0 {
		t.Fatal("partial accepted")
	}
	send(host, hostWorldWire(1, inc, epoch, 1, hostWorldPed, 0, 2, r[:14]))
	if b := poll(host, 1, 3); b[50] != 1 || b[51] != 1 {
		t.Fatal("complete absent")
	}
	if b := poll(guest, 2, 4); binary.BigEndian.Uint16(b[46:48]) != 15 {
		t.Fatal("guest count wrong")
	}
	read(guest, worldSnapshotMagic, func(b []byte) bool {
		for off := worldHeaderSize; off+worldRecordSize <= len(b); off += worldRecordSize {
			e, ok := decodeWorldRecord(b[off : off+worldRecordSize])
			if ok && e.ID == r[14].ID && e.Op != worldDespawn {
				return true
			}
		}
		return false
	})
	// Legacy traffic after the cut cannot downgrade the negotiated visual scope.
	legacy := r[0]
	legacy.ID = 999
	send(host, sampleWorldUp(1, 99, 0, 1, legacy))
	if b := poll(host, 1, 5); binary.BigEndian.Uint16(b[46:48]) != 15 {
		t.Fatal("legacy downgrade")
	}
	send(host, hostWorldWire(1, inc, epoch, 2, hostWorldAll, 0, 1, nil))
	if b := poll(host, 1, 6); b[50] != 1 || binary.BigEndian.Uint16(b[46:48]) != 0 {
		t.Fatal("empty cut ambiguous")
	}
	time.Sleep(30 * time.Millisecond)
	story(2, true)
	read(host, "LLS1DN00", nil)
	if b := poll(host, 1, 7); b[50] != 0 || b[51] != 1 {
		t.Fatal("mission gate")
	}
	send(host, hostWorldWire(1, inc, epoch, 3, hostWorldPed, 0, 1, r[:1]))
	if b := poll(host, 1, 8); b[50] != 0 {
		t.Fatal("previous epoch revived")
	}
}

func TestHostWorldRestartRejectsOldIncarnationUDP(t *testing.T) {
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)}
	start := func(a *net.UDPAddr) (*net.UDPConn, chan error) {
		c, e := net.ListenUDP("udp4", a)
		if e != nil {
			t.Fatal(e)
		}
		if p := c.LocalAddr().(*net.UDPAddr).Port; p == 27890 || p == 27891 {
			c.Close()
			t.Fatal("fixed port refused")
		}
		done := make(chan error, 1)
		go func() { done <- nativeServe(c) }()
		return c, done
	}
	c, done := start(addr)
	addr = c.LocalAddr().(*net.UDPAddr)
	defer func() {
		if c != nil {
			c.Close()
			<-done
		}
	}()
	host, e := net.DialUDP("udp4", nil, addr)
	if e != nil {
		t.Fatal(e)
	}
	defer host.Close()
	send := func(b []byte) {
		t.Helper()
		if _, e := host.Write(b); e != nil {
			t.Fatal(e)
		}
	}
	read := func(want string) []byte {
		t.Helper()
		_ = host.SetReadDeadline(time.Now().Add(2 * time.Second))
		for {
			var b [1200]byte
			n, e := host.Read(b[:])
			if e != nil {
				t.Fatal(e)
			}
			if n >= 8 && string(b[:8]) == want {
				return b[:n]
			}
		}
	}
	register := func() (uint64, uint32) {
		send(sampleNative(1, 1, 1))
		read(nativeDown)
		b := make([]byte, storyPacketSize)
		copy(b, "LLS1UP01")
		binary.BigEndian.PutUint64(b[8:16], 1)
		binary.BigEndian.PutUint32(b[17:21], 1)
		send(b)
		r := read("LLR1DN00")
		h := read("LLS1DN00")
		return binary.BigEndian.Uint64(r[20:28]), binary.BigEndian.Uint32(h[16:20])
	}
	query := func(inc uint64, req uint32) []byte {
		b := make([]byte, hostWorldPollSize)
		copy(b, hostWorldPoll)
		binary.BigEndian.PutUint64(b[8:16], 1)
		binary.BigEndian.PutUint64(b[16:24], inc)
		binary.BigEndian.PutUint32(b[24:28], req)
		send(b)
		return read(hostWorldDown)
	}
	inc, epoch := register()
	old := hostWorldWire(1, inc, epoch, 1, hostWorldPed, 0, 1, hostWorldRecords(1, 1))
	send(old)
	if query(inc, 1)[50] != 1 {
		t.Fatal("initial commit absent")
	}
	c.Close()
	<-done
	c = nil
	// Drain only our old local socket, then restart same explicitly selected ephemeral port.
	_ = host.SetReadDeadline(time.Now().Add(20 * time.Millisecond))
	for {
		var b [1200]byte
		if _, e := host.Read(b[:]); e != nil {
			break
		}
	}
	c, done = start(addr)
	fresh, epoch2 := register()
	if fresh == inc || fresh == 0 {
		t.Fatal("relay incarnation reused")
	}
	send(old)
	if b := query(fresh, 2); b[50] != 0 || b[51] != 0 {
		t.Fatal("stale pre-restart cut revived")
	}
	send(hostWorldWire(1, fresh, epoch2, 1, hostWorldPed, 0, 1, hostWorldRecords(1, 1)))
	if query(fresh, 3)[50] != 1 {
		t.Fatal("new scope refused")
	}
}

func TestHostWorldCapacityAndLegacyCollisionAreAtomic(t *testing.T) {
	now := time.Unix(100, 0)
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	p := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 7, endpoint: addr.String(), seen: now}
	s := hostWorldAuthority{}
	w := map[uint64]WorldEntity{}
	s.sync(w, h, now)
	r := hostWorldRecords(1, 1)
	apply := func(seq uint32) bool {
		v, ok := parseHostWorldChunk(hostWorldWire(1, 9, 7, seq, hostWorldPed, 0, 1, r))
		if !ok {
			t.Fatal("fixture")
		}
		return s.apply(w, nil, h, p, v, 9, false, now)
	}
	w[r[0].ID] = WorldEntity{ID: r[0].ID, Owner: 2, Kind: worldPed, Op: worldSpawn, Model: 1}
	if apply(1) || w[r[0].ID].Owner != 2 || s.latched {
		t.Fatal("foreign collision committed")
	}
	delete(w, r[0].ID)
	for i := 0; i < worldEntityCap; i++ {
		id := uint64(2000 + i)
		w[id] = WorldEntity{ID: id, Owner: 2, Kind: worldObject, Op: worldSpawn, Model: 1}
	}
	if apply(2) || len(w) != worldEntityCap || s.latched {
		t.Fatal("capacity mutation")
	}
	for i := 0; i <= nativeCap; i++ {
		delete(w, uint64(2000+i))
	}
	if !apply(3) || len(w) != worldEntityCap-nativeCap || !s.latched {
		t.Fatal("bounded commit refused")
	}
}
