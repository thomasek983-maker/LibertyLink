// Package garage adapts Muse's virtual garage design into a bounded,
// transport-independent two-phase state machine. Nothing in this package
// can spawn, despawn or modify a real game entity. All authority/proof methods
// are trusted adapter calls, never exposed as client commands.
package garage

import (
	"errors"
	"sort"
	"sync"
	"time"
)

type PlayerID uint64
type VehicleID uint64
type SlotID uint16
type OpID uint64

// Actor is the adapter's authenticated identity, including its nonzero
// session generation. Never construct this from a garage packet payload.
type Actor struct {
	ID         PlayerID
	Endpoint   string
	Generation uint64
}
type EntityKey struct{ ID, Generation uint64 }
type EntityProof struct {
	Key   EntityKey
	Model uint32
}

func (p EntityProof) valid() bool { return p.Key.ID != 0 && p.Key.Generation != 0 && p.Model != 0 }

type Descriptor struct {
	Model                        uint32
	PrimaryColor, SecondaryColor uint8
	DamagePermille               uint16
	Tuning                       uint32
}

func (d Descriptor) valid() bool { return d.Model != 0 && d.DamagePermille <= 1000 }

type StorePolicy uint8

const (
	StoreEveryone StorePolicy = iota
	StorePartyOnly
	StoreHostOnly
)

type Limits struct {
	Slots              int
	Policy             StorePolicy
	MaxStoredPerPlayer int
}
type Config struct {
	MaxPlayers     int // lifetime identity cap, not recycled during epoch
	MaxVehicles    int // includes removed IDs
	MaxEntityKeys  int // includes retired keys; no reuse
	MaxSlots       int
	InitialSlots   int
	ReservationTTL time.Duration
}

func (c *Config) defaults() {
	if c.MaxPlayers == 0 {
		c.MaxPlayers = 4
	}
	if c.MaxVehicles == 0 {
		c.MaxVehicles = 64
	}
	if c.MaxEntityKeys == 0 {
		c.MaxEntityKeys = 256
	}
	if c.MaxSlots == 0 {
		c.MaxSlots = 32
	}
	if c.InitialSlots == 0 {
		c.InitialSlots = 8
	}
	if c.ReservationTTL == 0 {
		c.ReservationTTL = 30 * time.Second
	}
}
func (c Config) valid() bool {
	return c.MaxPlayers >= 1 && c.MaxPlayers <= 4 && c.MaxVehicles >= 1 && c.MaxVehicles <= 256 && c.MaxEntityKeys >= c.MaxVehicles && c.MaxEntityKeys <= 1024 && c.MaxSlots >= 1 && c.MaxSlots <= 32 && c.InitialSlots >= 1 && c.InitialSlots <= c.MaxSlots && c.ReservationTTL > 0 && c.ReservationTTL <= time.Minute
}

type State uint8

const (
	StateOut State = iota + 1
	StateStored
	StateReservedStore
	StateReservedRetrieve
	StateQuarantined
	StateRemoved
)

type Direction uint8

const (
	Store Direction = iota + 1
	Retrieve
)

type Reason uint8

const (
	ReasonNone Reason = iota
	ReasonTimeout
	ReasonCancelled
	ReasonDisconnected
	ReasonHostChanged
	ReasonModeEnded
	ReasonSharingRevoked
)

type EventType uint8

const (
	EventVehicleRegistered EventType = iota + 1
	EventOperationReserved
	EventOperationCommitted
	EventOperationQuarantined
	EventOperationReconciled
	EventSharingChanged
	EventLimitsChanged
	EventVehicleRemoved
)

type Event struct {
	Type      EventType
	VehicleID VehicleID
	Owner     PlayerID
	Actor     PlayerID
	Slot      SlotID
	Operation OpID
	Direction Direction
	Reason    Reason
	At        time.Time
}
type Operation struct {
	ID        OpID
	Direction Direction
	Actor     Actor // trusted actor snapshot for operation proof; don't broadcast endpoint
	Deadline  time.Time
}
type Vehicle struct {
	ID                   VehicleID
	Owner                PlayerID
	Holder               PlayerID
	State                State
	Slot                 SlotID
	Descriptor           Descriptor
	Entity               EntityProof
	SharedWithParty      bool
	OperationID          OpID
	Direction            Direction
	ReservationExpiresAt time.Time
}
type record struct {
	Vehicle
	holderActor Actor
	pending     Operation
	staged      Descriptor
	last        Operation // last committed/resolved operation, only exact retry is allowed
	lastProof   EntityProof
	lastAbsent  bool
}
type player struct {
	actor                  Actor
	host, party, connected bool
}

