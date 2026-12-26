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
	if r, ok := parseModRequest(modSample(1, 1, 1, modStartTrial, 0, 1, modPoint{}, modPoint{100, 0, 0})); !ok || r.action != modStartTrial {
		t.Fatal("valid solo trial")
	}
	if _, ok := parseModRequest(modSample(1, 1, 1, modStartTrial, 0, 1, modPoint{}, modPoint{1, 0, 0})); ok {
		t.Fatal("bad trial course")
	}
	for _, bad := range [][]byte{good[:127], modSample(1, 1, 1, modStart, 0, 4, modPoint{}, modPoint{100, 0, 0}), modSample(1, 1, 1, modStart, 0, 1, modPoint{}, modPoint{1, 1, 0}), modSample(1, 1, 1, modStart, 0, 1, modPoint{}, modPoint{float32(math.NaN()), 0, 0}), modSample(1, 1, 1, modConfigure, 0x8000, 0), modSample(1, 0, 1, modPoll, 0, 0)} {
		if _, ok := parseModRequest(bad); ok {
			t.Fatal("invalid request accepted")
		}
	}
	bad := append([]byte(nil), good...)
	bad[8] = 1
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

func TestOnlineTimeTrialAuthorityAndCleanup(t *testing.T) {
	now := time.Now()
	addr := func(port int) *net.UDPAddr { return &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: port} }
	a, b := addr(18001).String(), addr(18002).String()
	peers := map[string]nativePeer{a: {id: 1, address: addr(18001), seen: now}, b: {id: 2, address: addr(18002), seen: now}}
	h := storyHost{id: 1, endpoint: a, epoch: 1, seen: now}
	var m onlineModules
	sa, sb := uint32(0), uint32(0)
	advance := func(d time.Duration) {
		now = now.Add(d)
		h.seen = now
		for k, p := range peers {
			p.seen = now
			peers[k] = p
		}
	}
	run := func(key string, action byte, mask uint16, laps byte, points ...modPoint) {
		t.Helper()
		advance(100 * time.Millisecond)
		id := uint64(1)
		seq := &sa
		if key == b {
			id = 2
			seq = &sb
		}
		*seq++
		q, ok := parseModRequest(modSample(id, *seq, h.epoch, action, mask, laps, points...))
		if !ok || !m.apply(h, peers, key, q, now) {
			t.Fatal("request denied")
		}
	}
	points := []modPoint{{0, 0, 0}, {100, 0, 0}}
	run(a, modStartTrial, 0, 1, points...)
	if !m.start.IsZero() {
		t.Fatal("trial must be enabled")
	}
	run(a, modConfigure, modTrial, 0)
	run(a, modStartTrial, 0, 1, points...)
	if !m.start.IsZero() {
		t.Fatal("trial started without accepted driver pose")
	}
	q := peers[a]
	driver := sampleNative(q.id, 1, 0)
	binary.BigEndian.PutUint32(driver[36:40], 1)
	binary.BigEndian.PutUint64(driver[40:48], q.id)
	copy(q.data[:], driver)
	peers[a] = q
	run(b, modStartTrial, 0, 1, points...)
	if !m.start.IsZero() {
		t.Fatal("guest started trial")
	}
	run(a, modStartTrial, 0, 1, points...)
	if m.start.IsZero() || m.trialKey != a || m.clients[a].joined {
		t.Fatal("solo host trial requires no party")
	}
	hostPacket, guestPacket := m.packet(a, now, hostWaypoint{}), m.packet(b, now, hostWaypoint{})
	if hostPacket[8] != modVersion || hostPacket[9] != 2 || hostPacket[32] != 1 || hostPacket[44] != 1 || hostPacket[45] != 1 || guestPacket[9] != 2 || guestPacket[32] != 0 || guestPacket[44] != 0 || guestPacket[45] != 1 || binary.BigEndian.Uint64(guestPacket[64:72]) != 1 {
		t.Fatal("recipient isolation")
	}
	pose := func(key string, x float32, driver bool) {
		t.Helper()
		advance(100 * time.Millisecond)
		q := peers[key]
		d := sampleNative(q.id, 1, x)
		if driver {
			binary.BigEndian.PutUint32(d[36:40], 1)
			binary.BigEndian.PutUint64(d[40:48], q.id)
		}
		copy(q.data[:], d)
		m.pose(key, q, now)
	}
	pose(b, 0, true)
	pose(b, 100, true)
	if m.clients[b].checkpoint != 0 || m.clients[b].finish != 0 {
		t.Fatal("spectator progress")
	}
	pose(a, 0, false)
	pose(a, 100, true)
	if m.clients[a].checkpoint != 0 {
		t.Fatal("on foot or wrong checkpoint accepted")
	}
	pose(a, 0, true)
	pose(a, 100, true)
	if m.clients[a].finish <= 0 || m.trialFinished.IsZero() {
		t.Fatal("host trial finish")
	}
	hostPacket = m.packet(a, now, hostWaypoint{})
	if hostPacket[44] != 0 || binary.BigEndian.Uint32(hostPacket[36:40]) == 0 {
		t.Fatal("finish result and marker cleanup")
	}
	// Keep the host fresh while holding the result for eight seconds.
	for i := 0; i < 7; i++ {
		advance(900 * time.Millisecond)
		run(a, modPoll, 0, 0)
		if m.start.IsZero() {
			t.Fatal("result hold ended early")
		}
	}
	advance(900 * time.Millisecond)
	run(a, modPoll, 0, 0)
	if !m.start.IsZero() || m.trialKey != "" || m.clients[a].finish != 0 {
		t.Fatal("result hold not cleared")
	}
	// Existing party membership is not trial enrollment and is restored after stop.
	run(a, modConfigure, modSupported, 0)
	run(a, modJoin, 0, 0)
	run(b, modJoin, 0, 0)
	run(a, modStartTrial, 0, 1, points...)
	if !m.clients[b].joined || m.packet(b, now, hostWaypoint{})[32] != 0 {
		t.Fatal("party guest became trial racer")
	}
	run(a, modStop, 0, 0)
	if !m.start.IsZero() || m.packet(b, now, hostWaypoint{})[32] != 1 {
		t.Fatal("party membership lost")
	}
	// Missing module poll stops solo event even when host LLN3/story remains fresh.
	run(a, modStartTrial, 0, 1, points...)
	advance(nativeTTL + time.Millisecond)
	m.sync(h, peers, now)
	if !m.start.IsZero() {
		t.Fatal("stale trial host not cleared")
	}
	run(a, modStartTrial, 0, 1, points...)
	h.active = true
	h.epoch++
	advance(time.Millisecond)
	m.sync(h, peers, now)
	if !m.start.IsZero() || m.mask != 0 || m.trialKey != "" {
		t.Fatal("mission did not reset trial")
	}
}

