// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"io"
	"libertylink/community-transport/actorregistry"
	"net/http"
	"reflect"
	"regexp"
	"time"
)

type object = map[string]any
type grant struct{ account, profile, binding string }
type verifier struct {
	url, key string
	client   *http.Client
}

var opaque = regexp.MustCompile("^[A-Za-z0-9_-]{43}$")
var identity = regexp.MustCompile("^[0-9a-f]{32}$")

func scope() object {
	return object{"version": json.Number("1"), "server": "official-community", "context": "Community", "mode": "Freeroam"}
}
func (g grant) fields() object {
	m := scope()
	m["accountId"] = g.account
	m["binding"] = g.binding
	return m
}
func (g grant) expected() object {
	m := g.fields()
	m["profile"] = g.profile
	m["saveKey"] = "community/v1/" + g.profile + "/world"
	m["leaseMs"] = json.Number("90000")
	m["permissions"] = object{"lanHost": false, "trainer": false, "op": false, "campaign": false, "admin": false}
	return m
}

// Accept only objects and scalar leaves. Do not let duplicate fields mask rights.
func decode(d *json.Decoder, depth int) (object, bool) {
	t, e := d.Token()
	if e != nil || t != json.Delim('{') || depth > 1 {
		return nil, false
	}
	m := object{}
	for d.More() {
		k, e := d.Token()
		key, ok := k.(string)
		if !ok || e != nil {
			return nil, false
		}
		if _, dup := m[key]; dup {
			return nil, false
		}
		if key == "permissions" {
			v, ok := decode(d, depth+1)
			if !ok {
				return nil, false
			}
			m[key] = v
		} else {
			v, e := d.Token()
			if _, nested := v.(json.Delim); nested || e != nil {
				return nil, false
			}
			m[key] = v
		}
	}
	t, e = d.Token()
	return m, e == nil && t == json.Delim('}')
}
func (v verifier) call(action string, body object) (object, bool) {
	return v.callContext(context.Background(), action, body)
}
func (v verifier) callContext(ctx context.Context, action string, body object) (object, bool) {
	data, _ := json.Marshal(body)
	req, err := http.NewRequestWithContext(ctx, "POST", v.url+"/internal/v1/"+action, bytes.NewReader(data))
	if err != nil {
		return nil, false
	}
	req.Header.Set("Content-Type", "application/json")
	req.Header.Set("Authorization", "Bearer "+v.key)
	req.Header.Set("X-Real-IP", "127.0.0.1")
	res, err := v.client.Do(req)
	if err != nil {
		return nil, false
	}
	defer res.Body.Close()
	if res.StatusCode != 200 {
		return nil, false
	}
	buf, e := io.ReadAll(io.LimitReader(res.Body, 2049))
	if e != nil || len(buf) > 2048 {
		return nil, false
	}
	d := json.NewDecoder(bytes.NewReader(buf))
	d.UseNumber()
	m, ok := decode(d, 0)
	_, e = d.Token()
	return m, ok && e == io.EOF
}
func newVerifier(url, key string) verifier {
	return verifier{url, key, &http.Client{Transport: &http.Transport{DisableCompression: true}, Timeout: time.Second, CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }}}
}
func validate(m object) (grant, bool) {
	a, _ := m["accountId"].(string)
	p, _ := m["profile"].(string)
	b, _ := m["binding"].(string)
	g := grant{a, p, b}
	return g, identity.MatchString(a) && identity.MatchString(p) && opaque.MatchString(b) && reflect.DeepEqual(g.expected(), m)
}

func (g grant) registryGrant() actorregistry.Grant {
	return actorregistry.Grant{Version: 1, Server: "official-community", Context: "Community", Mode: "Freeroam",
		AccountID: g.account, Profile: g.profile, Binding: g.binding, SaveKey: "community/v1/" + g.profile + "/world", LeaseMs: 90000}
}
func (v verifier) registryVerifier(action string) actorregistry.VerifyCurrent {
	return func(ctx context.Context, s actorregistry.ActorScope) (actorregistry.Grant, error) {
		data := scope()
		data["accountId"] = s.AccountID
		data["binding"] = s.Binding
		m, ok := v.callContext(ctx, action, data)
		g, valid := validate(m)
		if !ok || !valid || g.account != s.AccountID || g.binding != s.Binding {
			return actorregistry.Grant{}, errors.New("issuer grant refused")
		}
		return g.registryGrant(), nil
	}
}
