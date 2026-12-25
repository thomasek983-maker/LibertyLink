// SPDX-License-Identifier: GPL-3.0-only
package main

// Experimental server adapter only. No actual provider exists: the pinned
// Mac native reads a local interior handle, not a proven stable cross-platform
// identity, and LLN3 carries no such witness. Production must remain disabled.
// Tests inject a fake provider to validate the relay-state boundary, never
// claim that this constitutes native/gameplay integration.

import (
	"encoding/binary"
	"errors"
	"sort"
	"time"

	"libertylink/dedicated-server/apartments"
)

const apartmentPoseFresh = 2 * time.Second

var (
	errApartmentDisabled = errors.New("apartments: no verified stable interior witness")
	errApartmentPeer     = errors.New("apartments: missing or stale accepted relay peer/witness")
	errApartmentGate     = errors.New("apartments: host/session or mode not compatible")
	errApartmentHeld     = errors.New("apartments: unresolved prior occupancy")
)

// apartmentInteriorObservation must originate from a future verified native
// interior mapping and be tied to the exact accepted LLN3 pose. Never build
// it from a client-supplied "I arrived" command, raw local handle or guessed
// coordinates. Outside is affirmative, not absence of data.
type apartmentInteriorObservation struct {
	peer     uint64
	poseSeq  uint32
	received time.Time
	inside   bool
	location apartments.Descriptor
}
type apartmentWitnessProvider interface {
	stableMapping() bool
	supported(apartments.Descriptor) bool
	observation(key string, p nativePeer) (apartmentInteriorObservation, bool)
}
type apartmentMember struct {
	actor        apartments.Actor
	connected    bool
	reservedPose uint32
}
type apartmentRelay struct {
	source                                   apartmentWitnessProvider // nil in real relay, deliberately no env override
	engine                                   *apartments.Engine
	host                                     uint64
	endpoint                                 string
	epoch                                    uint32
	enabled                                  bool
	nextGeneration, nextApartment, nextEntry uint64
	members                                  map[uint64]*apartmentMember
	byLocation                               map[apartments.Descriptor]apartments.ApartmentID
}

func apartmentAcceptedPeer(key string, p nativePeer, now time.Time) bool {
	if p.id == 0 || p.address == nil || p.address.String() != key || !localIP(p.address.IP.String()) || p.seen.IsZero() || now.Before(p.seen) || now.Sub(p.seen) > apartmentPoseFresh {
		return false
	}
	return validNativePacket(p.data[:], nativeDown) && binary.BigEndian.Uint64(p.data[8:16]) == p.id && binary.BigEndian.Uint32(p.data[16:20]) == p.seq
}
func apartmentFreeRoam(h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) bool {
	if otherMode || h.active || h.id == 0 || h.epoch == 0 || h.endpoint == "" || h.seen.IsZero() || now.Before(h.seen) || now.Sub(h.seen) > nativeTTL {
		return false
	}
	p, ok := peers[h.endpoint]
	return ok && p.id == h.id && apartmentAcceptedPeer(h.endpoint, p, now)
}
func (a *apartmentRelay) proof(key string, p nativePeer, now time.Time) (apartmentInteriorObservation, bool) {
	if a.source == nil || !a.source.stableMapping() || !apartmentAcceptedPeer(key, p, now) {
		return apartmentInteriorObservation{}, false
	}
	v, ok := a.source.observation(key, p)
	if !ok || v.peer != p.id || v.poseSeq != p.seq || !v.received.Equal(p.seen) {
		return apartmentInteriorObservation{}, false
	}
	if v.inside {
		if v.location.Location == 0 || v.location.Interior == 0 || !a.source.supported(v.location) {
			return apartmentInteriorObservation{}, false
		}
	} else if v.location != (apartments.Descriptor{}) {
		return apartmentInteriorObservation{}, false
	}
	return v, true
}
func (a *apartmentRelay) ids() []uint64 {
	ids := make([]uint64, 0, len(a.members))
	for id := range a.members {
		ids = append(ids, id)
	}
	sort.Slice(ids, func(i, j int) bool { return ids[i] < ids[j] })
	return ids
}
func (a *apartmentRelay) stillHeld() bool {
	if a.engine == nil {
		return false
	}
	for id := range a.members {
		if _, ok := a.engine.Presence(apartments.PlayerID(id)); ok {
			return true
		}
	}
	return false
}
func (a *apartmentRelay) sameHost(h storyHost) bool {
	return a.host == h.id && a.endpoint == h.endpoint && a.epoch == h.epoch
}
func (a *apartmentRelay) stop(now time.Time) {
	if a.engine != nil && a.enabled {
		_, _ = a.engine.SetModeActive(false, now)
	}
	a.enabled = false
}
func (a *apartmentRelay) current(key string, peers map[string]nativePeer, now time.Time) (*apartmentMember, nativePeer, apartmentInteriorObservation, error) {
	p, ok := peers[key]
	if !ok {
		return nil, nativePeer{}, apartmentInteriorObservation{}, errApartmentPeer
	}
	m := a.members[p.id]
	if m == nil || !m.connected || m.actor.Endpoint != key {
		return nil, p, apartmentInteriorObservation{}, errApartmentPeer
	}
	v, ok := a.proof(key, p, now)
	if !ok {
		return m, p, v, errApartmentPeer
	}
	return m, p, v, nil
}

