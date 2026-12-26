// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"context"
	"net"
	"os"
	"os/exec"
	"sync/atomic"
	"testing"
	"time"
)

// Explicit cross-language probe, never the production wildcard discovery
// listen. The C++ Browser sends only loopback datagrams to port 27891.
func TestNativeF10DiscoveryFixture(t *testing.T) {
	probe := os.Getenv("LL_NATIVE_F10_DISCOVERY_PROBE")
	if probe == "" {
		t.Skip("set LL_NATIVE_F10_DISCOVERY_PROBE to the compiled C++ fixture")
	}
	for _, mode := range []struct {
		name, expected string
	}{
		{"legacy", "--unnamed"},
		{"default", defaultLANName},
		{"named", "North Liberty 2"},
	} {
		t.Run(mode.name, func(t *testing.T) {
			loopback := net.IPv4(127, 0, 0, 1)
			socket, err := net.ListenUDP("udp4", &net.UDPAddr{IP: loopback, Port: nativeDiscoveryPort})
			if err != nil {
				t.Fatal(err)
			}
			done := make(chan struct{})
			defer func() {
				socket.Close()
				<-done
			}()
			var count atomic.Int32
			count.Store(2)
			go func() {
				defer close(done)
				if mode.name != "legacy" {
					// Actual current relay discovery server, on a loopback socket.
					nativeDiscoveryServeNamed(socket, loopback, 37990, &count, mode.expected)
					return
				}
				// The unchanged old reply path, deliberately ignoring the
				// optional extension query exactly as a legacy relay does.
				var buf [128]byte
				for {
					n, peer, err := socket.ReadFromUDP(buf[:])
					if err != nil {
						return
					}
					if !peer.IP.IsLoopback() {
						continue
					}
					if packet := nativeDiscoveryReply(buf[:n], loopback, 37990, int(count.Load())); packet != nil {
						_, _ = socket.WriteToUDP(packet, peer)
					}
				}
			}()
			ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
			defer cancel()
			output, err := exec.CommandContext(ctx, probe, mode.expected).CombinedOutput()
			if err != nil {
				t.Fatalf("native Browser failed: %v\n%s", err, output)
			}
			t.Log(string(output))
		})
	}
}
