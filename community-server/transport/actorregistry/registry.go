// SPDX-License-Identifier: GPL-3.0-only
// Package actorregistry is the isolated Community peer-identity boundary. It
// opens no listener and implements no GTA native or LAN transport.
package actorregistry

import (
	"context"
	"crypto/rand"
	"crypto/sha256"
	"encoding/base64"
	"errors"
	"math"
	"regexp"
	"sort"
	"sync"
	"time"
)

const (
	LeaseDuration     = 90 * time.Second
	Freshness         = 2 * time.Second
	MinSampleInterval = 100 * time.Millisecond
	maxSpeed          = 90.0
	maxSlack          = 15.0
	maxCoord          = 100000.0
)

var (
	ErrConfig                 = errors.New("invalid registry configuration")
	ErrGrant                  = errors.New("invalid official community grant")
	ErrVerifier               = errors.New("current community grant verification failed")
	ErrHandle                 = errors.New("inactive or foreign actor handle")
	ErrExpired                = errors.New("community lease expired")
	ErrCapacity               = errors.New("community capacity exhausted")
	ErrConflict               = errors.New("community identity already active or inconsistent")
	ErrBindingUsed            = errors.New("community binding previously used")
	ErrHistoryCapacity        = errors.New("community binding history exhausted; coordinated issuer restart required")
	ErrClock                  = errors.New("registry clock safety latch")
	ErrSequence               = errors.New("invalid observation sequence")
	ErrInterval               = errors.New("observation interval too short")
	ErrFreshness              = errors.New("observation continuity lost; explicit reconnect required")
	ErrPosition               = errors.New("invalid observation position")
	ErrMovement               = errors.New("invalid observation movement")
	ErrNativeProofUnavailable = errors.New("authoritative native evidence is not enabled")
	ErrNativeProof            = errors.New("native observation proof invalid or stale")
	ErrEvidenceReplay         = errors.New("activity evidence already attempted for this sequence")
)
var hexID = regexp.MustCompile(`^[0-9a-f]{32}$`)
var vehicleID = regexp.MustCompile(`^[A-Za-z0-9_-]{1,48}$`)

// Permissions must all be false. No host/operator/trainer/campaign mode.
type Permissions struct{ LANHost, Trainer, Admin, OP, Campaign bool }

// Grant is the exact Entry-v1 grant decoded by a trusted server adapter; that
// decoder must reject duplicate, missing and additional JSON fields first.
type Grant struct {
	Version                              int
	Server, Context, Mode                string
	AccountID, Profile, Binding, SaveKey string
	LeaseMs                              int
	Permissions                          Permissions
}

func (g Grant) valid() bool {
	if g.Version != 1 || g.Server != "official-community" || g.Context != "Community" || g.Mode != "Freeroam" || !hexID.MatchString(g.AccountID) || !hexID.MatchString(g.Profile) || g.SaveKey != "community/v1/"+g.Profile+"/world" || g.LeaseMs != 90000 || g.Permissions != (Permissions{}) || len(g.Binding) != 43 {
		return false
	}
	b, err := base64.RawURLEncoding.Strict().DecodeString(g.Binding)
	return err == nil && len(b) == 32 && base64.RawURLEncoding.EncodeToString(b) == g.Binding
}

// ActorScope is only for a trusted relay's authenticated Entry/domain calls.
// Never serialize it to a game client.
type ActorScope struct {
	Version   int    `json:"version"`
	Server    string `json:"server"`
	Context   string `json:"context"`
	Mode      string `json:"mode"`
	AccountID string `json:"accountId"`
	Binding   string `json:"binding"`
}

func (g Grant) scope() ActorScope {
	return ActorScope{g.Version, g.Server, g.Context, g.Mode, g.AccountID, g.Binding}
}

// VerifyCurrent must check the actual issuer for the current full grant and
// honor the provided context. It may not synthesize grants from local claims.
type VerifyCurrent func(context.Context, ActorScope) (Grant, error)

