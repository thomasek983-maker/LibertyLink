// Package jobs is a standalone, transport-independent state machine for
// LibertyLink LAN work activities: taxi rides and cargo deliveries.
//
// It deliberately knows nothing about sockets, packet numbers, capability
// bits, NPCs, game files, money or the game save. A future LLM1 adapter
// (whose packet allocation is still being designed) is expected to:
//
//   - authenticate a player session and verify that a datagram really came
//     from that player's registered endpoint before calling this package,
//   - translate protocol messages into the method calls below, always
//     passing the verified Actor identity and the server's current time,
//   - broadcast the returned Events to the session participants.
//
// Points are a temporary in-memory session score only. Nothing here is
// persisted, and completing a job never writes to a game save.
//
// The engine is safe for concurrent use. All times are supplied by the
// caller, which keeps the logic deterministic and testable with a fake
// clock; the engine never reads the wall clock itself.
package jobs

import (
	"errors"
	"fmt"
	"math"
	"sort"
	"sync"
	"time"
)

// PlayerID identifies a player in the LAN session. Zero is never valid.
type PlayerID uint64

// JobID identifies one job instance. IDs are chosen by the host (through
// the adapter) and must be unique for the lifetime of the engine; reusing
// an ID with an identical request is an idempotent retry, reusing it with
// a different request is a conflict. Zero is never valid.
type JobID uint64

// Kind selects the flavour of work activity. Taxi and cargo share the same
// route/checkpoint core; they differ only in scoring multiplier and in how
// the client presents them (passenger pickup/drop-off vs. load/unload).
// There is no simulated passenger or cargo entity: the checkpoints are
// host-chosen points on the map.
type Kind int

const (
	KindTaxi Kind = iota + 1
	KindCargo
)

func (k Kind) String() string {
	switch k {
	case KindTaxi:
		return "taxi"
	case KindCargo:
		return "cargo"
	default:
		return fmt.Sprintf("kind(%d)", int(k))
	}
}

// State is the lifecycle state of a job.
type State int

const (
	// StateOffered: created by the host, waiting for a driver to accept.
	StateOffered State = iota + 1
	// StateToPickup: a driver accepted and must reach the pickup point.
	StateToPickup
	// StateToDestination: pickup reached, must reach the destination.
	StateToDestination
	// StateReadyToComplete: destination reached; the driver may complete
	// the job explicitly while still inside the destination radius with a
	// fresh position. Leaving the radius returns to StateToDestination.
	StateReadyToComplete
	// StateCompleted: finished successfully, points awarded exactly once.
	StateCompleted
	// StateAborted: ended early by the driver or by a disconnect.
	StateAborted
	// StateCancelled: ended early by the host.
	StateCancelled
	// StateExpired: the offer or the mission time limit ran out.
	StateExpired
)

func (s State) String() string {
	switch s {
	case StateOffered:
		return "offered"
	case StateToPickup:
		return "to_pickup"
	case StateToDestination:
		return "to_destination"
	case StateReadyToComplete:
		return "ready_to_complete"
	case StateCompleted:
		return "completed"
	case StateAborted:
		return "aborted"
	case StateCancelled:
		return "cancelled"
	case StateExpired:
		return "expired"
	default:
		return fmt.Sprintf("state(%d)", int(s))
	}
}

// Terminal reports whether the state is final. Terminal jobs never change
// again; retries of the finishing call are idempotent no-ops.
func (s State) Terminal() bool {
	return s == StateCompleted || s == StateAborted ||
		s == StateCancelled || s == StateExpired
}

// Active reports whether a driver is currently working the job.
func (s State) Active() bool {
	return s == StateToPickup || s == StateToDestination ||
		s == StateReadyToComplete
}

// Reason explains why a job reached a terminal state (or ReasonNone while
// it is still running / when it completed normally).
type Reason int

const (
	ReasonNone Reason = iota
	ReasonDriverAborted
	ReasonHostCancelled
	ReasonDriverDisconnected
	ReasonHostDisconnected
	ReasonOfferExpired
	ReasonTimeout
	ReasonModeEnded
	ReasonHostChanged
	ReasonDriverLostVehicle
)

func (r Reason) String() string {
	switch r {
	case ReasonNone:
		return "none"
	case ReasonDriverAborted:
		return "driver_aborted"
	case ReasonHostCancelled:
		return "host_cancelled"
	case ReasonDriverDisconnected:
		return "driver_disconnected"
	case ReasonHostDisconnected:
		return "host_disconnected"
	case ReasonOfferExpired:
		return "offer_expired"
	case ReasonTimeout:
		return "timeout"
	case ReasonModeEnded:
		return "mode_ended"
	case ReasonHostChanged:
		return "host_changed"
	case ReasonDriverLostVehicle:
		return "driver_lost_vehicle"
	default:
		return fmt.Sprintf("reason(%d)", int(r))
	}
}

// Checkpoint identifies which end of the route an event refers to.
type Checkpoint int

const (
	CheckpointPickup Checkpoint = iota + 1
	CheckpointDestination
)

func (c Checkpoint) String() string {
	switch c {
	case CheckpointPickup:
		return "pickup"
	case CheckpointDestination:
		return "destination"
	default:
		return fmt.Sprintf("checkpoint(%d)", int(c))
	}
}

// Vec3 is a position in game-world metres. The engine only uses Euclidean
// distance; axis orientation is the adapter's concern.
type Vec3 struct {
	X, Y, Z float64
}

// Distance returns the Euclidean distance to o, in metres.
func (v Vec3) Distance(o Vec3) float64 {
	dx, dy, dz := v.X-o.X, v.Y-o.Y, v.Z-o.Z
	return math.Sqrt(dx*dx + dy*dy + dz*dz)
}

func (v Vec3) finite() bool {
	return !math.IsNaN(v.X) && !math.IsNaN(v.Y) && !math.IsNaN(v.Z) &&
		!math.IsInf(v.X, 0) && !math.IsInf(v.Y, 0) && !math.IsInf(v.Z, 0)
}

// Actor is the verified identity behind a call. The adapter must fill it
// from its own session/endpoint verification, never from unverified fields
// inside a client payload. Endpoint is an opaque canonical string chosen
// by the adapter (for example "192.168.1.20:27890"); the engine compares
// it against the endpoint bound at RegisterPlayer time, so a call carrying
// another player's ID from a different endpoint is rejected here as a
// second line of defence.
type Actor struct {
	ID       PlayerID
	Endpoint string
}

