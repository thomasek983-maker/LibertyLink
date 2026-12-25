// SPDX-License-Identifier: GPL-3.0-only
package main

// No production provider exists. LLN3 driver category/owner and LLW1
// sampled seat serial/tombstones are not exact native physical entity effects.
// This gate is deliberately inert and has no wire/menu/native dispatch.
import (
	"encoding/binary"
	"errors"
	"sort"
	"time"

	"libertylink/dedicated-server/garage"
)

const garagePeerFresh = 2 * time.Second

var (
	errGarageDisabled = errors.New("garage: no stable native effect registry")
	errGarageGate     = errors.New("garage: incompatible host epoch or mode")
	errGaragePeer     = errors.New("garage: stale or unverified peer")
	errGarageProof    = errors.New("garage: authoritative vehicle/effect witness unavailable")
	errGaragePending  = errors.New("garage: unresolved previous operation")
)

// A future verified adapter must independently witness actual non-replica
// held entity identity+generation and actual garage access. The seat serial
// is a cross-check on accepted driver metadata, never the EntityKey itself.
type garageHeldObservation struct {
	peer                            uint64
	poseSeq, seatSerial             uint32
	received, seatSeen              time.Time
	nonReplica, exclusive, atGarage bool
	entity                          garage.EntityProof
	descriptor                      garage.Descriptor
}
type garageOutcome uint8

const (
	garageStoreAbsent garageOutcome = iota + 1
	garageStoreStillPresent
	garageRetrievedPresent
	garageRetrieveNeverDispatched
	garageRetrieveRetiredAbsent
)

type garagePendingOp struct {
	epoch     uint32
	vehicle   garage.VehicleID
	op        garage.OpID
	direction garage.Direction
	actor     garage.Actor
	original  garage.EntityProof
	started   time.Time
}
type garageEffectObservation struct {
	epoch     uint32
	vehicle   garage.VehicleID
	op        garage.OpID
	direction garage.Direction
	actor     garage.Actor
	sealed    bool // no later native effect can occur
	outcome   garageOutcome
	entity    garage.EntityProof
	received  time.Time
}

// Implement only after exact authoritative per-operation native entity
// effect registry and safe physical ownership/proximity are proven.
// Methods are read-only observation, not an instruction to create/delete.
type garageWitnessProvider interface {
	stableEffectRegistry() bool
	held(key string, p nativePeer) (garageHeldObservation, bool)
	effect(op garagePendingOp) (garageEffectObservation, bool)
}
type garageRelayMember struct {
	actor     garage.Actor
	connected bool
}
type garageRelay struct {
	source                      garageWitnessProvider // nil in real relay
	engine                      *garage.Engine
	host                        uint64
	endpoint                    string
	epoch                       uint32
	enabled                     bool
	nextGeneration, nextVehicle uint64
	members                     map[uint64]*garageRelayMember
	byEntity                    map[garage.EntityKey]garage.VehicleID
	pending                     map[garage.OpID]garagePendingOp
}

func garageAcceptedPeer(key string, p nativePeer, n time.Time) bool {
	if p.id == 0 || p.address == nil || p.address.String() != key || !localIP(p.address.IP.String()) || p.seen.IsZero() || n.Before(p.seen) || n.Sub(p.seen) > garagePeerFresh {
		return false
	}
	return validNativePacket(p.data[:], nativeDown) && binary.BigEndian.Uint64(p.data[8:16]) == p.id && binary.BigEndian.Uint32(p.data[16:20]) == p.seq
}
func garageFreeRoam(h storyHost, peers map[string]nativePeer, other bool, n time.Time) bool {
	if other || h.active || h.id == 0 || h.epoch == 0 || h.endpoint == "" || h.seen.IsZero() || n.Before(h.seen) || n.Sub(h.seen) > nativeTTL {
		return false
	}
	p, ok := peers[h.endpoint]
	return ok && p.id == h.id && garageAcceptedPeer(h.endpoint, p, n)
}