// PeerRef is safe as an ephemeral public replica identity. Compare both
// epoch and generation; no account, profile, binding or reusable slot.
type PeerRef struct {
	Epoch      [16]byte
	Generation uint64
}

// Handle is a server-side connection capability; exact pointer identity must
// match. Never derive it from a public PeerRef or player message.
type Handle struct {
	owner *Registry
	ref   PeerRef
}

func (h *Handle) Peer() PeerRef {
	if h == nil {
		return PeerRef{}
	}
	return h.ref
}

type Vec3 struct{ X, Y, Z float64 }

func (p Vec3) valid() bool {
	for _, n := range []float64{p.X, p.Y, p.Z} {
		if math.IsNaN(n) || math.IsInf(n, 0) || math.Abs(n) > maxCoord {
			return false
		}
	}
	return true
}
func distance(a, b Vec3) float64 { return math.Hypot(math.Hypot(a.X-b.X, a.Y-b.Y), a.Z-b.Z) }

// RawObservation is untrusted game position only, never proof of actual game
// state or eligibility for rewards. No identity/time/role/vehicle claims.
type RawObservation struct {
	Sequence uint32
	Position Vec3
}
type Observation struct {
	Peer       PeerRef
	Sequence   uint32
	Position   Vec3
	AcceptedAt time.Time
}

// NativeState is returned ONLY by independently proven server-owned native
// authority (not player claims or current LCT1 P/S). It must match the sample.
type NativeState struct {
	Peer        PeerRef
	Sequence    uint32
	Position    Vec3
	AcceptedAt  time.Time
	FreeRoam    bool
	Role        string // runner or owning driver (seat 0)
	VehicleID   string // stable server-verified identity; empty for runner
	VehicleKind string // Taxi, Cargo, Car; empty for runner
}
type VerifyNative func(context.Context, Observation) (NativeState, error)

// ActivityEvidence is an in-process result, NOT a wire format. Age must be
// checked before trusted loopback submission; never queue/restamp old evidence.
type ActivityEvidence struct {
	Peer                         PeerRef
	Sequence                     uint32
	Position                     Vec3
	AcceptedAt                   time.Time
	FreeRoam                     bool
	Role, VehicleID, VehicleKind string
}

// Config is operator-only. Native evidence defaults off; both explicit gate
// and trusted proof provider are necessary. Never enable on current LCT1.
type Config struct {
	Capacity             int              // 1..4; default 4
	MaxBindingHistory    int              // bounded process lifetime; default 4096
	VerifyTimeout        time.Duration    // 100ms..5s; default 1s
	Clock                func() time.Time // monotonic Now; defaults to time.Now
	Verifier             VerifyCurrent    // verifies and renews active sender only
	PassiveVerifier      VerifyCurrent    // verifies without renewing remote or idle actors
	EnableNativeEvidence bool
	NativeVerifier       VerifyNative
}
type actor struct {
	h               *Handle
	grant           Grant
	deadline        time.Time
	latest          *Observation
	slack           float64
	evidenceAttempt uint32
}
type Registry struct {
	mu                             sync.Mutex
	cfg                            Config
	epoch                          [16]byte
	generation                     uint64
	lastTime                       time.Time
	clockFault                     bool
	actors                         map[PeerRef]*actor
	accounts, profiles             map[string]*actor
	accountProfile, profileAccount map[string]string
	usedBindings                   map[[32]byte]struct{}
	retired                        []PeerRef
}