// PositionSample is one driver position report. SampledAt is when the
// position was true (server-side receive time is a good choice when the
// adapter cannot trust a client clock), Seq is a per-driver monotonically
// increasing sequence number used to ignore retries and reordering.
type PositionSample struct {
	Pos       Vec3
	SampledAt time.Time
	Seq       uint32
	// VehicleID and VehicleKind come only from an accepted driver-seat
	// state, not the job command. Zero means no verified driver vehicle.
	VehicleID   uint64
	VehicleKind Kind
}

// Route is a host-chosen pickup/destination pair. RadiusM is the
// checkpoint acceptance radius; zero selects Config.CheckpointRadiusM.
type Route struct {
	Pickup      Vec3
	Destination Vec3
	RadiusM     float64
}

// CreateJobRequest is a host's job offer. AssignedDriver, when non-zero,
// restricts acceptance to that one player; zero means any registered
// player (including the host) may explicitly accept. TimeLimit is the
// mission budget and starts when a driver accepts, not at creation.
type CreateJobRequest struct {
	ID               JobID
	Kind             Kind
	Route            Route
	TimeLimit        time.Duration
	AssignedDriver   PlayerID
	RequirePassenger bool // trusted adapter must separately confirm both physical checkpoints
}

// ScoreBreakdown shows how the temporary points for a completed job were
// computed. Total is what was added to the driver's session score.
type ScoreBreakdown struct {
	Base      int
	Distance  int
	TimeBonus int
	// Multiplier is the kind multiplier applied to Base+Distance+TimeBonus.
	Multiplier float64
	Total      int
}

// Job is an immutable snapshot of one job, safe to hand to the adapter.
// LastPosition is server-side state for the participants' HUD; the adapter
// should not broadcast it beyond the session.
type Job struct {
	ID             JobID
	Kind           Kind
	State          State
	Reason         Reason
	Route          Route
	RouteDistanceM float64
	TimeLimit      time.Duration
	CreatedBy      PlayerID
	AssignedDriver PlayerID
	DriverID       PlayerID // zero until accepted
	CreatedAt      time.Time
	OfferExpiresAt time.Time
	AcceptedAt     time.Time // zero until accepted
	Deadline       time.Time // zero until accepted
	FinishedAt     time.Time // zero until terminal
	LastPosition   Vec3
	HasPosition    bool
	Score          ScoreBreakdown // meaningful only when Completed
}

// EventType classifies state changes the adapter should broadcast.
type EventType int

const (
	EventJobOffered EventType = iota + 1
	EventJobAccepted
	EventCheckpointReached
	// EventDestinationLeft: the driver left the destination radius before
	// completing, so the job fell back to StateToDestination.
	EventDestinationLeft
	EventJobCompleted
	EventJobAborted
	EventJobCancelled
	EventJobExpired
)

func (t EventType) String() string {
	switch t {
	case EventJobOffered:
		return "job_offered"
	case EventJobAccepted:
		return "job_accepted"
	case EventCheckpointReached:
		return "checkpoint_reached"
	case EventDestinationLeft:
		return "destination_left"
	case EventJobCompleted:
		return "job_completed"
	case EventJobAborted:
		return "job_aborted"
	case EventJobCancelled:
		return "job_cancelled"
	case EventJobExpired:
		return "job_expired"
	default:
		return fmt.Sprintf("event(%d)", int(t))
	}
}

// Event is one state change. Methods return every event they caused,
// including expirations of unrelated jobs noticed at the supplied time,
// in deterministic (job ID) order.
type Event struct {
	Type       EventType
	JobID      JobID
	Kind       Kind
	DriverID   PlayerID
	Checkpoint Checkpoint // for EventCheckpointReached, otherwise zero
	Reason     Reason     // for terminal events, otherwise ReasonNone
	Points     int        // for EventJobCompleted, otherwise zero
	At         time.Time
}

// ScoreEntry is one row of the temporary session scoreboard.
type ScoreEntry struct {
	PlayerID  PlayerID
	Points    int
	Completed int
}

// Sentinel errors. Callers should match with errors.Is.
var (
	ErrInvalidConfig    = errors.New("jobs: invalid config")
	ErrClockRegression  = errors.New("jobs: time moved backwards")
	ErrUnknownPlayer    = errors.New("jobs: unknown player")
	ErrPlayerOffline    = errors.New("jobs: player is disconnected")
	ErrEndpointMismatch = errors.New("jobs: endpoint does not match registered player")
	ErrSessionFull      = errors.New("jobs: session is full")
	ErrHostExists       = errors.New("jobs: a different host is already registered")
	ErrNotHost          = errors.New("jobs: only the host may do this")
	ErrWrongRole        = errors.New("jobs: player has the wrong role for this job")
	ErrJobNotFound      = errors.New("jobs: job not found")
	ErrJobConflict      = errors.New("jobs: job id already used with a different request")
	ErrInvalidJob       = errors.New("jobs: invalid job request")
	ErrInvalidState     = errors.New("jobs: job is in the wrong state")
	ErrJobExpired       = errors.New("jobs: job expired")
	ErrDriverBusy       = errors.New("jobs: driver already has an active job")
	ErrStalePosition    = errors.New("jobs: position sample is too old")
	ErrFuturePosition   = errors.New("jobs: position sample is from the future")
	ErrPositionJump     = errors.New("jobs: position jump is implausibly fast")
	ErrOutOfOrderSample = errors.New("jobs: position sample sequence is out of order")
	ErrInvalidPosition  = errors.New("jobs: invalid position")
	ErrVehicleMismatch  = errors.New("jobs: no matching verified driver vehicle")
	ErrModeInactive     = errors.New("jobs: work mode inactive")
	ErrJobCapacity      = errors.New("jobs: session job history capacity reached")
)