// sync is wired to relay lifecycle only. No wire or menu can activate this
// feature. A missing/stale witness revokes logical access, but never claims
// physical exit. Only affirmative observed exit can release occupancy.
func (a *apartmentRelay) sync(h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) {
	if a.engine == nil {
		return
	}
	if a.source == nil || !a.source.stableMapping() || !a.sameHost(h) || !apartmentFreeRoam(h, peers, otherMode, now) {
		a.stop(now)
	}
	_, _ = a.engine.Tick(now)
	for _, id := range a.ids() {
		m := a.members[id]
		if !m.connected {
			continue
		}
		p, ok := peers[m.actor.Endpoint]
		if !ok || p.id != id || !apartmentAcceptedPeer(m.actor.Endpoint, p, now) {
			_, _ = a.engine.PlayerDisconnected(m.actor, now)
			m.connected = false
			if id == a.host {
				a.stop(now)
			}
			continue
		}
		hold, ok := a.engine.Presence(m.actor.ID)
		if !ok {
			continue
		}
		unit, ok := a.engine.Apartment(hold.Apartment)
		if !ok {
			continue
		}
		obs, verified := a.proof(m.actor.Endpoint, p, now)
		if !verified {
			_, _ = a.engine.Leave(m.actor, hold.Apartment, hold.Token, now)
			continue
		}
		here := obs.inside && obs.location == unit.Descriptor
		switch hold.State {
		case apartments.PresenceConfirmed:
			if !here {
				_, _ = a.engine.ObserveExit(m.actor, hold.Apartment, hold.Token, now)
			}
		case apartments.PresenceRevoked:
			if !here {
				_, _ = a.engine.ObserveExit(m.actor, hold.Apartment, hold.Token, now)
			}
		case apartments.PresenceReserved:
			if a.enabled && here && nativeNewer(p.seq, m.reservedPose) {
				// Confirm only while owner's independent current witness is also
				// present, even when guest sorts before owner in this sync pass.
				owner := a.members[uint64(unit.Owner)]
				if owner == nil || !owner.connected {
					continue
				}
				op, exists := peers[owner.actor.Endpoint]
				if !exists || op.id != uint64(unit.Owner) {
					continue
				}
				oo, ok := a.proof(owner.actor.Endpoint, op, now)
				if !ok || !oo.inside || oo.location != unit.Descriptor {
					continue
				}
				_, _ = a.engine.ObserveVisitorEntered(m.actor, hold.Apartment, hold.Invite, obs.location, now)
			}
		}
	}
}
func (a *apartmentRelay) enrol(key string, peers map[string]nativePeer, now time.Time) error {
	p, ok := peers[key]
	if !ok {
		return errApartmentPeer
	}
	if _, ok = a.proof(key, p, now); !ok {
		return errApartmentPeer
	}
	if m := a.members[p.id]; m != nil {
		if m.connected && m.actor.Endpoint == key {
			return nil
		}
		return errApartmentPeer
	}
	if len(a.members) >= nativeCap || a.nextGeneration == ^uint64(0) {
		return errApartmentPeer
	}
	a.nextGeneration++
	actor := apartments.Actor{ID: apartments.PlayerID(p.id), Endpoint: key, Generation: a.nextGeneration}
	_, err := a.engine.RegisterPlayer(actor, p.id == a.host && key == a.endpoint, now)
	if err != nil {
		return err
	}
	a.members[p.id] = &apartmentMember{actor: actor, connected: true}
	return nil
}

