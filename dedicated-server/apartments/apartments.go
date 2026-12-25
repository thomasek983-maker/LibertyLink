// Package apartments is a protocol-neutral, virtual ownership and consensual
// visit state machine, based on Muse's independent design. This package never
// teleports players, enters an interior, changes a save or asserts physical
// presence from an invitation acceptance. Only trusted observed entry/exit
// callbacks may change confirmed occupancy.
package apartments

import (
	"errors"
	"sort"
	"sync"
	"time"
)

type PlayerID uint64
type ApartmentID uint64
type InviteID uint64
type Actor struct {
	ID         PlayerID
	Endpoint   string
	Generation uint64
}
type Descriptor struct{ Location, Interior uint32 }
type Limits struct {
	MaxApartments, MaxPerOwner, MaxVisitors int
	InviteTTL                               time.Duration
}
type Config struct {
	MaxPlayers, MaxHistory, MaxInvites int
	Limits                             Limits
	ArrivalTTL                         time.Duration
}
type InviteState uint8

const (
	InvitePending  InviteState = iota + 1
	InviteReserved             // accepted but physical arrival not observed
	InvitePresent
	InviteDeclined
	InviteExpired
	InviteCancelled
	InviteEnded
)

type PresenceState uint8

const (
	PresenceReserved PresenceState = iota + 1
	PresenceConfirmed
	PresenceRevoked // access ended; trusted exit reconciliation pending
)

type EventType uint8

const (
	EventClaimed EventType = iota + 1
	EventOwnerPresent
	EventInvited
	EventVisitReserved
	EventVisitPresent
	EventInviteEnded
	EventPresenceRevoked
	EventExitObserved
	EventReleased
	EventLimitsChanged
)

type Event struct {
	Type         EventType
	Apartment    ApartmentID
	Owner, Guest PlayerID
	Invite       InviteID
	At           time.Time
}
type Invitation struct {
	ID        InviteID
	RequestID uint64
	Guest     PlayerID
	State     InviteState
	ExpiresAt time.Time
}
type Presence struct {
	Apartment ApartmentID
	Token     uint64 // specific occupancy incarnation, never zero
	Invite    InviteID
	State     PresenceState
	Owner     bool
	Deadline  time.Time
}
type Apartment struct {
	ID           ApartmentID
	Owner        PlayerID
	Descriptor   Descriptor
	Released     bool
	OwnerPresent bool
	Visitors     []PlayerID
	Invites      []Invitation
}
type unit struct {
	Apartment
	inv map[PlayerID]Invitation
}
type player struct {
	actor           Actor
	lastOwnerEntry  uint64
	connected, host bool
}
type hold struct {
	Presence
	actor Actor
}

var (
	ErrConfig   = errors.New("apartments: invalid config")
	ErrClock    = errors.New("apartments: clock regressed")
	ErrClosed   = errors.New("apartments: session closed")
	ErrIdentity = errors.New("apartments: stale or unverified actor")
	ErrMode     = errors.New("apartments: mode inactive")
	ErrRole     = errors.New("apartments: unauthorized role")
	ErrLimit    = errors.New("apartments: capacity reached")
	ErrConflict = errors.New("apartments: duplicate id or location")
	ErrState    = errors.New("apartments: invalid state")
	ErrInvite   = errors.New("apartments: stale or mismatched invitation")
	ErrPresence = errors.New("apartments: presence or exit unresolved")
	ErrInvalid  = errors.New("apartments: invalid argument")
)

type Engine struct {
	mu             sync.Mutex
	cfg            Config
	limits         Limits
	players        map[PlayerID]*player
	units          map[ApartmentID]*unit // tombstones retained, including location key
	holds          map[PlayerID]*hold    // at most one occupancy/reservation per identity
	nextInvite     InviteID
	now            time.Time
	active, closed bool
}