// Config tunes the engine. Zero fields take the defaults noted per field;
// negative or inconsistent values are rejected by NewEngine.
type Config struct {
	// MaxPlayers caps registered players. Default 4 (LibertyLink LAN).
	MaxPlayers int
	// MaxJobs caps all job IDs including terminal history (default 256).
	MaxJobs int
	// CheckpointRadiusM is the default acceptance radius. Default 8.
	CheckpointRadiusM float64
	// MinCheckpointRadiusM / MaxCheckpointRadiusM bound a route's radius
	// override. Defaults 3 and 25.
	MinCheckpointRadiusM float64
	MaxCheckpointRadiusM float64
	// MinRouteDistanceM / MaxRouteDistanceM bound the straight-line
	// pickup-to-destination distance. Defaults 50 and 6000.
	MinRouteDistanceM float64
	MaxRouteDistanceM float64
	// MinTimeLimit / MaxTimeLimit bound a job's mission budget.
	// Defaults 30s and 30m.
	MinTimeLimit time.Duration
	MaxTimeLimit time.Duration
	// OfferTTL is how long an unaccepted offer stays open. Default 60s.
	OfferTTL time.Duration
	// MaxPositionAge is the oldest a position sample may be when it is
	// reported, and how fresh the last position must be to complete.
	// Default 2s.
	MaxPositionAge time.Duration
	// MaxFutureSkew tolerates samples stamped slightly ahead of the
	// server clock. Default 500ms.
	MaxFutureSkew time.Duration
	// MaxSpeedMps is the fastest plausible movement between samples.
	// Default 90 (324 km/h, above any GTA IV vehicle).
	MaxSpeedMps float64
	// JumpSlackM is distance forgiven before the speed check, absorbing
	// sample jitter and short respawn nudges. Default 15.
	JumpSlackM float64
	// MaxCoordinateM bounds |X|, |Y| and |Z| of routes and positions.
	// Default 10000.
	MaxCoordinateM float64
	// MaxRequiredSpeedMps rejects routes whose straight-line distance
	// cannot be covered within the time limit at this average speed.
	// It is a sanity floor only: the driver also has to reach the
	// pickup, so hosts should allow generous limits. Default 60.
	MaxRequiredSpeedMps float64
	// Scoring: Total = round((BasePoints + PointsPerMeter*routeDistance
	// + timeBonus) * kindMultiplier), where timeBonus scales linearly
	// from MaxTimeBonusPoints at instant completion to 0 at the deadline.
	// Defaults: base 100, 0.5/m, max bonus 200, taxi x1.0, cargo x1.25.
	BasePoints         int
	PointsPerMeter     float64
	MaxTimeBonusPoints int
	TaxiMultiplier     float64
	CargoMultiplier    float64
}

func (c *Config) applyDefaults() {
	if c.MaxPlayers == 0 {
		c.MaxPlayers = 4
	}
	if c.MaxJobs == 0 {
		c.MaxJobs = 256
	}
	if c.CheckpointRadiusM == 0 {
		c.CheckpointRadiusM = 8
	}
	if c.MinCheckpointRadiusM == 0 {
		c.MinCheckpointRadiusM = 3
	}
	if c.MaxCheckpointRadiusM == 0 {
		c.MaxCheckpointRadiusM = 25
	}
	if c.MinRouteDistanceM == 0 {
		c.MinRouteDistanceM = 50
	}
	if c.MaxRouteDistanceM == 0 {
		c.MaxRouteDistanceM = 6000
	}
	if c.MinTimeLimit == 0 {
		c.MinTimeLimit = 30 * time.Second
	}
	if c.MaxTimeLimit == 0 {
		c.MaxTimeLimit = 30 * time.Minute
	}
	if c.OfferTTL == 0 {
		c.OfferTTL = 60 * time.Second
	}
	if c.MaxPositionAge == 0 {
		c.MaxPositionAge = 2 * time.Second
	}
	if c.MaxFutureSkew == 0 {
		c.MaxFutureSkew = 500 * time.Millisecond
	}
	if c.MaxSpeedMps == 0 {
		c.MaxSpeedMps = 90
	}
	if c.JumpSlackM == 0 {
		c.JumpSlackM = 15
	}
	if c.MaxCoordinateM == 0 {
		c.MaxCoordinateM = 10000
	}
	if c.MaxRequiredSpeedMps == 0 {
		c.MaxRequiredSpeedMps = 60
	}
	if c.BasePoints == 0 {
		c.BasePoints = 100
	}
	if c.PointsPerMeter == 0 {
		c.PointsPerMeter = 0.5
	}
	if c.MaxTimeBonusPoints == 0 {
		c.MaxTimeBonusPoints = 200
	}
	if c.TaxiMultiplier == 0 {
		c.TaxiMultiplier = 1.0
	}
	if c.CargoMultiplier == 0 {
		c.CargoMultiplier = 1.25
	}
}

func (c Config) validate() error {
	bad := func(field string) error {
		return fmt.Errorf("%w: %s", ErrInvalidConfig, field)
	}
	for _, v := range []float64{c.CheckpointRadiusM, c.MinCheckpointRadiusM, c.MaxCheckpointRadiusM, c.MinRouteDistanceM, c.MaxRouteDistanceM, c.MaxSpeedMps, c.JumpSlackM, c.MaxCoordinateM, c.MaxRequiredSpeedMps, c.PointsPerMeter, c.TaxiMultiplier, c.CargoMultiplier} {
		if math.IsInf(v, 0) || math.IsNaN(v) {
			return bad("non-finite config")
		}
	}
	// Bound scoreboard arithmetic on 32-bit and 64-bit platforms.
	maxRaw := float64(c.BasePoints) + float64(c.MaxTimeBonusPoints) + c.PointsPerMeter*c.MaxRouteDistanceM + 1
	if maxRaw > 1_000_000 || maxRaw*math.Max(c.TaxiMultiplier, c.CargoMultiplier) > 1_000_000 {
		return bad("score exceeds per-job bound")
	}
	switch {
	case c.MaxPlayers < 1 || c.MaxPlayers > 4:
		return bad("MaxPlayers")
	case c.MaxJobs < 1 || c.MaxJobs > 1024:
		return bad("MaxJobs")
	case c.MinCheckpointRadiusM <= 0 || c.MaxCheckpointRadiusM < c.MinCheckpointRadiusM || c.MaxCheckpointRadiusM > 25:
		return bad("checkpoint radius bounds")
	case c.CheckpointRadiusM < c.MinCheckpointRadiusM ||
		c.CheckpointRadiusM > c.MaxCheckpointRadiusM:
		return bad("CheckpointRadiusM outside bounds")
	case c.MinRouteDistanceM <= 0 || c.MaxRouteDistanceM < c.MinRouteDistanceM || c.MaxRouteDistanceM > 20000:
		return bad("route distance bounds")
	case c.MinTimeLimit <= 0 || c.MaxTimeLimit < c.MinTimeLimit || c.MaxTimeLimit > time.Hour:
		return bad("time limit bounds")
	case c.OfferTTL <= 0 || c.OfferTTL > 5*time.Minute:
		return bad("OfferTTL")
	case c.MaxPositionAge <= 0 || c.MaxPositionAge > 2*time.Second:
		return bad("MaxPositionAge")
	case c.MaxFutureSkew < 0 || c.MaxFutureSkew > 500*time.Millisecond:
		return bad("MaxFutureSkew")
	case c.MaxSpeedMps <= 0 || c.MaxSpeedMps > 90:
		return bad("MaxSpeedMps")
	case c.JumpSlackM < 0 || c.JumpSlackM > 15:
		return bad("JumpSlackM")
	case c.MaxCoordinateM <= 0 || c.MaxCoordinateM > 10000:
		return bad("MaxCoordinateM")
	case c.MaxRequiredSpeedMps <= 0 || math.IsNaN(c.MaxRequiredSpeedMps):
		return bad("MaxRequiredSpeedMps")
	case c.BasePoints < 0 || c.MaxTimeBonusPoints < 0:
		return bad("points")
	case c.PointsPerMeter < 0 || math.IsNaN(c.PointsPerMeter):
		return bad("PointsPerMeter")
	case c.TaxiMultiplier <= 0 || math.IsNaN(c.TaxiMultiplier):
		return bad("TaxiMultiplier")
	case c.CargoMultiplier <= 0 || math.IsNaN(c.CargoMultiplier):
		return bad("CargoMultiplier")
	}
	return nil
}

