// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"bytes"
	"encoding/binary"
	"encoding/json"
	"net"
	"strings"
	"sync/atomic"
	"testing"
	"time"
)

func TestNamedDiscoveryWire(t *testing.T) {
	host := net.IPv4(127, 0, 0, 1)
	q := append([]byte(ndNamedQuery), bytes.Repeat([]byte{0xA5}, 16)...)
	legacy := append([]byte(ndQuery), q[8:]...)
	old := nativeDiscoveryReply(legacy, host, 27890, 2)
	if len(old) != 32 || string(old[:8]) != ndReply || !bytes.Equal(old[8:24], legacy[8:]) ||
		binary.BigEndian.Uint16(old[28:30]) != 27890 || old[30] != 2 || old[31] != 4 {
		t.Fatal("legacy wire changed")
	}
	name := "North Liberty 2"
	b := namedDiscoveryReply(q, host, 27890, 2, name)
	if len(b) != 33+len(name) || string(b[:8]) != ndNamedReply || !bytes.Equal(b[8:32], old[8:32]) || int(b[32]) != len(name) {
		t.Fatal("bad named reply")
	}
	r, ok := parseNamedDiscovered(b, q, host, 9*time.Millisecond)
	if !ok || r.Name != name || r.IP != "127.0.0.1" || r.Port != 27890 || r.Players != 2 || r.Cap != 4 || r.PingMS != 9 {
		t.Fatal(r, ok)
	}
	if _, ok := parseDiscovered(b, legacy, host, 0); ok {
		t.Fatal("named response accepted by legacy decoder")
	}
	if nativeDiscoveryReply(q, host, 27890, 2) != nil || namedDiscoveryReply(legacy, host, 27890, 2, name) != nil {
		t.Fatal("cross-protocol reply")
	}
	for _, bad := range []string{"", "a\x00", "a\nb", "x\ry", "a\tb", "https://a", "a@example.com", "127.0.0.1", "a/b", "<a>", "é", "a\u202eb", " a", "a ", "-a", "a_", strings.Repeat("a", 33)} {
		if validLANName(bad) || namedDiscoveryReply(q, host, 27890, 2, bad) != nil {
			t.Fatalf("accepted %q", bad)
		}
		wire := append(append([]byte(nil), b[:32]...), byte(len(bad)))
		wire = append(wire, bad...)
		if _, ok := parseNamedDiscovered(wire, q, host, 0); ok {
			t.Fatalf("decoded %q", bad)
		}
	}
	for _, good := range []string{"A", "Liberty City", "A-1_B", strings.Repeat("a", 32)} {
		if !validLANName(good) {
			t.Fatalf("rejected %q", good)
		}
	}
	for _, change := range []func([]byte) []byte{
		func(b []byte) []byte { b[8] ^= 1; return b },
		func(b []byte) []byte { b[0] ^= 1; return b },
		func(b []byte) []byte { b[32]++; return b },
		func(b []byte) []byte { b[31]++; return b },
		func(b []byte) []byte { b[30] = 5; return b },
		func(b []byte) []byte { copy(b[24:28], []byte{8, 8, 8, 8}); return b },
		func(b []byte) []byte { b[28] = 0; b[29] = 22; return b },
		func(b []byte) []byte { return b[:33] },
		func(b []byte) []byte { return append(b, 'X') },
		func(b []byte) []byte { return append(b, make([]byte, 256)...) },
	} {
		if _, ok := parseNamedDiscovered(change(append([]byte(nil), b...)), q, host, 0); ok {
			t.Fatal("malformed named response accepted")
		}
	}
	if _, ok := parseNamedDiscovered(b, q, net.IPv4(192, 168, 1, 8), 0); ok {
		t.Fatal("remote loopback endpoint accepted")
	}
	if _, ok := parseNamedDiscovered(b, q, net.IPv4(8, 8, 8, 8), 0); ok {
		t.Fatal("public sender accepted")
	}
}

func openDiscoverySocket(t *testing.T, ip net.IP, port int) *net.UDPConn {
	t.Helper()
	c, err := net.ListenUDP("udp4", &net.UDPAddr{IP: ip, Port: port})
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { c.Close() })
	return c
}