func New(cfg Config) (*Registry, error) {
	if cfg.Capacity == 0 {
		cfg.Capacity = 4
	}
	if cfg.MaxBindingHistory == 0 {
		cfg.MaxBindingHistory = 4096
	}
	if cfg.VerifyTimeout == 0 {
		cfg.VerifyTimeout = time.Second
	}
	if cfg.PassiveVerifier == nil {
		return nil, ErrConfig
	}
	if cfg.Clock == nil {
		cfg.Clock = time.Now
	}
	if cfg.Capacity < 1 || cfg.Capacity > 4 || cfg.MaxBindingHistory < cfg.Capacity || cfg.MaxBindingHistory > 65536 || cfg.VerifyTimeout < 100*time.Millisecond || cfg.VerifyTimeout > 5*time.Second || cfg.Verifier == nil || cfg.EnableNativeEvidence != (cfg.NativeVerifier != nil) {
		return nil, ErrConfig
	}
	r := &Registry{cfg: cfg, actors: make(map[PeerRef]*actor), accounts: make(map[string]*actor), profiles: make(map[string]*actor), accountProfile: make(map[string]string), profileAccount: make(map[string]string), usedBindings: make(map[[32]byte]struct{})}
	if _, err := rand.Read(r.epoch[:]); err != nil {
		return nil, ErrConfig
	}
	return r, nil
}
func (r *Registry) drop(a *actor) {
	if r.actors[a.h.ref] != a {
		return
	}
	r.retired = append(r.retired, a.h.ref)
	delete(r.actors, a.h.ref)
	delete(r.accounts, a.grant.AccountID)
	delete(r.profiles, a.grant.Profile)
}

// timeLocked latches backwards clock movement and retires all actors.
func (r *Registry) timeLocked() (time.Time, error) {
	now := r.cfg.Clock()
	if r.clockFault || now.IsZero() || (!r.lastTime.IsZero() && now.Before(r.lastTime)) {
		r.clockFault = true
		for _, a := range r.actors {
			r.drop(a)
		}
		return time.Time{}, ErrClock
	}
	r.lastTime = now
	return now, nil
}
func (r *Registry) active(h *Handle, now time.Time) (*actor, error) {
	if h == nil || h.owner != r {
		return nil, ErrHandle
	}
	a := r.actors[h.ref]
	if a == nil || a.h != h {
		return nil, ErrHandle
	}
	if !now.Before(a.deadline) {
		r.drop(a)
		return nil, ErrExpired
	}
	return a, nil
}
func (r *Registry) verify(ctx context.Context, g Grant, renew bool) (time.Time, error) {
	if ctx == nil || !g.valid() {
		return time.Time{}, ErrGrant
	}
	r.mu.Lock()
	start, err := r.timeLocked()
	r.mu.Unlock()
	if err != nil {
		return time.Time{}, err
	}
	c, cancel := context.WithTimeout(ctx, r.cfg.VerifyTimeout)
	defer cancel()
	verifier := r.cfg.PassiveVerifier
	if renew {
		verifier = r.cfg.Verifier
	}
	actual, err := verifier(c, g.scope())
	if err != nil || c.Err() != nil || !actual.valid() || actual != g {
		return time.Time{}, ErrVerifier
	}
	return start.Add(LeaseDuration), nil
}
func (r *Registry) identityOK(g Grant) bool {
	if old, ok := r.accountProfile[g.AccountID]; ok && old != g.Profile {
		return false
	}
	if old, ok := r.profileAccount[g.Profile]; ok && old != g.AccountID {
		return false
	}
	return true
}
func (r *Registry) canMint(g Grant) error {
	binding := sha256.Sum256([]byte(g.Binding))
	if _, yes := r.usedBindings[binding]; yes {
		return ErrBindingUsed
	}
	if len(r.usedBindings) >= r.cfg.MaxBindingHistory || r.generation == math.MaxUint64 {
		return ErrHistoryCapacity
	}
	if !r.identityOK(g) {
		return ErrConflict
	}
	return nil
}
func (r *Registry) newActor(g Grant, deadline time.Time) *Handle {
	r.usedBindings[sha256.Sum256([]byte(g.Binding))] = struct{}{}
	r.generation++
	h := &Handle{owner: r, ref: PeerRef{r.epoch, r.generation}}
	a := &actor{h: h, grant: g, deadline: deadline, slack: maxSlack}
	r.actors[h.ref] = a
	r.accounts[g.AccountID] = a
	r.profiles[g.Profile] = a
	r.accountProfile[g.AccountID] = g.Profile
	r.profileAccount[g.Profile] = g.AccountID
	return h
}

