package main

import (
	"encoding/binary"
	"math"
	"time"
)

const missionRouteSize = 40

type routeSample struct {
	id         uint64
	epoch, seq uint32
	present    bool
	xyz        [3]float32
}
type hostMissionRoute struct {
	routeSample
	revision     uint32
	sequenceSeen bool
	seen         time.Time
}

func parseMissionRoute(b []byte) (routeSample, bool) {
	var s routeSample
	if len(b) != missionRouteSize || string(b[:8]) != "LLS6UP00" || b[24] > 1 || b[25] != 0 || b[26] != 0 || b[27] != 0 {
		return s, false
	}
	s.id = binary.BigEndian.Uint64(b[8:16])
	s.epoch = binary.BigEndian.Uint32(b[16:20])
	s.seq = binary.BigEndian.Uint32(b[20:24])
	s.present = b[24] == 1
	for i := range s.xyz {
		v := math.Float32frombits(binary.BigEndian.Uint32(b[28+4*i : 32+4*i]))
		if math.IsNaN(float64(v)) || math.IsInf(float64(v), 0) || math.Abs(float64(v)) > 10000 || (!s.present && v != 0) {
			return s, false
		}
		s.xyz[i] = v
	}
	return s, s.id != 0 && s.epoch != 0
}
func (r *hostMissionRoute) advance() {
	r.revision++
	if r.revision == 0 {
		r.revision = 1
	}
}
func syncMissionRoute(r *hostMissionRoute, h storyHost, now time.Time) {
	if !h.active || h.id == 0 {
		*r = hostMissionRoute{}
		return
	}
	if r.id != h.id || r.epoch != h.epoch {
		*r = hostMissionRoute{routeSample: routeSample{id: h.id, epoch: h.epoch}}
		return
	}
	if r.present && now.Sub(r.seen) > nativeTTL {
		r.present = false
		r.xyz = [3]float32{}
		r.advance()
	}
}
func applyMissionRoute(r *hostMissionRoute, h storyHost, p nativePeer, s routeSample, now time.Time) bool {
	syncMissionRoute(r, h, now)
	if !h.active || h.id == 0 || h.id != p.id || s.id != p.id || s.epoch != h.epoch || p.address == nil || p.address.String() != h.endpoint || now.Sub(h.seen) > nativeTTL || now.Sub(p.seen) > nativeTTL {
		return false
	}
	if r.sequenceSeen && (!nativeNewer(s.seq, r.seq) || now.Sub(r.seen) < 250*time.Millisecond) {
		return false
	}
	if !r.sequenceSeen || s.present != r.present || s.xyz != r.xyz {
		r.advance()
	}
	r.routeSample = s
	r.sequenceSeen = true
	r.seen = now
	return true
}
func missionRoutePacket(r hostMissionRoute) []byte {
	b := make([]byte, missionRouteSize)
	copy(b, "LLS6DN00")
	binary.BigEndian.PutUint64(b[8:16], r.id)
	binary.BigEndian.PutUint32(b[16:20], r.epoch)
	binary.BigEndian.PutUint32(b[20:24], r.revision)
	if r.present {
		b[24] = 1
	}
	for i, v := range r.xyz {
		binary.BigEndian.PutUint32(b[28+4*i:32+4*i], math.Float32bits(v))
	}
	return b
}