func TestCopsRobbersHoldTimeoutDisconnect(t *testing.T) {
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
		r := modRequest{id: peers[key].id, seq: c.seq + 1, epoch: h.epoch, action: action, mask: mask}
		if !m.apply(h, peers, key, r, now) {
			t.Fatal("valid request rejected")
		}
	}
	run(a, modConfigure, modCops)
	run(a, modRolePolice, 0)
	run(b, modRoleRunner, 0)
	run(b, modStartCops, 0)
	if m.cops {
		t.Fatal("guest started")
	}
	run(a, modStartCops, 0)
	if !m.cops {
		t.Fatal("host start")
	}
	run(b, modRolePolice, 0)
	if m.clients[b].role != 2 {
		t.Fatal("role changed during round")
	}
	m.copsPose(peers, nil, now)
	now = now.Add(3 * time.Second)
	m.copsPose(peers, nil, now)
	if m.clients[b].captured {
		t.Fatal("stale samples awarded capture")
	}
	for i := 0; i < 30; i++ {
		now = now.Add(100 * time.Millisecond)
		h.seen = now
		for k, p := range peers {
			p.seen = now
			peers[k] = p
		}
		for k, c := range m.clients {
			c.seen = now
			m.clients[k] = c
		}
		m.copsPose(peers, nil, now)
	}
	if !m.clients[b].captured || m.copsFinished.IsZero() {
		t.Fatal("fresh sustained capture not awarded")
	}
	pkt := m.packet(b, now, hostWaypoint{})
	if pkt[9] != 3 || pkt[46] != 2 || pkt[47] != 2 || pkt[64+16+11] != 1 {
		t.Fatal("wrong result packet")
	}
	now = now.Add(modTrialResultHold)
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
	if m.cops || !m.start.IsZero() {
		t.Fatal("result not cleaned")
	}
	run(a, modStartCops, 0)
	if !m.cops {
		t.Fatal("round not reset")
	}
	now = now.Add(modCopsDuration)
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
	if m.copsFinished.IsZero() || m.clients[b].captured || m.copsElapsed != modCopsDuration {
		t.Fatal("timeout didn't preserve runner score")
	}
	run(a, modStop, 0)
	run(a, modStartCops, 0)
	delete(peers, b)
	m.sync(h, peers, now)
	if m.cops || !m.start.IsZero() {
		t.Fatal("disconnect fabricated win")
	}
}

