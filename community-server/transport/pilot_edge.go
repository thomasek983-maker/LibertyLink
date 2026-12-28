// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"bytes"
	"crypto/tls"
	"crypto/x509"
	"encoding/json"
	"errors"
	"io"
	"net"
	"net/http"
	"net/netip"
	"reflect"
	"strings"
	"sync"
	"time"
)

// Closed dedicated pilot: explicit private-interface bind, exact tester IPv4
// addresses, generation-only poses and server scene clock. Default remains
// loopback. This is not authorization to advertise gameplay or rewards.
type pilotPeer struct {
	window           time.Time
	attempts, active int
}
type pilotEdge struct {
	bind, identity netip.Addr
	mu             sync.Mutex
	peers          map[netip.Addr]*pilotPeer
}

const pilotMaxConcurrent = 6
const pilotMaxAttempts = 24
const pilotAttemptWindow = time.Minute

func parsePilot(bind, identity, allow string, generation, scene, domain bool, pair tls.Certificate, now time.Time) (*pilotEdge, error) {
	if bind == "" && identity == "" && allow == "" {
		return nil, nil
	}
	bad := errors.New("invalid closed pilot configuration")
	b, e := netip.ParseAddr(bind)
	if e != nil || !b.Is4() || !b.IsPrivate() || b.IsLoopback() || !generation || !scene || domain {
		return nil, bad
	}
	target, e := netip.ParseAddr(identity)
	if e != nil || !publicPilotIPv4(target) || len(pair.Certificate) == 0 {
		return nil, bad
	}
	leaf, e := x509.ParseCertificate(pair.Certificate[0])
	if e != nil || now.Before(leaf.NotBefore) || !now.Before(leaf.NotAfter) || leaf.VerifyHostname(target.String()) != nil {
		return nil, bad
	}
	parts := strings.Split(allow, ",")
	if len(parts) < 1 || len(parts) > 4 {
		return nil, bad
	}
	edge := &pilotEdge{bind: b, identity: target, peers: make(map[netip.Addr]*pilotPeer)}
	for _, v := range parts {
		a, e := netip.ParseAddr(v)
		if e != nil || !publicPilotIPv4(a) || edge.peers[a] != nil {
			return nil, bad
		}
		edge.peers[a] = &pilotPeer{}
	}
	return edge, nil
}

// Exclude special-use destinations as well as private/loopback/multicast.
// An exact operator-specified public tester IP, never a subnet.
func publicPilotIPv4(a netip.Addr) bool {
	if !a.Is4() || !a.IsGlobalUnicast() || a.IsPrivate() || a.IsLoopback() || a.IsLinkLocalUnicast() {
		return false
	}
	raw := a.As4()
	switch {
	case raw[0] == 0, raw[0] >= 224, raw[0] == 100 && raw[1] >= 64 && raw[1] <= 127,
		raw[0] == 192 && raw[1] == 0 && (raw[2] == 0 || raw[2] == 2),
		raw[0] == 198 && (raw[1] == 18 || raw[1] == 19 || raw[1] == 51 && raw[2] == 100),
		raw[0] == 203 && raw[1] == 0 && raw[2] == 113:
		return false
	}
	return true
}
func (e *pilotEdge) address(port int) string {
	return netip.AddrPortFrom(e.bind, uint16(port)).String()
}

// Check actual TCP peer before TLS handshake. No forwarded header is trusted.
// State is bounded by the immutable list of four sources.
func (e *pilotEdge) take(addr net.Addr, now time.Time) (func(), bool) {
	if e == nil {
		return func() {}, true
	}
	tcp, ok := addr.(*net.TCPAddr)
	if !ok || tcp == nil {
		return nil, false
	}
	ip, ok := netip.AddrFromSlice(tcp.IP)
	if !ok {
		return nil, false
	}
	ip = ip.Unmap()
	e.mu.Lock()
	p := e.peers[ip]
	if p == nil {
		e.mu.Unlock()
		return nil, false
	}
	if p.window.IsZero() || now.Sub(p.window) >= pilotAttemptWindow {
		p.window = now
		p.attempts = 0
	}
	if p.attempts >= pilotMaxAttempts || p.active >= pilotMaxConcurrent {
		e.mu.Unlock()
		return nil, false
	}
	p.attempts++
	p.active++
	e.mu.Unlock()
	var once sync.Once
	return func() { once.Do(func() { e.mu.Lock(); p.active--; e.mu.Unlock() }) }, true
}

// Check the isolated issuer before starting a pilot and again before each
// connection. Refuse accidentally pointing this pilot at the live public
// signup service. It never uses an admin key or enables registration.
func pilotIssuerReady(v verifier) bool {
	req, err := http.NewRequest("GET", v.url+"/health", nil)
	if err != nil {
		return false
	}
	req.Header.Set("X-Real-IP", "127.0.0.1")
	resp, err := v.client.Do(req)
	if err != nil {
		return false
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return false
	}
	buf, err := io.ReadAll(io.LimitReader(resp.Body, 1025))
	if err != nil || len(buf) > 1024 {
		return false
	}
	dec := json.NewDecoder(bytes.NewReader(buf))
	dec.UseNumber()
	m, ok := decode(dec, 0)
	_, err = dec.Token()
	return ok && err == io.EOF && reflect.DeepEqual(m, object{"status": "ok", "service": "libertylink-community", "version": json.Number("1"), "registrationOpen": false})
}
