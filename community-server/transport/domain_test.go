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

func TestTransferGarageCommandAndReceipt(t *testing.T) {
	owner := strings.Repeat("a", 32)
	target := strings.Repeat("g", 48)
	request := append(be.AppendUint64([]byte{12}, 4), []byte(owner+target)...)
	action, payload, ok := domainCommand(request)
	if len(request) != domainMaxRequest || !ok || action != "properties.transferGarage" ||
		payload["revision"] != uint64(4) || payload["ownershipId"] != owner || payload["catalogId"] != target || len(payload) != 3 {
		t.Fatal("typed garage transfer not decoded exactly")
	}
	for _, b := range [][]byte{
		request[:41], append(append([]byte{}, request...), 'x'),
		append(be.AppendUint64([]byte{12}, 9007199254740991), []byte(owner+"garage")...),
		append(be.AppendUint64([]byte{12}, 4), []byte(strings.Repeat("A", 32)+"garage")...),
		append(be.AppendUint64([]byte{12}, 4), []byte(owner+"../garage")...),
		append(be.AppendUint64([]byte{12}, 4), []byte(owner+"-garage")...),
		append(be.AppendUint64([]byte{12}, 4), []byte(owner+"Garage")...),
		{13}, append(be.AppendUint64([]byte{4}, 4), []byte(strings.Repeat("g", 49))...),
	} {
		if _, _, ok := domainCommand(b); ok {
			t.Fatal("invalid transfer or expanded legacy grammar accepted")
		}
	}
	old := strings.Repeat("a", 32)
	next := strings.Repeat("b", 32)
	payload = object{"revision": uint64(4), "ownershipId": old, "catalogId": "garage-d"}
	state := `{"revision":5,"apartment":null,"garage":{"id":"garage-d","label":"G","ownershipId":"` + next +
		`","capacity":2},"vehicles":[{"vehicleId":"cccccccccccccccccccccccccccccccc","model":{"id":"model","label":"M"},"status":"virtual-entitlement"}],"nativeEffects":false}`
	if _, ok := domainResult(action, []byte(state), payload); !ok {
		t.Fatal("correct transfer receipt rejected")
	}
	for _, bad := range []string{
		strings.Replace(state, `"revision":5`, `"revision":4`, 1),
		strings.Replace(state, `"revision":5`, `"revision":6`, 1),
		strings.Replace(state, "garage-d", "garage-other", 1),
		strings.Replace(state, next, old, 1),
		strings.Replace(state, `"capacity":2`, `"available":false`, 1),
		strings.Replace(state, `"capacity":2`, `"capacity":2,"available":false`, 1),
		strings.Replace(state, `"nativeEffects":false`, `"nativeEffects":true`, 1),
		strings.Replace(state, `"capacity":2`, `"capacity":0`, 1),
	} {
		if _, ok := domainResult(action, []byte(bad), payload); ok {
			t.Fatal("wrong transfer receipt projected")
		}
	}
	if _, ok := domainResult(action, []byte(state)); ok {
		t.Fatal("receipt projected without exact command")
	}
}

// Retired vehicle models remain durable entitlements but cannot appear in the
// live acquisition catalog. The optional flag is exactly false, not a new
// generic property or an alternative source of authority.
func TestRetiredVehicleModelProjection(t *testing.T) {
	const model = `{"id":"model-a","label":"Unavailable catalog entry","available":false}`
	const state = `{"revision":2,"apartment":null,"garage":{"id":"garage-a","label":"A","ownershipId":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","capacity":2},"vehicles":[{"vehicleId":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","model":` + model + `,"status":"virtual-entitlement"}],"nativeEffects":false}`
	if _, ok := domainResult("properties.view", []byte(state)); !ok {
		t.Fatal("durable retired model refused")
	}
	for _, flag := range []string{"true", "null", "0", `"false"`} {
		if _, ok := domainResult("properties.view", []byte(strings.Replace(state, `"available":false`, `"available":`+flag, 1))); ok {
			t.Fatal("invalid model availability accepted")
		}
	}
	if _, ok := domainResult("properties.view", []byte(strings.Replace(state, `"available":false`, `"available":false,"admin":true`, 1))); ok {
		t.Fatal("privilege accepted")
	}
	if _, ok := domainResult("properties.catalog", []byte(`{"apartments":[],"garages":[],"vehicleModels":[`+model+`]}`)); ok {
		t.Fatal("retired model accepted in acquisition catalog")
	}
}
