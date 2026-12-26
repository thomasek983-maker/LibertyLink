package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func aclSample(id uint64, seq, epoch uint32, action byte, rights uint16, target uint64) []byte {
	b := make([]byte, aclSize)
	copy(b, "LLA1UP00")
	b[8] = aclVersion
	b[9] = action
	binary.BigEndian.PutUint16(b[10:12], rights)
	binary.BigEndian.PutUint64(b[12:20], id)
	binary.BigEndian.PutUint32(b[20:24], seq)
	binary.BigEndian.PutUint32(b[24:28], epoch)
	binary.BigEndian.PutUint64(b[28:36], target)
	return b
}
func TestACLAuthorityAndIsolation(t *testing.T) {
	now := time.Now()
	addr := func(port int) *net.UDPAddr { return &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: port} }
	ah, ag := addr(1234), addr(1235)
	host, guest := ah.String(), ag.String()
	peers := map[string]nativePeer{host: {id: 1, address: ah, seen: now}, guest: {id: 2, address: ag, seen: now}}
	h := storyHost{id: 1, endpoint: host, epoch: 1, seen: now}
	var a hostPermissions
	apply := func(k string, p []byte, race bool) bool {
		t.Helper()
		now = now.Add(100 * time.Millisecond)
		h.seen = now
		for k, q := range peers {
			q.seen = now
			peers[k] = q
		}
		r, ok := parseACL(p)
		if !ok {
			t.Fatal("fixture invalid")
		}
		return a.apply(h, peers, k, r, race, now)
	}
	apply(guest, aclSample(2, 1, 1, aclSetDefault, aclAll, 0), false)
	if a.effective(2) != 0 {
		t.Fatal("guest self grant")
	}
	if apply(guest, aclSample(1, 2, 1, aclSetDefault, aclAll, 0), false) {
		t.Fatal("spoof accepted")
	}
	apply(host, aclSample(1, 1, 1, aclSetDefault, aclHeal, 0), false)
	if a.effective(2) != aclHeal || a.effective(1) != aclHeal {
		t.Fatal("default")
	}
	apply(host, aclSample(1, 2, 1, aclSetPlayer, aclVehicle|aclUnarmed, 2), false)
	if a.effective(2) != aclVehicle|aclUnarmed || a.effective(1) != aclHeal {
		t.Fatal("override")
	}
	apply(host, aclSample(1, 3, 1, aclSetPlayer, 0, 2), false)
	if a.effective(2) != 0 {
		t.Fatal("deny override")
	}
	if apply(host, aclSample(1, 2, 1, aclSetPlayer, aclAll, 2), false) {
		t.Fatal("replay")
	}
	apply(host, aclSample(1, 4, 1, aclClearPlayer, 0, 2), false)
	if a.effective(2) != aclHeal {
		t.Fatal("inherit")
	}
	apply(host, aclSample(1, 5, 1, aclSetPlayer, aclAll, 2), false)
	h.active = true
	h.epoch = 2
	apply(guest, aclSample(2, 2, 2, aclPoll, 0, 0), false)
	if a.effective(2) != 0 || a.requested(2) != aclAll {
		t.Fatal("story suspended")
	}
	h.active = false
	h.epoch = 3
	apply(guest, aclSample(2, 3, 3, aclPoll, 0, 0), true)
	if a.effective(2) != 0 {
		t.Fatal("race suspended")
	}
	apply(guest, aclSample(2, 4, 3, aclPoll, 0, 0), false)
	if a.effective(2) != aclAll {
		t.Fatal("resume")
	}
	apply(host, aclSample(1, 6, 1, aclSetPlayer, 0, 2), false)
	if a.effective(2) != aclAll {
		t.Fatal("old epoch")
	}
	out := a.packet(2, peers, now)
	if binary.BigEndian.Uint16(out[14:16]) != aclAll || binary.BigEndian.Uint64(out[32:40]) != 2 || out[40] != 2 {
		t.Fatal("recipient state")
	}
	delete(peers, guest)
	a.sync(h, peers, false, now)
	if _, exists := a.overrides[2]; exists {
		t.Fatal("stale grant")
	}
	h.id = 3
	h.endpoint = guest
	h.epoch = 4
	a.sync(h, peers, false, now)
	if a.all != 0 || a.effective(3) != 0 {
		t.Fatal("new host inherited rights")
	}
}
func TestACLWireValidation(t *testing.T) {
	p := aclSample(1, 1, 1, aclSetPlayer, aclAll, 2)
	if _, ok := parseACL(p); !ok {
		t.Fatal("valid")
	}
	for _, q := range [][]byte{p[:127], aclSample(1, 0, 1, aclPoll, 0, 0), aclSample(1, 1, 1, aclSetPlayer, 16, 2), aclSample(1, 1, 1, aclSetPlayer, aclAll, 0), aclSample(1, 1, 0, aclSetDefault, aclAll, 0), aclSample(1, 1, 1, aclPoll, aclAll, 0), aclSample(1, 1, 1, aclClearPlayer, aclHeal, 2)} {
		if _, ok := parseACL(q); ok {
			t.Fatal("invalid accepted")
		}
	}
	p[127] = 1
	if _, ok := parseACL(p); ok {
		t.Fatal("reserved bytes")
	}
}
func TestACLActualRelay(t *testing.T) {
	server, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- nativeServe(server) }()
	t.Cleanup(func() { server.Close(); <-done })
	dial := func() *net.UDPConn {
		c, e := net.DialUDP("udp4", nil, server.LocalAddr().(*net.UDPAddr))
		if e != nil {
			t.Fatal(e)
		}
		t.Cleanup(func() { c.Close() })
		return c
	}
	host, guest := dial(), dial()
	write := func(c *net.UDPConn, b []byte) {
		t.Helper()
		if _, e := c.Write(b); e != nil {
			t.Fatal(e)
		}
	}
	read := func(c *net.UDPConn, magic string) []byte {
		t.Helper()
		c.SetReadDeadline(time.Now().Add(2 * time.Second))
		for {
			var b [1200]byte
			n, e := c.Read(b[:])
			if e != nil {
				t.Fatal(e)
			}
			if n >= 8 && string(b[:8]) == magic {
				return b[:n]
			}
		}
	}
	write(host, sampleNative(1, 1, 0))
	read(host, nativeDown)
	write(guest, sampleNative(2, 1, 0))
	read(guest, nativeDown)
	story := make([]byte, storyPacketSize)
	copy(story, "LLS1UP01")
	binary.BigEndian.PutUint64(story[8:16], 1)
	binary.BigEndian.PutUint32(story[17:21], 1)
	write(host, story)
	state := read(host, "LLS1DN00")
	epoch := binary.BigEndian.Uint32(state[16:20])
	send := func(c *net.UDPConn, p []byte) []byte {
		t.Helper()
		time.Sleep(90 * time.Millisecond)
		write(c, p)
		return read(c, "LLA1DN00")
	}
	if r := send(guest, aclSample(2, 1, epoch, aclSetPlayer, aclAll, 2)); binary.BigEndian.Uint16(r[14:16]) != 0 {
		t.Fatal("guest forged")
	}
	send(host, aclSample(1, 1, epoch, aclSetPlayer, aclHeal|aclVehicle, 2))
	// Permission changes should reach an already-negotiated recipient without
	// waiting for another poll. UDP may lose a push; the next poll still repairs it.
	if r := read(guest, "LLA1DN00"); binary.BigEndian.Uint16(r[14:16]) != aclHeal|aclVehicle {
		t.Fatal("grant update not pushed to guest")
	}
	if r := send(guest, aclSample(2, 2, epoch, aclPoll, 0, 0)); binary.BigEndian.Uint16(r[14:16]) != aclHeal|aclVehicle {
		t.Fatal("missing grant")
	}
	send(host, aclSample(1, 2, epoch, aclSetPlayer, 0, 2))
	if r := read(guest, "LLA1DN00"); binary.BigEndian.Uint16(r[14:16]) != 0 {
		t.Fatal("revocation update not pushed to guest")
	}
	send(host, aclSample(1, 3, epoch, aclSetPlayer, aclHeal|aclVehicle, 2))
	if r := read(guest, "LLA1DN00"); binary.BigEndian.Uint16(r[14:16]) != aclHeal|aclVehicle {
		t.Fatal("restored grant not pushed to guest")
	}
	// A v1 client in a v2 server session still receives the original three
	// capabilities, without the new cosmetic bit or a changed wire version.
	send(host, aclSample(1, 4, epoch, aclSetPlayer, aclHeal|aclVehicle|aclAvatar, 2))
	if r := read(guest, "LLA1DN00"); r[8] != 2 || binary.BigEndian.Uint16(r[14:16]) != aclHeal|aclVehicle|aclAvatar {
		t.Fatal("v2 avatar push")
	}
	legacyPoll := aclSample(2, 3, epoch, aclPoll, 0, 0)
	legacyPoll[8] = 1
	if r := send(guest, legacyPoll); r[8] != 1 || binary.BigEndian.Uint16(r[10:12]) != aclLegacy || binary.BigEndian.Uint16(r[14:16]) != aclHeal|aclVehicle {
		t.Fatal("v1 network compatibility")
	}
	send(host, aclSample(1, 5, epoch, aclSetPlayer, 0, 2))
	if r := read(guest, "LLA1DN00"); r[8] != 1 || binary.BigEndian.Uint16(r[14:16]) != 0 {
		t.Fatal("v1 revocation push version")
	}
	send(host, aclSample(1, 6, epoch, aclSetPlayer, aclHeal|aclVehicle|aclAvatar, 2))
	if r := read(guest, "LLA1DN00"); r[8] != 1 || binary.BigEndian.Uint16(r[14:16]) != aclHeal|aclVehicle {
		t.Fatal("v1 restored grant push masking")
	}
	story[16] = 1
	binary.BigEndian.PutUint32(story[17:21], 2)
	write(host, story)
	read(host, "LLS1DN00")
	if r := send(guest, aclSample(2, 4, epoch, aclPoll, 0, 0)); binary.BigEndian.Uint16(r[14:16]) != 0 {
		t.Fatal("mission didn't suspend")
	}
}

