package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func TestWaypointExpiryReplayActualUDP(t *testing.T) {
	relay, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- nativeServe(relay) }()
	t.Cleanup(func() { relay.Close(); <-done })
	dial := func() *net.UDPConn {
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
	read := func(c *net.UDPConn, magic string) []byte {
		t.Helper()
		c.SetReadDeadline(time.Now().Add(time.Second))
		var b [1200]byte
		for {
			n, e := c.Read(b[:])
			if e != nil {
				t.Fatalf("%s: %v", magic, e)
			}
			if n >= 8 && string(b[:8]) == magic {
				return append([]byte(nil), b[:n]...)
			}
		}
	}
	story := func(c *net.UDPConn, id uint64, seq uint32) []byte {
		b := make([]byte, 24)
		copy(b, "LLS1UP01")
		binary.BigEndian.PutUint64(b[8:16], id)
		binary.BigEndian.PutUint32(b[17:21], seq)
		b[16] = 1
		write(c, b)
		return read(c, "LLS1DN00")
	}
	poll := func(c *net.UDPConn, w hostWaypoint) hostWaypoint {
		write(c, waypointPacket(w, "LLS2UP00"))
		out, ok := parseWaypoint(read(c, "LLS2DN00"), "LLS2DN00")
		if !ok {
			t.Fatal("waypoint response malformed")
		}
		return out
	}
	const hid, gid = uint64(100), uint64(200)
	write(host, sampleNative(hid, 1, 10))
	read(host, nativeDown)
	state := story(host, hid, 1)
	if binary.BigEndian.Uint64(state[8:16]) != hid {
		t.Fatal("host registration")
	}
	write(guest, sampleNative(gid, 1, 20))
	read(guest, nativeDown)
	old := hostWaypoint{id: hid, seq: 9, present: true, x: 10, y: 20, z: 30}
	if got := poll(host, old); !got.present || got.seq != 9 {
		t.Fatalf("initial host publication: %+v", got)
	}
	if got := poll(guest, hostWaypoint{id: gid, seq: 1}); !got.present || got.id != hid {
		t.Fatalf("guest initial snapshot: %+v", got)
	}
	// Keep both registered and the SAME story host active but stop waypoint
	// publication. The marker's TTL is independent of host authority.
	end := time.Now().Add(nativeTTL + 150*time.Millisecond)
	seq := uint32(2)
	for time.Now().Before(end) {
		time.Sleep(275 * time.Millisecond)
		write(host, sampleNative(hid, seq, 10))
		write(guest, sampleNative(gid, seq, 20))
		state = story(host, hid, seq)
		if binary.BigEndian.Uint64(state[8:16]) != hid {
			t.Fatal("host lost during test")
		}
		seq++
	}
	if got := poll(guest, hostWaypoint{id: gid, seq: seq}); got.present {
		t.Fatalf("marker not expired: %+v", got)
	}
	// A delayed host datagram, identical to the old live marker, must not
	// resurrect it just because the visible snapshot expired.
	if got := poll(host, old); got.present {
		t.Fatalf("expired waypoint replay resurrected: %+v", got)
	}
	old.seq++
	old.x = 40
	if got := poll(host, old); !got.present || got.x != 40 {
		t.Fatalf("fresh publication rejected: %+v", got)
	}
	if got := poll(guest, hostWaypoint{id: gid, seq: seq + 1}); !got.present || got.x != 40 {
		t.Fatalf("guest fresh publication missing: %+v", got)
	}
}

// A temporary host heartbeat expiry must not grant the same registered
// identity permission to replay a waypoint. A different identity may
// begin its own sequence, but cannot publish for the former host.
func TestWaypointHostIdentityLifecycle(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 123}
	host := storyHost{id: 10, epoch: 1, active: true, seen: now, endpoint: addr.String()}
	peer := nativePeer{id: 10, address: addr, seen: now}
	old := hostWaypoint{id: 10, seq: 99, present: true, x: 5}
	var waypoint hostWaypoint
	if !applyHostWaypoint(&waypoint, old, host, peer, now) {
		t.Fatal("initial publication")
	}
	later := now.Add(nativeTTL + time.Second)
	syncHostWaypoint(&waypoint, storyHost{epoch: 2}, later)
	if waypoint.present || waypoint.seq != 99 {
		t.Fatal("temporary host absence lost watermark")
	}
	host.epoch = 3
	host.seen = later
	peer.seen = later
	syncHostWaypoint(&waypoint, host, later)
	if applyHostWaypoint(&waypoint, old, host, peer, later) {
		t.Fatal("same host replay after heartbeat absence")
	}
	old.seq++
	if !applyHostWaypoint(&waypoint, old, host, peer, later) {
		t.Fatal("same host fresh publication")
	}
	later = later.Add(time.Second)
	host.id = 11
	host.epoch = 4
	host.seen = later
	other := nativePeer{id: 11, address: addr, seen: later}
	syncHostWaypoint(&waypoint, host, later)
	if waypoint.id != 0 || waypoint.present {
		t.Fatal("old waypoint survived host migration")
	}
	if applyHostWaypoint(&waypoint, old, host, peer, later) {
		t.Fatal("former host publication accepted")
	}
	newMarker := hostWaypoint{id: 11, seq: 1, present: true, x: 7}
	if !applyHostWaypoint(&waypoint, newMarker, host, other, later) {
		t.Fatal("replacement host fresh publication rejected")
	}
}
