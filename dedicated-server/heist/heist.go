// Package heist is a protocol-neutral fictional GTA IV cooperative game
// activity, based on Muse's independent state-machine design. This package
// never creates actual game entities, network commands, money or save state.
// Objective success is accepted only via trusted adapter observation.
package heist

import (
	"errors"
	"sort"
	"sync"
	"time"
)

type PlayerID uint64
type HeistID uint64
type AssignmentID uint64
type AttemptID uint64
type Actor struct {
	ID         PlayerID
	Endpoint   string
	Generation uint64
}
type Role uint8

const (
	RoleNone Role = iota
	RoleDriver
	RoleGunner
	RoleTechnician
	RoleLookout
)

type ObjectiveKind uint8

const (
	Reach ObjectiveKind = iota + 1
	Hold
	Escort
	Interact
)

type Objective struct {
	Kind   ObjectiveKind
	Ref    uint32
	Role   Role
	Points int
}
type RoleSlot struct {
	Role     Role
	Required bool
}
type Definition struct {
	ID         HeistID
	Objectives []Objective
	Roles      []RoleSlot
	TimeLimit  time.Duration
}
type State uint8

const (
	Lobby State = iota + 1
	Running
	Completed
	Failed
	Aborted
	Expired
)

func terminal(s State) bool { return s >= Completed }

type Reason uint8

const (
	ReasonNone Reason = iota
	ReasonHostAbort
	ReasonHostChange
	ReasonModeEnd
	ReasonTimeout
	ReasonPlayerLoss
	ReasonObjectiveFailure
)

type EventType uint8

const (
	EventCreated EventType = iota + 1
	EventAssigned
	EventAssignmentEnded
	EventRoleJoined
	EventRoleLeft
	EventStarted
	EventObjectiveConfirmed
	EventCompleted
	EventEnded
)

type Event struct {
	Type           EventType
	Heist          HeistID
	Actor          PlayerID
	Role           Role
	Assignment     AssignmentID
	Attempt        AttemptID
	ObjectiveIndex int
	Reason         Reason
	Points         int
	At             time.Time
}
type Assignment struct {
	ID        AssignmentID
	RequestID uint64
	Role      Role
	ExpiresAt time.Time
}
type Member struct {
	ID   PlayerID
	Role Role
}
type Snapshot struct {
	ID          HeistID
	State       State
	Reason      Reason
	Definition  Definition
	Attempt     AttemptID
	Next        int
	Deadline    time.Time
	Team        []Member
	Assignments map[PlayerID]Assignment
	Score       int
}
type ObjectiveProof struct {
	Heist         HeistID
	Attempt       AttemptID
	Index         int
	Ref           uint32
	Kind          ObjectiveKind
	Actor         Actor     // relay-authenticated actual role holder, not claimed in objective request
	ObservationID uint64    // authoritative adapter event sequence, never a client ACK/packet sequence
	ObservedAt    time.Time // trusted accepted observation time
}
type Config struct {
	MaxPlayers, MaxActive, MaxHistory, MaxObjectives, MaxAssignments int
	LobbyTTL, AssignmentTTL, MaxProofAge                             time.Duration
	MaxPointsPerObjective, MaxTimeBonus                              int
}
type ScoreEntry struct {
	ID                PlayerID
	Points, Completed int
}
type player struct {
	actor           Actor
	connected, host bool
}
type run struct {
	def                              Definition
	state                            State
	reason                           Reason
	attempt                          AttemptID
	lobbyDeadline, started, deadline time.Time
	team                             map[PlayerID]Role
	pending                          map[PlayerID]Assignment
	assignRequest                    map[PlayerID]uint64
	roleRequest                      map[PlayerID]uint64
	confirmedAssignment              map[PlayerID]AssignmentID
	proofs                           []ObjectiveProof
	score                            int
}

var (
	ErrConfig     = errors.New("heist: invalid config")
	ErrClock      = errors.New("heist: clock regressed")
	ErrClosed     = errors.New("heist: session closed")
	ErrIdentity   = errors.New("heist: stale or unverified actor")
	ErrMode       = errors.New("heist: inactive mode")
	ErrRole       = errors.New("heist: role not authorized or invalid")
	ErrLimit      = errors.New("heist: capacity reached")
	ErrConflict   = errors.New("heist: conflicting reused ID")
	ErrState      = errors.New("heist: invalid state")
	ErrProof      = errors.New("heist: objective proof invalid")
	ErrOrder      = errors.New("heist: objective out of order")
	ErrAssignment = errors.New("heist: stale assignment")
)