func TestVIPConvoyFreshSharedGatesTimeoutAndAbort(t *testing.T) {
	now := time.Now()
	a, b := "127.0.0.1:1001", "127.0.0.1:1002"
	pa := nativePeer{id: 1, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1001}, seen: now}
	pb := nativePeer{id: 2, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1002}, seen: now}
	peers := map[string]nativePeer{a: pa, b: pb}
	h := storyHost{id: 1, endpoint: a, epoch: 1, seen: now}
	var m onlineModules
	run := func(key string, action byte, mask uint16, points ...modPoint) {
		now = now.Add(100 * time.Millisecond)
		h.seen = now
		for k, p := range peers {
			p.seen = now
			peers[k] = p
		}
		c := m.clients[key]
		r := modRequest{id: peers[key].id, seq: c.seq + 1, epoch: h.epoch, action: action, mask: mask, points: points}
		if len(points) > 0 {
			r.laps = 1
		}
		if !m.apply(h, peers, key, r, now) {
			t.Fatal("valid request rejected")
		}
	}
	points := []modPoint{{0, 0, 0}, {100, 0, 0}}
	makeDriver := func(k string, x float32, driver bool) {
		p := peers[k]
		binary.BigEndian.PutUint32(p.data[20:24], math.Float32bits(x))
		if driver {
			binary.BigEndian.PutUint32(p.data[36:40], 1)
			binary.BigEndian.PutUint64(p.data[40:48], p.id)
			binary.BigEndian.PutUint32(p.data[48:52], 0)
		} else {
			binary.BigEndian.PutUint32(p.data[36:40], 0)
		}
		p.seen = now
		peers[k] = p
	}
	run(a, modConfigure, modVIP)
	run(b, modRoleVIP, 0)
	if m.clients[b].role != 0 {
		t.Fatal("guest selected VIP role")
	}
	run(a, modRoleVIP, 0)
	run(b, modRoleEscort, 0)
	run(a, modStartVIP, 0, points...)
	if m.vipKey != "" {
		t.Fatal("start accepted invalid driver")
	}
	// Driver fixture uses exact accepted LLN3 packet offsets.
	makeDriver(a, 0, true)
	makeDriver(b, 100, true)
	run(a, modStartVIP, 0, points...)
	if m.vipKey == "" {
		t.Fatal("valid convoy not started")
	}
	m.vipPose(peers, now)
	if m.clients[a].checkpoint != 0 {
		t.Fatal("solo VIP advanced")
	}
	// Admission observations cannot advance gate zero. Even the escort's
	// fresh arrival is insufficient until the leader also samples after start.
	now = now.Add(time.Millisecond)
	makeDriver(b, 0, true)
	m.vipPose(peers, now)
	if m.clients[a].checkpoint != 0 || m.clients[b].checkpoint != 0 {
		t.Fatal("reused admission pose advanced")
	}
	makeDriver(a, 0, true)
	m.vipPose(peers, now)
	if m.clients[a].checkpoint != 1 || m.clients[b].checkpoint != 1 {
		t.Fatal("shared advance")
	}
	// Deliberately keep both accepted timestamps equal to the gate boundary.
	makeDriver(a, 100, true)
	makeDriver(b, 100, true)
	m.vipPose(peers, now)
	if m.vipWon {
		t.Fatal("reused same-gate timestamps won")
	}
	now = now.Add(time.Millisecond)
	makeDriver(a, 100, true)
	makeDriver(b, 100, true)
	q := peers[b]
	q.seen = now.Add(-time.Second)
	peers[b] = q
	m.vipPose(peers, now)
	if m.vipWon {
		t.Fatal("stale escort won")
	}
	makeDriver(b, 100, true)
	q = peers[b]
	q.id = 99
	peers[b] = q
	m.vipPose(peers, now)
	if m.vipWon {
		t.Fatal("replacement identity won")
	}
	q.id = 2
	q.seen = now.Add(time.Millisecond)
	peers[b] = q
	m.vipPose(peers, now)
	if m.vipWon {
		t.Fatal("future pose won")
	}
	makeDriver(b, 100, true)
	m.vipPose(peers, now)
	if !m.vipWon || m.vipFinished.IsZero() {
		t.Fatal("fresh convoy win")
	}
	if p := m.packet(a, now, hostWaypoint{}); p[9] != 4 || p[46] != 2 || p[44] == 1 {
		t.Fatal("bad result")
	}
	// Legal 36 m spacing gives the escort a 12 m overlap. A single
	// observation there must not serve both gates, even inside the TTL.
	run(a, modStop, 0)
	makeDriver(a, 0, true)
	makeDriver(b, 18, true)
	run(a, modStartVIP, 0, modPoint{0, 0, 0}, modPoint{36, 0, 0})
	now = now.Add(50 * time.Millisecond)
	makeDriver(a, 0, true)
	makeDriver(b, 18, true)
	m.vipPose(peers, now)
	if m.clients[a].checkpoint != 1 || m.clients[b].checkpoint != 1 {
		t.Fatal("shared first gate after restart")
	}
	now = now.Add(300 * time.Millisecond)
	makeDriver(a, 36, true)
	m.vipPose(peers, now)
	if m.vipWon || m.clients[b].checkpoint != 1 {
		t.Error("same escort observation used at two gates")
	}
	now = now.Add(50 * time.Millisecond)
	makeDriver(b, 18, true)
	m.vipPose(peers, now)
	if !m.vipWon || m.clients[b].finish != now.Sub(m.start) {
		t.Fatal("new stationary escort sample should allow finish at its arrival")
	}
	run(a, modStop, 0)
	run(a, modStartVIP, 0, points...)
	now = now.Add(modVIPDuration)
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
	if m.vipWon || m.vipFinished.IsZero() || m.vipElapsed != modVIPDuration {
		t.Fatal("bad timeout result")
	}
	run(a, modStop, 0)
	run(a, modStartVIP, 0, points...)
	delete(peers, b)
	m.sync(h, peers, now)
	if m.vipKey != "" || !m.start.IsZero() {
		t.Fatal("disconnect retained mode")
	}
}

