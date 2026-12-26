// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"bytes"
	"encoding/json"
	"io"
	"net/http"
	"regexp"
	"time"
)

const (
	domainMaxRequest  = 89 // transfer opcode + revision (8) + exact ownership (32) + maximum catalog ID (48)
	domainMaxResponse = 256 * 1024
	domainInterval    = 250 * time.Millisecond
)

var routeID = regexp.MustCompile("^[A-Za-z0-9_-]{1,48}$")
var propertyID = regexp.MustCompile("^[a-z0-9][a-z0-9_-]{0,47}$")

// The wire contains no identity, privilege field, or arbitrary verb. IDs in
// property claims/releases are exactly catalog or ownership IDs, not account IDs.
func domainCommand(b []byte) (string, object, bool) {
	if len(b) == 0 || len(b) > domainMaxRequest {
		return "", nil, false
	}
	p := object{}
	var a string
	switch b[0] {
	case 1:
		a = "properties.view"
	case 2:
		a = "properties.catalog"
	case 3, 4, 5, 6:
		if len(b) < 10 {
			return "", nil, false
		}
		revision := be.Uint64(b[1:9])
		if revision > 9007199254740990 {
			return "", nil, false
		}
		p["revision"] = revision
		id := string(b[9:])
		if b[0] <= 4 {
			if !propertyID.MatchString(id) {
				return "", nil, false
			}
			p["catalogId"] = id
		} else {
			if !identity.MatchString(id) {
				return "", nil, false
			}
			p["ownershipId"] = id
		}
		return [...]string{"properties.claimApartment", "properties.claimGarage", "properties.releaseApartment", "properties.releaseGarage"}[b[0]-3], p, true
	case 7:
		a = "activities.list"
	case 8:
		a = "activities.status"
	case 9:
		a = "activities.profile"
	case 10:
		if !routeID.MatchString(string(b[1:])) {
			return "", nil, false
		}
		p["routeId"] = string(b[1:])
		return "activities.start", p, true
	case 11:
		a = "activities.abort"
	case 12:
		// Ownership ID has a fixed width. Catalog ID occupies the bounded
		// remainder; there is no caller-provided account or arbitrary verb.
		if len(b) < 42 {
			return "", nil, false
		}
		revision := be.Uint64(b[1:9])
		ownership, target := string(b[9:41]), string(b[41:])
		if revision > 9007199254740990 || !identity.MatchString(ownership) || !propertyID.MatchString(target) {
			return "", nil, false
		}
		p["revision"], p["ownershipId"], p["catalogId"] = revision, ownership, target
		return "properties.transferGarage", p, true
	default:
		return "", nil, false
	}
	return a, p, len(b) == 1
}

func domainResponse(status int, body []byte) []byte {
	out := be.AppendUint16([]byte{'d'}, uint16(status))
	out = be.AppendUint32(out, uint32(len(body)))
	return append(out, body...)
}

type domainAdapter struct {
	url, key string
	client   *http.Client
}

func newDomainAdapter(v verifier, key string) *domainAdapter {
	if !opaque.MatchString(key) || key == v.key {
		return nil
	}
	return &domainAdapter{url: v.url, key: key, client: v.client}
}
func (d *domainAdapter) call(g grant, action string, payload object) (int, []byte) {
	data, err := json.Marshal(object{"actor": g.fields(), "action": action, "payload": payload})
	if err != nil {
		return 503, nil
	}
	req, err := http.NewRequest("POST", d.url+"/internal/v1/domain", bytes.NewReader(data))
	if err != nil {
		return 503, nil
	}
	req.Header.Set("Content-Type", "application/json")
	req.Header.Set("Authorization", "Bearer "+d.key)
	req.Header.Set("X-Real-IP", "127.0.0.1")
	res, err := d.client.Do(req)
	if err != nil {
		return 503, nil
	}
	defer res.Body.Close()
	// Never relay service errors, header values, authentication data, redirects,
	// or raw body text. The local service's success is schema-projected below.
	if res.StatusCode != 200 {
		switch res.StatusCode {
		case 400, 403, 404, 409, 429, 503:
			return res.StatusCode, nil
		default:
			return 503, nil
		}
	}
	buf, err := io.ReadAll(io.LimitReader(res.Body, domainMaxResponse+1))
	if err != nil || len(buf) > domainMaxResponse {
		return 503, nil
	}
	out, ok := domainResult(action, buf, payload)
	if !ok {
		return 503, nil
	}
	return 200, out
}

