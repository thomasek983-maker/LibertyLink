// Package chaos is a deterministic UDP impairment tool for LibertyLink
// integration tests: simulated delay, loss, duplication and reordering
// between local test clients and the relay.
//
// The package has two layers:
//
//   - Engine is the pure core. It decides the fate of each packet
//     (deliver now/later, drop, duplicate, reorder) from a seeded PRNG
//     and a caller-supplied clock, so unit tests can run on a fake clock
//     and reproduce a scenario exactly from its seed.
//   - Proxy is a thin UDP forwarder that only ever binds and dials
//     explicit loopback addresses. It never touches a public network,
//     never broadcasts and never logs packet contents; statistics are
//     counters only.
//
// The tool does not change the game protocol: payloads are opaque bytes
// that are copied, delayed, dropped, duplicated or reordered, never
// inspected or modified.
package chaos

import (
	"errors"
	"fmt"
	"math"
	"net"
	"sort"
	"strconv"
	"sync"
	"time"
)

// Sentinel errors; test with errors.Is.
var (
	ErrInvalidConfig   = errors.New("chaos: invalid config")
	ErrInvalidAddress  = errors.New("chaos: invalid address")
	ErrNotLoopback     = errors.New("chaos: address is not loopback")
	ErrQueueFull       = errors.New("chaos: queue full")
	ErrPacketTooLarge  = errors.New("chaos: packet too large")
	ErrInvalidFlow     = errors.New("chaos: invalid flow")
	ErrAlreadyStarted  = errors.New("chaos: proxy already started")
	ErrClosed          = errors.New("chaos: proxy closed")
	ErrNotStarted      = errors.New("chaos: proxy not started")
	ErrTooManyClients  = errors.New("chaos: too many clients")
	ErrNoClients       = errors.New("chaos: no client listen addresses")
	ErrDuplicateListen = errors.New("chaos: duplicate client listen address")
)

// Defaults applied when the corresponding Config field is zero.
const (
	DefaultMaxQueue       = 1024
	DefaultMaxPacketBytes = 16384
	DefaultReorderHold    = 50 * time.Millisecond
	DefaultPollInterval   = time.Millisecond
	DefaultProxyDuration  = 30 * time.Second
	MaxProxyDuration      = 120 * time.Second
	MaxProxyQueue         = 8192
	MaxProxyPacketBytes   = 65507
	MaxProxyHeldBytes     = 64 * 1024 * 1024

	// MaxClients is the number of local test clients the proxy serves.
	// LibertyLink sessions have at most 4 players; the impairment tool
	// is meant for the two-client setups used by the integration tests.
	MaxClients = 2
)

// Config controls the impairment applied by Engine (and therefore by
// Proxy). The zero Config is a pass-through: no loss, no duplication,
// no delay, no reordering.
type Config struct {
	// Seed drives the PRNG. The same seed and the same sequence of
	// Submit/Poll calls always produce the same fates, on any machine
	// and Go version (the PRNG is implemented here, not borrowed from
	// math/rand). Record the seed with every failing test.
	Seed uint64

	// LossProbability is the probability in [0,1] that a submitted
	// packet is dropped entirely.
	LossProbability float64

	// DuplicateProbability is the probability in [0,1] that a surviving
	// packet gets one extra copy. Each copy gets its own delay.
	DuplicateProbability float64

	// MinDelay and MaxDelay bound the uniform per-copy delay. Jitter
	// adds a further uniform [0, Jitter] on top, so a copy is delivered
	// between MinDelay and MaxDelay+Jitter after it leaves the reorder
	// buffer (or after Submit when reordering is off).
	MinDelay time.Duration
	MaxDelay time.Duration
	Jitter   time.Duration

	// ReorderWindow, when greater than 1, holds packets per flow until
	// the window fills (or ReorderHold elapses, or FlushReorder is
	// called) and then releases them in a seed-shuffled order. Values
	// 0 and 1 disable reordering.
	ReorderWindow int

	// ReorderHold bounds how long the oldest packet in a reorder window
	// may wait for the window to fill before Poll releases the window.
	// Zero means DefaultReorderHold when reordering is enabled.
	ReorderHold time.Duration

	// MaxQueue bounds the total number of packets held by the engine
	// (reorder buffers plus scheduled deliveries, duplicates included).
	// Submissions beyond the limit are dropped and counted. Zero means
	// DefaultMaxQueue.
	MaxQueue int

	// MaxPacketBytes bounds a single payload. Larger submissions are
	// dropped and counted. Zero means DefaultMaxPacketBytes.
	MaxPacketBytes int
}

