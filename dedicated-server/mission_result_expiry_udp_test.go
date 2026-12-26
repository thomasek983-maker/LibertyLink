package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func TestExpiredInactiveResultRetainsReplayBarrierActualUDP(t *testing.T) {
	relay, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- nativeServe(relay) }()
	t.Cleanup(func() { relay.Close(); <-done })
	dial := func() *net.UDPConn {
		t.Helper()
		c, e := net.DialUDP("udp4", nil, relay.LocalAddr().(*net.UDPAddr))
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
	read := func(c *net.UDPConn, prefix string) []byte {
		t.Helper()
		c.SetReadDeadline(time.Now().Add(time.Second))
		var b [1200]byte
		for {
			n, e := c.Read(b[:])
			if e != nil {
				t.Fatalf("%s: %v", prefix, e)
			}
			if n >= len(prefix) && string(b[:len(prefix)]) == prefix {
				return append([]byte(nil), b[:n]...)
			}
		}
	}
	const hid, gid = uint64(100), uint64(200)
	story := func(active bool, seq uint32) []byte {
		b := make([]byte, 24)
		copy(b, "LLS1UP01")
		binary.BigEndian.PutUint64(b[8:16], hid)
		binary.BigEndian.PutUint32(b[17:21], seq)
		if active {
			b[16] = 1
		}
		write(host, b)
		return read(host, "LLS1DN00")
	}
	write(host, sampleNative(hid, 1, 10))
	read(host, nativeDown)
	state := story(true, 1)
	epoch := binary.BigEndian.Uint32(state[16:20])
	if state[20] != 1 || epoch == 0 {
		t.Fatal("active story not established")
	}
	write(guest, sampleNative(gid, 1, 20))
	read(guest, nativeDown)
	event := make([]byte, missionResultSize)
	copy(event, "LLS7UP00")
	binary.BigEndian.PutUint64(event[8:16], hid)
	binary.BigEndian.PutUint32(event[16:20], epoch)
	binary.BigEndian.PutUint32(event[20:24], 19)
	event[24], event[25] = 1, 1
	write(host, event)
	if r := read(host, "LLS7DN0"); string(r[:8]) != "LLS7DN00" || r[25] != 1 {
		t.Fatal("initial result missing")
	}
	poll := make([]byte, missionResultSize)
	copy(poll, "LLS7UP00")
	binary.BigEndian.PutUint64(poll[8:16], gid)
	write(guest, poll)
	if r := read(guest, "LLS7DN0"); string(r[:8]) != "LLS7DN00" || r[25] != 1 {
		t.Fatal("guest result missing")
	}
	// Follow the completed attempt into its immediately following inactive
	// epoch, keeping host and guest registered through the visible TTL.
	end := time.Now().Add(resultTTL + 200*time.Millisecond)
	seq := uint32(2)
	for time.Now().Before(end) {
		time.Sleep(300 * time.Millisecond)
		write(host, sampleNative(hid, seq, 10))
		write(guest, sampleNative(gid, seq, 20))
		state = story(false, seq)
		if state[20] != 0 || binary.BigEndian.Uint32(state[16:20]) != nextStoryEpoch(epoch) {
			t.Fatal("inactive authority lost")
		}
		seq++
	}
	write(guest, poll)
	expired := read(guest, "LLS7DN0")
	if string(expired[:8]) != "LLS7DN01" || binary.BigEndian.Uint64(expired[8:16]) != hid || binary.BigEndian.Uint32(expired[16:20]) != epoch || binary.BigEndian.Uint32(expired[20:24]) != 19 || expired[24] != 1 || expired[25] != 1 {
		t.Fatalf("expired inactive result lost replay barrier: %x", expired)
	}
	// Replayed result does not become fresh, and a genuinely new attempt
	// must never inherit the prior attempt's tombstone.
	write(host, event)
	if r := read(host, "LLS7DN0"); string(r[:8]) != "LLS7DN01" {
		t.Fatalf("replayed result became visible: %x", r)
	}
	time.Sleep(30 * time.Millisecond)
	state = story(true, seq)
	if state[20] != 1 || binary.BigEndian.Uint32(state[16:20]) == epoch {
		t.Fatal("new attempt not established")
	}
	write(guest, poll)
	if r := read(guest, "LLS7DN0"); string(r[:8]) != "LLS7DN00" || r[25] != 0 {
		t.Fatalf("new attempt inherited terminal event: %x", r)
	}
}