type player struct {
	endpoint  string
	host      bool
	connected bool
	points    int
	completed int
}

type job struct {
	req        CreateJobRequest
	state      State
	reason     Reason
	routeDist  float64
	radius     float64
	createdBy  PlayerID
	driverID   PlayerID
	createdAt  time.Time
	offerExp   time.Time
	acceptedAt time.Time
	deadline   time.Time
	finishedAt time.Time

	lastPos       Vec3
	lastSampleAt  time.Time
	lastSeq       uint32
	hasPos        bool
	vehicleID     uint64
	movementSlack float64

	score ScoreBreakdown
}

func (j *job) snapshot() Job {
	route := j.req.Route
	route.RadiusM = j.radius
	return Job{
		ID:             j.req.ID,
		Kind:           j.req.Kind,
		State:          j.state,
		Reason:         j.reason,
		Route:          route,
		RouteDistanceM: j.routeDist,
		TimeLimit:      j.req.TimeLimit,
		CreatedBy:      j.createdBy,
		AssignedDriver: j.req.AssignedDriver,
		DriverID:       j.driverID,
		CreatedAt:      j.createdAt,
		OfferExpiresAt: j.offerExp,
		AcceptedAt:     j.acceptedAt,
		Deadline:       j.deadline,
		FinishedAt:     j.finishedAt,
		LastPosition:   j.lastPos,
		HasPosition:    j.hasPos,
		Score:          j.score,
	}
}

// Engine is the jobs state machine for one LAN session. Create one per
// session and discard it when the session ends; scores live only here.
type Engine struct {
	mu         sync.Mutex
	cfg        Config
	players    map[PlayerID]*player
	jobs       map[JobID]*job
	lastNow    time.Time
	hasNow     bool
	modeActive bool // trusted adapter gate; disabled by default
}

// NewEngine builds an engine, applying defaults to zero Config fields.
func NewEngine(cfg Config) (*Engine, error) {
	cfg.applyDefaults()
	if err := cfg.validate(); err != nil {
		return nil, err
	}
	return &Engine{
		cfg:     cfg,
		players: make(map[PlayerID]*player),
		jobs:    make(map[JobID]*job),
	}, nil
}

// Config returns the effective configuration (with defaults applied).
func (e *Engine) Config() Config { return e.cfg }

// checkClockLocked enforces a non-decreasing caller clock so deadlines and
// freshness checks stay meaningful.
func (e *Engine) checkClockLocked(now time.Time) error {
	if e.hasNow && now.Before(e.lastNow) {
		return ErrClockRegression
	}
	e.lastNow, e.hasNow = now, true
	return nil
}

// authenticateLocked verifies an Actor against the registered session: the
// player must exist, be connected, and call from the bound endpoint.
func (e *Engine) authenticateLocked(a Actor) (*player, error) {
	p, ok := e.players[a.ID]
	if a.ID == 0 || !ok {
		return nil, ErrUnknownPlayer
	}
	if !p.connected {
		return nil, ErrPlayerOffline
	}
	if a.Endpoint == "" || a.Endpoint != p.endpoint {
		return nil, ErrEndpointMismatch
	}
	return p, nil
}

// expireLocked finishes every offer/mission whose time ran out before now
// (a job is still valid exactly at its deadline). Events are returned in
// job-ID order.
func (e *Engine) expireLocked(now time.Time) []Event {
	var ids []JobID
	for id, j := range e.jobs {
		switch {
		case j.state == StateOffered && now.After(j.offerExp):
			ids = append(ids, id)
		case j.state.Active() && now.After(j.deadline):
			ids = append(ids, id)
		}
	}
	sort.Slice(ids, func(i, k int) bool { return ids[i] < ids[k] })
	var events []Event
	for _, id := range ids {
		j := e.jobs[id]
		reason := ReasonTimeout
		if j.state == StateOffered {
			reason = ReasonOfferExpired
		}
		j.state, j.reason, j.finishedAt = StateExpired, reason, now
		events = append(events, Event{
			Type: EventJobExpired, JobID: id, Kind: j.req.Kind,
			DriverID: j.driverID, Reason: reason, At: now,
		})
	}
	return events
}

func (e *Engine) sortedJobIDsLocked() []JobID {
	ids := make([]JobID, 0, len(e.jobs))
	for id := range e.jobs {
		ids = append(ids, id)
	}
	sort.Slice(ids, func(i, k int) bool { return ids[i] < ids[k] })
	return ids
}

