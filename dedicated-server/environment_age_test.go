// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func TestEnvironmentVerifiedAgePacket(t *testing.T) {
	now := time.Unix(100, 0)
	v := environmentState{id: 7, epoch: 3, seq: 4, present: true, hour: 21, minute: 30, weather: 3, seen: now}
	b := verifiedEnvironmentPacket(v, 65535, now.Add(1234*time.Millisecond))
	if string(b[:8]) != environmentDownVerified || b[24] != 1 || binary.BigEndian.Uint16(b[28:30]) != 1234 || binary.BigEndian.Uint16(b[30:32]) != 65535 {
		t.Fatal("wrong source age/echo")
	}
	for _, at := range []time.Time{now.Add(-time.Millisecond), now.Add(environmentTTL)} {
		b = verifiedEnvironmentPacket(v, 1, at)
		if b[24] != 0 || b[25] != 0 || b[26] != 0 || b[27] != 0 || binary.BigEndian.Uint16(b[28:30]) != 0 || binary.BigEndian.Uint16(b[30:32]) != 1 {
			t.Fatal("expired sample exposed")
		}
	}
	h := storyHost{id: 7, epoch: 3, seen: now}
	syncEnvironment(&v, h, now.Add(environmentTTL))
	if v.present {
		t.Fatal("legacy expiry exceeded source TTL")
	}
}

func TestEnvironmentVerifiedPollActualUDP(t *testing.T) {
	relay, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	port := relay.LocalAddr().(*net.UDPAddr).Port
	if port == 27890 || port == 27891 {
		relay.Close()
		t.Fatal("reserved test port")
	}
	done := make(chan error, 1)
	go func() { done <- nativeServe(relay) }()
	defer func() { relay.Close(); <-done }()
	read := func(c *net.UDPConn, magic string) []byte {
		t.Helper()
		c.SetReadDeadline(time.Now().Add(2 * time.Second))
		var b [1500]byte
		for {
			n, e := c.Read(b[:])
			if e != nil {
				t.Fatal(e)
			}
			if n >= 8 && string(b[:8]) == magic {
				return append([]byte(nil), b[:n]...)
			}
		}
	}
	dial := func(id uint64) *net.UDPConn {
		c, e := net.DialUDP("udp4", nil, relay.LocalAddr().(*net.UDPAddr))
		if e != nil {
			t.Fatal(e)
		}
		t.Cleanup(func() { c.Close() })
		c.Write(sampleNative(id, 1, 1))
		read(c, nativeDown)
		return c
	}
	host, guest := dial(1), dial(2)
	story := make([]byte, storyPacketSize)
	copy(story, "LLS1UP01")
	binary.BigEndian.PutUint64(story[8:16], 1)
	binary.BigEndian.PutUint32(story[17:21], 1)
	host.Write(story)
	state := read(host, "LLS1DN00")
	epoch := binary.BigEndian.Uint32(state[16:20])
	source := environmentState{id: 1, epoch: epoch, seq: 1, present: true, hour: 21, minute: 30, weather: 3}
	host.Write(environmentPacket(source, "LLS4UP00"))
	legacy := read(host, "LLS4DN00")
	if legacy[24] != 1 {
		t.Fatal("old host upload failed")
	}
	time.Sleep(250 * time.Millisecond)
	poll := func(nonce uint32) []byte {
		guest.Write(environmentPacket(environmentState{id: 2, epoch: epoch, seq: nonce}, environmentPollVerified))
		return read(guest, environmentDownVerified)
	}
	b := poll(65535)
	if b[24] != 1 || b[25] != 21 || binary.BigEndian.Uint16(b[28:30]) < 200 || binary.BigEndian.Uint16(b[30:32]) != 65535 {
		t.Fatalf("actual source age/echo %v", b)
	}
	b = poll(1)
	if b[24] != 1 || binary.BigEndian.Uint16(b[30:32]) != 1 {
		t.Fatal("nonce wrap denied")
	}
	guest.Write(environmentPacket(environmentState{id: 2, epoch: epoch}, "LLS4UP00"))
	legacy = read(guest, "LLS4DN00")
	if legacy[24] != 1 || legacy[28] != 0 || legacy[29] != 0 || legacy[30] != 0 || legacy[31] != 0 {
		t.Fatal("old guest contract changed")
	}
	time.Sleep(1300 * time.Millisecond)
	b = poll(2)
	if b[24] != 0 || binary.BigEndian.Uint32(b[20:24]) != 1 || binary.BigEndian.Uint16(b[28:30]) != 0 {
		t.Fatal("expired source replayed")
	}
	source.seq = 2
	host.Write(environmentPacket(source, "LLS4UP00"))
	read(host, "LLS4DN00")
	b = poll(3)
	if b[24] != 1 || binary.BigEndian.Uint32(b[20:24]) != 2 {
		t.Fatal("fresh update did not recover")
	}
}
