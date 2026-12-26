// SPDX-License-Identifier: GPL-3.0-only
// LCT1 is a disposable loopback test harness. No game or LAN protocol.
package main

import (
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
)

type seat struct {
	grant
	socket         net.Conn
	deadline, last time.Time
	seq            uint32
	pose           [12]byte
}
type room struct {
	sync.Mutex // serialize verifier, replacement and snapshots for four test seats
	verifier
	seats [4]*seat
}

func (r *room) drop(i int) {
	if c := r.seats[i].socket; c != nil {
		c.Close()
	}
	r.seats[i] = nil
}
func (r *room) refresh(i int) bool {
	s := r.seats[i]
	now := time.Now()
	if now.Before(s.deadline) {
		m, ok := r.call("check", s.fields())
		if ok && reflect.DeepEqual(m, s.expected()) && time.Now().Before(s.deadline) {
			s.deadline = now.Add(90 * time.Second)
			return true
		}
	}
	r.drop(i)
	return false
}
func (r *room) sweep() {
	r.Lock()
	defer r.Unlock()
	for i, s := range r.seats {
		if s == nil {
			continue
		}
		if !time.Now().Before(s.deadline) {
			r.drop(i)
		} else if s.socket != nil {
			r.refresh(i)
		}
	}
}
func (r *room) admit(conn net.Conn, challenge, ticket, previous string, until time.Time) (int, *seat) {
	r.Lock()
	defer r.Unlock()
	slot := -1
	for i, s := range r.seats {
		if s != nil && !time.Now().Before(s.deadline) {
			r.drop(i)
			s = nil
		}
		if previous == "" && s == nil || previous != "" && s != nil && s.binding == previous {
			slot = i
			break
		}
	}
	now := time.Now()
	if slot < 0 || !now.Before(until) {
		return -1, nil
	}
	data := scope()
	data["previous"] = nil
	data["challenge"] = challenge
	data["ticket"] = ticket
	if previous != "" {
		data["previous"] = previous
	}
	m, ok := r.call("redeem", data)
	g, valid := validate(m)
	if !ok || !valid {
		return -1, nil
	}
	// A successful redeem consumes the ticket even on a local deadline race.
	if !time.Now().Before(until) {
		r.call("close", g.fields())
		return -1, nil
	}
	old := r.seats[slot]
	if old != nil {
		if g.account != old.account || g.profile != old.profile || g.binding == old.binding || !time.Now().Before(old.deadline) {
			return -1, nil
		}
		r.drop(slot)
	}
	for j, s := range r.seats {
		if s == nil {
			continue
		}
		// A fresh issuer-approved join for the same profile supersedes a
		// revoked session that the idle sweep has not yet observed.
		if previous == "" && s.account == g.account && s.profile == g.profile && s.binding != g.binding {
			r.drop(j)
			continue
		}
		if s.account == g.account || s.binding == g.binding || s.profile == g.profile {
			return -1, nil
		}
	}
	s := &seat{grant: g, socket: conn, deadline: now.Add(90 * time.Second)}
	r.seats[slot] = s
	return slot, s
}
func (r *room) leave(i int, s *seat, quit bool) {
	r.Lock()
	defer r.Unlock()
	if r.seats[i] != s {
		return
	}
	s.socket = nil
	if quit {
		r.drop(i)
		r.call("close", s.fields())
	}
}

var be = binary.BigEndian

func (r *room) frame(i int, s *seat, b []byte) []byte {
	r.Lock()
	defer r.Unlock()
	n := be.Uint32(b)
	if r.seats[i] != s || n == 0 || n != s.seq+1 || time.Since(s.last) < 100*time.Millisecond {
		return nil
	}
	for j := 4; j < 16; j += 4 {
		x := float64(math.Float32frombits(be.Uint32(b[j:])))
		if math.IsNaN(x) || math.Abs(x) > 100000 {
			return nil
		}
	}
	if !r.refresh(i) {
		return nil
	}
	s.seq = n
	s.last = time.Now()
	copy(s.pose[:], b[4:])
	out := []byte{'S', 0}
	for j, p := range r.seats {
		if i != j && p != nil && p.socket != nil && p.seq != 0 && time.Since(p.last) < 2*time.Second && r.refresh(j) {
			out[1]++
			out = append(out, byte(j))
			out = be.AppendUint32(out, p.seq)
			out = append(out, p.pose[:]...)
		}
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
	_, err := c.Write(b)
	return err == nil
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
	switch read(c, 1) {
	case "J":
	case "R":
		previous = read(c, 43)
		if !opaque.MatchString(previous) {
			return
		}
	default:
		return
	}
	ticket := read(c, 43)
	if !opaque.MatchString(ticket) {
		return
	}
	i, s := r.admit(raw, challenge, ticket, previous, until)
	if s == nil {
		return
	}
	quit := false
	defer func() { r.leave(i, s, quit) }()
	if !send(c, append([]byte{'A', byte(i)}, s.binding...)) {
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
	flag.Parse()
	pair, err := tls.LoadX509KeyPair(*cert, *key)
	secret := os.Getenv("LL_COMMUNITY_ENTRY_KEY")
	if err != nil || !opaque.MatchString(secret) || *api < 1024 || *api > 65535 || *port < 1024 || *port > 65535 || *api == *port || flag.NArg() != 0 {
		fmt.Fprintln(os.Stderr, "invalid local configuration")
		os.Exit(2)
	}
	cfg := &tls.Config{Certificates: []tls.Certificate{pair}, MinVersion: tls.VersionTLS13, SessionTicketsDisabled: true}
	r := &room{verifier: newVerifier("http://"+local(*api), secret)}
	l, e := net.Listen("tcp4", local(*port))
	if e != nil {
		fmt.Fprintln(os.Stderr, "loopback unavailable")
		os.Exit(1)
	}
	fmt.Println("LCT1 test listener ready on loopback")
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
		select {
		case slots <- struct{}{}:
			go func() { defer func() { <-slots }(); r.serve(c, cfg) }()
		default:
			c.Close()
		}
	}
}