// RegisterPlayer binds a player ID to a verified endpoint. This is a
// trusted adapter call: only invoke it after the adapter's own session
// verification. Re-registering a connected player from the same endpoint
// is an idempotent no-op; from a different endpoint it is rejected (use
// PlayerDisconnected + RegisterPlayer, or RebindEndpoint after explicit
// re-verification). Reconnecting a disconnected player keeps their
// session score but never resumes an aborted job.
func (e *Engine) RegisterPlayer(id PlayerID, endpoint string, host bool, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	if id == 0 || endpoint == "" || len(endpoint) > 128 {
		return nil, ErrUnknownPlayer
	}
	events := e.expireLocked(now)
	if e.endpointOccupiedLocked(id, endpoint) {
		return events, ErrEndpointMismatch
	}
	if p, ok := e.players[id]; ok {
		if p.connected && p.endpoint != endpoint {
			return events, ErrEndpointMismatch
		}
		if host && !p.host {
			if other := e.hostLocked(); other != 0 && other != id {
				return events, ErrHostExists
			}
		}
		p.endpoint, p.connected = endpoint, true
		if host {
			p.host = true
		}
		return events, nil
	}
	if len(e.players) >= e.cfg.MaxPlayers {
		return events, ErrSessionFull
	}
	if host {
		if other := e.hostLocked(); other != 0 {
			return events, ErrHostExists
		}
	}
	e.players[id] = &player{endpoint: endpoint, host: host, connected: true}
	return events, nil
}

func (e *Engine) endpointOccupiedLocked(id PlayerID, endpoint string) bool {
	for other, p := range e.players {
		if other != id && p.connected && p.endpoint == endpoint {
			return true
		}
	}
	return false
}
func (e *Engine) hostLocked() PlayerID {
	for id, p := range e.players {
		if p.host && p.connected {
			return id
		}
	}
	return 0
}

// RebindEndpoint moves a connected player to a new endpoint. Trusted
// adapter call, only after re-verifying the player's identity (for
// example a NAT port change with a valid session token). An active job
// continues; without re-verification the new endpoint is simply rejected
// by every Actor check.
func (e *Engine) RebindEndpoint(id PlayerID, endpoint string, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	p, ok := e.players[id]
	if id == 0 || !ok {
		return events, ErrUnknownPlayer
	}
	if !p.connected {
		return events, ErrPlayerOffline
	}
	if endpoint == "" || len(endpoint) > 128 || e.endpointOccupiedLocked(id, endpoint) {
		return events, ErrEndpointMismatch
	}
	p.endpoint = endpoint
	return events, nil
}

// SetHost transfers host authority to a connected player (host migration
// after the old host left). Trusted adapter call; the previous host, if
// still registered, becomes a regular player.
func (e *Engine) SetHost(id PlayerID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	p, ok := e.players[id]
	if id == 0 || !ok {
		return events, ErrUnknownPlayer
	}
	if !p.connected {
		return events, ErrPlayerOffline
	}
	if p.host {
		return events, nil
	}
	e.modeActive = false
	events = append(events, e.abortAllLocked(ReasonHostChanged, now)...)
	for _, other := range e.players {
		other.host = false
	}
	p.host = true
	return events, nil
}

// PlayerDisconnected marks a player offline. Their active job is aborted
// (no points, no resume on reconnect), offers assigned to them are
// cancelled. Host departure ends all jobs and disables the mode. The session
// score is kept in case the same player reconnects.
func (e *Engine) PlayerDisconnected(id PlayerID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	p, ok := e.players[id]
	if id == 0 || !ok {
		return events, ErrUnknownPlayer
	}
	if !p.connected {
		return events, nil // idempotent
	}
	p.connected = false
	wasHost := p.host
	p.host = false
	if wasHost {
		e.modeActive = false
		return append(events, e.abortAllLocked(ReasonHostDisconnected, now)...), nil
	}
	for _, jobID := range e.sortedJobIDsLocked() {
		j := e.jobs[jobID]
		switch {
		case j.state.Active() && j.driverID == id:
			j.state, j.reason, j.finishedAt = StateAborted, ReasonDriverDisconnected, now
			events = append(events, Event{
				Type: EventJobAborted, JobID: jobID, Kind: j.req.Kind,
				DriverID: id, Reason: ReasonDriverDisconnected, At: now,
			})
		case j.state == StateOffered && j.req.AssignedDriver == id:
			j.state, j.reason, j.finishedAt = StateCancelled, ReasonDriverDisconnected, now
			events = append(events, Event{
				Type: EventJobCancelled, JobID: jobID, Kind: j.req.Kind,
				Reason: ReasonDriverDisconnected, At: now,
			})
		}
	}
	return events, nil
}

// SetModeActive is a trusted adapter call. Activate only after an
// authenticated host opts into work mode and relay verifies free-roam and no
// incompatible activity. Disable before any mission/mode transition.
func (e *Engine) SetModeActive(active bool, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	if active && e.hostLocked() == 0 {
		return events, ErrNotHost
	}
	e.modeActive = active
	if !active {
		events = append(events, e.abortAllLocked(ReasonModeEnded, now)...)
	}
	return events, nil
}
func (e *Engine) abortAllLocked(reason Reason, now time.Time) []Event {
	var events []Event
	for _, id := range e.sortedJobIDsLocked() {
		j := e.jobs[id]
		if j.state.Terminal() {
			continue
		}
		kind := EventJobAborted
		if j.state == StateOffered {
			j.state = StateCancelled
			kind = EventJobCancelled
		} else {
			j.state = StateAborted
		}
		j.reason = reason
		j.finishedAt = now
		events = append(events, Event{Type: kind, JobID: id, Kind: j.req.Kind, DriverID: j.driverID, Reason: reason, At: now})
	}
	return events
}

// InvalidateDriver is a trusted adapter call on loss/change of verified
// vehicle/driver state, accepted pose TTL or peer generation. Do not resume.
func (e *Engine) InvalidateDriver(id PlayerID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	if p := e.players[id]; p == nil || !p.connected {
		return events, ErrUnknownPlayer
	}
	for _, tid := range e.sortedJobIDsLocked() {
		j := e.jobs[tid]
		if j.state.Active() && j.driverID == id {
			j.state = StateAborted
			j.reason = ReasonDriverLostVehicle
			j.finishedAt = now
			events = append(events, Event{Type: EventJobAborted, JobID: tid, Kind: j.req.Kind, DriverID: id, Reason: ReasonDriverLostVehicle, At: now})
		}
	}
	return events, nil
}

func (e *Engine) validPointLocked(v Vec3) bool {
	return v.finite() &&
		math.Abs(v.X) <= e.cfg.MaxCoordinateM &&
		math.Abs(v.Y) <= e.cfg.MaxCoordinateM &&
		math.Abs(v.Z) <= e.cfg.MaxCoordinateM
}