// Validate reports whether the config is usable.
func (c Config) Validate() error {
	if math.IsNaN(c.LossProbability) || math.IsInf(c.LossProbability, 0) || c.LossProbability < 0 || c.LossProbability > 1 {
		return fmt.Errorf("%w: LossProbability %v outside [0,1]", ErrInvalidConfig, c.LossProbability)
	}
	if math.IsNaN(c.DuplicateProbability) || math.IsInf(c.DuplicateProbability, 0) || c.DuplicateProbability < 0 || c.DuplicateProbability > 1 {
		return fmt.Errorf("%w: DuplicateProbability %v outside [0,1]", ErrInvalidConfig, c.DuplicateProbability)
	}
	if c.MinDelay < 0 || c.MaxDelay < 0 || c.Jitter < 0 || c.ReorderHold < 0 {
		return fmt.Errorf("%w: negative delay/jitter/hold", ErrInvalidConfig)
	}
	if c.MaxDelay < c.MinDelay {
		return fmt.Errorf("%w: MaxDelay %v < MinDelay %v", ErrInvalidConfig, c.MaxDelay, c.MinDelay)
	}
	if c.ReorderWindow < 0 {
		return fmt.Errorf("%w: negative ReorderWindow", ErrInvalidConfig)
	}
	if c.MaxQueue < 0 {
		return fmt.Errorf("%w: negative MaxQueue", ErrInvalidConfig)
	}
	if c.MaxPacketBytes < 0 {
		return fmt.Errorf("%w: negative MaxPacketBytes", ErrInvalidConfig)
	}
	return nil
}

func (c Config) normalized() Config {
	if c.MaxQueue == 0 {
		c.MaxQueue = DefaultMaxQueue
	}
	if c.MaxPacketBytes == 0 {
		c.MaxPacketBytes = DefaultMaxPacketBytes
	}
	if c.ReorderWindow > 1 && c.ReorderHold == 0 {
		c.ReorderHold = DefaultReorderHold
	}
	return c
}

// prng is a splitmix64 generator: tiny, fast and, unlike math/rand,
// guaranteed to produce the same stream for a given seed forever. It is
// not cryptographic and must not be used for anything but test fates.
type prng struct{ state uint64 }

func (p *prng) next() uint64 {
	p.state += 0x9E3779B97F4A7C15
	z := p.state
	z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9
	z = (z ^ (z >> 27)) * 0x94D049BB133111EB
	return z ^ (z >> 31)
}

// float64 returns a uniform value in [0,1).
func (p *prng) float64() float64 {
	return float64(p.next()>>11) / (1 << 53)
}

// intn returns a uniform-ish value in [0,n). The modulo bias is
// irrelevant for impairment decisions.
func (p *prng) intn(n int) int {
	return int(p.next() % uint64(n))
}

// Delivery is one packet copy released by Engine.Poll. Payload is a copy
// owned by the caller.
type Delivery struct {
	// Flow identifies the stream the packet belongs to. The engine
	// treats flows independently (separate sequence numbers and reorder
	// buffers); Proxy maps flow 2*i to client i -> relay and flow 2*i+1
	// to relay -> client i.
	Flow int
	// Seq is the per-flow submission sequence number, starting at 1.
	// Duplicate copies share the Seq of the original.
	Seq uint64
	// Payload is the opaque packet content, byte-identical to what was
	// submitted.
	Payload []byte
	// SubmittedAt and DeliverAt are the caller-clock times of submission
	// and of the scheduled delivery.
	SubmittedAt time.Time
	DeliverAt   time.Time
}

// Stats are counters only. Packet contents are never recorded anywhere.
type Stats struct {
	Submitted           uint64 // Submit calls with a valid flow
	Accepted            uint64 // packets that survived the loss draw
	Lost                uint64 // packets dropped by LossProbability
	DuplicateCopies     uint64 // extra copies created
	Delivered           uint64 // copies released by Poll
	ReorderedDeliveries uint64 // copies delivered after a later Seq of the same flow
	QueueFullDropped    uint64 // submissions/copies dropped at MaxQueue
	OversizedDropped    uint64 // submissions dropped at MaxPacketBytes
	PendingReorder      int    // packets currently in reorder buffers
	Queued              int    // copies currently scheduled for delivery
}

