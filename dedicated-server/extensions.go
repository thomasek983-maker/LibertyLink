// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"bytes"
	"encoding/binary"
	"math"
	"net"
	"time"
)

// Optional extensions, negotiated per peer with one query. Peers and relays
// that do not know them never see a changed packet:
//   - LLN3UP01/DN01: a pose that also names the driver's physical car,
//   - LLW2RG00/RD00: the region a complete host cut was taken in.
const (
	extensionQuery          = "LLV2QRY0"
	extensionReply          = "LLV2CAP0"
	extensionQuerySize      = 24
	extensionFeatures       = "LLV2CAPS" // query echo plus a bit set
	extensionTTL            = 4 * time.Second
	identifiedUp            = "LLN3UP01"
	identifiedDown          = "LLN3DN01"
	identifiedPoseSize      = nativePacket + 4
	hostWorldRegionUp       = "LLW2RG00"
	hostWorldRegionDown     = "LLW2RD00"
	hostWorldRegionUpSize   = 52
	hostWorldRegionDownSize = 60
	hostSeatsUp             = "LLW2ST00"
	hostSeatsDown           = "LLW2SD00"
	hostSeatUpHeader        = 36
	hostSeatDownHeader      = 44
	hostSeatRecord          = 20
	hostSeatPerPacket       = 56
	hostSeatMaxChunks       = 8
)

const relayEmergencyVehicles uint32 = 1

func extensionFeaturesPacket(query []byte) []byte {
	b := make([]byte, 28)
	copy(b, extensionFeatures)
	copy(b[8:24], query[8:24])
	binary.BigEndian.PutUint32(b[24:], relayEmergencyVehicles|relayWorldHits|relayIdentityProjection|relayIdentityTransfer)
	return b
}

func posePacket(q nativePeer, identified bool) []byte {
	if !identified {
		return q.data[:]
	}
	b := make([]byte, identifiedPoseSize)
	copy(b, q.data[:])
	copy(b, identifiedDown)
	// The relay may have cleared a refused seat claim; never name its car.
	if car, _, _ := vehicle(q.data[:]); car != 0 {
		binary.BigEndian.PutUint32(b[nativePacket:], q.instance)
	}
	return b
}

type hostWorldRegion struct {
	seq            uint32
	flags, omitted uint16
	area           [16]byte // centre x, y, z and radius as sent
}

// Who sits in the vehicles of one cut. Forwarded as sent, never merged with
// another cut, and only while every vehicle it names is a member of that cut.
type hostSeats struct {
	seq     uint32
	chunks  uint8
	parts   [hostSeatMaxChunks][]byte
	first   time.Time
	invalid bool
}

// state 0 names a person; 1 is a seat taken by someone not shared, 2 one that
// could not be read (seat 15: all passenger seats of that vehicle). 3, only with
// seat 15: all of them were read, so one that is not listed was proven empty.
func validHostSeat(r []byte) bool {
	serial, model, seat, state := binary.BigEndian.Uint32(r[8:]), binary.BigEndian.Uint32(r[12:]), r[16], r[17]
	if binary.BigEndian.Uint64(r) == 0 || r[18] != 0 || r[19] != 0 {
		return false
	}
	passenger := seat >= 1 && seat <= 8
	switch state {
	case 0:
		return serial != 0 && model > 0xffff && seat <= 8
	case 1:
		return serial == 0 && model == 0 && passenger
	case 2:
		return serial == 0 && model == 0 && (passenger || seat == 15)
	case 3:
		return serial == 0 && model == 0 && seat == 15
	}
	return false
}