type Engine struct {
	mu             sync.Mutex
	cfg            Config
	players        map[PlayerID]*player
	runs           map[HeistID]*run
	scoreboard     map[PlayerID]ScoreEntry
	nextAssignment AssignmentID
	nextAttempt    AttemptID
	now            time.Time
	active, closed bool
}

func NewEngine(c Config) (*Engine, error) {
	if c.MaxPlayers == 0 {
		c.MaxPlayers = 4
	}
	if c.MaxActive == 0 {
		c.MaxActive = 4
	}
	if c.MaxHistory == 0 {
		c.MaxHistory = 64
	}
	if c.MaxObjectives == 0 {
		c.MaxObjectives = 32
	}
	if c.MaxAssignments == 0 {
		c.MaxAssignments = 256
	}
	if c.LobbyTTL == 0 {
		c.LobbyTTL = 10 * time.Minute
	}
	if c.AssignmentTTL == 0 {
		c.AssignmentTTL = 30 * time.Second
	}
	if c.MaxProofAge == 0 {
		c.MaxProofAge = 2 * time.Second
	}
	if c.MaxPointsPerObjective == 0 {
		c.MaxPointsPerObjective = 10000
	}
	if c.MaxTimeBonus == 0 {
		c.MaxTimeBonus = 200
	}
	if c.MaxPlayers < 1 || c.MaxPlayers > 4 || c.MaxActive < 1 || c.MaxActive > 4 || c.MaxHistory < c.MaxActive || c.MaxHistory > 256 || c.MaxObjectives < 1 || c.MaxObjectives > 32 || c.MaxAssignments < 1 || c.MaxAssignments > 1024 || c.LobbyTTL <= 0 || c.LobbyTTL > 10*time.Minute || c.AssignmentTTL <= 0 || c.AssignmentTTL > time.Minute || c.MaxProofAge <= 0 || c.MaxProofAge > 2*time.Second || c.MaxPointsPerObjective < 1 || c.MaxPointsPerObjective > 10000 || c.MaxTimeBonus < 0 || c.MaxTimeBonus > 10000 {
		return nil, ErrConfig
	}
	return &Engine{cfg: c, players: make(map[PlayerID]*player), runs: make(map[HeistID]*run), scoreboard: make(map[PlayerID]ScoreEntry)}, nil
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
func (e *Engine) ids() []HeistID {
	a := make([]HeistID, 0, len(e.runs))
	for id := range e.runs {
		a = append(a, id)
	}
	sort.Slice(a, func(i, j int) bool { return a[i] < a[j] })
	return a
}
func pendingIDs(r *run) []PlayerID {
	a := make([]PlayerID, 0, len(r.pending))
	for id := range r.pending {
		a = append(a, id)
	}
	sort.Slice(a, func(i, j int) bool { return a[i] < a[j] })
	return a
}
func (e *Engine) ev(r *run, typ EventType, a PlayerID, now time.Time) Event {
	return Event{Type: typ, Heist: r.def.ID, Actor: a, Attempt: r.attempt, ObjectiveIndex: -1, At: now}
}
func (e *Engine) end(r *run, s State, reason Reason, now time.Time) []Event {
	if terminal(r.state) {
		return nil
	}
	r.state = s
	r.reason = reason
	var ev []Event
	for _, id := range pendingIDs(r) {
		x := e.ev(r, EventAssignmentEnded, id, now)
		x.Assignment = r.pending[id].ID
		ev = append(ev, x)
		delete(r.pending, id)
	}
	typ := EventEnded
	// No completion/points for abort, timeout, failure or disconnect.
	if s == Completed {
		typ = EventCompleted
		for _, o := range r.def.Objectives {
			r.score += o.Points
		}
		if now.Before(r.deadline) {
			r.score += int(float64(e.cfg.MaxTimeBonus) * float64(r.deadline.Sub(now)) / float64(r.def.TimeLimit))
		}
		for id := range r.team {
			if p := e.players[id]; p != nil && p.connected {
				v := e.scoreboard[id]
				v.ID = id
				v.Completed++
				v.Points += r.score
				e.scoreboard[id] = v
			}
		}
	}
	x := e.ev(r, typ, 0, now)
	x.Reason = reason
	x.Points = r.score
	return append(ev, x)
}
func (e *Engine) abortAll(reason Reason, n time.Time) []Event {
	var ev []Event
	for _, id := range e.ids() {
		ev = append(ev, e.end(e.runs[id], Aborted, reason, n)...)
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
		r := e.runs[id]
		if r.state == Lobby {
			for _, a := range pendingIDs(r) {
				p := r.pending[a]
				if now.After(p.ExpiresAt) {
					x := e.ev(r, EventAssignmentEnded, a, now)
					x.Assignment = p.ID
					ev = append(ev, x)
					delete(r.pending, a)
				}
			}
			if now.After(r.lobbyDeadline) {
				ev = append(ev, e.end(r, Expired, ReasonTimeout, now)...)
			}
		} else if r.state == Running && now.After(r.deadline) {
			ev = append(ev, e.end(r, Expired, ReasonTimeout, now)...)
		}
	}
	return ev, nil
}
func (e *Engine) busy(id PlayerID, except HeistID) bool {
	for hid, r := range e.runs {
		if hid != except && !terminal(r.state) {
			if _, ok := r.team[id]; ok {
				return true
			}
			if _, ok := r.pending[id]; ok {
				return true
			}
		}
	}
	return false
}
func roleSlot(r *run, role Role) (RoleSlot, bool) {
	for _, s := range r.def.Roles {
		if s.Role == role {
			return s, true
		}
	}
	return RoleSlot{}, false
}
func roleTaken(r *run, role Role, except PlayerID) bool {
	for id, v := range r.team {
		if id != except && v == role {
			return true
		}
	}
	for id, v := range r.pending {
		if id != except && v.Role == role {
			return true
		}
	}
	return false
}

// RegisterPlayer is trusted, exact peer generation, no automatic ownership
// or role recovery from a disconnected gameplay identity.
func (e *Engine) RegisterPlayer(a Actor, host bool, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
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
func (e *Engine) SetHost(a Actor, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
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
	ev = append(ev, e.abortAll(ReasonHostChange, n)...)
	for _, q := range e.players {
		q.host = false
	}
	p.host = true
	return ev, nil
}

// SetModeActive trusted relay-only, after authenticated host explicitly
// selects the fictional activity and server verifies no story/other mode.
func (e *Engine) SetModeActive(active bool, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
	if err != nil {
		return ev, err
	}
	if active && e.host() == 0 {
		return ev, ErrRole
	}
	e.active = active
	if !active {
		ev = append(ev, e.abortAll(ReasonModeEnd, n)...)
	}
	return ev, nil
}
func (e *Engine) PlayerDisconnected(a Actor, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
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
		return append(ev, e.abortAll(ReasonHostChange, n)...), nil
	}
	for _, id := range e.ids() {
		r := e.runs[id]
		if !terminal(r.state) {
			ev = append(ev, e.leave(r, a.ID, n)...)
		}
	}
	return ev, nil
}
func (e *Engine) validDefinition(d Definition) bool {
	if d.ID == 0 || len(d.Objectives) < 1 || len(d.Objectives) > e.cfg.MaxObjectives || len(d.Roles) < 1 || len(d.Roles) > e.cfg.MaxPlayers || d.TimeLimit < 30*time.Second || d.TimeLimit > 30*time.Minute {
		return false
	}
	roles := make(map[Role]bool)
	required := 0
	for _, s := range d.Roles {
		if s.Role < RoleDriver || s.Role > RoleLookout {
			return false
		}
		if _, ok := roles[s.Role]; ok {
			return false
		}
		roles[s.Role] = s.Required
		if s.Required {
			required++
		}
	}
	if required == 0 {
		return false
	}
	refs := make(map[uint32]bool)
	for _, o := range d.Objectives {
		if o.Kind < Reach || o.Kind > Interact || o.Ref == 0 || refs[o.Ref] || o.Points < 1 || o.Points > e.cfg.MaxPointsPerObjective {
			return false
		}
		refs[o.Ref] = true
		if o.Role != RoleNone && !roles[o.Role] {
			return false
		}
	}
	return true
}
func sameDef(a, b Definition) bool {
	if a.ID != b.ID || a.TimeLimit != b.TimeLimit || len(a.Roles) != len(b.Roles) || len(a.Objectives) != len(b.Objectives) {
		return false
	}
	for i, o := range a.Objectives {
		if o != b.Objectives[i] {
			return false
		}
	}
	for i, s := range a.Roles {
		if s != b.Roles[i] {
			return false
		}
	}
	return true
}

// CreateHeist trusted adapter dispatch of explicit host selection. The
// definition's opaque refs must come from an allowlisted game objective
// registry, never arbitrary client world actions or custom instructions.
func (e *Engine) CreateHeist(a Actor, d Definition, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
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
	if !e.validDefinition(d) {
		return ev, ErrProof
	}
	if r := e.runs[d.ID]; r != nil {
		if sameDef(r.def, d) {
			return ev, nil
		}
		return ev, ErrConflict
	}
	live := 0
	for _, r := range e.runs {
		if !terminal(r.state) {
			live++
		}
	}
	if live >= e.cfg.MaxActive || len(e.runs) >= e.cfg.MaxHistory {
		return ev, ErrLimit
	}
	d.Objectives = append([]Objective(nil), d.Objectives...)
	d.Roles = append([]RoleSlot(nil), d.Roles...)
	r := &run{def: d, state: Lobby, lobbyDeadline: n.Add(e.cfg.LobbyTTL), team: make(map[PlayerID]Role), pending: make(map[PlayerID]Assignment), assignRequest: make(map[PlayerID]uint64), roleRequest: make(map[PlayerID]uint64), confirmedAssignment: make(map[PlayerID]AssignmentID)}
	e.runs[d.ID] = r
	return append(ev, e.ev(r, EventCreated, a.ID, n)), nil
}

// ClaimRole explicit own role selection, with a monotonically increasing
// command ID for this actor/run. No implicit consent from another actor.
func (e *Engine) ClaimRole(a Actor, id HeistID, role Role, request uint64, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
	if err != nil {
		return ev, err
	}
	if _, err = e.ready(a); err != nil {
		return ev, err
	}
	r := e.runs[id]
	if r == nil || r.state != Lobby {
		return ev, ErrState
	}
	if request == 0 || request <= r.roleRequest[a.ID] {
		return ev, nil
	}
	r.roleRequest[a.ID] = request
	if _, ok := roleSlot(r, role); !ok || e.busy(a.ID, id) || roleTaken(r, role, a.ID) {
		return ev, ErrRole
	}
	if r.team[a.ID] == role {
		return ev, nil
	}
	if pending, ok := r.pending[a.ID]; ok {
		x := e.ev(r, EventAssignmentEnded, a.ID, n)
		x.Assignment = pending.ID
		ev = append(ev, x)
		delete(r.pending, a.ID)
	}
	r.team[a.ID] = role
	delete(r.confirmedAssignment, a.ID)
	x := e.ev(r, EventRoleJoined, a.ID, n)
	x.Role = role
	return append(ev, x), nil
}
func (e *Engine) AssignRole(a Actor, id HeistID, target Actor, role Role, request uint64, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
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
	if _, err = e.auth(target); err != nil {
		return ev, err
	}
	r := e.runs[id]
	if r == nil || r.state != Lobby {
		return ev, ErrState
	}
	if request == 0 || request <= r.assignRequest[target.ID] {
		return ev, nil
	}
	r.assignRequest[target.ID] = request
	if old, ok := r.pending[target.ID]; ok {
		if old.Role == role {
			return ev, nil
		}
		return ev, ErrAssignment
	}
	if _, ok := roleSlot(r, role); !ok || r.team[target.ID] != RoleNone || e.busy(target.ID, id) || roleTaken(r, role, target.ID) {
		return ev, ErrRole
	}
	if int(e.nextAssignment) >= e.cfg.MaxAssignments {
		return ev, ErrLimit
	}
	e.nextAssignment++
	as := Assignment{ID: e.nextAssignment, RequestID: request, Role: role, ExpiresAt: n.Add(e.cfg.AssignmentTTL)}
	r.pending[target.ID] = as
	x := e.ev(r, EventAssigned, target.ID, n)
	x.Role = role
	x.Assignment = as.ID
	return append(ev, x), nil
}
func (e *Engine) ConfirmAssignment(a Actor, id HeistID, assignment AssignmentID, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
	if err != nil {
		return ev, err
	}
	if _, err = e.ready(a); err != nil {
		return ev, err
	}
	r := e.runs[id]
	if r == nil {
		return ev, ErrState
	}
	if assignment != 0 && r.confirmedAssignment[a.ID] == assignment && r.team[a.ID] != RoleNone {
		return ev, nil
	}
	as, ok := r.pending[a.ID]
	if r.state != Lobby || !ok || assignment == 0 || as.ID != assignment {
		return ev, ErrAssignment
	}
	if e.busy(a.ID, id) || roleTaken(r, as.Role, a.ID) {
		return ev, ErrRole
	}
	delete(r.pending, a.ID)
	r.team[a.ID] = as.Role
	r.confirmedAssignment[a.ID] = assignment
	x := e.ev(r, EventRoleJoined, a.ID, n)
	x.Role = as.Role
	x.Assignment = assignment
	return append(ev, x), nil
}
func (e *Engine) DeclineAssignment(a Actor, id HeistID, assignment AssignmentID, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
	if err != nil {
		return ev, err
	}
	if _, err = e.auth(a); err != nil {
		return ev, err
	}
	r := e.runs[id]
	if r == nil {
		return ev, ErrState
	}
	as, ok := r.pending[a.ID]
	if !ok {
		return ev, nil
	}
	if as.ID != assignment || assignment == 0 {
		return ev, ErrAssignment
	}
	delete(r.pending, a.ID)
	x := e.ev(r, EventAssignmentEnded, a.ID, n)
	x.Assignment = assignment
	return append(ev, x), nil
}
func (e *Engine) CancelAssignment(a Actor, id HeistID, target PlayerID, assignment AssignmentID, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
	if err != nil {
		return ev, err
	}
	p, err := e.auth(a)
	if err != nil {
		return ev, err
	}
	if !p.host {
		return ev, ErrRole
	}
	r := e.runs[id]
	if r == nil {
		return ev, ErrState
	}
	as, ok := r.pending[target]
	if !ok {
		return ev, nil
	}
	if as.ID != assignment || assignment == 0 {
		return ev, ErrAssignment
	}
	delete(r.pending, target)
	x := e.ev(r, EventAssignmentEnded, target, n)
	x.Assignment = assignment
	return append(ev, x), nil
}
func (e *Engine) leave(r *run, id PlayerID, n time.Time) []Event {
	var ev []Event
	if terminal(r.state) {
		return nil
	}
	if as, ok := r.pending[id]; ok {
		delete(r.pending, id)
		x := e.ev(r, EventAssignmentEnded, id, n)
		x.Assignment = as.ID
		ev = append(ev, x)
	}
	role, ok := r.team[id]
	if !ok {
		return ev
	}
	slot, _ := roleSlot(r, role)
	delete(r.team, id)
	delete(r.confirmedAssignment, id)
	ev = append(ev, e.ev(r, EventRoleLeft, id, n))
	if r.state == Running && slot.Required {
		ev = append(ev, e.end(r, Failed, ReasonPlayerLoss, n)...)
	}
	return ev
}
func (e *Engine) LeaveHeist(a Actor, id HeistID, request uint64, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
	if err != nil {
		return ev, err
	}
	if _, err = e.auth(a); err != nil {
		return ev, err
	}
	r := e.runs[id]
	if r == nil {
		return ev, ErrState
	}
	if request == 0 || request <= r.roleRequest[a.ID] {
		return ev, nil
	}
	r.roleRequest[a.ID] = request
	return append(ev, e.leave(r, a.ID, n)...), nil
}
func (e *Engine) StartHeist(a Actor, id HeistID, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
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
	r := e.runs[id]
	if r == nil {
		return ev, ErrState
	}
	if r.state == Running {
		return ev, nil
	}
	if r.state != Lobby {
		return ev, ErrState
	}
	for _, s := range r.def.Roles {
		if s.Required {
			has := false
			for id, role := range r.team {
				if role == s.Role && e.players[id].connected {
					has = true
				}
			}
			if !has {
				return ev, ErrRole
			}
		}
	}
	for _, id := range pendingIDs(r) {
		as := r.pending[id]
		delete(r.pending, id)
		x := e.ev(r, EventAssignmentEnded, id, n)
		x.Assignment = as.ID
		ev = append(ev, x)
	}
	e.nextAttempt++
	r.attempt = e.nextAttempt
	r.state = Running
	r.started = n
	r.deadline = n.Add(r.def.TimeLimit)
	return append(ev, e.ev(r, EventStarted, a.ID, n)), nil
}

// ConfirmObjective is trusted adapter only. It accepts actual verified
// game-specific objective observation, never a player-supplied "completed"
// packet or a host's abort. The adapter must independently verify game
// state and synthesize the observation from allowlisted objective registry.
func (e *Engine) ConfirmObjective(proof ObjectiveProof, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
	if err != nil {
		return ev, err
	}
	r := e.runs[proof.Heist]
	if r == nil {
		return ev, ErrState
	}
	if proof.Attempt == 0 || r.attempt != proof.Attempt || proof.Index < 0 || proof.Index >= len(r.def.Objectives) {
		return ev, ErrProof
	}
	if proof.Index < len(r.proofs) {
		if r.proofs[proof.Index] == proof {
			return ev, nil
		}
		return ev, ErrProof
	}
	if r.state != Running || !e.active {
		return ev, ErrState
	}
	if proof.Index != len(r.proofs) {
		return ev, ErrOrder
	}
	o := r.def.Objectives[proof.Index]
	if proof.Ref != o.Ref || proof.Kind != o.Kind || proof.ObservationID == 0 || proof.ObservedAt.Before(r.started) || proof.ObservedAt.After(n) || n.Sub(proof.ObservedAt) > e.cfg.MaxProofAge {
		return ev, ErrProof
	}
	if _, err = e.auth(proof.Actor); err != nil {
		return ev, err
	}
	role := r.team[proof.Actor.ID]
	if role == RoleNone || o.Role != RoleNone && o.Role != role {
		return ev, ErrRole
	}
	if len(r.proofs) > 0 {
		last := r.proofs[len(r.proofs)-1]
		if proof.ObservationID <= last.ObservationID || proof.ObservedAt.Before(last.ObservedAt) {
			return ev, ErrProof
		}
	}
	r.proofs = append(r.proofs, proof)
	x := e.ev(r, EventObjectiveConfirmed, proof.Actor.ID, n)
	x.ObjectiveIndex = proof.Index
	ev = append(ev, x)
	if len(r.proofs) == len(r.def.Objectives) {
		ev = append(ev, e.end(r, Completed, ReasonNone, n)...)
	}
	return ev, nil
}

// Abort or failure signals never award game money or score. A player may
// leave explicitly, host may abort, trusted adapter may fail exact attempt.
func (e *Engine) AbortHeist(a Actor, id HeistID, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
	if err != nil {
		return ev, err
	}
	p, err := e.auth(a)
	if err != nil {
		return ev, err
	}
	if !p.host {
		return ev, ErrRole
	}
	r := e.runs[id]
	if r == nil {
		return ev, ErrState
	}
	if r.state == Aborted {
		return ev, nil
	}
	if terminal(r.state) {
		return ev, ErrState
	}
	return append(ev, e.end(r, Aborted, ReasonHostAbort, n)...), nil
}
func (e *Engine) ObserveFailure(id HeistID, attempt AttemptID, n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	ev, err := e.begin(n)
	if err != nil {
		return ev, err
	}
	r := e.runs[id]
	if r == nil || attempt == 0 || r.attempt != attempt {
		return ev, ErrProof
	}
	if r.state == Failed {
		return ev, nil
	}
	if r.state != Running {
		return ev, ErrState
	}
	return append(ev, e.end(r, Failed, ReasonObjectiveFailure, n)...), nil
}
func (e *Engine) Tick(n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	return e.begin(n)
}
func (e *Engine) CloseSession(n time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if e.closed {
		return nil, nil
	}
	ev, err := e.begin(n)
	if err != nil {
		return ev, err
	}
	e.active = false
	e.closed = true
	return append(ev, e.abortAll(ReasonModeEnd, n)...), nil
}
func (e *Engine) Heist(id HeistID) (Snapshot, bool) {
	e.mu.Lock()
	defer e.mu.Unlock()
	r := e.runs[id]
	if r == nil {
		return Snapshot{}, false
	}
	d := r.def
	d.Objectives = append([]Objective(nil), d.Objectives...)
	d.Roles = append([]RoleSlot(nil), d.Roles...)
	s := Snapshot{ID: id, State: r.state, Reason: r.reason, Definition: d, Attempt: r.attempt, Next: len(r.proofs), Deadline: r.deadline, Assignments: make(map[PlayerID]Assignment), Score: r.score}
	for id, role := range r.team {
		s.Team = append(s.Team, Member{id, role})
	}
	sort.Slice(s.Team, func(i, j int) bool { return s.Team[i].ID < s.Team[j].ID })
	for id, as := range r.pending {
		s.Assignments[id] = as
	}
	return s, true
}
func (e *Engine) Scoreboard() []ScoreEntry {
	e.mu.Lock()
	defer e.mu.Unlock()
	out := make([]ScoreEntry, 0, len(e.scoreboard))
	for _, s := range e.scoreboard {
		out = append(out, s)
	}
	sort.Slice(out, func(i, j int) bool {
		if out[i].Points != out[j].Points {
			return out[i].Points > out[j].Points
		}
		return out[i].ID < out[j].ID
	})
	return out
}