type packet struct {
	flow        int
	seq         uint64
	payload     []byte
	submittedAt time.Time
	deliverAt   time.Time
	order       uint64 // global insertion counter, stable tiebreak
}

// Engine is the deterministic impairment core. All methods are safe for
// concurrent use, but determinism is defined for a given call sequence:
// concurrent submitters must synchronize externally if they need an exact
// replay. The clock is supplied by the caller on every call, which is
// what makes fake-clock tests possible; times are expected to be
// non-decreasing.
type Engine struct {
	mu  sync.Mutex
	cfg Config
	rng prng

	seqByFlow  map[int]uint64
	pending    map[int][]*packet // reorder buffers, per flow
	scheduled  []*packet
	orderCount uint64

	maxDelivered map[int]uint64
	stats        Stats
}

// NewEngine validates cfg and returns a ready engine.
func NewEngine(cfg Config) (*Engine, error) {
	if err := cfg.Validate(); err != nil {
		return nil, err
	}
	cfg = cfg.normalized()
	return &Engine{
		cfg:          cfg,
		rng:          prng{state: cfg.Seed},
		seqByFlow:    make(map[int]uint64),
		pending:      make(map[int][]*packet),
		maxDelivered: make(map[int]uint64),
	}, nil
}

// Config returns the normalized config in effect.
func (e *Engine) Config() Config { return e.cfg }

func (e *Engine) heldLocked() int {
	n := len(e.scheduled)
	for _, buf := range e.pending {
		n += len(buf)
	}
	return n
}

// delayLocked draws one copy's delay. Draws happen in a fixed order so a
// seed replays exactly.
func (e *Engine) delayLocked() time.Duration {
	d := e.cfg.MinDelay
	if span := e.cfg.MaxDelay - e.cfg.MinDelay; span > 0 {
		d += time.Duration(e.rng.float64() * float64(span))
	}
	if e.cfg.Jitter > 0 {
		d += time.Duration(e.rng.float64() * float64(e.cfg.Jitter))
	}
	return d
}

// scheduleLocked places one copy into the reorder buffer or, when
// reordering is off, directly into the scheduled queue. The caller has
// already checked queue capacity.
func (e *Engine) scheduleLocked(p *packet, now time.Time) {
	if e.cfg.ReorderWindow > 1 {
		e.pending[p.flow] = append(e.pending[p.flow], p)
		if len(e.pending[p.flow]) >= e.cfg.ReorderWindow {
			e.releaseFlowLocked(p.flow, now)
		}
		return
	}
	p.deliverAt = now.Add(e.delayLocked())
	e.orderCount++
	p.order = e.orderCount
	e.scheduled = append(e.scheduled, p)
}

// releaseFlowLocked shuffles one flow's reorder buffer with the seeded
// PRNG and schedules every packet in it, delay counted from now.
func (e *Engine) releaseFlowLocked(flow int, now time.Time) {
	buf := e.pending[flow]
	if len(buf) == 0 {
		return
	}
	delete(e.pending, flow)
	for i := len(buf) - 1; i > 0; i-- {
		j := e.rng.intn(i + 1)
		buf[i], buf[j] = buf[j], buf[i]
	}
	for _, p := range buf {
		p.deliverAt = now.Add(e.delayLocked())
		e.orderCount++
		p.order = e.orderCount
		e.scheduled = append(e.scheduled, p)
	}
}