// Exact model category table from pinned 426dd0fe llmp_native_net.h.
// Conservative subset; never infer identity from category/serial.
func garageModelHash(kind uint32) uint32 {
	names := [...]string{"admiral", "banshee", "comet", "dukes", "futo", "infernus", "sultan", "taxi", "police", "sentinel", "washington", "buffalo"}
	if kind == 0 || kind > uint32(len(names)) {
		return 0
	}
	var h uint32
	for _, c := range []byte(names[kind-1]) {
		h += uint32(c)
		h += h << 10
		h ^= h >> 6
	}
	h += h << 3
	h ^= h >> 11
	h += h << 15
	return h
}
func (a *garageRelay) held(key string, p nativePeer, peers map[string]nativePeer, world map[uint64]WorldEntity, n time.Time) (garageHeldObservation, bool) {
	if a.source == nil || !a.source.stableEffectRegistry() || !garageAcceptedPeer(key, p, n) {
		return garageHeldObservation{}, false
	}
	car, owner, seat := vehicle(p.data[:])
	if car == 0 || owner != p.id || seat != 0 {
		return garageHeldObservation{}, false
	}
	// A passenger claim also prevents describing a safely exclusive vehicle.
	for _, q := range peers {
		if q.id == p.id || q.seen.IsZero() || n.Before(q.seen) || n.Sub(q.seen) > nativeTTL {
			continue
		}
		qc, qo, qs := vehicle(q.data[:])
		if qc == car && qo == p.id && qs != 0 {
			return garageHeldObservation{}, false
		}
	}
	meta, ok := world[p.id]
	if !ok || meta.ID != p.id || meta.Owner != p.id || !freshDriverSeatMap(meta, n) {
		return garageHeldObservation{}, false
	}
	seats, ok := parseDriverSeatMap(meta)
	if !ok || seats.kind != car || seats.blocked != 0 {
		return garageHeldObservation{}, false
	}
	obs, ok := a.source.held(key, p)
	if !ok || obs.peer != p.id || obs.poseSeq != p.seq || !obs.received.Equal(p.seen) || obs.seatSerial != seats.serial || !obs.seatSeen.Equal(meta.Seen) || !obs.nonReplica || !obs.exclusive || !obs.atGarage {
		return garageHeldObservation{}, false
	}
	if obs.entity.Key.ID == 0 || obs.entity.Key.Generation == 0 || obs.entity.Model != garageModelHash(car) || obs.descriptor.Model != obs.entity.Model || obs.descriptor.DamagePermille > 1000 {
		return garageHeldObservation{}, false
	}
	// Explicitly refuse treating the current visual WorldPlayer/seat serial
	// or any known LLW1 ambient visual ID as the independent proof identity.
	if obs.entity.Key.ID == p.id {
		return garageHeldObservation{}, false
	}
	if _, ok := world[obs.entity.Key.ID]; ok {
		return garageHeldObservation{}, false
	}
	return obs, true
}
func (a *garageRelay) ids() []uint64 {
	ids := make([]uint64, 0, len(a.members))
	for id := range a.members {
		ids = append(ids, id)
	}
	sort.Slice(ids, func(i, j int) bool { return ids[i] < ids[j] })
	return ids
}
func (a *garageRelay) ops() []garage.OpID {
	ids := make([]garage.OpID, 0, len(a.pending))
	for id := range a.pending {
		ids = append(ids, id)
	}
	sort.Slice(ids, func(i, j int) bool { return ids[i] < ids[j] })
	return ids
}
func (a *garageRelay) sameHost(h storyHost) bool {
	return a.host == h.id && a.endpoint == h.endpoint && a.epoch == h.epoch
}
func (a *garageRelay) stop(n time.Time) {
	if a.engine != nil && a.enabled {
		_, _ = a.engine.SetModeActive(false, n)
	}
	a.enabled = false
}
func (a *garageRelay) current(key string, peers map[string]nativePeer, n time.Time) (*garageRelayMember, nativePeer, error) {
	p, ok := peers[key]
	if !ok || !garageAcceptedPeer(key, p, n) {
		return nil, p, errGaragePeer
	}
	m := a.members[p.id]
	if m == nil || !m.connected || m.actor.Endpoint != key {
		return nil, p, errGaragePeer
	}
	return m, p, nil
}