var (
	ErrInvalidConfig = errors.New("garage: invalid config")
	ErrClock         = errors.New("garage: clock regressed")
	ErrClosed        = errors.New("garage: session closed")
	ErrModeInactive  = errors.New("garage: mode inactive")
	ErrIdentity      = errors.New("garage: invalid or stale actor identity")
	ErrUnauthorized  = errors.New("garage: operation unauthorized")
	ErrCapacity      = errors.New("garage: capacity reached")
	ErrConflict      = errors.New("garage: reused identity or entity proof")
	ErrInvalid       = errors.New("garage: invalid argument")
	ErrState         = errors.New("garage: invalid state")
	ErrProof         = errors.New("garage: missing or mismatched authoritative proof")
	ErrOperation     = errors.New("garage: unknown or stale operation")
)

type Engine struct {
	mu       sync.Mutex
	cfg      Config
	limits   Limits
	players  map[PlayerID]*player
	vehicles map[VehicleID]*record
	// Never recycle a seen native entity key, even after confirmed despawn.
	seen           map[EntityKey]struct{}
	nextOp         OpID
	now            time.Time
	active, closed bool
}

func NewEngine(cfg Config) (*Engine, error) {
	cfg.defaults()
	if !cfg.valid() {
		return nil, ErrInvalidConfig
	}
	return &Engine{cfg: cfg, limits: Limits{Slots: cfg.InitialSlots}, players: make(map[PlayerID]*player), vehicles: make(map[VehicleID]*record), seen: make(map[EntityKey]struct{})}, nil
}

func (e *Engine) begin(now time.Time) ([]Event, error) {
	if e.closed {
		return nil, ErrClosed
	}
	if now.IsZero() || now.Before(e.now) {
		return nil, ErrClock
	}
	e.now = now
	var ev []Event
	for _, i := range e.ids() {
		r := e.vehicles[i]
		if pending(r.State) && now.After(r.pending.Deadline) {
			ev = append(ev, e.quarantine(r, ReasonTimeout, now))
		}
	}
	return ev, nil
}
func pending(s State) bool { return s == StateReservedStore || s == StateReservedRetrieve }
func (e *Engine) ids() []VehicleID {
	a := make([]VehicleID, 0, len(e.vehicles))
	for k := range e.vehicles {
		a = append(a, k)
	}
	sort.Slice(a, func(i, j int) bool { return a[i] < a[j] })
	return a
}
func (e *Engine) getActor(a Actor) (*player, error) {
	p := e.players[a.ID]
	if p == nil || !p.connected || p.actor != a {
		return nil, ErrIdentity
	}
	return p, nil
}
func (e *Engine) host() PlayerID {
	for id, p := range e.players {
		if p.connected && p.host {
			return id
		}
	}
	return 0
}
func (e *Engine) endpointUsed(a Actor) bool {
	for id, p := range e.players {
		if id != a.ID && p.connected && p.actor.Endpoint == a.Endpoint {
			return true
		}
	}
	return false
}
func validActor(a Actor) bool {
	return a.ID != 0 && a.Generation != 0 && len(a.Endpoint) > 0 && len(a.Endpoint) <= 128
}
func (e *Engine) ready(a Actor) (*player, error) {
	p, err := e.getActor(a)
	if err != nil {
		return nil, err
	}
	if !e.active || e.host() == 0 {
		return nil, ErrModeInactive
	}
	return p, nil
}
func (e *Engine) newOp(a Actor, d Direction, now time.Time) (Operation, error) {
	if e.nextOp == ^OpID(0) {
		return Operation{}, ErrCapacity
	}
	e.nextOp++
	return Operation{ID: e.nextOp, Actor: a, Direction: d, Deadline: now.Add(e.cfg.ReservationTTL)}, nil
}
func (e *Engine) event(r *record, typ EventType, reason Reason, now time.Time) Event {
	return Event{Type: typ, VehicleID: r.ID, Owner: r.Owner, Actor: r.pending.Actor.ID, Slot: r.Slot, Operation: r.pending.ID, Direction: r.pending.Direction, Reason: reason, At: now}
}
func (e *Engine) quarantine(r *record, reason Reason, now time.Time) Event {
	r.State = StateQuarantined
	return e.event(r, EventOperationQuarantined, reason, now)
}
func (e *Engine) quarantineAll(reason Reason, now time.Time, match func(*record) bool) []Event {
	var ev []Event
	for _, id := range e.ids() {
		r := e.vehicles[id]
		if pending(r.State) && match(r) {
			ev = append(ev, e.quarantine(r, reason, now))
		}
	}
	return ev
}
func (e *Engine) clearPending(r *record, proof EntityProof, absent bool) {
	r.last = r.pending
	r.lastProof = proof
	r.lastAbsent = absent
	r.pending = Operation{}
	r.staged = Descriptor{}
	r.OperationID = 0
	r.Direction = 0
	r.ReservationExpiresAt = time.Time{}
}