// Submit offers one packet to the engine at fake/real time now. The
// payload is copied; the caller may reuse its buffer immediately.
//
// Fate draws happen in a fixed order (loss, duplication, then per-copy
// delays and reorder shuffles), so a seed plus a call sequence fully
// determines the outcome. A packet dropped by the loss draw consumes no
// further draws.
//
// Errors: ErrInvalidFlow for a negative flow, ErrPacketTooLarge and
// ErrQueueFull for counted drops. A loss-draw drop is not an error.
func (e *Engine) Submit(flow int, payload []byte, now time.Time) error {
	if flow < 0 {
		return ErrInvalidFlow
	}
	e.mu.Lock()
	defer e.mu.Unlock()
	e.stats.Submitted++
	if len(payload) > e.cfg.MaxPacketBytes {
		e.stats.OversizedDropped++
		return ErrPacketTooLarge
	}
	if e.rng.float64() < e.cfg.LossProbability {
		e.stats.Lost++
		return nil
	}
	copies := 1
	if e.rng.float64() < e.cfg.DuplicateProbability {
		copies = 2
	}
	if e.heldLocked()+copies > e.cfg.MaxQueue {
		// All-or-nothing: a packet is never half-duplicated by the
		// queue limit, which keeps replays easy to reason about.
		e.stats.QueueFullDropped++
		return ErrQueueFull
	}
	e.stats.Accepted++
	e.stats.DuplicateCopies += uint64(copies - 1)
	e.seqByFlow[flow]++
	seq := e.seqByFlow[flow]
	for i := 0; i < copies; i++ {
		cp := make([]byte, len(payload))
		copy(cp, payload)
		e.scheduleLocked(&packet{
			flow:        flow,
			seq:         seq,
			payload:     cp,
			submittedAt: now,
		}, now)
	}
	return nil
}

// FlushReorder releases every reorder buffer immediately, shuffled,
// with delays counted from now. Tests use it at scenario end; the proxy
// relies on ReorderHold instead.
func (e *Engine) FlushReorder(now time.Time) {
	e.mu.Lock()
	defer e.mu.Unlock()
	for _, flow := range e.sortedPendingFlowsLocked() {
		e.releaseFlowLocked(flow, now)
	}
}

func (e *Engine) sortedPendingFlowsLocked() []int {
	flows := make([]int, 0, len(e.pending))
	for flow := range e.pending {
		flows = append(flows, flow)
	}
	sort.Ints(flows)
	return flows
}

// Poll releases every copy whose delivery time has come by now, in
// delivery-time order (insertion order breaks ties, which is where the
// reorder shuffle shows up). Before that, reorder buffers whose oldest
// packet has waited at least ReorderHold are released.
//
// Poll is the only place deliveries happen; with a fake clock a test
// advances time and polls, with the proxy a ticker polls on real time.
func (e *Engine) Poll(now time.Time) []Delivery {
	e.mu.Lock()
	defer e.mu.Unlock()
	if e.cfg.ReorderWindow > 1 {
		for _, flow := range e.sortedPendingFlowsLocked() {
			buf := e.pending[flow]
			if len(buf) > 0 && !now.Before(buf[0].submittedAt.Add(e.cfg.ReorderHold)) {
				e.releaseFlowLocked(flow, now)
			}
		}
	}
	var due, keep []*packet
	for _, p := range e.scheduled {
		if !now.Before(p.deliverAt) {
			due = append(due, p)
		} else {
			keep = append(keep, p)
		}
	}
	e.scheduled = keep
	sort.SliceStable(due, func(i, j int) bool {
		if !due[i].deliverAt.Equal(due[j].deliverAt) {
			return due[i].deliverAt.Before(due[j].deliverAt)
		}
		return due[i].order < due[j].order
	})
	out := make([]Delivery, 0, len(due))
	for _, p := range due {
		e.stats.Delivered++
		if p.seq < e.maxDelivered[p.flow] {
			e.stats.ReorderedDeliveries++
		}
		if p.seq > e.maxDelivered[p.flow] {
			e.maxDelivered[p.flow] = p.seq
		}
		out = append(out, Delivery{
			Flow:        p.flow,
			Seq:         p.seq,
			Payload:     p.payload,
			SubmittedAt: p.submittedAt,
			DeliverAt:   p.deliverAt,
		})
	}
	return out
}

// Stats returns a counter snapshot. It contains no packet contents.
func (e *Engine) Stats() Stats {
	e.mu.Lock()
	defer e.mu.Unlock()
	s := e.stats
	s.Queued = len(e.scheduled)
	for _, buf := range e.pending {
		s.PendingReorder += len(buf)
	}
	return s
}

