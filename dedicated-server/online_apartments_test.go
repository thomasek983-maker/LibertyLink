package main

import (
	"encoding/binary"
	"errors"
	"net"
	"sync/atomic"
	"testing"
	"time"

	"libertylink/dedicated-server/apartments"
)

// A deterministic synthetic provider verifies relay binding logic only.
// This is not a native observation producer and cannot be selected in real relay.
type fakeApartmentWitness struct {
	stable    bool
	locations map[string]apartments.Descriptor
	missing   map[string]bool
	stale     map[string]bool
	spoof     map[string]bool
}

var aptTestOne = apartments.Descriptor{Location: 1, Interior: 10}
var aptTestTwo = apartments.Descriptor{Location: 2, Interior: 20}

func (f *fakeApartmentWitness) stableMapping() bool { return f.stable }
func (f *fakeApartmentWitness) supported(d apartments.Descriptor) bool {
	return d == aptTestOne || d == aptTestTwo
}
func (f *fakeApartmentWitness) observation(key string, p nativePeer) (apartmentInteriorObservation, bool) {
	if f.missing[key] {
		return apartmentInteriorObservation{}, false
	}
	d := f.locations[key]
	o := apartmentInteriorObservation{peer: p.id, poseSeq: p.seq, received: p.seen, inside: d != (apartments.Descriptor{}), location: d}
	if f.stale[key] {
		o.poseSeq--
	}
	if f.spoof[key] {
		o.peer++
	}
	return o, true
}

type aptRelayHarness struct {
	a                  apartmentRelay
	w                  *fakeApartmentWitness
	host, guest, third string
	peers              map[string]nativePeer
	story              storyHost
	n                  time.Time
}