func TestZombiePreviewHostOnlyReportObservationAndTimeout(t *testing.T) {
	now := time.Now()
	a, b := "127.0.0.1:1001", "127.0.0.1:1002"
	pa := nativePeer{id: 1, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1001}, seen: now}
	pb := nativePeer{id: 2, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1002}, seen: now}
	peers := map[string]nativePeer{a: pa, b: pb}
	h := storyHost{id: 1, endpoint: a, epoch: 1, seen: now}
	var m onlineModules
	run := func(key string, action byte, mask uint16, count byte) {
		now = now.Add(100 * time.Millisecond)
		h.seen = now
		for k, p := range peers {
			p.seen = now
			peers[k] = p
		}
		c := m.clients[key]
		raw := modSample(peers[key].id, c.seq+1, h.epoch, action, mask, count)
		r, ok := parseModRequest(raw)
		if !ok {
			t.Fatal("request fixture invalid")
		}
		if !m.apply(h, peers, key, r, now) {
			t.Fatal("valid request rejected")
		}
	}
	run(a, modConfigure, modZombie, 0)
	run(b, modStartZombie, 0, 0)
	if m.zombieKey != "" {
		t.Fatal("guest started")
	}
	run(a, modStartZombie, 0, 0)
	token := m.zombieToken
	if token == 0 || m.zombieKey != a {
		t.Fatal("host start")
	}
	run(b, modZombieReport, 0, 1)
	run(a, modZombieReport, 0, 2)
	if m.zombieCount != 0 {
		t.Fatal("guest or skipped count credited")
	}
	run(b, modObserveZombie, 0, 0)
	if !m.zombieObservers[b] {
		t.Fatal("observer not enrolled")
	}
	for i := byte(1); i <= modZombieTotal; i++ {
		run(a, modZombieReport, 0, i)
	}
	if m.zombieCount != modZombieTotal || m.zombieFinished.IsZero() {
		t.Fatal("completion")
	}
	pkt := m.packet(b, now, hostWaypoint{})
	if pkt[9] != 5 || pkt[46] != 2 || pkt[33] != 18 || binary.BigEndian.Uint32(pkt[60:64]) != token {
		t.Fatal("bad result")
	}
	run(a, modStop, 0, 0)
	run(a, modStartZombie, 0, 0)
	if m.zombieToken == token || m.zombieCount != 0 || m.zombieObservers[b] {
		t.Fatal("session reset")
	}
	now = now.Add(modZombieDuration)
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
	if m.zombieFinished.IsZero() || m.zombieElapsed != modZombieDuration || m.zombieCount != 0 {
		t.Fatal("timeout")
	}
	run(a, modStop, 0, 0)
	run(a, modStartZombie, 0, 0)
	delete(peers, a)
	m.sync(h, peers, now)
	if m.zombieKey != "" || !m.start.IsZero() {
		t.Fatal("host disconnect")
	}
}
