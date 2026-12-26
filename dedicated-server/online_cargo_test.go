// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func cargoFixture(id uint64, seq, epoch, model, generation uint32) []byte {
	b := make([]byte, cargoProofSize)
	copy(b, "LLJ1UP00")
	b[8] = 1
	if model != 0 {
		b[9] = 1
	}
	binary.BigEndian.PutUint64(b[12:20], id)
	binary.BigEndian.PutUint32(b[20:24], seq)
	binary.BigEndian.PutUint32(b[24:28], epoch)
	binary.BigEndian.PutUint32(b[28:32], model)
	binary.BigEndian.PutUint32(b[32:36], generation)
	return b
}
func TestCargoProofExactEndpointSequenceEpochAndClass(t *testing.T) {
	for _, name := range []string{"mule", "yankee", "boxville"} {
		if _, ok := parseCargoProof(cargoFixture(1, 1, 1, cargoHash(name), 1)); !ok {
			t.Fatal(name)
		}
	}
	for _, name := range []string{"taxi", "benson", "admiral", "pounder"} {
		if _, ok := parseCargoProof(cargoFixture(1, 1, 1, cargoHash(name), 1)); ok {
			t.Fatal("unverified class accepted", name)
		}
	}
	bad := cargoFixture(2, 7, 1, cargoHash("mule"), 1)
	bad[39] = 1
	if _, ok := parseCargoProof(bad); ok {
		t.Fatal("reserved field")
	}
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1001}
	key := addr.String()
	other := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1002}
	guest := other.String()
	peers := map[string]nativePeer{key: {id: 1, address: addr, seq: 7, seen: now}, guest: {id: 2, address: other, seq: 7, seen: now}}
	h := storyHost{id: 1, endpoint: key, epoch: 1, seen: now}
	var m onlineModules
	m.sync(h, peers, now)
	m.mask = modJobs | modCargo
	proof, _ := parseCargoProof(cargoFixture(2, 7, 1, cargoHash("mule"), 1))
	if m.applyCargoProof(h, peers, key, proof, now) {
		t.Fatal("endpoint spoof")
	}
	wrong := proof
	wrong.seq--
	if m.applyCargoProof(h, peers, guest, wrong, now) {
		t.Fatal("sequence spoof")
	}
	wrong = proof
	wrong.epoch++
	if m.applyCargoProof(h, peers, guest, wrong, now) {
		t.Fatal("epoch spoof")
	}
	wrong = proof
	wrong.model = cargoHash("benson")
	if m.applyCargoProof(h, peers, guest, wrong, now) {
		t.Fatal("unknown model")
	}
	p := peers[guest]
	binary.BigEndian.PutUint32(p.data[36:40], jobTaxiModel)
	binary.BigEndian.PutUint64(p.data[40:48], p.id)
	peers[guest] = p
	if m.applyCargoProof(h, peers, guest, proof, now) {
		t.Fatal("legacy taxi spoofed cargo")
	}
	p = peers[guest]
	binary.BigEndian.PutUint32(p.data[36:40], 0)
	binary.BigEndian.PutUint64(p.data[40:48], 0)
	peers[guest] = p
	original := p.data
	if !m.applyCargoProof(h, peers, guest, proof, now) {
		t.Fatal("valid native claim not accepted")
	}
	if peers[guest].data != original {
		t.Fatal("proof modified legacy pose")
	}
	if _, ok := jobCargoSample(peers[guest], m.cargoProofs[guest], now); !ok {
		t.Fatal("matching sample not available")
	}
	if m.applyCargoProof(h, peers, guest, proof, now) {
		t.Fatal("replay accepted")
	}
	if _, ok := jobCargoSample(peers[guest], m.cargoProofs[guest], now.Add(time.Second)); ok {
		t.Fatal("stale proof accepted")
	}
	p = peers[guest]
	p.seq++
	p.seen = now.Add(100 * time.Millisecond)
	peers[guest] = p
	if _, ok := jobCargoSample(p, m.cargoProofs[guest], p.seen); ok {
		t.Fatal("proof used with new pose")
	}
	clear, _ := parseCargoProof(cargoFixture(2, p.seq, 1, 0, 0))
	if !m.applyCargoProof(h, peers, guest, clear, p.seen) {
		t.Fatal("clear ignored")
	}
	if _, ok := jobCargoSample(p, m.cargoProofs[guest], p.seen); ok {
		t.Fatal("cleared proof accepted")
	}
	proof.seq = p.seq
	if m.applyCargoProof(h, peers, guest, proof, p.seen) {
		t.Fatal("cleared seq replay")
	}
	h.active = true
	m.sync(h, peers, p.seen)
	if len(m.cargoProofs) != 0 {
		t.Fatal("mission retained classifier")
	}
}