// ProxyConfig configures the loopback UDP forwarder.
type ProxyConfig struct {
	// Engine is the impairment configuration shared by all flows.
	Engine Config

	// RelayAddr is the relay's UDP address, e.g. "127.0.0.1:27890".
	// It must be an IP-literal loopback address with an explicit,
	// non-zero port.
	RelayAddr string

	// ClientListenAddrs holds one listen address per test client
	// (1 or 2), e.g. "127.0.0.1:27891" and "127.0.0.1:27892". Clients
	// send to these ports instead of directly to the relay; replies
	// return through the same ports. Addresses must be IP-literal
	// loopback with explicit ports.
	ClientListenAddrs []string

	// AllowEphemeralPorts permits port 0 in ClientListenAddrs so the OS
	// picks a free port (read it back with Proxy.ClientAddr). It exists
	// for automated tests; manual scenarios should name explicit test
	// ports so nothing else can be caught by accident. The relay port
	// must always be explicit.
	AllowEphemeralPorts bool

	// PollInterval is how often the proxy polls the engine for due
	// deliveries. Zero means DefaultPollInterval.
	PollInterval time.Duration
	// MaxDuration automatically closes sockets; zero selects 30 seconds.
	MaxDuration time.Duration
}

// parseLoopbackAddr parses "IP:port" and enforces the safety rules:
// IP literal only (no hostnames to resolve), loopback only (no public,
// private-LAN, unspecified, broadcast or multicast addresses), and an
// explicit port unless allowZeroPort is set.
func parseLoopbackAddr(s string, allowZeroPort bool) (*net.UDPAddr, error) {
	host, portStr, err := net.SplitHostPort(s)
	if err != nil {
		return nil, fmt.Errorf("%w: %q: %v", ErrInvalidAddress, s, err)
	}
	ip := net.ParseIP(host)
	if ip == nil {
		return nil, fmt.Errorf("%w: %q: host must be an IP literal", ErrInvalidAddress, s)
	}
	if !ip.IsLoopback() {
		return nil, fmt.Errorf("%w: %q", ErrNotLoopback, s)
	}
	port, err := strconv.Atoi(portStr)
	if err != nil || port < 0 || port > 65535 {
		return nil, fmt.Errorf("%w: %q: bad port", ErrInvalidAddress, s)
	}
	if port == 0 && !allowZeroPort {
		return nil, fmt.Errorf("%w: %q: port 0 requires AllowEphemeralPorts", ErrInvalidAddress, s)
	}
	return &net.UDPAddr{IP: ip, Port: port}, nil
}

// Validate reports whether the proxy config is safe and usable. It does
// not bind anything.
func (c ProxyConfig) Validate() error {
	if err := c.Engine.Validate(); err != nil {
		return err
	}
	ec := c.Engine.normalized()
	if ec.MaxQueue > MaxProxyQueue || ec.MaxPacketBytes > MaxProxyPacketBytes || uint64(ec.MaxQueue)*uint64(ec.MaxPacketBytes) > MaxProxyHeldBytes || ec.MaxDelay > 5*time.Second || ec.Jitter > 5*time.Second || ec.ReorderHold > 5*time.Second || ec.ReorderWindow > 256 {
		return ErrInvalidConfig
	}
	if c.MaxDuration < 0 || c.MaxDuration > MaxProxyDuration {
		return ErrInvalidConfig
	}
	if c.PollInterval < 0 || c.PollInterval > 250*time.Millisecond {
		return fmt.Errorf("%w: negative PollInterval", ErrInvalidConfig)
	}
	if len(c.ClientListenAddrs) == 0 {
		return ErrNoClients
	}
	if len(c.ClientListenAddrs) > MaxClients {
		return fmt.Errorf("%w: %d > %d", ErrTooManyClients, len(c.ClientListenAddrs), MaxClients)
	}
	relay, err := parseLoopbackAddr(c.RelayAddr, false)
	if err != nil {
		return err
	}
	seen := make(map[string]bool, len(c.ClientListenAddrs))
	for _, s := range c.ClientListenAddrs {
		addr, err := parseLoopbackAddr(s, c.AllowEphemeralPorts)
		if err != nil {
			return err
		}
		key := addr.String()
		if addr.Port != 0 && addr.Port == relay.Port && addr.IP.Equal(relay.IP) {
			return ErrDuplicateListen
		}
		if addr.Port != 0 && seen[key] {
			return fmt.Errorf("%w: %s", ErrDuplicateListen, key)
		}
		seen[key] = true
	}
	return nil
}

