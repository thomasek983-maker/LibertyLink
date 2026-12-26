// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"
)

var sample = grant{strings.Repeat("a", 32), strings.Repeat("b", 32), strings.Repeat("c", 43)}

func TestScopedGrant(t *testing.T) {
	if g, ok := validate(sample.expected()); !ok || g != sample {
		t.Fatal("valid grant rejected")
	}
	for key := range sample.expected() {
		m := sample.expected()
		delete(m, key)
		if _, ok := validate(m); ok {
			t.Fatal("missing", key)
		}
	}
	for key := range sample.expected()["permissions"].(object) {
		for _, val := range []any{nil, true, "false"} {
			m := sample.expected()
			m["permissions"].(object)[key] = val
			if _, ok := validate(m); ok {
				t.Fatal("bad privilege", key)
			}
		}
	}
	for k, v := range (object{"mode": "Story", "context": "LAN", "server": "private", "profile": "../", "saveKey": "story", "leaseMs": json.Number("90001"), "host": true}) {
		m := sample.expected()
		m[k] = v
		if _, ok := validate(m); ok {
			t.Fatal(k)
		}
	}
}

func TestBadVerifier(t *testing.T) {
	for _, body := range []string{`{"mode":"Story","mode":"Freeroam"}`, `{"permissions":{"op":true,"op":false}}`, `{}{}`, strings.Repeat(" ", 2048) + "{}"} {
		srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { w.Write([]byte(body)) }))
		if _, ok := newVerifier(srv.URL, "test").call("check", scope()); ok {
			t.Fatal("ambiguous grant")
		}
		srv.Close()
	}
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path == "/trap" {
			t.Error("followed redirect")
			return
		}
		http.Redirect(w, r, "/trap", 307)
	}))
	defer srv.Close()
	if _, ok := newVerifier(srv.URL, "test").call("check", scope()); ok {
		t.Fatal("accepted redirect")
	}
}

func TestExpiryAndIdentity(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, req *http.Request) {
		g := sample
		g.profile = strings.Repeat("e", 32)
		g.binding = strings.Repeat("f", 43)
		json.NewEncoder(w).Encode(g.expected())
	}))
	defer srv.Close()
	r, err := newRoom(newVerifier(srv.URL, "test"))
	if err != nil {
		t.Fatal(err)
	}
	r.seats[0] = &seat{grant: sample, deadline: time.Now().Add(-time.Second)}
	r.sweep()
	if r.seats[0] != nil {
		t.Fatal("expired lease survived")
	}
	r.seats[0] = &seat{grant: sample, deadline: time.Now().Add(time.Minute)}
	if r.inspect(r.seats[0]) {
		t.Fatal("identity changed")
	}
	r.sweep()
	if r.seats[0] != nil {
		t.Fatal("changed grant survived")
	}
	if _, s := r.admit(nil, "", "", sample.binding, time.Now().Add(time.Second), true); s != nil {
		t.Fatal("unreserved reconnect")
	}
	if _, s := r.admit(nil, "", "", "", time.Now().Add(-time.Second), true); s != nil {
		t.Fatal("expired challenge")
	}
}