// Admit accepts only a freshly redeemed issuer J/R grant on this connection,
// never a cached or fabricated grant. Reconnecting active actors uses Replace.
func (r *Registry) Admit(ctx context.Context, g Grant) (*Handle, error) {
	deadline, err := r.verify(ctx, g, true)
	if err != nil {
		return nil, err
	}
	r.mu.Lock()
	defer r.mu.Unlock()
	now, err := r.timeLocked()
	if err != nil {
		return nil, err
	}
	if !now.Before(deadline) {
		return nil, ErrExpired
	}
	for _, a := range r.actors {
		if !now.Before(a.deadline) {
			r.drop(a)
		}
	}
	if r.accounts[g.AccountID] != nil || r.profiles[g.Profile] != nil {
		return nil, ErrConflict
	}
	if len(r.actors) >= r.cfg.Capacity {
		return nil, ErrCapacity
	}
	if err = r.canMint(g); err != nil {
		return nil, err
	}
	return r.newActor(g, deadline), nil
}

// Replace requires the new grant returned by explicit successful Entry R and
// the previous active handle. No observation or replica identity transfers.
func (r *Registry) Replace(ctx context.Context, old *Handle, g Grant) (*Handle, error) {
	deadline, err := r.verify(ctx, g, true)
	if err != nil {
		return nil, err
	}
	r.mu.Lock()
	defer r.mu.Unlock()
	now, err := r.timeLocked()
	if err != nil {
		return nil, err
	}
	if !now.Before(deadline) {
		return nil, ErrExpired
	}
	a, err := r.active(old, now)
	if err != nil {
		return nil, err
	}
	if a.grant.AccountID != g.AccountID || a.grant.Profile != g.Profile || a.grant.Binding == g.Binding {
		return nil, ErrConflict
	}
	if err = r.canMint(g); err != nil {
		return nil, err
	}
	r.drop(a)
	return r.newActor(g, deadline), nil
}

// withCurrent verifies outside the global lock then rechecks actor incarnation
// and prior lease. Callback runs under lock and must not perform I/O.
func (r *Registry) withCurrent(ctx context.Context, h *Handle, renew bool, fn func(*actor, time.Time) error) error {
	r.mu.Lock()
	now, err := r.timeLocked()
	if err != nil {
		r.mu.Unlock()
		return err
	}
	a, err := r.active(h, now)
	if err != nil {
		r.mu.Unlock()
		return err
	}
	g := a.grant
	r.mu.Unlock()
	deadline, verifyErr := r.verify(ctx, g, renew)
	r.mu.Lock()
	defer r.mu.Unlock()
	now, err = r.timeLocked()
	if err != nil {
		return err
	}
	cur, err := r.active(h, now)
	if err != nil {
		return err
	}
	if cur != a {
		return ErrHandle
	}
	if verifyErr != nil || !now.Before(deadline) {
		r.drop(cur)
		if verifyErr != nil {
			return verifyErr
		}
		return ErrExpired
	}
	if renew && deadline.After(cur.deadline) {
		cur.deadline = deadline
	}
	return fn(cur, now)
}

// BoundActor returns only the verified internal domain scope; never send to
// the game client. Domain service independently rechecks it.
func (r *Registry) BoundActor(ctx context.Context, h *Handle) (ActorScope, error) {
	var result ActorScope
	err := r.withCurrent(ctx, h, false, func(a *actor, _ time.Time) error { result = a.grant.scope(); return nil })
	return result, err
}