// ProxyStats are forwarding counters only.
type ProxyStats struct {
	ForwardedToRelay     uint64
	ForwardedToClients   uint64
	DroppedForeignSource uint64
	DroppedNoClient      uint64 // relay reply before any client packet was seen
	ReadErrors           uint64
	WriteErrors          uint64
}

type proxyClient struct {
	listen   *net.UDPConn
	upstream *net.UDPConn

	mu       sync.Mutex
	lastAddr *net.UDPAddr // first explicit local test source pinned for this slot
}

// Proxy forwards UDP between up to two local test clients and the relay,
// applying the engine's impairment in both directions. Each client gets
// its own upstream socket toward the relay, so the relay sees two
// distinct loopback endpoints, exactly as with direct connections.
//
// The proxy only ever talks to the configured loopback addresses. It
// does not inspect, log or store packet contents.
type Proxy struct {
	cfg    ProxyConfig
	engine *Engine
	relay  *net.UDPAddr

	mu      sync.Mutex
	clients []*proxyClient
	started bool
	closed  bool
	done    chan struct{}
	wg      sync.WaitGroup
	timer   *time.Timer

	statsMu sync.Mutex
	stats   ProxyStats
}

// NewProxy validates cfg and prepares a proxy. Nothing is bound until
// Start.
func NewProxy(cfg ProxyConfig) (*Proxy, error) {
	if err := cfg.Validate(); err != nil {
		return nil, err
	}
	engine, err := NewEngine(cfg.Engine)
	if err != nil {
		return nil, err
	}
	relay, err := parseLoopbackAddr(cfg.RelayAddr, false)
	if err != nil {
		return nil, err
	}
	cfg.ClientListenAddrs = append([]string(nil), cfg.ClientListenAddrs...)
	if cfg.MaxDuration == 0 {
		cfg.MaxDuration = DefaultProxyDuration
	}
	if cfg.PollInterval == 0 {
		cfg.PollInterval = DefaultPollInterval
	}
	return &Proxy{cfg: cfg, engine: engine, relay: relay, done: make(chan struct{})}, nil
}

// Engine exposes the impairment engine, e.g. for Stats in tests. Do not
// Submit to it directly while the proxy runs; that would break the
// flow mapping.
func (p *Proxy) Engine() *Engine { return p.engine }

// Start binds the client listen sockets, dials the relay per client and
// launches the forwarding goroutines. It returns once bound; use Close
// to stop.
func (p *Proxy) Start() error {
	p.mu.Lock()
	defer p.mu.Unlock()
	if p.closed {
		return ErrClosed
	}
	if p.started {
		return ErrAlreadyStarted
	}
	clients := make([]*proxyClient, 0, len(p.cfg.ClientListenAddrs))
	closeAll := func() {
		for _, c := range clients {
			c.listen.Close()
			c.upstream.Close()
		}
	}
	for _, s := range p.cfg.ClientListenAddrs {
		addr, err := parseLoopbackAddr(s, p.cfg.AllowEphemeralPorts)
		if err != nil {
			closeAll()
			return err
		}
		listen, err := net.ListenUDP("udp", addr)
		if err != nil {
			closeAll()
			return fmt.Errorf("chaos: listen %s: %w", s, err)
		}
		upstream, err := net.DialUDP("udp", &net.UDPAddr{IP: p.relay.IP}, p.relay)
		if err != nil {
			listen.Close()
			closeAll()
			return fmt.Errorf("chaos: dial relay %s: %w", p.relay, err)
		}
		clients = append(clients, &proxyClient{listen: listen, upstream: upstream})
	}
	p.clients = clients
	p.started = true
	for i, c := range clients {
		p.wg.Add(2)
		go p.readClient(i, c)
		go p.readRelay(i, c)
	}
	p.wg.Add(1)
	go p.deliverLoop()
	p.timer = time.AfterFunc(p.cfg.MaxDuration, func() { _ = p.Close() })
	return nil
}