// RegisterPlayer is trusted. A disconnected ID cannot be registered again
// in this engine. A future stable identity/reconnect system must prove
// ownership separately; current gameplay IDs alone are insufficient.
func (e *Engine) RegisterPlayer(a Actor, host bool, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if !validActor(a) || e.endpointUsed(a) {
		return ev, ErrIdentity
	}
	if p := e.players[a.ID]; p != nil {
		if p.connected && p.actor == a && p.host == host {
			return ev, nil
		}
		return ev, ErrConflict
	}
	if len(e.players) >= e.cfg.MaxPlayers {
		return ev, ErrCapacity
	}
	if host && e.host() != 0 {
		return ev, ErrConflict
	}
	e.players[a.ID] = &player{actor: a, host: host, connected: true}
	return ev, nil
}

// RebindEndpoint is trusted and requires the exact still-connected old
// actor plus its same generation. Pending operations become quarantined;
// no in-flight native effect is silently transferred to a new endpoint.
func (e *Engine) RebindEndpoint(old Actor, endpoint string, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p, err := e.getActor(old)
	if err != nil {
		return ev, err
	}
	next := old
	next.Endpoint = endpoint
	if !validActor(next) || e.endpointUsed(next) {
		return ev, ErrIdentity
	}
	if next == old {
		return ev, nil
	}
	ev = append(ev, e.quarantineAll(ReasonDisconnected, now, func(r *record) bool { return r.pending.Actor == old })...)
	p.actor = next
	for _, r := range e.vehicles {
		if r.holderActor == old {
			r.holderActor = next
		}
	}
	return ev, nil
}
func (e *Engine) SetHost(a Actor, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p, err := e.getActor(a)
	if err != nil {
		return ev, err
	}
	if p.host {
		return ev, nil
	}
	e.active = false
	ev = append(ev, e.quarantineAll(ReasonHostChanged, now, func(*record) bool { return true })...)
	for _, q := range e.players {
		q.host = false
	}
	p.host = true
	return ev, nil
}