func NewEngine(c Config) (*Engine, error) {
	if c.MaxPlayers == 0 {
		c.MaxPlayers = 4
	}
	if c.MaxHistory == 0 {
		c.MaxHistory = 64
	}
	if c.MaxInvites == 0 {
		c.MaxInvites = 256
	}
	if c.Limits == (Limits{}) {
		c.Limits = Limits{MaxApartments: 4, MaxPerOwner: 1, MaxVisitors: 3, InviteTTL: time.Minute}
	}
	if c.ArrivalTTL == 0 {
		c.ArrivalTTL = 30 * time.Second
	}
	if c.MaxPlayers < 1 || c.MaxPlayers > 4 || c.MaxHistory < 1 || c.MaxHistory > 128 || c.MaxInvites < 1 || c.MaxInvites > 1024 || c.ArrivalTTL <= 0 || c.ArrivalTTL > time.Minute || !validLimits(c, c.Limits) {
		return nil, ErrConfig
	}
	return &Engine{cfg: c, limits: c.Limits, players: make(map[PlayerID]*player), units: make(map[ApartmentID]*unit), holds: make(map[PlayerID]*hold)}, nil
}
func validLimits(c Config, l Limits) bool {
	return l.MaxApartments >= 0 && l.MaxApartments <= 16 && l.MaxApartments <= c.MaxHistory && l.MaxPerOwner >= 0 && l.MaxPerOwner <= l.MaxApartments && l.MaxVisitors >= 0 && l.MaxVisitors <= 3 && l.InviteTTL > 0 && l.InviteTTL <= 10*time.Minute
}
func validActor(a Actor) bool {
	return a.ID != 0 && a.Generation != 0 && len(a.Endpoint) > 0 && len(a.Endpoint) <= 128
}
func (e *Engine) auth(a Actor) (*player, error) {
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
func (e *Engine) ready(a Actor) (*player, error) {
	p, err := e.auth(a)
	if err != nil {
		return nil, err
	}
	if !e.active || e.host() == 0 {
		return nil, ErrMode
	}
	return p, nil
}
func (e *Engine) ids() []ApartmentID {
	a := make([]ApartmentID, 0, len(e.units))
	for k := range e.units {
		a = append(a, k)
	}
	sort.Slice(a, func(i, j int) bool { return a[i] < a[j] })
	return a
}
func (e *Engine) guestIDs(u *unit) []PlayerID {
	a := make([]PlayerID, 0, len(u.inv))
	for k := range u.inv {
		a = append(a, k)
	}
	sort.Slice(a, func(i, j int) bool { return a[i] < a[j] })
	return a
}
func (e *Engine) occupancyIDs() []PlayerID {
	a := make([]PlayerID, 0, len(e.holds))
	for k := range e.holds {
		a = append(a, k)
	}
	sort.Slice(a, func(i, j int) bool { return a[i] < a[j] })
	return a
}
func (e *Engine) unit(id ApartmentID) (*unit, error) {
	u := e.units[id]
	if u == nil || u.Released {
		return nil, ErrState
	}
	return u, nil
}
func (e *Engine) ev(u *unit, typ EventType, guest PlayerID, id InviteID, now time.Time) Event {
	return Event{Type: typ, Apartment: u.ID, Owner: u.Owner, Guest: guest, Invite: id, At: now}
}
func (e *Engine) revokeHold(h *hold, now time.Time) []Event {
	if h.State == PresenceRevoked {
		return nil
	}
	h.State = PresenceRevoked
	u := e.units[h.Apartment]
	if !h.Owner {
		in := u.inv[h.actor.ID]
		if in.ID == h.Invite {
			in.State = InviteEnded
			u.inv[h.actor.ID] = in
		}
	}
	return []Event{e.ev(u, EventPresenceRevoked, h.actor.ID, h.Invite, now)}
}
func (e *Engine) cancelUnit(u *unit, now time.Time, ownerToo bool) []Event {
	var ev []Event
	for _, g := range e.guestIDs(u) {
		in := u.inv[g]
		if in.State == InvitePending {
			in.State = InviteCancelled
			u.inv[g] = in
			ev = append(ev, e.ev(u, EventInviteEnded, g, in.ID, now))
		}
	}
	for _, g := range e.occupancyIDs() {
		h := e.holds[g]
		if h.Apartment == u.ID && (!h.Owner || ownerToo) {
			ev = append(ev, e.revokeHold(h, now)...)
		}
	}
	return ev
}
func (e *Engine) cancelAll(now time.Time) []Event {
	var ev []Event
	for _, id := range e.ids() {
		ev = append(ev, e.cancelUnit(e.units[id], now, true)...)
	}
	return ev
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
	for _, id := range e.ids() {
		u := e.units[id]
		for _, g := range e.guestIDs(u) {
			in := u.inv[g]
			if in.State == InvitePending && now.After(in.ExpiresAt) {
				in.State = InviteExpired
				u.inv[g] = in
				ev = append(ev, e.ev(u, EventInviteEnded, g, in.ID, now))
			}
		}
	}
	for _, g := range e.occupancyIDs() {
		h := e.holds[g]
		if h.State == PresenceReserved && now.After(h.Deadline) {
			ev = append(ev, e.revokeHold(h, now)...)
		}
	}
	return ev, nil
}
func (e *Engine) ownerPresent(u *unit) bool {
	h := e.holds[u.Owner]
	return h != nil && h.Owner && h.Apartment == u.ID && h.State == PresenceConfirmed
}
func (e *Engine) visitorCount(id ApartmentID) int {
	n := 0
	for _, h := range e.holds {
		if !h.Owner && h.Apartment == id {
			n++
		}
	}
	return n
} // includes revoked until exit

// RegisterPlayer is trusted; no disconnected identity reuse or automatic
// ownership restoration from a gameplay peer ID.
func (e *Engine) RegisterPlayer(a Actor, host bool, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if !validActor(a) {
		return ev, ErrIdentity
	}
	if p := e.players[a.ID]; p != nil {
		if p.connected && p.actor == a && p.host == host {
			return ev, nil
		}
		return ev, ErrConflict
	}
	for _, p := range e.players {
		if p.connected && p.actor.Endpoint == a.Endpoint {
			return ev, ErrConflict
		}
	}
	if len(e.players) >= e.cfg.MaxPlayers {
		return ev, ErrLimit
	}
	if host && e.host() != 0 {
		return ev, ErrRole
	}
	e.players[a.ID] = &player{actor: a, connected: true, host: host}
	return ev, nil
}
func (e *Engine) SetHost(a Actor, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p, err := e.auth(a)
	if err != nil {
		return ev, err
	}
	if p.host {
		return ev, nil
	}
	e.active = false
	ev = append(ev, e.cancelAll(now)...)
	for _, q := range e.players {
		q.host = false
	}
	p.host = true
	return ev, nil
}
func (e *Engine) SetModeActive(active bool, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if active && e.host() == 0 {
		return ev, ErrRole
	}
	e.active = active
	if !active {
		ev = append(ev, e.cancelAll(now)...)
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
	if wasHost {
		e.active = false
		return append(ev, e.cancelAll(now)...), nil
	}
	if h := e.holds[a.ID]; h != nil {
		ev = append(ev, e.revokeHold(h, now)...)
	}
	for _, id := range e.ids() {
		u := e.units[id]
		if u.Owner == a.ID {
			ev = append(ev, e.cancelUnit(u, now, true)...)
			continue
		}
		in, ok := u.inv[a.ID]
		if ok && in.State == InvitePending {
			in.State = InviteCancelled
			u.inv[a.ID] = in
			ev = append(ev, e.ev(u, EventInviteEnded, a.ID, in.ID, now))
		}
	}
	return ev, nil
}

// ClaimApartment is trusted adapter dispatch after explicit player claim at
// an allowlisted verified building/interior, not arbitrary supplied coords.
func (e *Engine) ClaimApartment(a Actor, id ApartmentID, d Descriptor, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if _, err = e.ready(a); err != nil {
		return ev, err
	}
	if id == 0 || d.Location == 0 || d.Interior == 0 {
		return ev, ErrInvalid
	}
	if u := e.units[id]; u != nil {
		if !u.Released && u.Owner == a.ID && u.Descriptor == d {
			return ev, nil
		}
		return ev, ErrConflict
	}
	live, owned := 0, 0
	for _, u := range e.units {
		if u.Descriptor == d || u.Descriptor.Location == d.Location {
			return ev, ErrConflict
		}
		if !u.Released {
			live++
			if u.Owner == a.ID {
				owned++
			}
		}
	}
	if len(e.units) >= e.cfg.MaxHistory || live >= e.limits.MaxApartments || owned >= e.limits.MaxPerOwner {
		return ev, ErrLimit
	}
	u := &unit{Apartment: Apartment{ID: id, Owner: a.ID, Descriptor: d}, inv: make(map[PlayerID]Invitation)}
	e.units[id] = u
	return append(ev, e.ev(u, EventClaimed, a.ID, 0, now)), nil
}

// ObserveOwnerEntered is trusted observed arrival after owner's explicit
// entry. Never trigger a teleport or mark presence from an input request.
func (e *Engine) ObserveOwnerEntered(a Actor, id ApartmentID, observed Descriptor, entryToken uint64, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if _, err = e.ready(a); err != nil {
		return ev, err
	}
	u, err := e.unit(id)
	if err != nil {
		return ev, err
	}
	if u.Owner != a.ID || u.Descriptor != observed {
		return ev, ErrRole
	}
	if h := e.holds[a.ID]; h != nil {
		if h.Owner && h.Apartment == id && h.actor == a && h.State == PresenceConfirmed && h.Token == entryToken {
			return ev, nil
		}
		return ev, ErrPresence
	}
	p := e.players[a.ID]
	if entryToken == 0 || entryToken <= p.lastOwnerEntry {
		return ev, ErrPresence
	}
	p.lastOwnerEntry = entryToken
	e.holds[a.ID] = &hold{Presence: Presence{Apartment: id, Token: entryToken, Owner: true, State: PresenceConfirmed}, actor: a}
	return append(ev, e.ev(u, EventOwnerPresent, a.ID, 0, now)), nil
}

// Invite only the confirmed present owner, exact connected guest. No
// guest becomes present or is moved by the invitation.
func (e *Engine) Invite(a Actor, id ApartmentID, g Actor, requestID uint64, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if _, err = e.ready(a); err != nil {
		return ev, err
	}
	if _, err = e.auth(g); err != nil {
		return ev, err
	}
	u, err := e.unit(id)
	if err != nil {
		return ev, err
	}
	if u.Owner != a.ID || g.ID == a.ID || !e.ownerPresent(u) {
		return ev, ErrRole
	}
	if h := e.holds[g.ID]; h != nil {
		return ev, ErrPresence
	}
	if requestID == 0 {
		return ev, ErrInvite
	}
	if in, ok := u.inv[g.ID]; ok {
		if requestID <= in.RequestID {
			return ev, nil
		}
		if in.State == InvitePending {
			in.RequestID = requestID
			u.inv[g.ID] = in
			return ev, nil
		}
	}
	if int(e.nextInvite) >= e.cfg.MaxInvites {
		return ev, ErrLimit
	}
	e.nextInvite++
	in := Invitation{ID: e.nextInvite, RequestID: requestID, Guest: g.ID, State: InvitePending, ExpiresAt: now.Add(e.limits.InviteTTL)}
	u.inv[g.ID] = in
	return append(ev, e.ev(u, EventInvited, g.ID, in.ID, now)), nil
}

// AcceptInvite reserves capacity for exact outstanding invitation. It
// does NOT constitute arrival or authorize movement; the player still
// enters the allowed location through a verified normal interaction.
func (e *Engine) AcceptInvite(a Actor, id ApartmentID, invite InviteID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if _, err = e.ready(a); err != nil {
		return ev, err
	}
	u, err := e.unit(id)
	if err != nil {
		return ev, err
	}
	in, ok := u.inv[a.ID]
	if !ok || in.ID != invite || invite == 0 {
		return ev, ErrInvite
	}
	if h := e.holds[a.ID]; h != nil {
		if h.Apartment == id && h.Invite == invite && h.actor == a && (h.State == PresenceReserved || h.State == PresenceConfirmed) {
			return ev, nil
		}
		return ev, ErrPresence
	}
	if in.State != InvitePending || !e.ownerPresent(u) {
		return ev, ErrInvite
	}
	if e.visitorCount(id) >= e.limits.MaxVisitors {
		return ev, ErrLimit
	}
	in.State = InviteReserved
	u.inv[a.ID] = in
	e.holds[a.ID] = &hold{Presence: Presence{Apartment: id, Token: uint64(invite), Invite: invite, State: PresenceReserved, Deadline: now.Add(e.cfg.ArrivalTTL)}, actor: a}
	return append(ev, e.ev(u, EventVisitReserved, a.ID, invite, now)), nil
}

// ObserveVisitorEntered is trusted actual arrival matching reserved exact
// invite, actor generation and descriptor. No user/peer ACK alone suffices.
func (e *Engine) ObserveVisitorEntered(a Actor, id ApartmentID, invite InviteID, observed Descriptor, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if _, err = e.ready(a); err != nil {
		return ev, err
	}
	u, err := e.unit(id)
	if err != nil {
		return ev, err
	}
	h := e.holds[a.ID]
	if h == nil || h.actor != a || h.Owner || h.Apartment != id || h.Invite != invite || invite == 0 || observed != u.Descriptor {
		return ev, ErrPresence
	}
	if h.State == PresenceConfirmed {
		return ev, nil
	}
	if h.State != PresenceReserved || !e.ownerPresent(u) {
		return ev, ErrPresence
	}
	in := u.inv[a.ID]
	if in.ID != invite || in.State != InviteReserved {
		return ev, ErrInvite
	}
	in.State = InvitePresent
	u.inv[a.ID] = in
	h.State = PresenceConfirmed
	h.Deadline = time.Time{}
	return append(ev, e.ev(u, EventVisitPresent, a.ID, invite, now)), nil
}

// Exit request revokes access immediately, but never claims physical exit.
// Trusted ObserveExit must reconcile actual absence (including no arrival).
func (e *Engine) Leave(a Actor, id ApartmentID, token uint64, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if _, err = e.auth(a); err != nil {
		return ev, err
	}
	h := e.holds[a.ID]
	if h == nil {
		return ev, nil
	}
	if h.actor != a || h.Apartment != id || h.Token != token {
		return ev, ErrPresence
	}
	ev = append(ev, e.revokeHold(h, now)...)
	if h.Owner {
		ev = append(ev, e.cancelUnit(e.units[id], now, false)...)
	}
	return ev, nil
}

// ObserveExit is trusted proof of actual absence for the same actor
// generation, apartment, specific occupancy invitation. May reconcile
// disconnected or revoked guests; stale events cannot free newer occupancy.
func (e *Engine) ObserveExit(a Actor, id ApartmentID, token uint64, now time.Time) ([]Event, error) {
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
	h := e.holds[a.ID]
	if h == nil {
		return ev, nil
	}
	if h.actor != a || h.Apartment != id || h.Token != token {
		return ev, ErrPresence
	}
	ev = append(ev, e.revokeHold(h, now)...)
	u := e.units[id]
	if h.Owner {
		ev = append(ev, e.cancelUnit(u, now, false)...)
	}
	delete(e.holds, a.ID)
	return append(ev, e.ev(u, EventExitObserved, a.ID, h.Invite, now)), nil
}
func (e *Engine) DeclineInvite(a Actor, id ApartmentID, invite InviteID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	if _, err = e.auth(a); err != nil {
		return ev, err
	}
	u, err := e.unit(id)
	if err != nil {
		return ev, err
	}
	in, ok := u.inv[a.ID]
	if !ok || in.ID != invite || invite == 0 {
		return ev, ErrInvite
	}
	if in.State == InviteDeclined {
		return ev, nil
	}
	if in.State != InvitePending {
		return ev, ErrState
	}
	in.State = InviteDeclined
	u.inv[a.ID] = in
	return append(ev, e.ev(u, EventInviteEnded, a.ID, invite, now)), nil
}

// Cancel or remove access only; never issue forced relocation.
func (e *Engine) RevokeGuest(a Actor, id ApartmentID, g PlayerID, invite InviteID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p, err := e.auth(a)
	if err != nil {
		return ev, err
	}
	u, err := e.unit(id)
	if err != nil {
		return ev, err
	}
	if a.ID != u.Owner && !p.host {
		return ev, ErrRole
	}
	in, ok := u.inv[g]
	if !ok || in.ID != invite || invite == 0 {
		return ev, ErrInvite
	}
	if in.State == InvitePending {
		in.State = InviteCancelled
		u.inv[g] = in
		return append(ev, e.ev(u, EventInviteEnded, g, invite, now)), nil
	}
	if h := e.holds[g]; h != nil && h.Apartment == id && h.Invite == invite {
		return append(ev, e.revokeHold(h, now)...), nil
	}
	return ev, nil
}
func (e *Engine) ReleaseApartment(a Actor, id ApartmentID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(now)
	if err != nil {
		return ev, err
	}
	p, err := e.auth(a)
	if err != nil {
		return ev, err
	}
	u := e.units[id]
	if u == nil {
		return ev, ErrInvalid
	}
	if u.Owner != a.ID && !p.host {
		return ev, ErrRole
	}
	if u.Released {
		return ev, nil
	}
	ev = append(ev, e.cancelUnit(u, now, true)...)
	u.Released = true
	return append(ev, e.ev(u, EventReleased, a.ID, 0, now)), nil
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
		return ev, ErrRole
	}
	if !validLimits(e.cfg, l) {
		return ev, ErrInvalid
	}
	live := 0
	for _, u := range e.units {
		if !u.Released {
			live++
			if e.visitorCount(u.ID) > l.MaxVisitors {
				return ev, ErrLimit
			}
		}
	}
	if live > l.MaxApartments {
		return ev, ErrLimit
	}
	if l == e.limits {
		return ev, nil
	}
	e.limits = l
	return append(ev, Event{Type: EventLimitsChanged, Guest: a.ID, At: now}), nil
}
func (e *Engine) Tick(now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	return e.begin(now)
}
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
	return append(ev, e.cancelAll(now)...), nil
}
func (e *Engine) Apartment(id ApartmentID) (Apartment, bool) {
	e.mu.Lock()
	defer e.mu.Unlock()
	u := e.units[id]
	if u == nil {
		return Apartment{}, false
	}
	a := u.Apartment
	a.OwnerPresent = e.ownerPresent(u)
	for _, id := range e.occupancyIDs() {
		h := e.holds[id]
		if h.Apartment == u.ID && !h.Owner && h.State == PresenceConfirmed {
			a.Visitors = append(a.Visitors, id)
		}
	}
	for _, g := range e.guestIDs(u) {
		a.Invites = append(a.Invites, u.inv[g])
	}
	return a, true
}
func (e *Engine) Presence(id PlayerID) (Presence, bool) {
	e.mu.Lock()
	defer e.mu.Unlock()
	h := e.holds[id]
	if h == nil {
		return Presence{}, false
	}
	return h.Presence, true
}