// ClientAddr returns the actual listen address of client i after Start
// (relevant with AllowEphemeralPorts).
func (p *Proxy) ClientAddr(i int) (*net.UDPAddr, error) {
	p.mu.Lock()
	defer p.mu.Unlock()
	if p.closed || !p.started || i < 0 || i >= len(p.clients) {
		return nil, ErrNotStarted
	}
	return p.clients[i].listen.LocalAddr().(*net.UDPAddr), nil
}

// Close stops forwarding and closes all sockets. It is idempotent and
// waits for the goroutines to finish.
func (p *Proxy) Close() error {
	p.mu.Lock()
	if p.closed {
		p.mu.Unlock()
		return nil
	}
	p.closed = true
	if p.timer != nil {
		p.timer.Stop()
	}
	clients := p.clients
	started := p.started
	p.mu.Unlock()
	if !started {
		return nil
	}
	close(p.done)
	for _, c := range clients {
		c.listen.Close()
		c.upstream.Close()
	}
	p.wg.Wait()
	return nil
}

func (p *Proxy) bump(f func(*ProxyStats)) {
	p.statsMu.Lock()
	f(&p.stats)
	p.statsMu.Unlock()
}

// Stats returns engine and forwarding counter snapshots.
func (p *Proxy) Stats() (Stats, ProxyStats) {
	p.statsMu.Lock()
	ps := p.stats
	p.statsMu.Unlock()
	return p.engine.Stats(), ps
}

func (p *Proxy) readClient(i int, c *proxyClient) {
	defer p.wg.Done()
	buf := make([]byte, 65535)
	for {
		n, src, err := c.listen.ReadFromUDP(buf)
		if err != nil {
			select {
			case <-p.done:
				return
			default:
			}
			p.bump(func(s *ProxyStats) { s.ReadErrors++ })
			return
		}
		if src == nil || !src.IP.IsLoopback() || src.Port <= 0 {
			p.bump(func(s *ProxyStats) { s.DroppedForeignSource++ })
			continue
		}
		c.mu.Lock()
		if c.lastAddr == nil {
			addr := *src
			addr.IP = append(net.IP(nil), src.IP...)
			c.lastAddr = &addr
		}
		trusted := c.lastAddr.Port == src.Port && c.lastAddr.Zone == src.Zone && c.lastAddr.IP.Equal(src.IP)
		c.mu.Unlock()
		if !trusted {
			p.bump(func(s *ProxyStats) { s.DroppedForeignSource++ })
			continue
		}
		// Engine copies the payload; buf is reused. Drops (loss, queue,
		// oversized) are counted inside the engine.
		_ = p.engine.Submit(2*i, buf[:n], time.Now())
	}
}

func (p *Proxy) readRelay(i int, c *proxyClient) {
	defer p.wg.Done()
	buf := make([]byte, 65535)
	for {
		n, err := c.upstream.Read(buf)
		if err != nil {
			select {
			case <-p.done:
				return
			default:
			}
			p.bump(func(s *ProxyStats) { s.ReadErrors++ })
			return
		}
		_ = p.engine.Submit(2*i+1, buf[:n], time.Now())
	}
}

func (p *Proxy) deliverLoop() {
	defer p.wg.Done()
	ticker := time.NewTicker(p.cfg.PollInterval)
	defer ticker.Stop()
	for {
		select {
		case <-p.done:
			return
		case now := <-ticker.C:
			for _, d := range p.engine.Poll(now) {
				p.dispatch(d)
			}
		}
	}
}

func (p *Proxy) dispatch(d Delivery) {
	i := d.Flow / 2
	if i < 0 || i >= len(p.clients) {
		return
	}
	c := p.clients[i]
	if d.Flow%2 == 0 {
		// client -> relay
		if _, err := c.upstream.Write(d.Payload); err != nil {
			p.bump(func(s *ProxyStats) { s.WriteErrors++ })
			return
		}
		p.bump(func(s *ProxyStats) { s.ForwardedToRelay++ })
		return
	}
	// relay -> client
	c.mu.Lock()
	dst := c.lastAddr
	c.mu.Unlock()
	if dst == nil {
		p.bump(func(s *ProxyStats) { s.DroppedNoClient++ })
		return
	}
	if _, err := c.listen.WriteToUDP(d.Payload, dst); err != nil {
		p.bump(func(s *ProxyStats) { s.WriteErrors++ })
		return
	}
	p.bump(func(s *ProxyStats) { s.ForwardedToClients++ })
}