// SetModeActive must be driven by the authenticated host + relay's
// free-roam and incompatible-mode gate, not a client permission.
func (e *Engine) SetModeActive(active bool, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if active && e.host() == 0 {
		return ev, ErrUnauthorized
	}
	e.active = active
	if !active {
		ev = append(ev, e.quarantineAll(ReasonModeEnded, now, func(*record) bool { return true })...)
	}
	return ev, nil
}
func (e *Engine) SetPartyMember(a Actor, member bool, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p, err := e.getActor(a)
	if err != nil {
		return ev, err
	}
	p.party = member
	if !member {
		ev = append(ev, e.quarantineAll(ReasonSharingRevoked, now, func(r *record) bool {
			return r.pending.Direction == Retrieve && ((r.pending.Actor == a && r.Owner != a.ID) || (r.Owner == a.ID && r.pending.Actor.ID != a.ID))
		})...)
	}
	return ev, nil
}
func (e *Engine) PlayerDisconnected(a Actor, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p := e.players[a.ID]
	if p == nil || p.actor != a {
		return ev, ErrIdentity
	}
	if !p.connected {
		return ev, nil
	}
	wasHost := p.host
	p.connected = false
	p.host = false
	p.party = false
	if wasHost {
		e.active = false
	}
	ev = append(ev, e.quarantineAll(ReasonDisconnected, now, func(r *record) bool { return wasHost || r.pending.Actor == a || r.Owner == a.ID })...)
	return ev, nil
}
func (e *Engine) pendingRetrievals() int {
	n := 0
	for _, r := range e.vehicles {
		if r.pending.ID != 0 && r.pending.Direction == Retrieve {
			n++
		}
	}
	return n
}
func (e *Engine) freshProof(proof EntityProof) error {
	if !proof.valid() {
		return ErrProof
	}
	if _, seen := e.seen[proof.Key]; seen {
		return ErrConflict
	}
	if len(e.seen) >= e.cfg.MaxEntityKeys {
		return ErrCapacity
	}
	return nil
}

// RegisterVehicle is trusted: the adapter must verify the exact non-replica
// vehicle exists and belongs to the authenticated owner, using an authoritative
// entity registry and current accepted vehicle state.
func (e *Engine) RegisterVehicle(id VehicleID, owner Actor, desc Descriptor, proof EntityProof, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if _, err = e.ready(owner); err != nil {
		return ev, err
	}
	if id == 0 || !desc.valid() || proof.Model != desc.Model {
		return ev, ErrInvalid
	}
	if r := e.vehicles[id]; r != nil {
		if r.State == StateOut && r.Owner == owner.ID && r.holderActor == owner && r.Entity == proof && r.Descriptor == desc {
			return ev, nil
		}
		return ev, ErrConflict
	}
	if len(e.vehicles) >= e.cfg.MaxVehicles || len(e.seen)+e.pendingRetrievals() >= e.cfg.MaxEntityKeys {
		return ev, ErrCapacity
	}
	if err = e.freshProof(proof); err != nil {
		return ev, err
	}
	e.seen[proof.Key] = struct{}{}
	e.vehicles[id] = &record{Vehicle: Vehicle{ID: id, Owner: owner.ID, Holder: owner.ID, State: StateOut, Descriptor: desc, Entity: proof}, holderActor: owner}
	return append(ev, Event{Type: EventVehicleRegistered, VehicleID: id, Owner: owner.ID, Actor: owner.ID, At: now}), nil
}
func (e *Engine) pickSlot(preferred SlotID) (SlotID, error) {
	occupied := make(map[SlotID]bool)
	for _, r := range e.vehicles {
		if r.Slot != 0 {
			occupied[r.Slot] = true
		}
	}
	if preferred != 0 {
		if int(preferred) > e.limits.Slots || occupied[preferred] {
			return 0, ErrCapacity
		}
		return preferred, nil
	}
	for i := 1; i <= e.limits.Slots; i++ {
		if !occupied[SlotID(i)] {
			return SlotID(i), nil
		}
	}
	return 0, ErrCapacity
}
func (e *Engine) reserve(r *record, op Operation, state State) {
	r.pending = op
	r.State = state
	r.OperationID = op.ID
	r.Direction = op.Direction
	r.ReservationExpiresAt = op.Deadline
}