// CreateJob publishes a host-chosen offer. Only the host may create jobs.
// Retrying with the same ID and an identical request returns no new event
// (the existing job stands); the same ID with different parameters is
// ErrJobConflict. Job IDs are never recycled within a session.
func (e *Engine) CreateJob(actor Actor, req CreateJobRequest, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	p, err := e.authenticateLocked(actor)
	if err != nil {
		return events, err
	}
	if !p.host {
		return events, ErrNotHost
	}
	if !e.modeActive {
		return events, ErrModeInactive
	}
	if existing, ok := e.jobs[req.ID]; ok && req.ID != 0 {
		if existing.req == req {
			return events, nil
		}
		return events, ErrJobConflict
	}
	if len(e.jobs) >= e.cfg.MaxJobs {
		return events, ErrJobCapacity
	}
	if err := e.validateRequestLocked(req); err != nil {
		return events, err
	}
	radius := req.Route.RadiusM
	if radius == 0 {
		radius = e.cfg.CheckpointRadiusM
	}
	j := &job{
		req:       req,
		state:     StateOffered,
		routeDist: req.Route.Pickup.Distance(req.Route.Destination),
		radius:    radius,
		createdBy: actor.ID,
		createdAt: now,
		offerExp:  now.Add(e.cfg.OfferTTL),
	}
	e.jobs[req.ID] = j
	events = append(events, Event{
		Type: EventJobOffered, JobID: req.ID, Kind: req.Kind, At: now,
	})
	return events, nil
}

func (e *Engine) validateRequestLocked(req CreateJobRequest) error {
	invalid := func(why string) error {
		return fmt.Errorf("%w: %s", ErrInvalidJob, why)
	}
	if req.ID == 0 {
		return invalid("job id is zero")
	}
	if (req.Kind != KindTaxi && req.Kind != KindCargo) || (req.RequirePassenger && req.Kind != KindTaxi) {
		return invalid("unknown kind")
	}
	if !e.validPointLocked(req.Route.Pickup) ||
		!e.validPointLocked(req.Route.Destination) {
		return invalid("route point outside the world bounds")
	}
	if r := req.Route.RadiusM; r != 0 &&
		(r < e.cfg.MinCheckpointRadiusM || r > e.cfg.MaxCheckpointRadiusM ||
			math.IsNaN(r)) {
		return invalid("checkpoint radius outside bounds")
	}
	dist := req.Route.Pickup.Distance(req.Route.Destination)
	if dist < e.cfg.MinRouteDistanceM || dist > e.cfg.MaxRouteDistanceM {
		return invalid("route distance outside bounds")
	}
	radius := req.Route.RadiusM
	if radius == 0 {
		radius = e.cfg.CheckpointRadiusM
	}
	if dist <= 2*radius {
		return invalid("overlapping checkpoints")
	}
	if req.TimeLimit < e.cfg.MinTimeLimit || req.TimeLimit > e.cfg.MaxTimeLimit {
		return invalid("time limit outside bounds")
	}
	if dist/req.TimeLimit.Seconds() > e.cfg.MaxRequiredSpeedMps {
		return invalid("time limit is infeasible for the route distance")
	}
	if req.AssignedDriver != 0 {
		d, ok := e.players[req.AssignedDriver]
		if !ok {
			return invalid("assigned driver is not registered")
		}
		if !d.connected {
			return invalid("assigned driver is offline")
		}
	}
	return nil
}

// validateSampleLocked checks freshness and plausibility of a sample
// against the job's last accepted position (if any). It does not mutate.
func (e *Engine) validateSampleLocked(j *job, s PositionSample, now time.Time) error {
	if !e.validPointLocked(s.Pos) {
		return ErrInvalidPosition
	}
	if s.SampledAt.IsZero() || s.SampledAt.After(now.Add(e.cfg.MaxFutureSkew)) {
		return ErrFuturePosition
	}
	if now.Sub(s.SampledAt) > e.cfg.MaxPositionAge {
		return ErrStalePosition
	}
	if j != nil && j.hasPos {
		dist := s.Pos.Distance(j.lastPos)
		dt := s.SampledAt.Sub(j.lastSampleAt).Seconds()
		if dt <= 0 {
			return ErrOutOfOrderSample
		}
		// Slack replenishes within the speed budget, not on every packet.
		if dist > e.cfg.MaxSpeedMps*dt+j.movementSlack {
			return ErrPositionJump
		}
	}
	return nil
}

// AcceptJob is the driver's explicit participation: it claims an offered
// job and starts the mission clock. The sample is the driver's verified
// current position and becomes the baseline for jump detection; if it is
// already inside the pickup radius, the pickup counts immediately.
// Accepting again as the same driver is an idempotent no-op; a driver may
// hold only one active job at a time, but different drivers may run jobs
// in parallel.
func (e *Engine) AcceptJob(actor Actor, jobID JobID, sample PositionSample, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	if _, err := e.authenticateLocked(actor); err != nil {
		return events, err
	}
	j, ok := e.jobs[jobID]
	if !ok {
		return events, ErrJobNotFound
	}
	if !e.modeActive {
		return events, ErrModeInactive
	}
	if j.state.Active() && j.driverID == actor.ID {
		return events, nil // idempotent retry
	}
	if j.state == StateExpired {
		return events, ErrJobExpired
	}
	if j.state != StateOffered {
		return events, ErrInvalidState
	}
	if j.req.AssignedDriver != 0 && j.req.AssignedDriver != actor.ID {
		return events, ErrWrongRole
	}
	for _, other := range e.jobs {
		if other.state.Active() && other.driverID == actor.ID {
			return events, ErrDriverBusy
		}
	}
	if sample.VehicleID == 0 || sample.VehicleKind != j.req.Kind {
		return events, ErrVehicleMismatch
	}
	if err := e.validateSampleLocked(nil, sample, now); err != nil {
		return events, err
	}
	j.driverID = actor.ID
	j.acceptedAt = now
	j.deadline = now.Add(j.req.TimeLimit)
	j.lastPos, j.lastSampleAt, j.lastSeq, j.hasPos =
		sample.Pos, sample.SampledAt, sample.Seq, true
	j.vehicleID = sample.VehicleID
	j.movementSlack = e.cfg.JumpSlackM
	j.state = StateToPickup
	events = append(events, Event{
		Type: EventJobAccepted, JobID: jobID, Kind: j.req.Kind,
		DriverID: actor.ID, At: now,
	})
	if !j.req.RequirePassenger && sample.Pos.Distance(j.req.Route.Pickup) <= j.radius {
		j.state = StateToDestination
		events = append(events, Event{
			Type: EventCheckpointReached, JobID: jobID, Kind: j.req.Kind,
			DriverID: actor.ID, Checkpoint: CheckpointPickup, At: now,
		})
	}
	return events, nil
}