// enable is a future trusted dispatch of an explicit host command. The real
// relay creates a zero-value apartmentRelay, which cannot enable. A prior
// host/epoch's unresolved occupancy prevents replacement.
func (a *apartmentRelay) enable(key string, requestedEpoch uint32, h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) error {
	if a.source == nil || !a.source.stableMapping() {
		return errApartmentDisabled
	}
	a.sync(h, peers, otherMode, now)
	if key != h.endpoint || requestedEpoch != h.epoch || !apartmentFreeRoam(h, peers, otherMode, now) {
		return errApartmentGate
	}
	if _, ok := a.proof(key, peers[key], now); !ok {
		return errApartmentPeer
	}
	if a.engine != nil && !a.sameHost(h) {
		if a.stillHeld() {
			return errApartmentHeld
		}
		_, _ = a.engine.CloseSession(now)
		a.engine = nil
	}
	if a.engine == nil {
		e, err := apartments.NewEngine(apartments.Config{})
		if err != nil {
			return err
		}
		a.engine = e
		a.host = h.id
		a.endpoint = h.endpoint
		a.epoch = h.epoch
		a.members = map[uint64]*apartmentMember{}
		a.byLocation = map[apartments.Descriptor]apartments.ApartmentID{}
	}
	if a.enabled {
		return nil
	}
	if a.stillHeld() {
		return errApartmentHeld
	}
	if err := a.enrol(key, peers, now); err != nil {
		return err
	}
	if _, err := a.engine.SetModeActive(true, now); err != nil {
		return err
	}
	a.enabled = true
	return nil
}
func (a *apartmentRelay) join(key string, h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) error {
	a.sync(h, peers, otherMode, now)
	if !a.enabled {
		return errApartmentGate
	}
	return a.enrol(key, peers, now)
}

