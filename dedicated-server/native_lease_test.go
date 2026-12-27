package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func TestNativeLeaseSeparatesMembershipFromPose(t *testing.T) {
	now := time.Now()
	p := nativePeer{id: 7, seq: 4, seen: now, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 34567}}
	b := make([]byte, nativeLeaseSize)
	copy(b, nativeLeaseUp)
	binary.BigEndian.PutUint64(b[8:16], p.id)
	binary.BigEndian.PutUint64(b[16:24], 9)
	binary.BigEndian.PutUint32(b[24:28], 5)
	binary.BigEndian.PutUint32(b[28:32], 1)
	if acceptNativeLease(&p, b, 8, now) || !acceptNativeLease(&p, b, 9, now) {
		t.Fatal("wrong incarnation or valid lease failed")
	}
	if !p.held || !p.seen.IsZero() || p.seq != 4 || p.heldPoseSeq != 5 || !peerLeaseLive(p, now) || !registeredWorldPlayer(map[string]nativePeer{"a": p}, 7, now) {
		t.Fatal("lease fabricated pose or lost body namespace")
	}
	if acceptNativeLease(&p, b, 9, now.Add(time.Second)) {
		t.Fatal("replay renewed lease")
	}
	h := storyHost{id: 7, endpoint: p.address.String(), epoch: 2, active: true, seen: now}
	if !applyStorySample(&h, p.address.IP, &p, 7, true, 1, true, now.Add(time.Second)) {
		t.Fatal("current host cannot report native story state")
	}
	h2 := storyHost{}
	if applyStorySample(&h2, p.address.IP, &p, 7, true, 2, true, now.Add(time.Second)) {
		t.Fatal("held peer elected host")
	}
	m := hostMissionCandidate{}
	if !applyMissionCandidate(&m, h, p, missionCandidateSample{id: 7, epoch: 2, seq: 1, candidate: 1}, now.Add(time.Second)) {
		t.Fatal("held authority lost current mission candidate")
	}
	if peerLeaseLive(p, now.Add(4*time.Second)) {
		t.Fatal("unrenewed lease live")
	}
	binary.BigEndian.PutUint32(b[28:32], 2)
	if acceptNativeLease(&p, b, 9, now.Add(4*time.Second)) {
		t.Fatal("expired peer lease revived")
	}
}

func TestNativeLeaseActualRelay(t *testing.T) {
	relay, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- nativeServe(relay) }()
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
		if _, e := c.Write(b); e != nil {
			t.Fatal(e)
		}
	}
	read := func(c *net.UDPConn, magic string, check func([]byte) bool, wait time.Duration) bool {
		c.SetReadDeadline(time.Now().Add(wait))
		for {
			var b [1200]byte
			n, e := c.Read(b[:])
			if e != nil {
				return false
			}
			if n >= 8 && string(b[:8]) == magic && check(b[:n]) {
				return true
			}
		}
	}
	any := func([]byte) bool { return true }
	isPose := func(id uint64, seq uint32) func([]byte) bool {
		return func(b []byte) bool {
			return len(b) == nativePacket && binary.BigEndian.Uint64(b[8:16]) == id && binary.BigEndian.Uint32(b[16:20]) == seq
		}
	}
	driver := sampleNative(7, 1, 10)
	binary.BigEndian.PutUint32(driver[36:40], 1)
	binary.BigEndian.PutUint64(driver[40:48], 7)
	send(host, driver)
	if !read(host, nativeDown, isPose(7, 1), time.Second) {
		t.Fatal("driver registration")
	}
	story := make([]byte, storyPacketSize)
	copy(story, "LLS1UP01")
	binary.BigEndian.PutUint64(story[8:16], 7)
	story[16] = 1
	binary.BigEndian.PutUint32(story[17:21], 1)
	send(host, story)
	var inc uint64
	if !read(host, "LLR1DN00", func(b []byte) bool { inc = binary.BigEndian.Uint64(b[20:28]); return inc != 0 }, time.Second) {
		t.Fatal("incarnation")
	}
	lease := make([]byte, nativeLeaseSize)
	copy(lease, nativeLeaseUp)
	binary.BigEndian.PutUint64(lease[8:16], 7)
	binary.BigEndian.PutUint64(lease[16:24], inc)
	binary.BigEndian.PutUint32(lease[24:28], 1)
	binary.BigEndian.PutUint32(lease[28:32], 1)
	send(foreign, lease)
	if read(foreign, nativeLeaseDown, any, 80*time.Millisecond) {
		t.Fatal("unregistered endpoint leased")
	}
	send(host, lease)
	if !read(host, nativeLeaseDown, any, time.Second) {
		t.Fatal("valid lease missing")
	}
	send(host, lease)
	if read(host, nativeLeaseDown, any, 80*time.Millisecond) {
		t.Fatal("replay lease ACK")
	}
	send(guest, sampleNative(8, 1, 12))
	if !read(guest, nativeDown, isPose(8, 1), time.Second) {
		t.Fatal("guest registration")
	}
	if read(guest, nativeDown, isPose(7, 1), 80*time.Millisecond) {
		t.Fatal("late guest got held as fresh pose")
	}
	// New raw gameplay sequence resumes, and an older held watermark cannot park it again.
	binary.BigEndian.PutUint32(driver[16:20], 2)
	send(host, driver)
	if !read(host, nativeDown, isPose(7, 2), time.Second) {
		t.Fatal("real resume rejected")
	}
	binary.BigEndian.PutUint32(lease[28:32], 2)
	send(host, lease)
	if read(host, nativeLeaseDown, any, 80*time.Millisecond) {
		t.Fatal("pre-resume lease replay accepted")
	}
	send(guest, sampleNative(8, 2, 12))
	if !read(guest, nativeDown, isPose(7, 2), time.Second) {
		t.Fatal("fresh resumed driver missing")
	}
}