// ReportPosition feeds one verified driver position into an active job.
// Only the job's driver may report. Checkpoints count strictly in order:
// being at the destination before the pickup changes nothing. Exact
// retries (same sequence, same position) are ignored; older sequences are
// rejected. A rejected sample (stale, future, jump) never updates the
// accepted baseline, so the next honest sample can still succeed.
func (e *Engine) ReportPosition(actor Actor, jobID JobID, sample PositionSample, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	if _, err := e.authenticateLocked(actor); err != nil {
		return events, err
	}
	j, ok := e.jobs[jobID]
	if !ok {
		return events, ErrJobNotFound
	}
	if j.state == StateExpired && j.driverID == actor.ID {
		return events, ErrJobExpired
	}
	if !j.state.Active() {
		return events, ErrInvalidState
	}
	if j.driverID != actor.ID {
		return events, ErrWrongRole
	}
	if !e.modeActive {
		return events, ErrModeInactive
	}
	if sample.VehicleID == 0 || sample.VehicleID != j.vehicleID || sample.VehicleKind != j.req.Kind {
		return events, ErrVehicleMismatch
	}
	// Sequence handling: serial-number arithmetic so uint32 wrap works.
	if diff := int32(sample.Seq - j.lastSeq); diff <= 0 {
		if diff == 0 && sample.Pos == j.lastPos && sample.SampledAt.Equal(j.lastSampleAt) {
			return events, nil // exact retry
		}
		return events, ErrOutOfOrderSample
	}
	if err := e.validateSampleLocked(j, sample, now); err != nil {
		return events, err
	}
	dt := sample.SampledAt.Sub(j.lastSampleAt).Seconds()
	j.movementSlack = math.Max(0, math.Min(e.cfg.JumpSlackM, j.movementSlack+e.cfg.MaxSpeedMps*dt-sample.Pos.Distance(j.lastPos)))
	j.lastPos, j.lastSampleAt, j.lastSeq = sample.Pos, sample.SampledAt, sample.Seq

	switch j.state {
	case StateToPickup:
		if !j.req.RequirePassenger && sample.Pos.Distance(j.req.Route.Pickup) <= j.radius {
			j.state = StateToDestination
			events = append(events, Event{
				Type: EventCheckpointReached, JobID: jobID, Kind: j.req.Kind,
				DriverID: actor.ID, Checkpoint: CheckpointPickup, At: now,
			})
		}
	case StateToDestination:
		if !j.req.RequirePassenger && sample.Pos.Distance(j.req.Route.Destination) <= j.radius {
			j.state = StateReadyToComplete
			events = append(events, Event{
				Type: EventCheckpointReached, JobID: jobID, Kind: j.req.Kind,
				DriverID: actor.ID, Checkpoint: CheckpointDestination, At: now,
			})
		}
	case StateReadyToComplete:
		if sample.Pos.Distance(j.req.Route.Destination) > j.radius {
			j.state = StateToDestination
			events = append(events, Event{
				Type: EventDestinationLeft, JobID: jobID, Kind: j.req.Kind,
				DriverID: actor.ID, Checkpoint: CheckpointDestination, At: now,
			})
		}
	}
	return events, nil
}

// ConfirmPassengerCheckpoint is a trusted adapter-only transition on the
// current accepted generation-bound position, after two native seat witnesses.
// No player packet or score field is accepted here; ordinary jobs are unchanged.
func (e *Engine) ConfirmPassengerCheckpoint(actor Actor, jobID JobID, latest PositionSample, checkpoint Checkpoint, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	if _, err := e.authenticateLocked(actor); err != nil {
		return events, err
	}
	j, ok := e.jobs[jobID]
	if !ok {
		return events, ErrJobNotFound
	}
	if !j.req.RequirePassenger || !e.modeActive || j.driverID != actor.ID || !j.state.Active() {
		return events, ErrInvalidState
	}
	if latest.VehicleID != j.vehicleID || latest.VehicleKind != j.req.Kind {
		return events, ErrVehicleMismatch
	}
	if latest.Seq != j.lastSeq || latest.Pos != j.lastPos || !latest.SampledAt.Equal(j.lastSampleAt) {
		return events, ErrOutOfOrderSample
	}
	if now.Before(j.lastSampleAt) || now.Sub(j.lastSampleAt) > e.cfg.MaxPositionAge {
		return events, ErrStalePosition
	}
	if checkpoint == CheckpointPickup && j.state == StateToPickup && j.lastPos.Distance(j.req.Route.Pickup) <= j.radius {
		j.state = StateToDestination
	} else if checkpoint == CheckpointDestination && j.state == StateToDestination && j.lastPos.Distance(j.req.Route.Destination) <= j.radius {
		j.state = StateReadyToComplete
	} else {
		return events, ErrInvalidState
	}
	events = append(events, Event{Type: EventCheckpointReached, JobID: jobID, Kind: j.req.Kind, DriverID: actor.ID, Checkpoint: checkpoint, At: now})
	return events, nil
}

