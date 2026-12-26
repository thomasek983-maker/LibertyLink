// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func TestRelayIncarnationReceiptActualUDP(t *testing.T) {
	relay, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- nativeServe(relay) }()
	t.Cleanup(func() { relay.Close(); <-done })
	conn, err := net.DialUDP("udp4", nil, relay.LocalAddr().(*net.UDPAddr))
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()
	const id = uint64(317)
	story := func(magic string, who uint64, seq uint32) []byte {
		b := make([]byte, storyPacketSize)
		copy(b, magic)
		binary.BigEndian.PutUint64(b[8:16], who)
		binary.BigEndian.PutUint32(b[17:21], seq)
		return b
	}
	write := func(b []byte) {
		t.Helper()
		if _, err := conn.Write(b); err != nil {
			t.Fatal(err)
		}
	}
	readMagic := func(magic string, timeout time.Duration) []byte {
		t.Helper()
		conn.SetReadDeadline(time.Now().Add(timeout))
		var buf [1200]byte
		for {
			n, err := conn.Read(buf[:])
			if err != nil {
				if ne, ok := err.(net.Error); ok && ne.Timeout() {
					return nil
				}
				t.Fatal(err)
			}
			if n >= 8 && string(buf[:8]) == magic {
				return append([]byte(nil), buf[:n]...)
			}
		}
	}
	// Not even a receipt is returned to an unregistered or impersonated ID.
	write(story("LLS1UP01", id, 7))
	if readMagic("LLR1DN00", 100*time.Millisecond) != nil {
		t.Fatal("unregistered receipt")
	}
	write(sampleNative(id, 1, 0))
	if readMagic(nativeDown, time.Second) == nil {
		t.Fatal("pose not registered")
	}
	write(story("LLS1UP01", id+1, 7))
	if readMagic("LLR1DN00", 100*time.Millisecond) != nil {
		t.Fatal("wrong recipient receipt")
	}
	// A legacy poll retains the existing 24-byte response and no new receipt.
	write(story("LLS1UP00", id, 0))
	if r := readMagic("LLS1DN00", time.Second); len(r) != storyPacketSize {
		t.Fatal("legacy story response missing")
	}
	if readMagic("LLR1DN00", 100*time.Millisecond) != nil {
		t.Fatal("legacy poll got receipt")
	}
	var boot uint64
	for _, seq := range []uint32{0xffffffff, 0, 1} {
		write(story("LLS1UP01", id, seq))
		r := readMagic("LLR1DN00", time.Second)
		if len(r) != relayIncarnationSize || binary.BigEndian.Uint64(r[8:16]) != id || binary.BigEndian.Uint32(r[16:20]) != seq || binary.BigEndian.Uint32(r[28:32]) != 0 {
			t.Fatalf("bad receipt: %x", r)
		}
		nonce := binary.BigEndian.Uint64(r[20:28])
		if nonce == 0 || boot != 0 && nonce != boot {
			t.Fatal("serving lifetime changed within same relay")
		}
		boot = nonce
		if state := readMagic("LLS1DN00", time.Second); len(state) != storyPacketSize || binary.BigEndian.Uint64(state[8:16]) != id {
			t.Fatal("existing story response missing")
		}
	}
}