// Observe accepts only fresh contiguous positions. Sequence starts at one,
// never wraps, cannot replay and resets only by a new generation. Long gaps
// or impossible movement retire the actor, requiring explicit reconnect.
func (r *Registry) Observe(ctx context.Context, h *Handle, raw RawObservation) (Observation, error) {
	return r.ObserveAt(ctx, h, raw, r.cfg.Clock())
}

// ObserveAt takes a timestamp from the trusted relay at full-frame receipt,
// before waiting for a shared room lock. Never pass a client timestamp.
// Reject old queued or future samples rather than re-stamping them.
func (r *Registry) ObserveAt(ctx context.Context, h *Handle, raw RawObservation, received time.Time) (Observation, error) {
	r.mu.Lock()
	now, err := r.timeLocked()
	if err == nil {
		var a *actor
		a, err = r.active(h, now)
		if err == nil && (received.IsZero() || received.After(now) || now.Sub(received) > Freshness) {
			r.drop(a)
			err = ErrFreshness
		}
	}
	r.mu.Unlock()
	if err != nil {
		return Observation{}, err
	}
	var result Observation
	err = r.withCurrent(ctx, h, true, func(a *actor, now time.Time) error {
		if now.Sub(received) > Freshness {
			r.drop(a)
			return ErrFreshness
		}
		if !raw.Position.valid() {
			r.drop(a)
			return ErrPosition
		}
		if raw.Sequence == 0 || (a.latest == nil && raw.Sequence != 1) || (a.latest != nil && (a.latest.Sequence == math.MaxUint32 || raw.Sequence != a.latest.Sequence+1)) {
			return ErrSequence
		}
		if a.latest != nil {
			dt := received.Sub(a.latest.AcceptedAt)
			if dt < MinSampleInterval {
				return ErrInterval
			}
			if dt > Freshness {
				r.drop(a)
				return ErrFreshness
			}
			available := maxSpeed*dt.Seconds() + a.slack
			travelled := distance(raw.Position, a.latest.Position)
			if travelled > available {
				r.drop(a)
				return ErrMovement
			}
			a.slack = math.Min(maxSlack, available-travelled)
		}
		result = Observation{h.ref, raw.Sequence, raw.Position, received}
		a.latest = &result
		return nil
	})
	return result, err
}

// Disconnect retires exact incarnation; intentional departure must close at
// issuer. Transient reconnect needs new redeemed binding; used bindings fail.
func (r *Registry) Disconnect(h *Handle) bool {
	r.mu.Lock()
	defer r.mu.Unlock()
	now, err := r.timeLocked()
	if err != nil {
		return false
	}
	a, err := r.active(h, now)
	if err != nil {
		return false
	}
	r.drop(a)
	return true
}

// Revoke is trusted server notification, never a remote client verb.
func (r *Registry) Revoke(h *Handle) bool { return r.Disconnect(h) }

// DrainRetired lets transport close exact retired connection generations and
// remove replicas. Queue bounded by process binding-history cap.
func (r *Registry) DrainRetired() []PeerRef {
	r.mu.Lock()
	defer r.mu.Unlock()
	out := append([]PeerRef(nil), r.retired...)
	r.retired = nil
	return out
}
func (r *Registry) checkedHandles() ([]*Handle, error) {
	r.mu.Lock()
	defer r.mu.Unlock()
	now, err := r.timeLocked()
	if err != nil {
		return nil, err
	}
	var list []*Handle
	for _, a := range r.actors {
		if now.Before(a.deadline) {
			list = append(list, a.h)
		} else {
			r.drop(a)
		}
	}
	return list, nil
}

// Sweep verifies live grants during idle traffic. Actual verifier must honor
// timeout/cancellation. Observe and Snapshot independently reverify.
func (r *Registry) Sweep(ctx context.Context) error {
	if ctx == nil {
		return ErrVerifier
	}
	list, err := r.checkedHandles()
	if err != nil {
		return err
	}
	for _, h := range list {
		err = r.withCurrent(ctx, h, false, func(_ *actor, _ time.Time) error { return nil })
		if err == ErrClock {
			return err
		}
		if ctx.Err() != nil {
			return ctx.Err()
		}
	}
	return nil
}