// claimCurrent is explicit virtual registration, not game property
// ownership. Location derives exclusively from the witnessed actual interior,
// never from command fields. Claim observes the owner already inside.
func (a *apartmentRelay) claimCurrent(key string, h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) (apartments.ApartmentID, error) {
	a.sync(h, peers, otherMode, now)
	if !a.enabled {
		return 0, errApartmentGate
	}
	m, _, obs, err := a.current(key, peers, now)
	if err != nil || !obs.inside {
		return 0, errApartmentPeer
	}
	id := a.byLocation[obs.location]
	if hold, ok := a.engine.Presence(m.actor.ID); ok {
		if id != 0 && hold.Apartment == id && hold.Owner && hold.State == apartments.PresenceConfirmed {
			return id, nil
		}
		return 0, errApartmentHeld
	}
	if id == 0 {
		if a.nextApartment == ^uint64(0) {
			return 0, errApartmentGate
		}
		a.nextApartment++
		id = apartments.ApartmentID(a.nextApartment)
		if _, err = a.engine.ClaimApartment(m.actor, id, obs.location, now); err != nil {
			return 0, err
		}
		a.byLocation[obs.location] = id
	}
	unit, ok := a.engine.Apartment(id)
	if !ok || unit.Released || unit.Owner != m.actor.ID {
		return 0, errApartmentGate
	}
	if hold, ok := a.engine.Presence(m.actor.ID); ok {
		if hold.Apartment == id && hold.Owner && hold.State == apartments.PresenceConfirmed {
			return id, nil
		}
		return 0, errApartmentHeld
	}
	if a.nextEntry == ^uint64(0) {
		return 0, errApartmentGate
	}
	a.nextEntry++
	_, err = a.engine.ObserveOwnerEntered(m.actor, id, obs.location, a.nextEntry, now)
	if err != nil {
		return 0, err
	}
	return id, nil
}
func (a *apartmentRelay) invite(key, guestKey string, id apartments.ApartmentID, request uint64, h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) ([]apartments.Event, error) {
	a.sync(h, peers, otherMode, now)
	if !a.enabled {
		return nil, errApartmentGate
	}
	owner, _, _, err := a.current(key, peers, now)
	if err != nil {
		return nil, err
	}
	guest, _, _, err := a.current(guestKey, peers, now)
	if err != nil {
		return nil, err
	}
	return a.engine.Invite(owner.actor, id, guest.actor, request, now)
}
func (a *apartmentRelay) accept(key string, id apartments.ApartmentID, invite apartments.InviteID, h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) ([]apartments.Event, error) {
	a.sync(h, peers, otherMode, now)
	if !a.enabled {
		return nil, errApartmentGate
	}
	m, p, _, err := a.current(key, peers, now)
	if err != nil {
		return nil, err
	}
	_, had := a.engine.Presence(m.actor.ID)
	ev, err := a.engine.AcceptInvite(m.actor, id, invite, now)
	if err == nil && !had {
		if hold, ok := a.engine.Presence(m.actor.ID); ok && hold.State == apartments.PresenceReserved {
			m.reservedPose = p.seq
		}
	}
	return ev, err
}
func (a *apartmentRelay) decline(key string, id apartments.ApartmentID, invite apartments.InviteID, h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) ([]apartments.Event, error) {
	a.sync(h, peers, otherMode, now)
	if !a.enabled {
		return nil, errApartmentGate
	}
	m, _, _, err := a.current(key, peers, now)
	if err != nil {
		return nil, err
	}
	return a.engine.DeclineInvite(m.actor, id, invite, now)
}
func (a *apartmentRelay) leave(key string, id apartments.ApartmentID, token uint64, h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) ([]apartments.Event, error) {
	a.sync(h, peers, otherMode, now)
	if a.engine == nil {
		return nil, errApartmentGate
	}
	m, _, _, err := a.current(key, peers, now)
	if err != nil {
		return nil, err
	}
	return a.engine.Leave(m.actor, id, token, now)
}
func (a *apartmentRelay) revoke(key string, id apartments.ApartmentID, guest apartments.PlayerID, invite apartments.InviteID, h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) ([]apartments.Event, error) {
	a.sync(h, peers, otherMode, now)
	if a.engine == nil {
		return nil, errApartmentGate
	}
	m, _, _, err := a.current(key, peers, now)
	if err != nil {
		return nil, err
	}
	return a.engine.RevokeGuest(m.actor, id, guest, invite, now)
}
func (a *apartmentRelay) configure(key string, limits apartments.Limits, h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) ([]apartments.Event, error) {
	a.sync(h, peers, otherMode, now)
	if !a.enabled {
		return nil, errApartmentGate
	}
	m, _, _, err := a.current(key, peers, now)
	if err != nil {
		return nil, err
	}
	return a.engine.SetLimits(m.actor, limits, now)
}

func (a *apartmentRelay) release(key string, id apartments.ApartmentID, h storyHost, peers map[string]nativePeer, otherMode bool, now time.Time) ([]apartments.Event, error) {
	a.sync(h, peers, otherMode, now)
	if a.engine == nil {
		return nil, errApartmentGate
	}
	m, _, _, err := a.current(key, peers, now)
	if err != nil {
		return nil, err
	}
	return a.engine.ReleaseApartment(m.actor, id, now)
}
