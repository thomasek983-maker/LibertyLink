// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/tls"
	"crypto/x509"
	"math/big"
	"net"
	"net/http"
	"net/http/httptest"
	"net/netip"
	"testing"
	"time"
)

func pilotCert(t *testing.T, now time.Time) tls.Certificate {
	t.Helper()
	key, e := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	if e != nil {
		t.Fatal(e)
	}
	cert := x509.Certificate{SerialNumber: big.NewInt(1), NotBefore: now.Add(-time.Hour), NotAfter: now.Add(time.Hour), IPAddresses: []net.IP{net.ParseIP("8.8.8.8")}}
	der, e := x509.CreateCertificate(rand.Reader, &cert, &cert, &key.PublicKey, key)
	if e != nil {
		t.Fatal(e)
	}
	return tls.Certificate{Certificate: [][]byte{der}, PrivateKey: key}
}
func TestClosedPilotConfig(t *testing.T) {
	now := time.Now()
	cert := pilotCert(t, now)
	e, err := parsePilot("", "", "", false, false, false, cert, now)
	if e != nil || err != nil {
		t.Fatal("default changed")
	}
	parsed, err := parsePilot("10.0.0.162", "8.8.8.8", "1.1.1.1,9.9.9.9", true, true, false, cert, now)
	if err != nil || parsed == nil || parsed.address(9443) != "10.0.0.162:9443" {
		t.Fatal("closed valid config rejected", err)
	}
	for _, c := range []struct {
		bind, identity, allow string
		gen, scene, domain    bool
	}{
		{"0.0.0.0", "8.8.8.8", "1.1.1.1", true, true, false},
		{"127.0.0.1", "8.8.8.8", "1.1.1.1", true, true, false},
		{"8.8.4.4", "8.8.8.8", "1.1.1.1", true, true, false},
		{"10.0.0.162", "1.1.1.1", "1.1.1.1", true, true, false},
		{"10.0.0.162", "8.8.8.8", "", true, true, false},
		{"10.0.0.162", "8.8.8.8", "1.1.1.0/24", true, true, false},
		{"10.0.0.162", "8.8.8.8", "1.1.1.1,1.1.1.1", true, true, false},
		{"10.0.0.162", "8.8.8.8", "127.0.0.1", true, true, false},
		{"10.0.0.162", "8.8.8.8", "10.0.0.1", true, true, false},
		{"10.0.0.162", "8.8.8.8", "100.64.0.1", true, true, false},
		{"10.0.0.162", "8.8.8.8", "1.1.1.1", false, true, false},
		{"10.0.0.162", "8.8.8.8", "1.1.1.1", true, false, false},
		{"10.0.0.162", "8.8.8.8", "1.1.1.1", true, true, true},
	} {
		if _, err := parsePilot(c.bind, c.identity, c.allow, c.gen, c.scene, c.domain, cert, now); err == nil {
			t.Fatalf("accepted unsafe config %+v", c)
		}
	}
	if _, err := parsePilot("10.0.0.162", "8.8.8.8", "1.1.1.1", true, true, false, cert, now.Add(2*time.Hour)); err == nil {
		t.Fatal("accepted expired leaf")
	}
}
func TestClosedPilotIngress(t *testing.T) {
	now := time.Now()
	p, e := parsePilot("10.0.0.162", "8.8.8.8", "1.1.1.1,9.9.9.9", true, true, false, pilotCert(t, now), now)
	if e != nil {
		t.Fatal(e)
	}
	a := &net.TCPAddr{IP: net.IP(netip.MustParseAddr("1.1.1.1").AsSlice()), Port: 8000}
	b := &net.TCPAddr{IP: net.ParseIP("9.9.9.9"), Port: 8000}
	unknown := &net.TCPAddr{IP: net.ParseIP("8.8.4.4"), Port: 8000}
	if _, ok := p.take(unknown, now); ok {
		t.Fatal("unknown source admitted")
	}
	free := make([]func(), 0, pilotMaxConcurrent)
	for i := 0; i < pilotMaxConcurrent; i++ {
		r, ok := p.take(a, now)
		if !ok {
			t.Fatal("slot prematurely denied")
		}
		free = append(free, r)
	}
	if _, ok := p.take(a, now); ok {
		t.Fatal("concurrent limit bypassed")
	}
	r, ok := p.take(b, now)
	if !ok {
		t.Fatal("one source blocked another")
	}
	r()
	for _, r := range free {
		r()
		r()
	}
	for i := pilotMaxConcurrent; i < pilotMaxAttempts; i++ {
		r, ok := p.take(a, now)
		if !ok {
			t.Fatal("attempt prematurely denied")
		}
		r()
	}
	if _, ok := p.take(a, now.Add(time.Second)); ok {
		t.Fatal("rate limit bypassed")
	}
	r, ok = p.take(a, now.Add(time.Minute))
	if !ok {
		t.Fatal("rate limit never recovered")
	}
	r()
}

func TestClosedPilotIssuer(t *testing.T) {
	for _, c := range []struct {
		body   string
		status int
		want   bool
	}{
		{"{\"status\":\"ok\",\"service\":\"libertylink-community\",\"version\":1,\"registrationOpen\":false}", 200, true},
		{"{\"status\":\"ok\",\"service\":\"libertylink-community\",\"version\":1,\"registrationOpen\":true}", 200, false},
		{"{\"status\":\"ok\",\"service\":\"libertylink-community\",\"version\":1,\"registrationOpen\":true,\"registrationOpen\":false}", 200, false},
		{"{\"status\":\"ok\",\"service\":\"libertylink-community\",\"version\":1}", 200, false},
		{"{\"status\":\"ok\",\"service\":\"libertylink-community\",\"version\":1,\"registrationOpen\":false}", 503, false},
	} {
		srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			if r.Method != "GET" || r.URL.Path != "/health" || r.Header.Get("Authorization") != "" || r.Header.Get("X-Real-IP") != "127.0.0.1" {
				t.Error("wrong private health probe")
			}
			w.WriteHeader(c.status)
			w.Write([]byte(c.body))
		}))
		got := pilotIssuerReady(newVerifier(srv.URL, "unused"))
		srv.Close()
		if got != c.want {
			t.Fatalf("issuer case %+v: %v", c, got)
		}
	}
}