// CompleteJob finishes a job explicitly. The driver must have reached the
// destination in order, still be inside its radius, and have a fresh last
// position. Points are awarded exactly once; repeating the call as the
// same driver is an idempotent no-op.
func (e *Engine) CompleteJob(actor Actor, jobID JobID, latest PositionSample, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	if _, err := e.authenticateLocked(actor); err != nil {
		return events, err
	}
	j, ok := e.jobs[jobID]
	if !ok {
		return events, ErrJobNotFound
	}
	if j.driverID != 0 && j.driverID != actor.ID {
		return events, ErrWrongRole
	}
	if j.state == StateCompleted {
		return events, nil // idempotent retry, no double points
	}
	if j.state == StateExpired {
		return events, ErrJobExpired
	}
	if !e.modeActive {
		return events, ErrModeInactive
	}
	if j.state != StateReadyToComplete {
		return events, ErrInvalidState
	}
	// Adapter must pass the latest accepted driver sample (after feeding the
	// normal pose stream). A stale cached sample cannot complete the job.
	if latest.VehicleID != j.vehicleID || latest.VehicleKind != j.req.Kind {
		return events, ErrVehicleMismatch
	}
	if latest.Seq != j.lastSeq || latest.Pos != j.lastPos || !latest.SampledAt.Equal(j.lastSampleAt) {
		return events, ErrOutOfOrderSample
	}
	if now.Before(j.lastSampleAt) || now.Sub(j.lastSampleAt) > e.cfg.MaxPositionAge {
		return events, ErrStalePosition
	}
	if j.lastPos.Distance(j.req.Route.Destination) > j.radius {
		// Defensive: ReportPosition already demotes on leaving, but a
		// completion must never succeed from outside the radius.
		j.state = StateToDestination
		return events, ErrInvalidState
	}
	j.score = e.scoreLocked(j, now)
	j.state, j.finishedAt = StateCompleted, now
	if p := e.players[actor.ID]; p != nil {
		p.points += j.score.Total
		p.completed++
	}
	events = append(events, Event{
		Type: EventJobCompleted, JobID: jobID, Kind: j.req.Kind,
		DriverID: actor.ID, Points: j.score.Total, At: now,
	})
	return events, nil
}

func (e *Engine) scoreLocked(j *job, now time.Time) ScoreBreakdown {
	remaining := j.deadline.Sub(now).Seconds() / j.req.TimeLimit.Seconds()
	if remaining < 0 {
		remaining = 0
	}
	if remaining > 1 {
		remaining = 1
	}
	multiplier := e.cfg.TaxiMultiplier
	if j.req.Kind == KindCargo {
		multiplier = e.cfg.CargoMultiplier
	}
	b := ScoreBreakdown{
		Base:       e.cfg.BasePoints,
		Distance:   int(math.Round(e.cfg.PointsPerMeter * j.routeDist)),
		TimeBonus:  int(math.Round(float64(e.cfg.MaxTimeBonusPoints) * remaining)),
		Multiplier: multiplier,
	}
	b.Total = int(math.Round(float64(b.Base+b.Distance+b.TimeBonus) * multiplier))
	return b
}

// AbortJob ends the driver's own active job early, with no points.
// Repeating it after the abort is an idempotent no-op.
func (e *Engine) AbortJob(actor Actor, jobID JobID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	if _, err := e.authenticateLocked(actor); err != nil {
		return events, err
	}
	j, ok := e.jobs[jobID]
	if !ok {
		return events, ErrJobNotFound
	}
	if j.driverID != 0 && j.driverID != actor.ID {
		return events, ErrWrongRole
	}
	if j.state == StateAborted && j.reason == ReasonDriverAborted {
		return events, nil
	}
	if j.state == StateExpired {
		return events, ErrJobExpired
	}
	if !j.state.Active() {
		return events, ErrInvalidState
	}
	j.state, j.reason, j.finishedAt = StateAborted, ReasonDriverAborted, now
	events = append(events, Event{
		Type: EventJobAborted, JobID: jobID, Kind: j.req.Kind,
		DriverID: actor.ID, Reason: ReasonDriverAborted, At: now,
	})
	return events, nil
}

// CancelJob lets the host end an offered or active job early, with no
// points. Repeating it after the cancellation is an idempotent no-op.
func (e *Engine) CancelJob(actor Actor, jobID JobID, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	p, err := e.authenticateLocked(actor)
	if err != nil {
		return events, err
	}
	if !p.host {
		return events, ErrNotHost
	}
	j, ok := e.jobs[jobID]
	if !ok {
		return events, ErrJobNotFound
	}
	if j.state == StateCancelled && j.reason == ReasonHostCancelled {
		return events, nil
	}
	if j.state == StateExpired {
		return events, ErrJobExpired
	}
	if j.state.Terminal() {
		return events, ErrInvalidState
	}
	j.state, j.reason, j.finishedAt = StateCancelled, ReasonHostCancelled, now
	events = append(events, Event{
		Type: EventJobCancelled, JobID: jobID, Kind: j.req.Kind,
		DriverID: j.driverID, Reason: ReasonHostCancelled, At: now,
	})
	return events, nil
}

// Tick advances time without any player action, expiring offers and
// missions whose limit ran out. The adapter should call it periodically
// (for example once a second) so timeouts are broadcast promptly;
// expirations are also noticed lazily by every other method.
func (e *Engine) Tick(now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	return e.expireLocked(now), nil
}

// Job returns a snapshot of one job.
func (e *Engine) Job(id JobID) (Job, bool) {
	e.mu.Lock()
	defer e.mu.Unlock()
	j, ok := e.jobs[id]
	if !ok {
		return Job{}, false
	}
	return j.snapshot(), true
}

// Jobs returns snapshots of all jobs, ordered by ID.
func (e *Engine) Jobs() []Job {
	e.mu.Lock()
	defer e.mu.Unlock()
	out := make([]Job, 0, len(e.jobs))
	for _, id := range e.sortedJobIDsLocked() {
		out = append(out, e.jobs[id].snapshot())
	}
	return out
}

// Scoreboard returns the temporary session scores, best first, ties
// broken by player ID. Disconnected players keep their row.
func (e *Engine) Scoreboard() []ScoreEntry {
	e.mu.Lock()
	defer e.mu.Unlock()
	out := make([]ScoreEntry, 0, len(e.players))
	for id, p := range e.players {
		out = append(out, ScoreEntry{
			PlayerID: id, Points: p.points, Completed: p.completed,
		})
	}
	sort.Slice(out, func(i, k int) bool {
		if out[i].Points != out[k].Points {
			return out[i].Points > out[k].Points
		}
		return out[i].PlayerID < out[k].PlayerID
	})
	return out
}

// ResetScores zeroes the temporary scoreboard. Host only. Active jobs are
// unaffected and will add their points when completed.
func (e *Engine) ResetScores(actor Actor, now time.Time) ([]Event, error) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if err := e.checkClockLocked(now); err != nil {
		return nil, err
	}
	events := e.expireLocked(now)
	p, err := e.authenticateLocked(actor)
	if err != nil {
		return events, err
	}
	if !p.host {
		return events, ErrNotHost
	}
	for _, player := range e.players {
		player.points, player.completed = 0, 0
	}
	return events, nil
}