// contradictAbsent rejects a sealed-absence receipt while the current
// authenticated actor still has an accepted driver pose for that exact
// vehicle. If currently driving but independent identity is unavailable,
// fail closed rather than treating missing proof as absence. Disconnected
// actors may be reconciled only via a future trusted sealed registry.
func (a *garageRelay) contradictAbsent(op garagePendingOp, entity garage.EntityProof, peers map[string]nativePeer, world map[uint64]WorldEntity, n time.Time) bool {
	if rec, ok := world[entity.Key.ID]; ok && rec.Kind == worldVehicle && rec.Op != worldDespawn {
		return true
	}
	p, ok := peers[op.actor.Endpoint]
	if !ok || p.id != uint64(op.actor.ID) || !garageAcceptedPeer(op.actor.Endpoint, p, n) {
		return false
	}
	car, owner, seat := vehicle(p.data[:])
	if car == 0 {
		return false
	}
	if owner != p.id || seat != 0 {
		return true
	}
	obs, verified := a.held(op.actor.Endpoint, p, peers, world, n)
	return !verified || obs.entity == entity
}

// reconcile is the only path that can commit virtual records. Receipts come
// from a future trusted sealed effect registry, never from a wire command.
// An uncertain/expired operation retains the slot; late present spawn cannot
// silently recommit a quarantined retrieve.
func (a *garageRelay) reconcile(op garagePendingOp, peers map[string]nativePeer, world map[uint64]WorldEntity, n time.Time) bool {
	if a.source == nil || !a.source.stableEffectRegistry() {
		return false
	}
	receipt, ok := a.source.effect(op)
	if !ok || !receipt.sealed || receipt.epoch != op.epoch || receipt.vehicle != op.vehicle || receipt.op != op.op || receipt.direction != op.direction || receipt.actor != op.actor || receipt.received.IsZero() || receipt.received.Before(op.started) || receipt.received.After(n) || n.Sub(receipt.received) > garagePeerFresh {
		return false
	}
	var err error
	switch receipt.outcome {
	case garageStoreAbsent:
		if op.direction != garage.Store || receipt.entity != op.original || a.contradictAbsent(op, receipt.entity, peers, world, n) {
			return false
		}
		_, err = a.engine.ConfirmStored(op.vehicle, op.op, receipt.entity, n)
	case garageStoreStillPresent:
		if op.direction != garage.Store || receipt.entity != op.original {
			return false
		}
		_, err = a.engine.ResolveStorePresent(op.vehicle, op.op, receipt.entity, n)
	case garageRetrievedPresent:
		if op.direction != garage.Retrieve || !a.enabled || receipt.entity.Key.ID == 0 || receipt.entity.Key.Generation == 0 {
			return false
		}
		m, p, e := a.current(op.actor.Endpoint, peers, n)
		if e != nil || m.actor != op.actor {
			return false
		}
		observed, ok := a.held(op.actor.Endpoint, p, peers, world, n)
		if !ok || observed.entity != receipt.entity {
			return false
		}
		_, err = a.engine.ConfirmRetrieved(op.vehicle, op.op, op.actor, receipt.entity, n)
		if err == nil {
			a.byEntity[receipt.entity.Key] = op.vehicle
		}
	case garageRetrieveNeverDispatched:
		if op.direction != garage.Retrieve || receipt.entity != (garage.EntityProof{}) {
			return false
		}
		_, err = a.engine.ResolveRetrievalAbsent(op.vehicle, op.op, garage.EntityProof{}, n)
	case garageRetrieveRetiredAbsent:
		if op.direction != garage.Retrieve || receipt.entity.Key.ID == 0 || receipt.entity.Key.Generation == 0 || receipt.entity.Model == 0 || a.contradictAbsent(op, receipt.entity, peers, world, n) {
			return false
		}
		_, err = a.engine.ResolveRetrievalAbsent(op.vehicle, op.op, receipt.entity, n)
	default:
		return false
	}
	return err == nil
}
func (a *garageRelay) sync(h storyHost, peers map[string]nativePeer, world map[uint64]WorldEntity, other bool, n time.Time) {
	if a.engine == nil {
		return
	} // production fast return
	if a.source == nil || !a.source.stableEffectRegistry() || !a.sameHost(h) || !garageFreeRoam(h, peers, other, n) {
		a.stop(n)
	}
	_, _ = a.engine.Tick(n)
	for _, id := range a.ids() {
		m := a.members[id]
		if !m.connected {
			continue
		}
		p, ok := peers[m.actor.Endpoint]
		if !ok || p.id != id || !garageAcceptedPeer(m.actor.Endpoint, p, n) {
			_, _ = a.engine.PlayerDisconnected(m.actor, n)
			m.connected = false
			if id == a.host {
				a.stop(n)
			}
		}
	}
	for _, id := range a.ops() {
		if a.reconcile(a.pending[id], peers, world, n) {
			delete(a.pending, id)
		}
	}
}
func (a *garageRelay) enrol(key string, peers map[string]nativePeer, n time.Time) error {
	p, ok := peers[key]
	if !ok || !garageAcceptedPeer(key, p, n) {
		return errGaragePeer
	}
	if m := a.members[p.id]; m != nil {
		if m.connected && m.actor.Endpoint == key {
			return nil
		}
		return errGaragePeer
	}
	if len(a.members) >= nativeCap || a.nextGeneration == ^uint64(0) {
		return errGaragePeer
	}
	a.nextGeneration++
	actor := garage.Actor{ID: garage.PlayerID(p.id), Generation: a.nextGeneration, Endpoint: key}
	if _, err := a.engine.RegisterPlayer(actor, p.id == a.host && key == a.endpoint, n); err != nil {
		return err
	}
	a.members[p.id] = &garageRelayMember{actor: actor, connected: true}
	return nil
}

