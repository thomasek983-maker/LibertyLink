// SPDX-License-Identifier: GPL-3.0-only
// LCT1 is a loopback-only Community transport. State is visual, not native evidence.
package main

import (
	"context"
	"crypto/rand"
	"crypto/tls"
	"encoding/base64"
	"encoding/binary"
	"flag"
	"fmt"
	"io"
	"math"
	"net"
	"os"
	"reflect"
	"sync"
	"time"

	"libertylink/community-transport/actorregistry"
)

type seat struct {
	grant
	socket         net.Conn
	deadline       time.Time
	handle         *actorregistry.Handle
	generationWire bool
	lastDomain     time.Time
	lastScene      time.Time
}
type room struct {
	sync.Mutex // atomically associate each issuer grant, exact socket and registry handle
	verifier
	reg            *actorregistry.Registry
	seats          [4]*seat
	domain         *domainAdapter
	generationOnly bool        // explicit private QA, never permit legacy slot admission
	scene          *sceneClock // opt-in, dedicated server-owned time/weather
}

func newRoom(v verifier) (*room, error) {
	reg, err := actorregistry.New(actorregistry.Config{Verifier: v.registryVerifier("check"), PassiveVerifier: v.registryVerifier("inspect")})
	if err != nil {
		return nil, err
	}
	return &room{verifier: v, reg: reg}, nil
}

func (r *room) detach(s *seat) {
	if s.handle != nil {
		r.reg.Disconnect(s.handle)
		s.handle = nil
	}
	if s.socket != nil {
		s.socket.Close()
		s.socket = nil
	}
}
func (r *room) drop(i int) {
	if s := r.seats[i]; s != nil {
		r.detach(s)
		r.seats[i] = nil
	}
}
func (r *room) retired() {
	for _, peer := range r.reg.DrainRetired() {
		for _, s := range r.seats {
			if s != nil && s.handle != nil && s.handle.Peer() == peer {
				r.detach(s)
			}
		}
	}
}
func (r *room) inspect(s *seat) bool {
	if !time.Now().Before(s.deadline) {
		return false
	}
	m, ok := r.call("inspect", s.fields())
	return ok && reflect.DeepEqual(m, s.expected()) && time.Now().Before(s.deadline)
}
func (r *room) sweepLocked() {
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	_ = r.reg.Sweep(ctx)
	r.retired()
	for i, s := range r.seats {
		if s != nil && (!time.Now().Before(s.deadline) || (s.handle == nil && !r.inspect(s))) {
			r.drop(i)
		}
	}
	r.retired()
}
func (r *room) sweep() {
	r.Lock()
	defer r.Unlock()
	r.sweepLocked()
}
func (r *room) admit(conn net.Conn, challenge, ticket, previous string, until time.Time, generationWire bool) (int, *seat) {
	r.Lock()
	defer r.Unlock()
	r.sweepLocked()
	slot := -1
	for i, s := range r.seats {
		if (previous == "" && s == nil) || (previous != "" && s != nil && s.binding == previous) {
			slot = i
			break
		}
	}
	now := time.Now()
	if slot < 0 || !now.Before(until) {
		return -1, nil
	}
	if old := r.seats[slot]; old != nil && old.generationWire != generationWire {
		return -1, nil
	}
	data := scope()
	data["previous"] = nil
	data["challenge"] = challenge
	data["ticket"] = ticket
	if previous != "" {
		data["previous"] = previous
	}
	ctx, cancel := context.WithDeadline(context.Background(), until)
	defer cancel()
	m, ok := r.callContext(ctx, "redeem", data)
	g, valid := validate(m)
	if !ok || !valid {
		return -1, nil
	}
	// A successful redeem consumes a ticket. Close only its exact new binding on failure.
	accepted := false
	defer func() {
		if !accepted {
			r.call("close", g.fields())
		}
	}()
	if !time.Now().Before(until) {
		return -1, nil
	}
	old := r.seats[slot]
	if old != nil && (g.account != old.account || g.profile != old.profile || g.binding == old.binding || !time.Now().Before(old.deadline)) {
		return -1, nil
	}
	for j, s := range r.seats {
		if s == nil || j == slot {
			continue
		}
		// Issuer accepts fresh J for the same profile only after prior binding is gone.
		if previous == "" && s.account == g.account && s.profile == g.profile && s.binding != g.binding {
			r.drop(j)
			continue
		}
		if s.account == g.account || s.binding == g.binding || s.profile == g.profile {
			return -1, nil
		}
	}
	var h *actorregistry.Handle
	var err error
	if old != nil && old.handle != nil {
		h, err = r.reg.Replace(ctx, old.handle, g.registryGrant())
	} else {
		h, err = r.reg.Admit(ctx, g.registryGrant())
	}
	if err != nil {
		return -1, nil
	}
	if !time.Now().Before(until) {
		r.reg.Disconnect(h)
		return -1, nil
	}
	r.drop(slot) // exact former incarnation, not the new handle
	s := &seat{grant: g, socket: conn, deadline: now.Add(actorregistry.LeaseDuration), handle: h, generationWire: generationWire}
	if old != nil {
		s.lastDomain = old.lastDomain
		s.lastScene = old.lastScene
	}
	r.seats[slot] = s
	r.retired()
	accepted = true
	return slot, s
}
func (r *room) leave(i int, s *seat, quit bool) {
	r.Lock()
	defer r.Unlock()
	if r.seats[i] != s {
		return
	}
	r.detach(s) // immediately remove visual state on any socket termination
	if quit {
		r.drop(i)
		r.call("close", s.fields())
	}
	r.retired()
}

