package main

import (
	"encoding/binary"
	"net"
	"sync/atomic"
	"testing"
	"time"
)

func TestSessionAdminAuthority(t *testing.T) {
	now := time.Now()
	addr := func(port int) *net.UDPAddr { return &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: port} }
	a, b, c := addr(1234), addr(1235), addr(1236)
	peers := map[string]nativePeer{a.String(): {id: 1, address: a, seen: now}, b.String(): {id: 2, address: b, seen: now}, c.String(): {id: 3, address: c, seen: now}}
	h := storyHost{id: 1, endpoint: a.String(), epoch: 2, seen: now}
	var ad sessionAdmin
	r := kickPacket{kickRequest, 1, 1, 2, 2}
	raw := encodeKick("LLK1UP00", r)
	if p, ok := parseKick(raw, "LLK1UP00"); !ok || p != r {
		t.Fatal("wire")
	}
	raw[36] = 1
	if _, ok := parseKick(raw, "LLK1UP00"); ok {
		t.Fatal("reserved")
	}
	reject := func(h storyHost, key string, r kickPacket) {
		t.Helper()
		if _, _, ok := ad.authorize(h, peers, key, r, now); ok {
			t.Fatal("unauthorized action accepted")
		}
	}
	reject(h, b.String(), r)
	reject(h, c.String(), r)
	reject(h, "127.0.0.1:1237", r)
	stale := r
	stale.epoch = 1
	reject(h, a.String(), stale)
	self := r
	self.target = 1
	reject(h, a.String(), self)
	target, q, ok := ad.authorize(h, peers, a.String(), r, now)
	if !ok || target != b.String() || q.id != 2 {
		t.Fatal("kick declined")
	}
	delete(peers, target)
	reject(h, a.String(), r)
	r.seq = 2
	r.target = 3
	reject(h, a.String(), r)
	if blocked, msg := ad.rejectPose(b.String(), 2, now); !blocked || msg != nil {
		t.Fatal("cooldown")
	}
	if blocked, msg := ad.rejectPose(b.String(), 2, now.Add(time.Second)); !blocked || msg == nil {
		t.Fatal("lost notice retry")
	}
	if blocked, _ := ad.rejectPose(b.String(), 22, now); blocked {
		t.Fatal("fresh identity blocked")
	}
	if blocked, _ := ad.rejectPose(c.String(), 2, now); blocked {
		t.Fatal("different endpoint blocked")
	}
	h.id = 3
	h.endpoint = c.String()
	h.epoch = 3
	reject(h, a.String(), r)
	if blocked, _ := ad.rejectPose(b.String(), 2, now.Add(kickCooldown)); blocked {
		t.Fatal("permanent ban")
	}
}

func TestSessionAdminRelayEndpoint(t *testing.T) {
	relay, e := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if e != nil {
		t.Fatal(e)
	}
	var count atomic.Int32
	done := make(chan error, 1)
	go func() { done <- nativeServeCount(relay, &count) }()
	defer func() { relay.Close(); <-done }()
	dial := func() *net.UDPConn {
		c, e := net.DialUDP("udp4", nil, relay.LocalAddr().(*net.UDPAddr))
		if e != nil {
			t.Fatal(e)
		}
		t.Cleanup(func() { c.Close() })
		return c
	}
	host, guest, foreign := dial(), dial(), dial()
	send := func(c *net.UDPConn, b []byte) {
		t.Helper()
		if _, e := c.Write(b); e != nil {
			t.Fatal(e)
		}
	}
	read := func(c *net.UDPConn, magic string, timeout time.Duration) []byte {
		t.Helper()
		c.SetReadDeadline(time.Now().Add(timeout))
		for {
			var b [1200]byte
			n, e := c.Read(b[:])
			if e != nil {
				return nil
			}
			if n >= 8 && string(b[:8]) == magic {
				return b[:n]
			}
		}
	}
	send(host, sampleNative(1, 1, 1))
	if read(host, nativeDown, time.Second) == nil {
		t.Fatal("host not registered")
	}
	send(guest, sampleNative(2, 1, 2))
	if read(guest, nativeDown, time.Second) == nil {
		t.Fatal("guest not registered")
	}
	story := make([]byte, storyPacketSize)
	copy(story, "LLS1UP01")
	binary.BigEndian.PutUint64(story[8:16], 1)
	binary.BigEndian.PutUint32(story[17:21], 1)
	send(host, story)
	state := read(host, "LLS1DN00", time.Second)
	if state == nil {
		t.Fatal("host not elected")
	}
	epoch := binary.BigEndian.Uint32(state[16:20])
	r := kickPacket{kickRequest, 1, 1, epoch, 2}
	raw := encodeKick("LLK1UP00", r)
	send(guest, raw)
	send(foreign, raw)
	invalid := r
	invalid.epoch++
	send(host, encodeKick("LLK1UP00", invalid))
	if got := read(guest, "LLK1DN00", 150*time.Millisecond); got != nil || count.Load() != 2 {
		t.Fatal("unauthorized kick")
	}
	send(host, raw)
	receipt := read(host, "LLK1DN00", time.Second)
	notice := read(guest, "LLK1DN00", time.Second)
	if receipt == nil || notice == nil || receipt[9] != kickReceipt || notice[9] != kickNotice || count.Load() != 1 {
		t.Fatal("authorized removal failed")
	}
	time.Sleep(600 * time.Millisecond)
	send(guest, sampleNative(2, 2, 2))
	if msg := read(guest, "LLK1DN00", time.Second); msg == nil || msg[9] != kickNotice || count.Load() != 1 {
		t.Fatal("old pose rejoined")
	}
	send(guest, sampleNative(9, 1, 2))
	if read(guest, nativeDown, time.Second) == nil || count.Load() != 2 {
		t.Fatal("new session blocked")
	}
}