func TestACLVersionCompatibility(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1234}
	peers := map[string]nativePeer{addr.String(): {id: 1, address: addr, seen: now}}
	h := storyHost{id: 1, endpoint: addr.String(), epoch: 1, seen: now}
	var a hostPermissions
	p := aclSample(1, 1, 1, aclSetDefault, aclAvatar|aclHeal, 0)
	r, ok := parseACL(p)
	if !ok || r.version != 2 || !a.apply(h, peers, addr.String(), r, false, now) {
		t.Fatal("v2 rejected")
	}
	v1 := append([]byte(nil), p...)
	v1[8] = 1
	if _, ok := parseACL(v1); ok {
		t.Fatal("v1 accepted new capability")
	}
	binary.BigEndian.PutUint16(v1[10:12], aclHeal)
	if _, ok := parseACL(v1); !ok {
		t.Fatal("original v1 rights rejected")
	}
	legacy := a.packet(1, peers, now, 1)
	modern := a.packet(1, peers, now, 2)
	if legacy[8] != 1 || binary.BigEndian.Uint16(legacy[10:12]) != aclLegacy || binary.BigEndian.Uint16(legacy[14:16]) != aclHeal || modern[8] != 2 || binary.BigEndian.Uint16(modern[10:12]) != aclAll || binary.BigEndian.Uint16(modern[14:16]) != aclAvatar|aclHeal {
		t.Fatal("versioned masks wrong")
	}
}
