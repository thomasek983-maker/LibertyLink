package main

import (
	"encoding/binary"
	"math"
	"net"
	"testing"
	"time"
)

func modSample(id uint64, seq, epoch uint32, action byte, mask uint16, laps byte, points ...modPoint) []byte {
	b := make([]byte, modPacket)
	copy(b, "LLM1UP00")
	b[8] = modVersion
	b[9] = action
	binary.BigEndian.PutUint16(b[10:12], mask)
	binary.BigEndian.PutUint64(b[12:20], id)
	binary.BigEndian.PutUint32(b[20:24], seq)
	binary.BigEndian.PutUint32(b[24:28], epoch)
	b[28], b[29] = laps, byte(len(points))
	for i, p := range points {
		for j, v := range []float32{p.x, p.y, p.z} {
			binary.BigEndian.PutUint32(b[32+i*12+j*4:], math.Float32bits(v))
		}
	}
	return b
}
func TestOnlineModuleWireStrict(t *testing.T) {
	good := modSample(1, 1, 1, modStart, 0, 2, modPoint{0, 0, 0}, modPoint{100, 0, 0})
	if r, ok := parseModRequest(good); !ok || len(r.points) != 2 {
		t.Fatal("valid start")
	}
	for _, bad := range [][]byte{good[:127], modSample(1, 1, 1, modStart, 0, 4, modPoint{}, modPoint{100, 0, 0}), modSample(1, 1, 1, modStart, 0, 1, modPoint{}, modPoint{1, 1, 0}), modSample(1, 1, 1, modStart, 0, 1, modPoint{}, modPoint{float32(math.NaN()), 0, 0}), modSample(1, 1, 1, modConfigure, 0x8000, 0), modSample(1, 0, 1, modPoll, 0, 0)} {
		if _, ok := parseModRequest(bad); ok {
			t.Fatal("invalid request accepted")
		}
	}
	bad := append([]byte(nil), good...)
	bad[8] = 2
	if _, ok := parseModRequest(bad); ok {
		t.Fatal("incompatible version")
	}
	bad = append([]byte(nil), good...)
	bad[127] = 1
	if _, ok := parseModRequest(bad); ok {
		t.Fatal("nonzero reserved")
	}
}
func TestOnlineModuleAuthorityRaceAndStoryIsolation(t *testing.T) {
	now := time.Now()
	addr := func(port int) *net.UDPAddr { return &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: port} }
	a, b := addr(1001).String(), addr(1002).String()
	peers := map[string]nativePeer{a: {id: 1, address: addr(1001), seen: now}, b: {id: 2, address: addr(1002), seen: now}}
	h := storyHost{id: 1, endpoint: a, epoch: 1, seen: now}
	var m onlineModules
	run := func(key string, raw []byte) bool {
		t.Helper()
		now = now.Add(100 * time.Millisecond)
		h.seen = now
		for k, p := range peers {
			p.seen = now
			peers[k] = p
		}
		q, ok := parseModRequest(raw)
		if !ok {
			t.Fatal("invalid fixture")
		}
		return m.apply(h, peers, key, q, now)
	}
	if run(a, modSample(2, 1, 1, modConfigure, modSupported, 0)) {
		t.Fatal("spoof accepted")
	}
	run(b, modSample(2, 1, 1, modConfigure, modSupported, 0))
	if m.mask != 0 {
		t.Fatal("guest configured")
	}
	run(a, modSample(1, 1, 1, modConfigure, modSupported, 0))
	if m.mask != modSupported {
		t.Fatal("host config failed")
	}
	if run(a, modSample(1, 1, 1, modConfigure, 0, 0)) {
		t.Fatal("replay accepted")
	}
	w := hostWaypoint{id: 1, present: true, x: 42, seen: now}
	p := m.packet(b, now, w)
	if p[44] != 2 || math.Float32frombits(binary.BigEndian.Uint32(p[48:52])) != 42 {
		t.Fatal("host GPS")
	}
	run(a, modSample(1, 2, 1, modJoin, 0, 0))
	points := []modPoint{{0, 0, 0}, {100, 0, 0}}
	run(a, modSample(1, 3, 1, modStart, 0, 1, points...))
	if !m.start.IsZero() {
		t.Fatal("solo race")
	}
	run(b, modSample(2, 2, 1, modJoin, 0, 0))
	run(b, modSample(2, 3, 1, modStart, 0, 1, points...))
	if !m.start.IsZero() {
		t.Fatal("guest starts")
	}
	run(a, modSample(1, 4, 1, modStart, 0, 1, points...))
	if m.start.IsZero() {
		t.Fatal("host start")
	}
	pose := func(key string, x float32, driver bool) {
		t.Helper()
		q := peers[key]
		d := sampleNative(q.id, 1, x)
		if driver {
			binary.BigEndian.PutUint32(d[36:40], 1)
			binary.BigEndian.PutUint64(d[40:48], q.id)
		}
		copy(q.data[:], d)
		now = now.Add(100 * time.Millisecond)
		m.pose(key, q, now)
	}
	pose(b, 100, true)
	pose(b, 0, false)
	if m.clients[b].checkpoint != 0 {
		t.Fatal("wrong checkpoint or on foot")
	}
	pose(b, 0, true)
	if m.clients[b].checkpoint != 1 {
		t.Fatal("checkpoint")
	}
	pose(b, 0, true)
	if m.clients[b].lap != 0 {
		t.Fatal("duplicate checkpoint")
	}
	pose(b, 100, true)
	if m.clients[b].finish <= 0 {
		t.Fatal("finish")
	}
	p = m.packet(b, now, w)
	if p[34] != 1 || binary.BigEndian.Uint32(p[36:40]) == 0 || p[45] != 2 {
		t.Fatal("standings")
	}
	h.active = true
	h.epoch = 2
	m.sync(h, peers, now)
	if !m.start.IsZero() || m.mask != 0 || m.clients[b].joined || m.clients[b].finish != 0 {
		t.Fatal("mission must clean up")
	}
	h.active = false
	h.epoch = 3
	run(a, modSample(1, 5, 1, modConfigure, modSupported, 0))
	if m.mask != 0 {
		t.Fatal("old epoch reopened")
	}
}
func TestOnlineModuleActualRelay(t *testing.T) {
	server, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- nativeServe(server) }()
	t.Cleanup(func() { server.Close(); <-done })
	dial := func() *net.UDPConn {
		c, e := net.DialUDP("udp4", nil, server.LocalAddr().(*net.UDPAddr))
		if e != nil {
			t.Fatal(e)
		}
		t.Cleanup(func() { c.Close() })
		return c
	}
	host, guest := dial(), dial()
	write := func(c *net.UDPConn, b []byte) {
		t.Helper()
		if _, e := c.Write(b); e != nil {
			t.Fatal(e)
		}
	}
	read := func(c *net.UDPConn, magic string) []byte {
		t.Helper()
		c.SetReadDeadline(time.Now().Add(2 * time.Second))
		for {
			var b [1200]byte
			n, e := c.Read(b[:])
			if e != nil {
				t.Fatal(e)
			}
			if n >= 8 && string(b[:8]) == magic {
				return b[:n]
			}
		}
	}
	write(host, sampleNative(1, 1, 0))
	read(host, nativeDown)
	write(guest, sampleNative(2, 1, 0))
	read(guest, nativeDown)
	story := make([]byte, storyPacketSize)
	copy(story, "LLS1UP01")
	binary.BigEndian.PutUint64(story[8:16], 1)
	binary.BigEndian.PutUint32(story[17:21], 1)
	write(host, story)
	state := read(host, "LLS1DN00")
	epoch := binary.BigEndian.Uint32(state[16:20])
	send := func(c *net.UDPConn, p []byte) []byte {
		t.Helper()
		time.Sleep(90 * time.Millisecond)
		write(c, p)
		return read(c, "LLM1DN00")
	}
	send(host, modSample(1, 1, epoch, modConfigure, modSupported, 0))
	send(host, modSample(1, 2, epoch, modJoin, 0, 0))
	send(guest, modSample(2, 1, epoch, modJoin, 0, 0))
	start := send(host, modSample(1, 3, epoch, modStart, 0, 1, modPoint{}, modPoint{100, 0, 0}))
	if start[9] != 1 {
		t.Fatal("no real start")
	}
	drive := func(x float32, seq uint32) {
		p := sampleNative(2, seq, x)
		binary.BigEndian.PutUint32(p[36:40], 1)
		binary.BigEndian.PutUint64(p[40:48], 2)
		write(guest, p)
		read(guest, nativeDown)
		time.Sleep(20 * time.Millisecond)
	}
	drive(0, 2)
	drive(100, 3)
	result := send(guest, modSample(2, 2, epoch, modPoll, 0, 0))
	if binary.BigEndian.Uint32(result[36:40]) == 0 {
		t.Fatal("missing real finish")
	}
	story[16] = 1
	binary.BigEndian.PutUint32(story[17:21], 2)
	write(host, story)
	read(host, "LLS1DN00")
	result = send(guest, modSample(2, 3, epoch, modPoll, 0, 0))
	if result[9] != 0 || result[32] != 0 || binary.BigEndian.Uint16(result[12:14]) != 0 {
		t.Fatal("story isolation")
	}
}

func TestOnlineModuleExpiredMembershipClearsProgress(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1000}
	key := addr.String()
	h := storyHost{id: 1, endpoint: key, epoch: 1, seen: now}
	m := onlineModules{host: 1, epoch: 1, mask: modParty | modRace, start: now.Add(-4 * time.Second), points: []modPoint{{}, {100, 0, 0}}, laps: 1, clients: map[string]modClient{key: {id: 1, seq: 7, seen: now.Add(-4 * time.Second), joined: true, lap: 1, finish: time.Second}}}
	peers := map[string]nativePeer{key: {id: 1, address: addr, seen: now}}
	m.sync(h, peers, now)
	c := m.clients[key]
	if c.joined || c.lap != 0 || c.checkpoint != 0 || c.finish != 0 || c.seq != 7 {
		t.Fatalf("expired enrollment: %+v", c)
	}
	if m.apply(h, peers, key, modRequest{id: 1, seq: 7, action: modPoll}, now) {
		t.Fatal("expired membership accepted replay")
	}
}