// Snapshot contains equal-rights fresh visual state of other verified actors;
// no credentials or account IDs. Every included actor was reverified.
func (r *Registry) Snapshot(ctx context.Context, recipient *Handle) ([]Observation, error) {
	if _, err := r.BoundActor(ctx, recipient); err != nil {
		return nil, err
	}
	list, err := r.checkedHandles()
	if err != nil {
		return nil, err
	}
	checked := make(map[PeerRef]bool, len(list))
	for _, h := range list {
		if h == recipient {
			continue
		}
		err = r.withCurrent(ctx, h, false, func(a *actor, now time.Time) error {
			if a.latest != nil && now.Sub(a.latest.AcceptedAt) <= Freshness {
				checked[h.ref] = true
			}
			return nil
		})
		if err == ErrClock {
			return nil, err
		}
		if ctx.Err() != nil {
			return nil, ctx.Err()
		}
	}
	var out []Observation
	err = r.withCurrent(ctx, recipient, false, func(_ *actor, now time.Time) error {
		out = make([]Observation, 0, len(checked))
		for ref := range checked {
			if a := r.actors[ref]; a != nil && now.Before(a.deadline) && a.latest != nil && now.Sub(a.latest.AcceptedAt) <= Freshness {
				out = append(out, *a.latest)
			}
		}
		return nil
	})
	sort.Slice(out, func(i, j int) bool { return out[i].Peer.Generation < out[j].Peer.Generation })
	return out, err
}
func proofMatches(s NativeState, o Observation) bool {
	if s.Peer != o.Peer || s.Sequence != o.Sequence || s.Position != o.Position || !s.AcceptedAt.Equal(o.AcceptedAt) || !s.FreeRoam {
		return false
	}
	if s.Role == "runner" {
		return s.VehicleID == "" && s.VehicleKind == ""
	}
	return s.Role == "driver" && vehicleID.MatchString(s.VehicleID) && (s.VehicleKind == "Taxi" || s.VehicleKind == "Cargo" || s.VehicleKind == "Car")
}

// Evidence is default off. Verify one exact latest fresh observation once,
// derive role/vehicle from native authority, then recheck grant and sample.
// No reward/complete verb. Current LCT1 cannot satisfy this contract.
func (r *Registry) Evidence(ctx context.Context, h *Handle, sequence uint32) (ActivityEvidence, error) {
	if !r.cfg.EnableNativeEvidence || r.cfg.NativeVerifier == nil {
		return ActivityEvidence{}, ErrNativeProofUnavailable
	}
	var o Observation
	err := r.withCurrent(ctx, h, false, func(a *actor, now time.Time) error {
		if a.latest == nil || a.latest.Sequence != sequence || now.Sub(a.latest.AcceptedAt) > Freshness {
			return ErrNativeProof
		}
		if a.evidenceAttempt >= sequence {
			return ErrEvidenceReplay
		}
		a.evidenceAttempt = sequence
		o = *a.latest
		return nil
	})
	if err != nil {
		return ActivityEvidence{}, err
	}
	c, cancel := context.WithTimeout(ctx, r.cfg.VerifyTimeout)
	defer cancel()
	s, err := r.cfg.NativeVerifier(c, o)
	if err != nil || c.Err() != nil || !proofMatches(s, o) {
		return ActivityEvidence{}, ErrNativeProof
	}
	var result ActivityEvidence
	err = r.withCurrent(ctx, h, false, func(a *actor, now time.Time) error {
		if a.latest == nil || *a.latest != o || now.Sub(o.AcceptedAt) > Freshness {
			return ErrNativeProof
		}
		result = ActivityEvidence{o.Peer, o.Sequence, o.Position, o.AcceptedAt, true, s.Role, s.VehicleID, s.VehicleKind}
		return nil
	})
	return result, err
}