// StoreVehicle reserves a slot but does NOT claim storage. The adapter may
// start a single idempotent despawn only after receiving EventOperationReserved.
// Proof must match the held actual entity; physical garage proximity is
// separately required by the trusted adapter.
func (e *Engine) StoreVehicle(a Actor, id VehicleID, desc Descriptor, preferred SlotID, proof EntityProof, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p, err := e.ready(a)
	if err != nil {
		return ev, err
	}
	r := e.vehicles[id]
	if r == nil {
		return ev, ErrInvalid
	}
	if r.State == StateReservedStore && r.pending.Actor == a && r.Entity == proof && r.staged == desc && (preferred == 0 || preferred == r.Slot) {
		return ev, nil
	}
	if r.State == StateStored && r.last.Direction == Store && r.last.Actor == a && r.lastProof == proof && r.lastAbsent && r.Descriptor == desc && (preferred == 0 || preferred == r.Slot) {
		return ev, nil
	}
	if r.State != StateOut {
		return ev, ErrState
	}
	if r.holderActor != a {
		return ev, ErrUnauthorized
	}
	if r.Entity != proof || proof.Model != desc.Model || !desc.valid() {
		return ev, ErrProof
	}
	if e.limits.Policy == StoreHostOnly && !p.host || e.limits.Policy == StorePartyOnly && !p.party {
		return ev, ErrUnauthorized
	}
	if e.limits.MaxStoredPerPlayer > 0 {
		n := 0
		for _, q := range e.vehicles {
			if q.Owner == r.Owner && q.Slot != 0 {
				n++
			}
		}
		if n >= e.limits.MaxStoredPerPlayer {
			return ev, ErrCapacity
		}
	}
	slot, err := e.pickSlot(preferred)
	if err != nil {
		return ev, err
	}
	op, err := e.newOp(a, Store, now)
	if err != nil {
		return ev, err
	}
	r.Slot = slot
	r.staged = desc
	e.reserve(r, op, StateReservedStore)
	return append(ev, e.event(r, EventOperationReserved, ReasonNone, now)), nil
}

// ConfirmStored is trusted: exact operation and actual entity proof verified
// absent in authoritative registry. Timeout/cancel => quarantine, not stored.
// A late positive absence proof may safely resolve the quarantined store.
func (e *Engine) ConfirmStored(id VehicleID, op OpID, absent EntityProof, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	r := e.vehicles[id]
	if r == nil {
		return ev, ErrInvalid
	}
	if r.last.ID == op && op != 0 && r.last.Direction == Store && r.lastProof == absent && r.lastAbsent {
		return ev, nil
	}
	if r.pending.ID != op || op == 0 || r.pending.Direction != Store || !(r.State == StateReservedStore || r.State == StateQuarantined) {
		return ev, ErrOperation
	}
	if !absent.valid() || r.Entity != absent {
		return ev, ErrProof
	}
	x := e.event(r, EventOperationCommitted, ReasonNone, now)
	r.State = StateStored
	r.Descriptor = r.staged
	r.Entity = EntityProof{}
	r.Holder = 0
	r.holderActor = Actor{}
	e.clearPending(r, absent, true)
	return append(ev, x), nil
}
func (e *Engine) canRetrieve(a Actor, p *player, r *record) bool {
	owner := e.players[r.Owner]
	return owner != nil && owner.connected && (a.ID == r.Owner || r.SharedWithParty && p.party && owner.party)
}

// RetrieveVehicle reserves a stored record; actual native spawn is external
// and must be keyed by this operation ID, exactly once.
func (e *Engine) RetrieveVehicle(a Actor, id VehicleID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p, err := e.ready(a)
	if err != nil {
		return ev, err
	}
	r := e.vehicles[id]
	if r == nil {
		return ev, ErrInvalid
	}
	if r.State == StateReservedRetrieve && r.pending.Actor == a {
		return ev, nil
	}
	if r.State == StateOut && r.last.Direction == Retrieve && r.last.Actor == a && r.holderActor == a {
		return ev, nil
	}
	if r.State != StateStored {
		return ev, ErrState
	}
	if !e.canRetrieve(a, p, r) {
		return ev, ErrUnauthorized
	}
	if len(e.seen)+e.pendingRetrievals() >= e.cfg.MaxEntityKeys {
		return ev, ErrCapacity
	}
	op, err := e.newOp(a, Retrieve, now)
	if err != nil {
		return ev, err
	}
	e.reserve(r, op, StateReservedRetrieve)
	return append(ev, e.event(r, EventOperationReserved, ReasonNone, now)), nil
}

