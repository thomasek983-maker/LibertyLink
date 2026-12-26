// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"bytes"
	"crypto/rand"
	"encoding/json"
	"io"
	"net"
	"sort"
	"strconv"
	"time"
)

// Additive discovery-only extension to LLN3, never a gameplay packet.
const (
	ndNamedQuery   = "LLN3NAME"
	ndNamedReply   = "LLN3NAMR"
	defaultLANName = "Liberty City"
	maxLANName     = 32
	maxDiscovered  = 256
)

func validLANName(s string) bool {
	if len(s) < 1 || len(s) > maxLANName {
		return false
	}
	alnum := func(c byte) bool { return c >= 'A' && c <= 'Z' || c >= 'a' && c <= 'z' || c >= '0' && c <= '9' }
	if !alnum(s[0]) || !alnum(s[len(s)-1]) {
		return false
	}
	for i := 0; i < len(s); i++ {
		c := s[i]
		if !alnum(c) && c != ' ' && c != '_' && c != '-' {
			return false
		}
	}
	return true
}

func namedDiscoveryReply(q []byte, host net.IP, port, count int, name string) []byte {
	if len(q) != 24 || string(q[:8]) != ndNamedQuery || !validLANName(name) {
		return nil
	}
	legacy := make([]byte, 24)
	copy(legacy, ndQuery)
	copy(legacy[8:], q[8:])
	b := nativeDiscoveryReply(legacy, host, port, count)
	if b == nil {
		return nil
	}
	copy(b, ndNamedReply)
	return append(append(b, byte(len(name))), name...)
}

func parseNamedDiscovered(b, q []byte, peer net.IP, elapsed time.Duration) (DiscoveredServer, bool) {
	if len(q) != 24 || string(q[:8]) != ndNamedQuery ||
		len(b) < 34 || len(b) > 33+maxLANName || string(b[:8]) != ndNamedReply ||
		!bytes.Equal(b[8:24], q[8:24]) || int(b[32]) != len(b)-33 {
		return DiscoveredServer{}, false
	}
	name := string(b[33:])
	if !validLANName(name) {
		return DiscoveredServer{}, false
	}
	row, ok := parseDiscoveryEndpoint(b, peer, elapsed)
	if !ok {
		return DiscoveredServer{}, false
	}
	row.Name = name
	return row, true
}

type namedDiscoveryKey struct{ endpoint, responder string }
type discoveryRow struct {
	row       DiscoveredServer
	responder string
}

// The old nonce reply creates the sole row and determines endpoint, players,
// cap and ping. A distinct valid named response from the same sender for the
// same advertised endpoint can add only the display title. Keep bounded state.
func scanDiscovered(c *net.UDPConn, targets []net.IP, port int, timeout time.Duration, output io.Writer) error {
	legacy, named := make([]byte, 24), make([]byte, 24)
	copy(legacy, ndQuery)
	copy(named, ndNamedQuery)
	if _, err := rand.Read(legacy[8:]); err != nil {
		return err
	}
	if _, err := rand.Read(named[8:]); err != nil {
		return err
	}
	send := func(q []byte) {
		sent := map[string]bool{}
		for _, ip := range targets {
			if sent[ip.String()] {
				continue
			}
			sent[ip.String()] = true
			_, _ = c.WriteToUDP(q, &net.UDPAddr{IP: ip, Port: port})
		}
	}
	start := time.Now()
	deadline := start.Add(timeout)
	// Existing relays throttle replies globally for 20ms. Read old replies
	// immediately, then send the new query after a minimum 40ms gap.
	send(legacy)
	next := time.Now().Add(40 * time.Millisecond)
	found := map[string]discoveryRow{}
	names := map[namedDiscoveryKey]string{}
	var buf [128]byte // greater than exact maximum reply, so truncation cannot be valid
	namedSent := false
	for {
		if !namedSent && !time.Now().Before(next) {
			if !time.Now().Before(deadline) {
				break
			}
			send(named)
			namedSent = true
		}
		readUntil := deadline
		if !namedSent {
			readUntil = next
		}
		if err := c.SetReadDeadline(readUntil); err != nil {
			return err
		}
		n, peer, err := c.ReadFromUDP(buf[:])
		if err != nil {
			if ne, ok := err.(net.Error); ok && ne.Timeout() {
				if !namedSent && time.Now().Before(deadline) {
					continue
				}
				break
			}
			return err
		}
		if !time.Now().Before(deadline) {
			break
		}
		if peer.Port != port {
			continue
		}
		elapsed := time.Since(start)
		responder := peer.String()
		if row, ok := parseDiscovered(buf[:n], legacy, peer.IP, elapsed); ok {
			endpoint := net.JoinHostPort(row.IP, strconv.Itoa(row.Port))
			if _, exists := found[endpoint]; !exists && len(found) < maxDiscovered {
				found[endpoint] = discoveryRow{row, responder}
			}
		} else if namedSent {
			if row, ok := parseNamedDiscovered(buf[:n], named, peer.IP, elapsed); ok {
				key := namedDiscoveryKey{net.JoinHostPort(row.IP, strconv.Itoa(row.Port)), responder}
				if _, exists := names[key]; !exists && len(names) < maxDiscovered {
					names[key] = row.Name
				}
			}
		}
	}
	out := []DiscoveredServer{}
	for endpoint, f := range found {
		row := f.row
		row.Name = names[namedDiscoveryKey{endpoint, f.responder}]
		out = append(out, row)
	}
	sort.Slice(out, func(i, j int) bool {
		if out[i].PingMS != out[j].PingMS {
			return out[i].PingMS < out[j].PingMS
		}
		if out[i].IP != out[j].IP {
			return out[i].IP < out[j].IP
		}
		return out[i].Port < out[j].Port
	})
	return json.NewEncoder(output).Encode(out)
}