func runDiscoveryScan(t *testing.T, port int) []DiscoveredServer {
	t.Helper()
	c := openDiscoverySocket(t, net.IPv4(127, 0, 0, 1), 0)
	var out bytes.Buffer
	err := scanDiscovered(c, []net.IP{net.IPv4(127, 0, 0, 1)}, port, 200*time.Millisecond, &out)
	if err != nil {
		t.Fatal(err)
	}
	var rows []DiscoveredServer
	if err = json.Unmarshal(out.Bytes(), &rows); err != nil {
		t.Fatal(err)
	}
	for _, r := range rows {
		if r.Name == "" && strings.Contains(out.String(), "\"name\"") {
			t.Fatal("empty names must be omitted")
		}
	}
	return rows
}

func TestNamedDiscoveryRealRelayAndLegacyDiagnosis(t *testing.T) {
	c := openDiscoverySocket(t, net.IPv4(127, 0, 0, 1), 0)
	dp := c.LocalAddr().(*net.UDPAddr).Port
	var count atomic.Int32
	count.Store(2)
	go nativeDiscoveryServeNamed(c, net.IPv4(127, 0, 0, 1), 27890, &count, "North Liberty 2")
	rows := runDiscoveryScan(t, dp)
	if len(rows) != 1 || rows[0].Name != "North Liberty 2" || rows[0].Players != 2 || rows[0].Cap != 4 || rows[0].Port != 27890 {
		t.Fatal(rows)
	}
	// The existing diagnose helper still uses the unmodified LLN3FIND wire.
	if r := probeDiscoveryPort("127.0.0.1", 27890, dp, 500); !r.OK {
		t.Fatal(r)
	}
}

func TestNamedDiscoveryLegacyAndForgedPairing(t *testing.T) {
	for _, mode := range []string{"legacy", "named-only", "other-endpoint", "other-sender", "wrong-nonce", "bad-name", "valid-changed-count", "late-legacy"} {
		t.Run(mode, func(t *testing.T) {
			host := net.IPv4(127, 0, 0, 1)
			c := openDiscoverySocket(t, host, 0)
			dp := c.LocalAddr().(*net.UDPAddr).Port
			other := openDiscoverySocket(t, host, 0)
			go func() {
				var buf [128]byte
				var legacy []byte
				for {
					n, peer, err := c.ReadFromUDP(buf[:])
					if err != nil {
						return
					}
					q := buf[:n]
					if b := nativeDiscoveryReply(q, host, 27890, 1); b != nil {
						switch mode {
						case "named-only":
							continue
						case "late-legacy":
							legacy = b
						default:
							c.WriteToUDP(b, peer)
						}
						continue
					}
					b := namedDiscoveryReply(q, host, 27890, 2, "North Liberty 2")
					if b == nil {
						continue
					}
					switch mode {
					case "legacy":
						continue
					case "other-endpoint":
						binary.BigEndian.PutUint16(b[28:30], 27892)
					case "other-sender":
						other.WriteToUDP(b, peer)
						continue
					case "wrong-nonce":
						b[8] ^= 1
					case "bad-name":
						b[33] = '<'
					}
					c.WriteToUDP(b, peer)
					if mode == "late-legacy" && legacy != nil {
						c.WriteToUDP(legacy, peer)
					}
				}
			}()
			rows := runDiscoveryScan(t, dp)
			if mode == "named-only" {
				if len(rows) != 0 {
					t.Fatal(rows)
				}
				return
			}
			if len(rows) != 1 || rows[0].Players != 1 || rows[0].Port != 27890 {
				t.Fatal(rows)
			}
			want := ""
			if mode == "valid-changed-count" || mode == "late-legacy" {
				want = "North Liberty 2"
			}
			if rows[0].Name != want {
				t.Fatal(rows, want)
			}
		})
	}
}

func TestNamedDiscoveryInvalidCLITitle(t *testing.T) {
	if err := run([]string{"--name", "https://example.com", "--discovery-port", "0"}); err == nil || !strings.Contains(err.Error(), "invalid LAN display title") {
		t.Fatal("invalid title reached relay startup", err)
	}
}
