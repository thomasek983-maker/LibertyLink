// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
)

func TestDomainCommandWhitelist(t *testing.T) {
	for _, b := range [][]byte{{1}, {2}, {7}, {8}, {9}, {10, 'r'}, {11}, append(be.AppendUint64([]byte{3}, 0), []byte("unit-1")...), append(be.AppendUint64([]byte{5}, 2), []byte(strings.Repeat("a", 32))...)} {
		if a, _, ok := domainCommand(b); !ok || a == "" {
			t.Fatal("valid command rejected")
		}
	}
	for _, b := range [][]byte{nil, {0}, {12}, {255}, {1, 0}, {10}, {10, '/'}, {3}, {3, 0}, append(be.AppendUint64([]byte{3}, 9007199254740991), []byte("unit")...), append(be.AppendUint64([]byte{5}, 2), []byte("unit")...), append(be.AppendUint64([]byte{3}, 0), []byte(strings.Repeat("x", 49))...)} {
		if _, _, ok := domainCommand(b); ok {
			t.Fatal("bad command accepted")
		}
	}
}
func TestDomainResponseProjection(t *testing.T) {
	state := `{"revision":0,"apartment":null,"garage":null,"vehicles":[],"nativeEffects":false}`
	if _, ok := domainResult("properties.view", []byte(state)); !ok {
		t.Fatal("valid state refused")
	}
	for _, bad := range []string{
		`{"revision":0,"revision":0,"apartment":null,"garage":null,"vehicles":[],"nativeEffects":false}`,
		strings.Replace(state, `"nativeEffects":false`, `"nativeEffects":true`, 1),
		strings.Replace(state, `"nativeEffects":false`, `"nativeEffects":false,"binding":"secret"`, 1),
		strings.Replace(state, `"garage":null`, `"garage":{"id":"g","label":"g","ownershipId":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","capacity":1,"accountId":"secret"}`, 1),
		state + "{}", `null`,
	} {
		if _, ok := domainResult("properties.view", []byte(bad)); ok {
			t.Fatal("bad state projected")
		}
	}
	if _, ok := domainResult("activities.status", []byte(`{"active":null,"lastResult":{"status":"completed","routeId":"taxi","runId":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","kind":"Taxi","points":25,"elapsedMs":500}}`)); !ok {
		t.Fatal("valid receipt refused")
	}
}
func TestDomainAdapterExactGrantAndKey(t *testing.T) {
	k := strings.Repeat("d", 43)
	var got object
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/internal/v1/domain" || r.Header.Get("Authorization") != "Bearer "+k || r.Header.Get("X-Real-IP") != "127.0.0.1" {
			t.Error("wrong boundary")
		}
		d := json.NewDecoder(r.Body)
		d.UseNumber()
		if d.Decode(&got) != nil {
			t.Error("bad request")
		}
		w.WriteHeader(403)
		w.Write([]byte("secret service detail"))
	}))
	defer srv.Close()
	v := newVerifier(srv.URL, strings.Repeat("a", 43))
	if newDomainAdapter(v, "") == nil && newDomainAdapter(v, v.key) == nil {
	} else {
		t.Fatal("invalid key accepted")
	}
	d := newDomainAdapter(v, k)
	status, data := d.call(sample, "properties.view", object{})
	if status != 403 || len(data) != 0 || got["actor"].(map[string]any)["accountId"] != sample.account || got["actor"].(map[string]any)["binding"] != sample.binding {
		t.Fatal("scope or response mismatch")
	}
}
