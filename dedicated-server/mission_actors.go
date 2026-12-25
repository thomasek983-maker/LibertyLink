package main

import (
	"encoding/binary"
	"math"
	"time"
)

// LLS8 captures script-selected objective actors as bounded visual state.
// No raw game handles, scripts or guest commands are accepted.
const missionActorHeader = 28
const missionActorRecord = 32
const missionActorCap = 6
const missionActorTTL = 1500 * time.Millisecond

type missionActorRecordBytes [missionActorRecord]byte
type missionActorSample struct {
	id         uint64
	epoch, seq uint32
	actors     []missionActorRecordBytes
}
type hostMissionActors struct {
	id                        uint64
	epoch, revision, sequence uint32
	sequenceSeen              bool
	seen                      time.Time
	actors                    []missionActorRecordBytes
}

func validMissionActorRecord(d []byte) bool {
	if len(d) != missionActorRecord || binary.BigEndian.Uint32(d[:4]) == 0 || d[4] < 1 || d[4] > 2 || d[5]&^byte(7) != 0 || d[5]&2 != 0 && d[5]&1 == 0 || d[5]&4 != 0 && (d[4] != 1 || d[5]&3 != 3) ||
		d[6] == 0 || d[6] > maxMissionCandidate || d[7] != 0 || binary.BigEndian.Uint32(d[8:12]) == 0 || d[14] != 0 || d[15] != 0 {
		return false
	}
	for i := 16; i < 32; i += 4 {
		v := float64(math.Float32frombits(binary.BigEndian.Uint32(d[i : i+4])))
		limit := 10000.0
		if i == 28 {
			limit = 360
		}
		if math.IsNaN(v) || math.IsInf(v, 0) || math.Abs(v) > limit {
			return false
		}
	}
	return true
}
func parseMissionActors(b []byte) (missionActorSample, bool) {
	var s missionActorSample
	if len(b) < missionActorHeader || string(b[:8]) != "LLS8UP00" || b[24] > missionActorCap || b[25] != 0 || b[26] != 0 || b[27] != 0 ||
		len(b) != missionActorHeader+int(b[24])*missionActorRecord {
		return s, false
	}
	s.id = binary.BigEndian.Uint64(b[8:16])
	s.epoch = binary.BigEndian.Uint32(b[16:20])
	s.seq = binary.BigEndian.Uint32(b[20:24])
	if s.id == 0 || s.epoch == 0 {
		return s, false
	}
	seen := map[uint32]bool{}
	for i := 0; i < int(b[24]); i++ {
		d := b[missionActorHeader+i*missionActorRecord : missionActorHeader+(i+1)*missionActorRecord]
		serial := binary.BigEndian.Uint32(d[:4])
		if !validMissionActorRecord(d) || seen[serial] {
			return s, false
		}
		seen[serial] = true
		var r missionActorRecordBytes
		copy(r[:], d)
		s.actors = append(s.actors, r)
	}
	return s, true
}
func (a *hostMissionActors) advance() {
	a.revision++
	if a.revision == 0 {
		a.revision = 1
	}
}
func syncMissionActors(a *hostMissionActors, h storyHost, now time.Time) {
	if !h.active || h.id == 0 {
		*a = hostMissionActors{}
		return
	}
	if a.id != h.id || a.epoch != h.epoch {
		*a = hostMissionActors{id: h.id, epoch: h.epoch}
		return
	}
	if len(a.actors) > 0 && now.Sub(a.seen) > missionActorTTL {
		a.actors = nil
		a.advance()
	}
}
func applyMissionActors(a *hostMissionActors, h storyHost, p nativePeer, s missionActorSample, now time.Time) bool {
	syncMissionActors(a, h, now)
	if !h.active || h.id == 0 || s.id != h.id || p.id != h.id || s.epoch != h.epoch || p.address == nil || p.address.String() != h.endpoint ||
		now.Sub(h.seen) > nativeTTL || now.Sub(p.seen) > nativeTTL || len(s.actors) > missionActorCap {
		return false
	}
	if a.sequenceSeen && (!nativeNewer(s.seq, a.sequence) || now.Sub(a.seen) < 150*time.Millisecond) {
		return false
	}
	for _, r := range s.actors {
		if !validMissionActorRecord(r[:]) {
			return false
		}
	}
	a.sequence, a.sequenceSeen, a.seen = s.seq, true, now
	a.actors = append(a.actors[:0], s.actors...)
	a.advance()
	return true
}
func missionActorsPacket(a hostMissionActors) []byte {
	b := make([]byte, missionActorHeader+len(a.actors)*missionActorRecord)
	copy(b, "LLS8DN00")
	binary.BigEndian.PutUint64(b[8:16], a.id)
	binary.BigEndian.PutUint32(b[16:20], a.epoch)
	binary.BigEndian.PutUint32(b[20:24], a.revision)
	b[24] = byte(len(a.actors))
	for i, r := range a.actors {
		copy(b[missionActorHeader+i*missionActorRecord:], r[:])
	}
	return b
}