func (s *hostWorldAuthority) observeSeats(p nativePeer, h storyHost, b []byte, inc uint64, now time.Time) bool {
	if len(b) < hostSeatUpHeader || h.id == 0 || h.active || p.id != h.id || p.address == nil || p.address.String() != h.endpoint || now.Before(p.seen) || now.Sub(p.seen) > nativeTTL || now.Before(h.seen) || now.Sub(h.seen) > nativeTTL ||
		s.owner != h.id || s.epoch != h.epoch || s.endpoint != h.endpoint ||
		binary.BigEndian.Uint64(b[8:16]) != h.id || binary.BigEndian.Uint64(b[16:24]) != inc || binary.BigEndian.Uint32(b[24:28]) != h.epoch {
		return false
	}
	seq, count, index, chunks := binary.BigEndian.Uint32(b[28:32]), int(binary.BigEndian.Uint16(b[32:34])), b[34], b[35]
	if seq == 0 || chunks == 0 || chunks > hostSeatMaxChunks || index >= chunks || count > hostSeatPerPacket || len(b) != hostSeatUpHeader+count*hostSeatRecord || (index+1 < chunks && count != hostSeatPerPacket) || (chunks > 1 && count == 0) {
		return false
	}
	for i := 0; i < count; i++ {
		r := b[hostSeatUpHeader+i*hostSeatRecord:]
		if !validHostSeat(r[:hostSeatRecord]) {
			return false
		}
	}
	latest := &s.seats[1]
	if latest.seq != seq {
		if latest.seq != 0 && !nativeNewer(seq, latest.seq) {
			return false
		}
		s.seats[0], s.seats[1] = s.seats[1], hostSeats{seq: seq, chunks: chunks, first: now}
	}
	if latest.invalid {
		return false
	}
	if latest.chunks != chunks {
		latest.invalid = true
		return false
	}
	if part := latest.parts[index]; part != nil {
		// Duplicate fragments never renew anything; conflicting versions poison this cut.
		if !bytes.Equal(part, b[hostSeatUpHeader:]) {
			latest.invalid = true
		}
		return false
	}
	if now.Before(latest.first) || now.Sub(latest.first) > hostWorldPendingTTL {
		latest.invalid = true
		return false
	}
	latest.parts[index] = append([]byte{}, b[hostSeatUpHeader:]...)
	return true
}

func (s *hostWorldAuthority) seatPackets(recipient, inc uint64, h storyHost, now time.Time) [][]byte {
	if h.id == 0 || h.active || recipient == h.id || s.owner != h.id || s.epoch != h.epoch || s.seen.IsZero() || now.Before(s.seen) || now.Sub(s.seen) > hostWorldLease {
		return nil
	}
	for _, q := range s.seats {
		if q.seq == 0 || q.seq != s.committed || q.invalid {
			continue
		}
		var out [][]byte
		occupied := map[struct {
			vehicle uint64
			seat    uint8
		}]bool{}
		people := map[uint32]bool{}
		for i := uint8(0); i < q.chunks; i++ {
			part := q.parts[i]
			if part == nil {
				return nil
			}
			for o := 0; o < len(part); o += hostSeatRecord {
				id := binary.BigEndian.Uint64(part[o:])
				serial := binary.BigEndian.Uint32(part[o+8:])
				seat := part[o+16]
				key := struct {
					vehicle uint64
					seat    uint8
				}{id, seat}
				if e, ok := s.active[id]; !ok || e.Owner != h.id || e.Op != worldSpawn || !movingTraffic(e) || occupied[key] || serial != 0 && people[serial] {
					return nil
				}
				occupied[key] = true
				people[serial] = true
			}
			b := make([]byte, hostSeatDownHeader, hostSeatDownHeader+len(part))
			copy(b, hostSeatsDown)
			binary.BigEndian.PutUint64(b[8:], recipient)
			binary.BigEndian.PutUint64(b[16:], inc)
			binary.BigEndian.PutUint64(b[24:], h.id)
			binary.BigEndian.PutUint32(b[32:], h.epoch)
			binary.BigEndian.PutUint32(b[36:], s.committed)
			binary.BigEndian.PutUint16(b[40:], uint16(len(part)/hostSeatRecord))
			b[42], b[43] = i, q.chunks
			out = append(out, append(b, part...))
		}
		return out
	}
	return nil
}

