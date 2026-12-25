// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"libertylink/dedicated-server/jobs"
	"math"
	"net"
	"testing"
	"time"
)

func TestOnlineJobsHostRouteTaxiOnlyAndExpiry(t *testing.T) {
	now := time.Now()
	a, b := "127.0.0.1:1001", "127.0.0.1:1002"
	pa := nativePeer{id: 1, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1001}, seen: now}
	pb := nativePeer{id: 2, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1002}, seen: now}
	peers := map[string]nativePeer{a: pa, b: pb}
	h := storyHost{id: 1, endpoint: a, epoch: 1, seen: now}
	var m onlineModules
	run := func(key string, action byte, mask uint16) {
		now = now.Add(100 * time.Millisecond)
		h.seen = now
		for k, p := range peers {
			p.seen = now
			peers[k] = p
		}
		c := m.clients[key]
		raw := modSample(peers[key].id, c.seq+1, h.epoch, action, mask, 0)
		r, ok := parseModRequest(raw)
		if !ok {
			t.Fatal("request fixture invalid")
		}
		if !m.apply(h, peers, key, r, now) {
			t.Fatal("request rejected")
		}
	}
	pose := func(k string, x float32, model uint32) {
		p := peers[k]
		binary.BigEndian.PutUint32(p.data[20:24], math.Float32bits(x))
		binary.BigEndian.PutUint32(p.data[36:40], model)
		binary.BigEndian.PutUint64(p.data[40:48], p.id)
		binary.BigEndian.PutUint32(p.data[48:52], 0)
		p.seq++
		p.seen = now
		peers[k] = p
	}
	run(a, modConfigure, modJobs)
	pose(a, 0, 1)
	pose(b, 100, 8)
	run(b, modJobPoint, 0)
	if len(m.jobRoute) != 0 {
		t.Fatal("guest wrote host route")
	}
	run(a, modJobPoint, 0)
	pose(a, 10, 1)
	run(a, modJobPoint, 0)
	if len(m.jobRoute) != 1 {
		t.Fatal("overlapping route")
	}
	pose(a, 100, 1)
	run(a, modJobPoint, 0)
	if len(m.jobRoute) != 2 {
		t.Fatal("route not captured")
	}
	run(a, modStartJob, 0)
	if m.job == nil || m.job.snapshot().State != jobs.StateOffered {
		t.Fatal("offer absent")
	}
	pose(b, 0, 1)
	run(b, modAcceptJob, 0)
	if m.job.snapshot().State != jobs.StateOffered {
		t.Fatal("wrong model accepted")
	}
	pose(b, 0, 8)
	run(b, modAcceptJob, 0)
	if m.job.snapshot().State != jobs.StateToDestination {
		t.Fatal("taxi no pickup")
	}
	run(a, modCompleteJob, 0)
	if m.job.snapshot().State != jobs.StateToDestination {
		t.Fatal("non-driver completed")
	}
	now = now.Add(3 * time.Second)
	h.seen = now
	pose(a, 100, 1)
	m.sync(h, peers, now)
	if m.job == nil || m.job.snapshot().State != jobs.StateAborted || m.job.snapshot().Score.Total != 0 {
		t.Fatal("stale driver scored")
	}
	run(a, modStop, 0)
	run(a, modStartJob, 0)
	now = now.Add(jobOfferTTL + time.Millisecond)
	h.seen = now
	for k, p := range peers {
		p.seen = now
		peers[k] = p
	}
	for k, c := range m.clients {
		c.seen = now
		m.clients[k] = c
	}
	m.sync(h, peers, now)
	if m.job == nil || m.job.snapshot().State != jobs.StateExpired {
		t.Fatal("offer not expired")
	}
	h.active = true
	m.sync(h, peers, now)
	if m.job != nil || len(m.jobRoute) != 0 {
		t.Fatal("story retained job/draft")
	}
}