// Projection strictly limits which response fields can leave the trusted domain
// service. Duplicate object members and unknown/identity fields are refused.
func domainJSON(d *json.Decoder, depth int, budget *int) (any, bool) {
	if depth > 12 || *budget <= 0 {
		return nil, false
	}
	(*budget)--
	t, err := d.Token()
	if err != nil {
		return nil, false
	}
	switch t {
	case json.Delim('{'):
		m := object{}
		for d.More() {
			k, err := d.Token()
			key, ok := k.(string)
			if err != nil || !ok {
				return nil, false
			}
			if _, dup := m[key]; dup {
				return nil, false
			}
			v, ok := domainJSON(d, depth+1, budget)
			if !ok {
				return nil, false
			}
			m[key] = v
		}
		e, err := d.Token()
		return m, err == nil && e == json.Delim('}')
	case json.Delim('['):
		a := []any{}
		for d.More() {
			v, ok := domainJSON(d, depth+1, budget)
			if !ok {
				return nil, false
			}
			a = append(a, v)
		}
		e, err := d.Token()
		return a, err == nil && e == json.Delim(']')
	case json.Delim('}'), json.Delim(']'):
		return nil, false
	default:
		return t, true
	}
}
func fields(v any, required []string, optional ...string) (object, bool) {
	m, ok := v.(object)
	if !ok {
		return nil, false
	}
	for _, k := range required {
		if _, ok = m[k]; !ok {
			return nil, false
		}
	}
	for k := range m {
		found := false
		for _, allowed := range required {
			if k == allowed {
				found = true
				break
			}
		}
		if !found {
			for _, allowed := range optional {
				if k == allowed {
					found = true
					break
				}
			}
		}
		if !found {
			return nil, false
		}
	}
	return m, true
}
func boundedText(v any, n int) bool      { s, ok := v.(string); return ok && len(s) > 0 && len(s) <= n }
func match(v any, r *regexp.Regexp) bool { s, ok := v.(string); return ok && r.MatchString(s) }
func number(v any, lo, hi int64) bool {
	n, ok := v.(json.Number)
	if !ok {
		return false
	}
	i, e := n.Int64()
	return e == nil && i >= lo && i <= hi
}
func boolean(v any) bool { _, ok := v.(bool); return ok }
func array(v any, min, max int, each func(any) bool) bool {
	a, ok := v.([]any)
	if !ok || len(a) < min || len(a) > max {
		return false
	}
	for _, x := range a {
		if !each(x) {
			return false
		}
	}
	return true
}
func descriptor(v any, owned, garage, available bool) bool {
	keys := []string{"id", "label"}
	optional := []string{}
	if owned {
		keys = append(keys, "ownershipId")
		optional = append(optional, "available")
	}
	if garage {
		if owned {
			optional = append(optional, "capacity")
		} else {
			keys = append(keys, "capacity")
		}
	}
	if available {
		keys = append(keys, "available")
	}
	m, ok := fields(v, keys, optional...)
	if !ok || !match(m["id"], propertyID) || !boundedText(m["label"], 256) {
		return false
	}
	if owned && !match(m["ownershipId"], identity) {
		return false
	}
	if cap, exists := m["capacity"]; exists && !number(cap, 1, 16) {
		return false
	}
	if a, exists := m["available"]; exists && !boolean(a) {
		return false
	}
	return true
}