// enable is future trusted explicit host command dispatch, never called
// in production. Old pending operations block mode/epoch replacement.
func (a *garageRelay) enable(key string, epoch uint32, h storyHost, peers map[string]nativePeer, world map[uint64]WorldEntity, other bool, n time.Time) error {
	if a.source == nil || !a.source.stableEffectRegistry() {
		return errGarageDisabled
	}
	a.sync(h, peers, world, other, n)
	if key != h.endpoint || epoch != h.epoch || !garageFreeRoam(h, peers, other, n) {
		return errGarageGate
	}
	if a.engine != nil && !a.sameHost(h) {
		if len(a.pending) > 0 {
			return errGaragePending
		}
		_, _ = a.engine.CloseSession(n)
		a.engine = nil
	}
	if a.engine == nil {
		e, err := garage.NewEngine(garage.Config{})
		if err != nil {
			return err
		}
		a.engine = e
		a.host = h.id
		a.endpoint = h.endpoint
		a.epoch = h.epoch
		a.members = map[uint64]*garageRelayMember{}
		a.byEntity = map[garage.EntityKey]garage.VehicleID{}
		a.pending = map[garage.OpID]garagePendingOp{}
	}
	if a.enabled {
		return nil
	}
	if len(a.pending) > 0 {
		return errGaragePending
	}
	if err := a.enrol(key, peers, n); err != nil {
		return err
	}
	if _, err := a.engine.SetModeActive(true, n); err != nil {
		return err
	}
	a.enabled = true
	return nil
}
func (a *garageRelay) join(key string, h storyHost, peers map[string]nativePeer, world map[uint64]WorldEntity, other bool, n time.Time) error {
	a.sync(h, peers, world, other, n)
	if !a.enabled {
		return errGarageGate
	}
	return a.enrol(key, peers, n)
}

// claim only records virtual membership for exact authoritative current
// held proof, not a game property or ambient/replica takeover.
func (a *garageRelay) claim(key string, h storyHost, peers map[string]nativePeer, world map[uint64]WorldEntity, other bool, n time.Time) (garage.VehicleID, error) {
	a.sync(h, peers, world, other, n)
	if !a.enabled {
		return 0, errGarageGate
	}
	m, p, e := a.current(key, peers, n)
	if e != nil {
		return 0, e
	}
	obs, ok := a.held(key, p, peers, world, n)
	if !ok {
		return 0, errGarageProof
	}
	if id := a.byEntity[obs.entity.Key]; id != 0 {
		v, ok := a.engine.Vehicle(id)
		if ok && v.State == garage.StateOut && v.Entity == obs.entity && v.Owner == m.actor.ID && v.Holder == m.actor.ID {
			return id, nil
		}
		return 0, errGarageProof
	}
	if a.nextVehicle == ^uint64(0) {
		return 0, errGarageGate
	}
	a.nextVehicle++
	id := garage.VehicleID(a.nextVehicle)
	if _, err := a.engine.RegisterVehicle(id, m.actor, obs.descriptor, obs.entity, n); err != nil {
		return 0, err
	}
	a.byEntity[obs.entity.Key] = id
	return id, nil
}
func (a *garageRelay) remember(ev []garage.Event, actor garage.Actor, original garage.EntityProof, n time.Time) {
	for _, x := range ev {
		if x.Type == garage.EventOperationReserved {
			a.pending[x.Operation] = garagePendingOp{epoch: a.epoch, vehicle: x.VehicleID, op: x.Operation, direction: x.Direction, actor: actor, original: original, started: n}
		}
	}
}

