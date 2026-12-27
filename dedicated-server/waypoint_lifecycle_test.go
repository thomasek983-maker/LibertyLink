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

func TestVerifiedWaypointEpochAgeAndOrder(t *testing.T){
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:123};h:=storyHost{id:100,epoch:1,seen:now,endpoint:addr.String()};p:=nativePeer{id:h.id,address:addr,seen:now};var w hostWaypoint
 a:=hostWaypoint{id:h.id,seq:1,present:true,x:10,epoch:h.epoch,verified:true};b:=make([]byte,waypointVerifiedUpSize);copy(b,waypointPacket(a,"LLS2UP01"));binary.BigEndian.PutUint32(b[36:],a.epoch);v,ok:=parseVerifiedWaypoint(b);if !ok||v!=a{t.Fatal("verified input")};b[22]=1;if _,ok:=parseVerifiedWaypoint(b);ok{t.Fatal("reserved input")}
 if !applyVerifiedWaypoint(&w,a,h,p,now){t.Fatal("initial source")};legacy:=waypointPacket(w,"LLS2DN00")
 for _,c:=range []struct{age time.Duration;present byte;encoded uint16}{{0,1,0},{time.Nanosecond,1,1},{2999*time.Millisecond,1,2999},{2999*time.Millisecond+time.Nanosecond,0,0},{3*time.Second,0,0},{-time.Nanosecond,0,0}}{b:=verifiedWaypointPacket(w,h,3,7,now.Add(c.age));if len(b)!=waypointVerifiedDownSize||string(b[:8])!="LLS2DN01"||b[20]!=c.present||binary.BigEndian.Uint16(b[22:])!=c.encoded||binary.BigEndian.Uint32(b[36:])!=h.epoch||binary.BigEndian.Uint32(b[40:])!=7||binary.BigEndian.Uint64(b[44:])!=3{t.Fatal("age/echo",c)};if c.present==0&&binary.BigEndian.Uint32(b[24:])!=0{t.Fatal("coordinates on withdrawal")}}
 if !w.present||!w.seen.Equal(now)||string(waypointPacket(w,"LLS2DN00"))!=string(legacy){t.Fatal("query modified source or legacy output")}
 latest:=a;latest.seq=3;latest.x=80;if applyVerifiedWaypoint(&w,latest,h,p,now.Add(100*time.Millisecond))||w.present||w.seq!=3||!w.seen.Equal(now){t.Fatal("changed rate-limited marker must retire")};a.seq=2;if applyVerifiedWaypoint(&w,a,h,p,now.Add(300*time.Millisecond))||w.present{t.Fatal("delayed old marker revived")}
 latest.seq=4;if !applyVerifiedWaypoint(&w,latest,h,p,now.Add(300*time.Millisecond))||!w.present||w.x!=80{t.Fatal("fresh update denied")};legacyUpdate:=latest;legacyUpdate.verified=false;legacyUpdate.seq++;if applyHostWaypoint(&w,legacyUpdate,h,p,now.Add(600*time.Millisecond)){t.Fatal("verified downgrade")}
 h.epoch++;h.seen=now.Add(700*time.Millisecond);p.seen=h.seen;syncHostWaypoint(&w,h,h.seen);if w.present{t.Fatal("old epoch retained")};if applyVerifiedWaypoint(&w,latest,h,p,h.seen){t.Fatal("old epoch upload")};b=verifiedWaypointPacket(w,h,3,8,h.seen);if b[20]!=0||binary.BigEndian.Uint32(b[16:])!=0{t.Fatal("old sequence installed in new epoch")};latest.epoch=h.epoch;latest.seq=1;if !applyVerifiedWaypoint(&w,latest,h,p,h.seen){t.Fatal("new scope")};other:=p;other.address=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:124};latest.seq=2;if applyVerifiedWaypoint(&w,latest,h,other,h.seen.Add(300*time.Millisecond)){t.Fatal("foreign endpoint")}
 var oldHost hostWaypoint;legacyUpdate=hostWaypoint{id:h.id,seq:5,present:true,x:1};if !applyHostWaypoint(&oldHost,legacyUpdate,h,p,h.seen){t.Fatal("legacy unchanged")};b=verifiedWaypointPacket(oldHost,h,3,9,h.seen);if b[20]!=0||binary.BigEndian.Uint32(b[16:])!=0{t.Fatal("legacy unverified marker exposed to verified guest")}
}