func aptPeer(id uint64, port int, seq uint32, now time.Time) nativePeer {
	p := nativePeer{address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: port}, id: id, seq: seq, seen: now}
	copy(p.data[:8], nativeDown)
	binary.BigEndian.PutUint64(p.data[8:16], id)
	binary.BigEndian.PutUint32(p.data[16:20], seq)
	return p
}
func aptSetup(t *testing.T) *aptRelayHarness {
	t.Helper()
	n := time.Unix(100, 0)
	h, g, q := aptPeer(10, 31001, 1, n), aptPeer(11, 31002, 1, n), aptPeer(12, 31003, 1, n)
	f := &fakeApartmentWitness{stable: true, locations: map[string]apartments.Descriptor{h.address.String(): aptTestOne}, missing: map[string]bool{}, stale: map[string]bool{}, spoof: map[string]bool{}}
	x := &aptRelayHarness{w: f, host: h.address.String(), guest: g.address.String(), third: q.address.String(), peers: map[string]nativePeer{h.address.String(): h, g.address.String(): g, q.address.String(): q}, n: n}
	x.a.source = f
	x.story = storyHost{id: h.id, endpoint: x.host, epoch: 1, seen: n}
	return x
}
func (x *aptRelayHarness) advance(keys ...string) {
	x.n = x.n.Add(100 * time.Millisecond)
	for _, k := range keys {
		p := x.peers[k]
		p.seq++
		p.seen = x.n
		binary.BigEndian.PutUint32(p.data[16:20], p.seq)
		x.peers[k] = p
	}
	x.story.seen = x.n
}
func aptOK(t *testing.T, e error) {
	t.Helper()
	if e != nil {
		t.Fatal(e)
	}
}
func aptWant(t *testing.T, e, w error) {
	t.Helper()
	if !errors.Is(e, w) {
		t.Fatalf("got %v want %v", e, w)
	}
}
func (x *aptRelayHarness) open(t *testing.T) {
	t.Helper()
	aptOK(t, x.a.enable(x.host, x.story.epoch, x.story, x.peers, false, x.n))
	aptOK(t, x.a.join(x.guest, x.story, x.peers, false, x.n))
}
func (x *aptRelayHarness) claim(t *testing.T) apartments.ApartmentID {
	t.Helper()
	id, e := x.a.claimCurrent(x.host, x.story, x.peers, false, x.n)
	aptOK(t, e)
	if id == 0 {
		t.Fatal("missing claim")
	}
	return id
}
func (x *aptRelayHarness) invite(t *testing.T, id apartments.ApartmentID) apartments.InviteID {
	t.Helper()
	ev, e := x.a.invite(x.host, x.guest, id, 1, x.story, x.peers, false, x.n)
	aptOK(t, e)
	if len(ev) != 1 || ev[0].Invite == 0 {
		t.Fatalf("missing invite %+v", ev)
	}
	return ev[0].Invite
}
func TestApartmentRelayProductionDisabled(t *testing.T) {
	x := aptSetup(t)
	var production apartmentRelay
	aptWant(t, production.enable(x.host, 1, x.story, x.peers, false, x.n), errApartmentDisabled)
	production.sync(x.story, x.peers, false, x.n)
	if production.engine != nil || production.enabled {
		t.Fatal("zero-valued runtime became active")
	}
	x.w.stable = false
	aptWant(t, x.a.enable(x.host, 1, x.story, x.peers, false, x.n), errApartmentDisabled)
}
func TestApartmentRelayHostIdentityAndWitnessBinding(t *testing.T) {
	x := aptSetup(t)
	aptWant(t, x.a.enable(x.guest, 1, x.story, x.peers, false, x.n), errApartmentGate)
	aptWant(t, x.a.enable(x.host, 2, x.story, x.peers, false, x.n), errApartmentGate)
	aptWant(t, x.a.enable(x.host, 1, x.story, x.peers, true, x.n), errApartmentGate)
	x.w.stale[x.host] = true
	aptWant(t, x.a.enable(x.host, 1, x.story, x.peers, false, x.n), errApartmentPeer)
	x.w.stale[x.host] = false
	x.w.spoof[x.host] = true
	aptWant(t, x.a.enable(x.host, 1, x.story, x.peers, false, x.n), errApartmentPeer)
	x.w.spoof[x.host] = false
	x.open(t)
	p := x.peers[x.third]
	p.data[8] = 0xff
	x.peers[x.third] = p
	aptWant(t, x.a.join(x.third, x.story, x.peers, false, x.n), errApartmentPeer)
}
func TestApartmentRelayConsentNewPoseAndVerifiedExit(t *testing.T) {
	x := aptSetup(t)
	x.open(t)
	id := x.claim(t)
	i := x.invite(t, id)
	_, e := x.a.accept(x.guest, id, i+1, x.story, x.peers, false, x.n)
	aptWant(t, e, apartments.ErrInvite)
	_, e = x.a.accept(x.guest, id, i, x.story, x.peers, false, x.n)
	aptOK(t, e)
	u, _ := x.a.engine.Apartment(id)
	if len(u.Visitors) != 0 {
		t.Fatal("accepted became physical")
	}
	// Synthetic observation tied to same pre-accept pose never confirms arrival.
	x.w.locations[x.guest] = aptTestOne
	x.a.sync(x.story, x.peers, false, x.n)
	u, _ = x.a.engine.Apartment(id)
	if len(u.Visitors) != 0 {
		t.Fatal("same pose was treated as arrival")
	}
	x.advance(x.host, x.guest)
	x.a.sync(x.story, x.peers, false, x.n)
	u, _ = x.a.engine.Apartment(id)
	if len(u.Visitors) != 1 || u.Visitors[0] != 11 {
		t.Fatalf("new accepted pose witness not used %+v", u)
	}
	_, e = x.a.leave(x.guest, id, uint64(i), x.story, x.peers, false, x.n)
	aptOK(t, e)
	hold, ok := x.a.engine.Presence(11)
	if !ok || hold.State != apartments.PresenceRevoked {
		t.Fatal("leave falsely claimed actual exit")
	}
	x.w.missing[x.guest] = true
	x.advance(x.host, x.guest)
	x.a.sync(x.story, x.peers, false, x.n)
	if _, ok = x.a.engine.Presence(11); !ok {
		t.Fatal("missing witness freed occupancy")
	}
	x.w.missing[x.guest] = false
	delete(x.w.locations, x.guest)
	x.advance(x.host, x.guest)
	x.a.sync(x.story, x.peers, false, x.n)
	if _, ok = x.a.engine.Presence(11); ok {
		t.Fatal("verified exit failed to free")
	}
}
func TestApartmentRelayOwnerWitnessLossAndMissionCleanup(t *testing.T) {
	x := aptSetup(t)
	x.open(t)
	id := x.claim(t)
	i := x.invite(t, id)
	_, e := x.a.accept(x.guest, id, i, x.story, x.peers, false, x.n)
	aptOK(t, e)
	x.w.locations[x.guest] = aptTestOne
	x.w.missing[x.host] = true
	x.advance(x.host, x.guest)
	x.a.sync(x.story, x.peers, false, x.n)
	u, _ := x.a.engine.Apartment(id)
	if u.OwnerPresent || len(u.Visitors) != 0 {
		t.Fatal("owner lost witness did not revoke")
	}
	hold, ok := x.a.engine.Presence(11)
	if !ok || hold.State != apartments.PresenceRevoked {
		t.Fatal("guest reservation not revoked")
	}
	x.story.active = true
	x.story.epoch++
	x.a.sync(x.story, x.peers, false, x.n)
	if x.a.enabled {
		t.Fatal("mission didn't suspend")
	}
	x.story.active = false
	x.story.epoch++
	x.w.missing[x.host] = false // positive inside witness still holds, not an exit
	aptWant(t, x.a.enable(x.host, x.story.epoch, x.story, x.peers, false, x.n), errApartmentHeld)
	x.w.missing[x.host] = false
	delete(x.w.locations, x.host)
	delete(x.w.locations, x.guest)
	x.advance(x.host, x.guest)
	x.a.sync(x.story, x.peers, false, x.n)
	if x.a.stillHeld() {
		t.Fatal("verified actual departure failed reconciliation")
	}
	aptOK(t, x.a.enable(x.host, x.story.epoch, x.story, x.peers, false, x.n))
	if _, ok := x.a.engine.Apartment(id); ok {
		t.Fatal("old epoch apartment restored")
	}
}
func TestApartmentRelayUnknownMappingAndPeerRejoin(t *testing.T) {
	x := aptSetup(t)
	x.open(t)
	x.w.locations[x.host] = apartments.Descriptor{Location: 999, Interior: 999}
	_, e := x.a.claimCurrent(x.host, x.story, x.peers, false, x.n)
	aptWant(t, e, errApartmentPeer)
	x.w.locations[x.host] = aptTestOne
	id := x.claim(t)
	_ = id
	old := x.peers[x.guest]
	delete(x.peers, x.guest)
	x.a.sync(x.story, x.peers, false, x.n)
	x.peers[x.guest] = old
	aptWant(t, x.a.join(x.guest, x.story, x.peers, false, x.n), errApartmentPeer)
}
func TestApartmentRelayNoUnallocatedWireIngress(t *testing.T) {
	relay, e := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	aptOK(t, e)
	var count atomic.Int32
	done := make(chan error, 1)
	go func() { done <- nativeServeCount(relay, &count) }()
	defer func() { relay.Close(); <-done }()
	c, e := net.DialUDP("udp4", nil, relay.LocalAddr().(*net.UDPAddr))
	aptOK(t, e)
	defer c.Close()
	b := sampleNative(19, 1, 1)
	copy(b[:8], "LLAPUP00")
	_, e = c.Write(b)
	aptOK(t, e)
	_ = c.SetReadDeadline(time.Now().Add(180 * time.Millisecond))
	buf := make([]byte, 1200)
	_, e = c.Read(buf)
	if e == nil {
		t.Fatal("unknown apartment packet got a response")
	}
	if count.Load() != 0 {
		t.Fatal("unknown magic registered a peer")
	}
	_, e = c.Write(sampleNative(19, 2, 1))
	aptOK(t, e)
	_ = c.SetReadDeadline(time.Now().Add(time.Second))
	n, e := c.Read(buf)
	aptOK(t, e)
	if n != nativePacket || string(buf[:8]) != nativeDown || count.Load() != 1 {
		t.Fatal("normal native relay changed")
	}
}
