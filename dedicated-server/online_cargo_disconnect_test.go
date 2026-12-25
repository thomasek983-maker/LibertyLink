// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"net"
	"testing"
	"time"

	"libertylink/dedicated-server/jobs"
)

func TestCargoDriverDisconnectClearsProofAndAborts(t *testing.T) {
	now := time.Now()
	hostAddr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1001}
	guestAddr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1002}
	a, b := hostAddr.String(), guestAddr.String()
	pa := nativePeer{id: 1, address: hostAddr, seq: 4, seen: now}
	pb := nativePeer{id: 2, address: guestAddr, seq: 7, seen: now}
	peers := map[string]nativePeer{a: pa, b: pb}
	h := storyHost{id: 1, endpoint: a, epoch: 1, seen: now}
	var m onlineModules
	m.sync(h, peers, now)
	m.mask = modJobs | modCargo
	j, ok := newOnlineJob(a, pa, []modPoint{{0, 0, 0}, {100, 0, 0}}, 1, jobs.KindCargo, now)
	if !ok {
		t.Fatal("cargo offer")
	}
	m.job = j
	m.start = now
	q, ok := parseCargoProof(cargoFixture(2, 7, 1, cargoHash("yankee"), 1))
	if !ok || !m.applyCargoProof(h, peers, b, q, now) {
		t.Fatal("valid cargo proof")
	}
	if !m.job.command(b, pb, m.cargoProofs[b], modAcceptJob, now) || !m.job.snapshot().State.Active() {
		t.Fatal("valid cargo accepted")
	}
	delete(peers, b)
	m.sync(h, peers, now.Add(time.Millisecond))
	if _, ok := m.cargoProofs[b]; ok {
		t.Fatal("disconnected proof retained")
	}
	if m.job == nil || m.job.snapshot().State != jobs.StateAborted || m.job.snapshot().Score.Total != 0 {
		t.Fatal("disconnected cargo scored")
	}
}