// A region is only ever reported together with the commit it was sent for. It
// may arrive just before or just after the last chunk of that cut.
func (s *hostWorldAuthority) observeRegion(p nativePeer, h storyHost, b []byte, inc uint64, now time.Time) bool {
	if len(b) != hostWorldRegionUpSize || h.id == 0 || h.active || p.id != h.id || p.address == nil || p.address.String() != h.endpoint || now.Sub(p.seen) > nativeTTL ||
		s.owner != h.id || s.epoch != h.epoch || s.endpoint != h.endpoint ||
		binary.BigEndian.Uint64(b[8:16]) != h.id || binary.BigEndian.Uint64(b[16:24]) != inc || binary.BigEndian.Uint32(b[24:28]) != h.epoch {
		return false
	}
	r := hostWorldRegion{seq: binary.BigEndian.Uint32(b[28:32]), flags: binary.BigEndian.Uint16(b[32:34]), omitted: binary.BigEndian.Uint16(b[34:36])}
	copy(r.area[:], b[36:52])
	for i := 0; i < 16; i += 4 {
		v := float64(math.Float32frombits(binary.BigEndian.Uint32(r.area[i:])))
		if math.IsNaN(v) || math.Abs(v) > 10000 || i == 12 && (v <= 0 || v > 500) {
			return false
		}
	}
	if r.flags == 0 || r.flags&^hostWorldAll != 0 || s.regions[1].seq != 0 && !nativeNewer(r.seq, s.regions[1].seq) {
		return false
	}
	s.regions[0], s.regions[1] = s.regions[1], r
	return true
}

func (s *hostWorldAuthority) regionPacket(recipient, inc uint64, h storyHost, now time.Time) []byte {
	if h.id == 0 || h.active || recipient == h.id || s.owner != h.id || s.epoch != h.epoch || s.seen.IsZero() || now.Before(s.seen) || now.Sub(s.seen) > hostWorldLease {
		return nil
	}
	for _, r := range s.regions {
		if r.seq == 0 || r.seq != s.committed || r.flags != s.flags {
			continue
		}
		b := make([]byte, hostWorldRegionDownSize)
		copy(b, hostWorldRegionDown)
		binary.BigEndian.PutUint64(b[8:], recipient)
		binary.BigEndian.PutUint64(b[16:], inc)
		binary.BigEndian.PutUint64(b[24:], h.id)
		binary.BigEndian.PutUint32(b[32:], h.epoch)
		binary.BigEndian.PutUint32(b[36:], s.committed)
		binary.BigEndian.PutUint16(b[40:], s.flags)
		omitted := r.omitted
		// Positional placement is not evidence that vitality was applied. This
		// lower bound also covers terminal records absent from live bindings.
		var vitalityUnapplied uint16
		for _, e := range s.active {
			if e.Kind == worldPed && e.State&0xfff0 == 0x5610 {
				vitalityUnapplied++
			}
		}
		if omitted < vitalityUnapplied {
			omitted = vitalityUnapplied
		}
		binary.BigEndian.PutUint16(b[42:], omitted)
		copy(b[44:], r.area[:])
		return b
	}
	return nil
}

func (s *hostWorldAuthority) sendRegions(c *net.UDPConn, peers map[string]nativePeer, h storyHost, inc uint64, now time.Time) {
	for _, p := range peers {
		if p.address == nil || p.extensionsSeen.IsZero() || now.Sub(p.extensionsSeen) > extensionTTL {
			continue
		}
		if b := s.regionPacket(p.id, inc, h, now); b != nil {
			_, _ = c.WriteToUDP(b, p.address)
		}
		for _, b := range s.seatPackets(p.id, inc, h, now) {
			_, _ = c.WriteToUDP(b, p.address)
		}
	}
}