// ConfirmRetrieved is trusted and requires a newly verified actual entity,
// exact operation and the original actor generation. Late/unknown outcomes
// cannot commit normally; quarantine persists until an absence reconciliation.
func (e *Engine) ConfirmRetrieved(id VehicleID, op OpID, a Actor, proof EntityProof, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	r := e.vehicles[id]
	if r == nil {
		return ev, ErrInvalid
	}
	if r.last.ID == op && op != 0 && r.last.Direction == Retrieve && r.last.Actor == a && r.lastProof == proof && !r.lastAbsent {
		return ev, nil
	}
	if r.pending.ID != op || op == 0 || r.pending.Actor != a || r.pending.Direction != Retrieve || r.State != StateReservedRetrieve {
		return ev, ErrOperation
	}
	p, err := e.ready(a)
	if err != nil {
		return ev, err
	}
	if !e.canRetrieve(a, p, r) {
		return ev, ErrUnauthorized
	}
	if proof.Model != r.Descriptor.Model {
		return ev, ErrProof
	}
	if err = e.freshProof(proof); err != nil {
		return ev, err
	}
	e.seen[proof.Key] = struct{}{}
	x := e.event(r, EventOperationCommitted, ReasonNone, now)
	r.State = StateOut
	r.Slot = 0
	r.Holder = a.ID
	r.holderActor = a
	r.Entity = proof
	e.clearPending(r, proof, false)
	return append(ev, x), nil
}

// CancelOperation by authorized actor/host cannot assume the native
// operation didn't occur. The exact slot stays locked in quarantine.
func (e *Engine) CancelOperation(a Actor, id VehicleID, op OpID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p, err := e.getActor(a)
	if err != nil {
		return ev, err
	}
	r := e.vehicles[id]
	if r == nil {
		return ev, ErrInvalid
	}
	if r.pending.ID != op || op == 0 {
		return ev, ErrOperation
	}
	if r.pending.Actor != a && !p.host && r.Owner != a.ID {
		return ev, ErrUnauthorized
	}
	if r.State == StateQuarantined {
		return ev, nil
	}
	if !pending(r.State) {
		return ev, ErrState
	}
	return append(ev, e.quarantine(r, ReasonCancelled, now)), nil
}

// ResolveRetrievalAbsent is trusted: the authoritative registry confirms the
// exact op cannot subsequently create an entity (cancelled before dispatch,
// or completed cleanup with any spawned entity demonstrably absent). A
// network timeout by itself NEVER qualifies. Retire any actual spawned proof.
func (e *Engine) ResolveRetrievalAbsent(id VehicleID, op OpID, retired EntityProof, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	r := e.vehicles[id]
	if r == nil {
		return ev, ErrInvalid
	}
	if r.last.ID == op && op != 0 && r.last.Direction == Retrieve && r.lastAbsent && r.lastProof == retired {
		return ev, nil
	}
	if r.pending.ID != op || op == 0 || r.pending.Direction != Retrieve || r.State != StateQuarantined {
		return ev, ErrOperation
	}
	if retired != (EntityProof{}) {
		if retired.Model != r.Descriptor.Model {
			return ev, ErrProof
		}
		if err = e.freshProof(retired); err != nil {
			return ev, err
		}
		e.seen[retired.Key] = struct{}{}
	}
	x := e.event(r, EventOperationReconciled, ReasonNone, now)
	r.State = StateStored
	e.clearPending(r, retired, true)
	return append(ev, x), nil
}

// ResolveStorePresent is a trusted reconciliation only after the registry
// proves the exact original entity still exists and seals the operation so no
// late despawn can occur. The adapter may release the reserved garage slot.
func (e *Engine) ResolveStorePresent(id VehicleID, op OpID, present EntityProof, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	r := e.vehicles[id]
	if r == nil {
		return ev, ErrInvalid
	}
	if r.last.ID == op && op != 0 && r.last.Direction == Store && !r.lastAbsent && r.lastProof == present {
		return ev, nil
	}
	if r.pending.ID != op || op == 0 || r.pending.Direction != Store || r.State != StateQuarantined {
		return ev, ErrOperation
	}
	if !present.valid() || r.Entity != present {
		return ev, ErrProof
	}
	x := e.event(r, EventOperationReconciled, ReasonNone, now)
	r.State = StateOut
	r.Slot = 0
	e.clearPending(r, present, false)
	return append(ev, x), nil
}