// Only inventory snapshots may name a retired model. The server's tombstone
// is explicit false; catalog rows still require exactly id and label.
func entitlementModel(v any) bool {
	m, ok := fields(v, []string{"id", "label"}, "available")
	if !ok || !match(m["id"], propertyID) || !boundedText(m["label"], 256) {
		return false
	}
	flag, exists := m["available"]
	return !exists || flag == false
}
func propertyState(v any) bool {
	m, ok := fields(v, []string{"revision", "apartment", "garage", "vehicles", "nativeEffects"})
	return ok && number(m["revision"], 0, 9007199254740990) && m["nativeEffects"] == false &&
		(m["apartment"] == nil || descriptor(m["apartment"], true, false, false)) &&
		(m["garage"] == nil || descriptor(m["garage"], true, true, false)) &&
		array(m["vehicles"], 0, 16, func(v any) bool {
			a, ok := fields(v, []string{"vehicleId", "model", "status"})
			return ok && match(a["vehicleId"], identity) && a["status"] == "virtual-entitlement" && entitlementModel(a["model"])
		})
}
func propertyCatalog(v any) bool {
	m, ok := fields(v, []string{"apartments", "garages", "vehicleModels"})
	return ok && array(m["apartments"], 0, 128, func(v any) bool { return descriptor(v, false, false, true) }) &&
		array(m["garages"], 0, 128, func(v any) bool { return descriptor(v, false, true, true) }) &&
		array(m["vehicleModels"], 0, 128, func(v any) bool { return descriptor(v, false, false, false) })
}
func kind(v any) bool { return v == "Taxi" || v == "Cargo" || v == "Race" || v == "CheckpointSprint" }
func coord(v any) bool {
	n, ok := v.(json.Number)
	if !ok {
		return false
	}
	x, e := n.Float64()
	return e == nil && x >= -100000 && x <= 100000
}
func route(v any) bool {
	m, ok := fields(v, []string{"id", "kind", "radiusM", "timeLimitMs", "points", "checkpoints"})
	return ok && match(m["id"], routeID) && kind(m["kind"]) && number(m["radiusM"], 4, 30) && number(m["timeLimitMs"], 30000, 1800000) && number(m["points"], 1, 100000) &&
		array(m["checkpoints"], 2, 16, func(v any) bool { return array(v, 3, 3, coord) })
}
func activityStatus(v any) bool {
	m, ok := fields(v, []string{"active", "lastResult"})
	if !ok {
		return false
	}
	if m["active"] != nil {
		a, ok := fields(m["active"], []string{"runId", "routeId", "kind", "nextCheckpoint", "checkpoints", "remainingMs"})
		if !ok || !match(a["runId"], identity) || !match(a["routeId"], routeID) || !kind(a["kind"]) ||
			!number(a["nextCheckpoint"], 0, 16) || !number(a["checkpoints"], 2, 16) || !number(a["remainingMs"], 0, 1800000) || m["lastResult"] != nil {
			return false
		}
	}
	if m["lastResult"] != nil {
		a, ok := fields(m["lastResult"], []string{"status"})
		if ok {
			switch a["status"] {
			case "sample-gap", "expired", "not-credited", "unsafe-or-stale", "vehicle-or-role-changed",
				"movement-discontinuity", "aborted", "adapter-invalidated", "disconnected":
				return true
			default:
				return false
			}
		}
		a, ok = fields(m["lastResult"], []string{"status", "routeId", "kind", "points", "elapsedMs", "runId"})
		if !ok || a["status"] != "completed" || !match(a["routeId"], routeID) || !match(a["runId"], identity) ||
			!kind(a["kind"]) || !number(a["points"], 1, 100000) || !number(a["elapsedMs"], 0, 1800000) {
			return false
		}
	}
	return true
}
func activityProfile(v any) bool {
	m, ok := fields(v, []string{"points", "completions", "best"})
	return ok && number(m["points"], 0, 204800000) && number(m["completions"], 0, 2048) && array(m["best"], 0, 2048, func(v any) bool {
		a, ok := fields(v, []string{"routeId", "bestMs", "completions"})
		return ok && match(a["routeId"], routeID) && number(a["bestMs"], 0, 1800000) && number(a["completions"], 1, 2048)
	})
}