// store/retrieve only reserve a logical slot/effect ticket. This source
// deliberately implements no effect execution. Later trusted code must
// independently dispatch at most once after native registry verification.
func (a *garageRelay) store(key string, id garage.VehicleID, slot garage.SlotID, h storyHost, peers map[string]nativePeer, world map[uint64]WorldEntity, other bool, n time.Time) ([]garage.Event, error) {
	a.sync(h, peers, world, other, n)
	if !a.enabled {
		return nil, errGarageGate
	}
	m, p, e := a.current(key, peers, n)
	if e != nil {
		return nil, e
	}
	obs, ok := a.held(key, p, peers, world, n)
	if !ok {
		return nil, errGarageProof
	}
	ev, err := a.engine.StoreVehicle(m.actor, id, obs.descriptor, slot, obs.entity, n)
	if err == nil {
		a.remember(ev, m.actor, obs.entity, n)
	}
	return ev, err
}

// Retrieval requires separate affirmative garage access proof before
// reserving/spawning. The currently seated driver witness cannot establish
// a volunteer pedestrian's physical access. Until that read-only witness is
// established, this private adapter only exposes the trusted reservation
// path to tests/future actual registry. A future dispatch must validate it.
// Use a provider's separate exact sample of garage access, never pose coords.
type garageAccessProvider interface {
	access(key string, p nativePeer) (peer uint64, poseSeq uint32, received time.Time, verified bool)
}

func (a *garageRelay) access(key string, p nativePeer, n time.Time) bool {
	if !garageAcceptedPeer(key, p, n) || a.source == nil || !a.source.stableEffectRegistry() {
		return false
	}
	if c, o, s := vehicle(p.data[:]); c != 0 || o != 0 || s != 0 {
		return false
	}
	provider, ok := a.source.(garageAccessProvider)
	if !ok {
		return false
	}
	id, seq, received, ok := provider.access(key, p)
	return ok && id == p.id && seq == p.seq && received.Equal(p.seen)
}
func (a *garageRelay) retrieve(key string, id garage.VehicleID, h storyHost, peers map[string]nativePeer, world map[uint64]WorldEntity, other bool, n time.Time) ([]garage.Event, error) {
	a.sync(h, peers, world, other, n)
	if !a.enabled {
		return nil, errGarageGate
	}
	m, p, e := a.current(key, peers, n)
	if e != nil {
		return nil, e
	}
	if !a.access(key, p, n) {
		return nil, errGarageProof
	}
	ev, err := a.engine.RetrieveVehicle(m.actor, id, n)
	if err == nil {
		a.remember(ev, m.actor, garage.EntityProof{}, n)
	}
	return ev, err
}
func (a *garageRelay) cancel(key string, id garage.VehicleID, op garage.OpID, h storyHost, peers map[string]nativePeer, world map[uint64]WorldEntity, other bool, n time.Time) ([]garage.Event, error) {
	a.sync(h, peers, world, other, n)
	if a.engine == nil {
		return nil, errGarageGate
	}
	m, _, e := a.current(key, peers, n)
	if e != nil {
		return nil, e
	}
	return a.engine.CancelOperation(m.actor, id, op, n)
}
func (a *garageRelay) configure(key string, l garage.Limits, h storyHost, peers map[string]nativePeer, world map[uint64]WorldEntity, other bool, n time.Time) ([]garage.Event, error) {
	a.sync(h, peers, world, other, n)
	if !a.enabled {
		return nil, errGarageGate
	}
	m, _, e := a.current(key, peers, n)
	if e != nil {
		return nil, e
	}
	return a.engine.SetLimits(m.actor, l, n)
}
func (a *garageRelay) share(key string, id garage.VehicleID, shared bool, h storyHost, peers map[string]nativePeer, world map[uint64]WorldEntity, other bool, n time.Time) ([]garage.Event, error) {
	a.sync(h, peers, world, other, n)
	if !a.enabled {
		return nil, errGarageGate
	}
	m, _, e := a.current(key, peers, n)
	if e != nil {
		return nil, e
	}
	return a.engine.SetSharedWithParty(m.actor, id, shared, n)
}