// SetSharedWithParty is owner-only. Revocation quarantines a pending
// borrow rather than silently permitting a late spawn or restoring storage.
func (e *Engine) SetSharedWithParty(a Actor, id VehicleID, shared bool, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if _, err = e.ready(a); err != nil {
		return ev, err
	}
	r := e.vehicles[id]
	if r == nil || r.State == StateRemoved {
		return ev, ErrInvalid
	}
	if r.Owner != a.ID {
		return ev, ErrUnauthorized
	}
	if r.SharedWithParty == shared {
		return ev, nil
	}
	r.SharedWithParty = shared
	if !shared && r.State == StateReservedRetrieve && r.pending.Actor.ID != r.Owner {
		ev = append(ev, e.quarantine(r, ReasonSharingRevoked, now))
	}
	return append(ev, Event{Type: EventSharingChanged, VehicleID: id, Actor: a.ID, Owner: r.Owner, At: now}), nil
}
func (e *Engine) SetLimits(a Actor, l Limits, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p, err := e.ready(a)
	if err != nil {
		return ev, err
	}
	if !p.host {
		return ev, ErrUnauthorized
	}
	if l.Slots < 0 || l.Slots > e.cfg.MaxSlots || l.Policy > StoreHostOnly || l.MaxStoredPerPlayer < 0 || l.MaxStoredPerPlayer > e.cfg.MaxSlots {
		return ev, ErrInvalid
	}
	for _, r := range e.vehicles {
		if int(r.Slot) > l.Slots {
			return ev, ErrCapacity
		}
	}
	if e.limits == l {
		return ev, nil
	}
	e.limits = l
	return append(ev, Event{Type: EventLimitsChanged, Actor: a.ID, At: now}), nil
}

// RemoveVehicle only retires a confirmed stored record, never an unknown or
// live world entity. Tombstone and all seen entity keys remain reserved.
func (e *Engine) RemoveVehicle(a Actor, id VehicleID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p, err := e.ready(a)
	if err != nil {
		return ev, err
	}
	r := e.vehicles[id]
	if r == nil {
		return ev, ErrInvalid
	}
	if r.Owner != a.ID && !p.host {
		return ev, ErrUnauthorized
	}
	if r.State == StateRemoved {
		return ev, nil
	}
	if r.State != StateStored {
		return ev, ErrState
	}
	r.State = StateRemoved
	r.Slot = 0
	return append(ev, Event{Type: EventVehicleRemoved, VehicleID: id, Owner: r.Owner, Actor: a.ID, At: now}), nil
}

// RetireOut is trusted destruction/absence confirmation for an exact live
// entity. No game mutation here. Pending stores must use ConfirmStored.
func (e *Engine) RetireOut(id VehicleID, absent EntityProof, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	r := e.vehicles[id]
	if r == nil {
		return ev, ErrInvalid
	}
	if r.State == StateRemoved && r.Entity == absent && absent.valid() {
		return ev, nil
	}
	if r.State != StateOut || !absent.valid() || r.Entity != absent {
		return ev, ErrProof
	}
	r.State = StateRemoved
	r.Holder = 0
	r.holderActor = Actor{}
	return append(ev, Event{Type: EventVehicleRemoved, VehicleID: id, Owner: r.Owner, At: now}), nil
}
func (e *Engine) Tick(now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	return e.begin(now)
}

// CloseSession stops operations and quarantines unresolved operations. The
// native adapter must separately retire/reconcile its exact effect registry
// and block all later effects before dropping this engine.
func (e *Engine) CloseSession(now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if e.closed {
		return nil, nil
	}
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	e.active = false
	e.closed = true
	return append(ev, e.quarantineAll(ReasonModeEnded, now, func(*record) bool { return true })...), nil
}
func (e *Engine) Vehicle(id VehicleID) (Vehicle, bool) {
	e.mu.Lock()
	defer e.mu.Unlock()
	r := e.vehicles[id]
	if r == nil {
		return Vehicle{}, false
	}
	return r.Vehicle, true
}
func (e *Engine) Vehicles() []Vehicle {
	e.mu.Lock()
	defer e.mu.Unlock()
	out := make([]Vehicle, 0, len(e.vehicles))
	for _, id := range e.ids() {
		out = append(out, e.vehicles[id].Vehicle)
	}
	return out
}
func (e *Engine) Limits() Limits { e.mu.Lock(); defer e.mu.Unlock(); return e.limits }