var be = binary.BigEndian

func peerBytes(out []byte, peer actorregistry.PeerRef) []byte {
	out = append(out, peer.Epoch[:]...)
	return be.AppendUint64(out, peer.Generation)
}
func (s *seat) ack(i int) []byte {
	if s.generationWire {
		return append(peerBytes([]byte{'B'}, s.handle.Peer()), s.binding...)
	}
	return append([]byte{'A', byte(i)}, s.binding...)
}
func (r *room) frame(i int, s *seat, b []byte) []byte {
	received := time.Now() // complete fixed frame arrived before waiting on room lock
	r.Lock()
	defer r.Unlock()
	if r.seats[i] != s || s.handle == nil || len(b) != 16 {
		return nil
	}
	n := be.Uint32(b)
	x, y, z := float64(math.Float32frombits(be.Uint32(b[4:]))), float64(math.Float32frombits(be.Uint32(b[8:]))), float64(math.Float32frombits(be.Uint32(b[12:])))
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	_, err := r.reg.ObserveAt(ctx, s.handle, actorregistry.RawObservation{Sequence: n, Position: actorregistry.Vec3{X: x, Y: y, Z: z}}, received)
	if err != nil {
		r.retired()
		return nil
	}
	s.deadline = received.Add(actorregistry.LeaseDuration)
	states, err := r.reg.Snapshot(ctx, s.handle)
	r.retired()
	if err != nil || s.handle == nil {
		return nil
	}
	tag := byte('S')
	if s.generationWire {
		tag = 'T'
	}
	out := []byte{tag, 0}
	for _, p := range states {
		j := -1
		for k, q := range r.seats {
			if q != nil && q.handle != nil && q.handle.Peer() == p.Peer && q.socket != nil {
				j = k
				break
			}
		}
		if j < 0 {
			continue
		}
		out[1]++
		if s.generationWire {
			out = peerBytes(out, p.Peer)
		} else {
			out = append(out, byte(j))
		}
		out = be.AppendUint32(out, p.Sequence)
		out = be.AppendUint32(out, math.Float32bits(float32(p.Position.X)))
		out = be.AppendUint32(out, math.Float32bits(float32(p.Position.Y)))
		out = be.AppendUint32(out, math.Float32bits(float32(p.Position.Z)))
	}
	return out
}
func read(c net.Conn, n int) string {
	b := make([]byte, n)
	if _, e := io.ReadFull(c, b); e != nil {
		return ""
	}
	return string(b)
}
func send(c net.Conn, b []byte) bool {
	c.SetWriteDeadline(time.Now().Add(2 * time.Second))
	n, err := c.Write(b)
	return err == nil && n == len(b)
}
func (r *room) serve(raw net.Conn, cfg *tls.Config) {
	defer raw.Close()
	c := tls.Server(raw, cfg)
	c.SetDeadline(time.Now().Add(5 * time.Second))
	if c.Handshake() != nil {
		return
	}
	var entropy [32]byte
	if _, err := rand.Read(entropy[:]); err != nil {
		return
	}
	challenge := base64.RawURLEncoding.EncodeToString(entropy[:])
	until := time.Now().Add(30 * time.Second)
	c.SetReadDeadline(until)
	if !send(c, []byte("LCT1"+challenge)) {
		return
	}
	previous := ""
	generationWire := false
	switch read(c, 1) {
	case "J":
	case "j":
		generationWire = true
	case "R":
		previous = read(c, 43)
		if !opaque.MatchString(previous) {
			return
		}
	case "r":
		generationWire = true
		previous = read(c, 43)
		if !opaque.MatchString(previous) {
			return
		}
	default:
		return
	}
	if r.generationOnly && !generationWire {
		return // no legacy ticket consumption or mode downgrade
	}
	ticket := read(c, 43)
	if !opaque.MatchString(ticket) {
		return
	}
	i, s := r.admit(raw, challenge, ticket, previous, until, generationWire)
	if s == nil {
		return
	}
	quit := false
	defer func() { r.leave(i, s, quit) }()
	// Read the ack under the same lock as replacement; the peer cannot nil the handle mid-read.
	r.Lock()
	var ack []byte
	if r.seats[i] == s && s.handle != nil {
		ack = s.ack(i)
	}
	r.Unlock()
	if ack == nil || !send(c, ack) {
		return
	}
	for {
		c.SetReadDeadline(time.Now().Add(20 * time.Second))
		switch read(c, 1) {
		case "Q":
			quit = true
			return
		case "P":
			b := read(c, 16)
			if len(b) != 16 {
				return
			}
			out := r.frame(i, s, []byte(b))
			if out == nil || !send(c, out) {
				return
			}
		case "W":
			out := r.sceneFrame(i, s)
			if out == nil || !send(c, out) {
				return
			}
		case "D":
			if !s.generationWire {
				return
			}
			h := read(c, 2)
			if len(h) != 2 {
				return
			}
			n := int(be.Uint16([]byte(h)))
			if n < 1 || n > domainMaxRequest {
				return
			}
			b := read(c, n)
			if len(b) != n {
				return
			}
			out := r.domainFrame(i, s, []byte(b))
			if out == nil || !send(c, out) {
				return
			}
		default:
			return
		}
	}
}
func local(p int) string { return fmt.Sprintf("127.0.0.1:%d", p) }
func main() {
	port := flag.Int("port", 9443, "loopback TLS port")
	api := flag.Int("api", 8080, "loopback verifier port")
	cert := flag.String("cert", "", "test certificate path")
	key := flag.String("key", "", "test private key path")
	domainEnabled := flag.Bool("domain", false, "enable test-only account-bound domain commands")
	generationOnly := flag.Bool("generation-only", false, "reject legacy uppercase admission in private QA")
	sceneEnabled := flag.Bool("scene-clock", false, "enable dedicated QA time/weather queries; requires generation-only, no domain")
	pilotBind := flag.String("pilot-bind", "", "closed pilot: exact private IPv4 interface")
	pilotIdentity := flag.String("pilot-identity", "", "closed pilot: expected public IP in TLS certificate")
	pilotAllow := flag.String("pilot-allow", "", "closed pilot: comma-separated exact tester public IPv4s (max 4)")
	betaBind := flag.String("public-beta-bind", "", "explicit public beta: exact private IPv4 interface")
	betaIdentity := flag.String("public-beta-identity", "", "explicit public beta: public IPv4 certificate identity")
	flag.Parse()
	pair, err := tls.LoadX509KeyPair(*cert, *key)
	secret := os.Getenv("LL_COMMUNITY_ENTRY_KEY")
	if err != nil || !opaque.MatchString(secret) || *api < 1024 || *api > 65535 || *port < 1024 || *port > 65535 || *api == *port || flag.NArg() != 0 || (*sceneEnabled && (!*generationOnly || *domainEnabled)) {
		fmt.Fprintln(os.Stderr, "invalid local configuration")
		os.Exit(2)
	}
	cfg := &tls.Config{Certificates: []tls.Certificate{pair}, MinVersion: tls.VersionTLS13, SessionTicketsDisabled: true}
	r, err := newRoom(newVerifier("http://"+local(*api), secret))
	if err != nil {
		fmt.Fprintln(os.Stderr, "invalid registry configuration")
		os.Exit(2)
	}
	r.generationOnly = *generationOnly
	if *sceneEnabled {
		r.scene = newSceneClock(time.Now())
	}
	if *domainEnabled {
		r.domain = newDomainAdapter(r.verifier, os.Getenv("LL_COMMUNITY_DOMAIN_KEY"))
		if r.domain == nil {
			fmt.Fprintln(os.Stderr, "invalid separate domain service configuration")
			os.Exit(2)
		}
	}
	pilot, err := parsePilot(*pilotBind, *pilotIdentity, *pilotAllow, *generationOnly, *sceneEnabled, *domainEnabled, pair, time.Now())
	if *betaBind != "" || *betaIdentity != "" {
		if *pilotBind != "" || *pilotIdentity != "" || *pilotAllow != "" {
			fmt.Fprintln(os.Stderr, "cannot combine public beta and closed pilot")
			os.Exit(2)
		}
		pilot, err = parsePublicBeta(*betaBind, *betaIdentity, *generationOnly, *sceneEnabled, *domainEnabled, pair, time.Now())
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(2)
	}
	address := local(*port)
	if pilot != nil {
		if !pilot.publicBeta && !pilotIssuerReady(r.verifier) {
			fmt.Fprintln(os.Stderr, "closed pilot issuer unavailable or registration open")
			os.Exit(2)
		}
		address = pilot.address(*port)
	}
	l, e := net.Listen("tcp4", address)
	if e != nil {
		fmt.Fprintln(os.Stderr, "configured listener unavailable")
		os.Exit(1)
	}
	if pilot == nil {
		fmt.Println("LCT1 test listener ready on loopback")
	} else if pilot.publicBeta {
		fmt.Println("LCT1 public beta listener ready (authenticated pose/scene only)")
	} else {
		fmt.Println("LCT1 closed dedicated pilot listener ready (not public join)")
	}
	go func() {
		for range time.Tick(5 * time.Second) {
			r.sweep()
		}
	}()
	slots := make(chan struct{}, 12)
	for {
		c, e := l.Accept()
		if e != nil {
			return
		}
		release, admitted := pilot.take(c.RemoteAddr(), time.Now())
		if !admitted {
			c.Close()
			continue
		}
		select {
		case slots <- struct{}{}:
			go func() {
				defer func() { <-slots; release() }()
				if pilot != nil && !pilot.publicBeta && !pilotIssuerReady(r.verifier) {
					c.Close()
					return
				}
				r.serve(c, cfg)
			}()
		default:
			release()
			c.Close()
		}
	}
}
