// SPDX-License-Identifier: GPL-3.0-only
package chaos

import (
	"errors"
	"math"
	"net"
	"testing"
	"time"
)

func TestProxyHardSafetyBounds(t *testing.T) {
	base := ProxyConfig{RelayAddr: "127.0.0.1:12345", ClientListenAddrs: []string{"127.0.0.1:12346"}}
	for _, tc := range []struct {
		name string
		mut  func(*ProxyConfig)
	}{
		{"nan loss", func(c *ProxyConfig) { c.Engine.LossProbability = math.NaN() }},
		{"nan duplicate", func(c *ProxyConfig) { c.Engine.DuplicateProbability = math.NaN() }},
		{"unbounded queue", func(c *ProxyConfig) { c.Engine.MaxQueue = MaxProxyQueue + 1 }},
		{"unbounded bytes", func(c *ProxyConfig) { c.Engine.MaxQueue = MaxProxyQueue; c.Engine.MaxPacketBytes = MaxProxyPacketBytes }},
		{"long delay", func(c *ProxyConfig) { c.Engine.MaxDelay = 6 * time.Second }},
		{"long jitter", func(c *ProxyConfig) { c.Engine.Jitter = 6 * time.Second }},
		{"long hold", func(c *ProxyConfig) { c.Engine.ReorderHold = 6 * time.Second }},
		{"long lifetime", func(c *ProxyConfig) { c.MaxDuration = MaxProxyDuration + time.Second }},
		{"long poll", func(c *ProxyConfig) { c.PollInterval = time.Second }},
		{"self relay", func(c *ProxyConfig) { c.ClientListenAddrs = []string{c.RelayAddr} }},
	} {
		t.Run(tc.name, func(t *testing.T) {
			cfg := base
			tc.mut(&cfg)
			if _, err := NewProxy(cfg); err == nil {
				t.Fatal("unsafe config accepted")
			}
		})
	}
	p, err := NewProxy(base)
	if err != nil {
		t.Fatal(err)
	}
	if err = p.Close(); err != nil {
		t.Fatal(err)
	}
	if err = p.Start(); !errors.Is(err, ErrClosed) {
		t.Fatal("closed proxy could start", err)
	}
}
func TestProxyPinsLocalTestSourceAndAutoCloses(t *testing.T) {
	// Unlike portable original tests, this required local negative/positive
	// fixture must actually exercise loopback rather than silently skip.
	relay, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	defer relay.Close()
	go func() {
		buf := make([]byte, 64)
		for {
			n, src, err := relay.ReadFromUDP(buf)
			if err != nil {
				return
			}
			_, _ = relay.WriteToUDP(buf[:n], src)
		}
	}()
	p, err := NewProxy(ProxyConfig{RelayAddr: relay.LocalAddr().String(), ClientListenAddrs: []string{"127.0.0.1:0"}, AllowEphemeralPorts: true, MaxDuration: 2 * time.Second})
	if err != nil {
		t.Fatal(err)
	}
	if err = p.Start(); err != nil {
		t.Fatal(err)
	}
	defer p.Close()
	dst, err := p.ClientAddr(0)
	if err != nil {
		t.Fatal(err)
	}
	one, err := net.DialUDP("udp", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)}, dst)
	if err != nil {
		t.Fatal(err)
	}
	defer one.Close()
	two, err := net.DialUDP("udp", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)}, dst)
	if err != nil {
		t.Fatal(err)
	}
	defer two.Close()
	echo := func(c *net.UDPConn) {
		t.Helper()
		_, err := c.Write([]byte{7})
		if err != nil {
			t.Fatal(err)
		}
		_ = c.SetReadDeadline(time.Now().Add(500 * time.Millisecond))
		buf := make([]byte, 4)
		n, err := c.Read(buf)
		if err != nil || n != 1 || buf[0] != 7 {
			t.Fatal("test loopback echo missing")
		}
	}
	echo(one)
	_, _ = two.Write([]byte{8})
	_ = two.SetReadDeadline(time.Now().Add(200 * time.Millisecond))
	if _, err = two.Read(make([]byte, 8)); err == nil {
		t.Fatal("second source was forwarded")
	}
	_, stats := p.Stats()
	if stats.DroppedForeignSource != 1 {
		t.Fatal("foreign source not counted", stats)
	}
	echo(one)
	deadline := time.Now().Add(3 * time.Second)
	for time.Now().Before(deadline) {
		if _, err = p.ClientAddr(0); err != nil {
			return
		}
		time.Sleep(10 * time.Millisecond)
	}
	t.Fatal("proxy did not auto-close")
}