// The SQLite service preserves every vehicle row. The transport independently
// checks the response's requested garage, new token, revision and capacity;
// launchers also compare their previously read virtual inventory.
func transferGarageResult(v any, request object) bool {
	if !propertyState(v) {
		return false
	}
	prior, ok := request["revision"].(uint64)
	if !ok || prior >= 9007199254740990 {
		return false
	}
	m := v.(object)
	garage, ok := m["garage"].(object)
	if !ok || !number(m["revision"], int64(prior+1), int64(prior+1)) ||
		!match(request["ownershipId"], identity) || !match(request["catalogId"], propertyID) ||
		garage["id"] != request["catalogId"] || garage["ownershipId"] == request["ownershipId"] ||
		garage["available"] == false || !number(garage["capacity"], 1, 16) {
		return false
	}
	capacity, err := garage["capacity"].(json.Number).Int64()
	return err == nil && int64(len(m["vehicles"].([]any))) <= capacity
}

func domainResult(action string, b []byte, payload ...object) ([]byte, bool) {
	d := json.NewDecoder(bytes.NewReader(b))
	d.UseNumber()
	budget := 50000
	v, ok := domainJSON(d, 0, &budget)
	if !ok {
		return nil, false
	}
	if _, err := d.Token(); err != io.EOF {
		return nil, false
	}
	switch action {
	case "properties.view", "properties.claimApartment", "properties.claimGarage", "properties.releaseApartment", "properties.releaseGarage":
		ok = propertyState(v)
	case "properties.transferGarage":
		// Even a success-shaped response must match the committing target
		// and advance the exact request revision, or the receipt is uncertain.
		ok = len(payload) == 1 && transferGarageResult(v, payload[0])
	case "properties.catalog":
		ok = propertyCatalog(v)
	case "activities.list":
		ok = array(v, 0, 128, route)
	case "activities.status", "activities.start", "activities.abort":
		ok = activityStatus(v)
	case "activities.profile":
		ok = activityProfile(v)
	default:
		ok = false
	}
	if !ok {
		return nil, false
	}
	out, err := json.Marshal(v)
	return out, err == nil && len(out) <= domainMaxResponse
}

// A domain operation is serialized with reconnect/seat replacement by the room
// lock and uses precisely the admitted grant. Passive inspection before and
// after dispatch detects revocation/expiry without extending the lease. A
// commit can precede a concurrent logout; no stale response is sent afterward.
// The next valid incarnation must refresh the durable revision.
func (r *room) domainFrame(i int, s *seat, b []byte) []byte {
	r.Lock()
	defer r.Unlock()
	if r.seats[i] != s || s.handle == nil || !s.generationWire || !time.Now().Before(s.deadline) {
		return nil
	}
	if !s.lastDomain.IsZero() && time.Since(s.lastDomain) < domainInterval {
		// A flood gets no issuer calls or response. The seat retains its
		// last attempt timestamp across an explicit reconnect.
		r.detach(s)
		return nil
	}
	s.lastDomain = time.Now()
	if !r.inspect(s) {
		r.detach(s)
		return nil
	}
	action, payload, ok := domainCommand(b)
	if !ok {
		return domainResponse(400, nil)
	}
	if r.domain == nil {
		return domainResponse(503, nil)
	}
	status, out := r.domain.call(s.grant, action, payload)
	// Also compare the exact grant with the service's independently authenticated
	// seat after processing, never authorize from any client field.
	if r.seats[i] != s || s.handle == nil || !time.Now().Before(s.deadline) || !r.inspect(s) {
		r.detach(s)
		return nil
	}
	return domainResponse(status, out)
}
