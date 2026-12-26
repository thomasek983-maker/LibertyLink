// SPDX-License-Identifier: GPL-3.0-only
package main

import "time"

const (
	// LLW1SNAP reserved header word 26..27: relay-only capability for
	// versioned, age-stamped parked ambient appearance. Old clients ignore it.
	worldParkedAppearanceCap    uint16 = 1
	worldParkedAppearanceSource uint16 = 0x4c50
	worldParkedAppearanceRelay  uint16 = 0x4c51
	worldParkedPaintTag         uint32 = 0x50410000
	worldParkedDirtTag          uint32 = 0x44520000
)

func parkedAppearanceTagged(e WorldEntity) bool {
	return e.Kind == worldVehicle && e.Flags == 0 && (e.State == worldParkedAppearanceSource || e.State == worldParkedAppearanceRelay)
}
func validParkedAppearanceSource(e WorldEntity) bool {
	return parkedAppearanceTagged(e) && e.State == worldParkedAppearanceSource && e.Op != worldDespawn && movingTrafficModel(e.Model) && e.Health == 0 &&
		e.Animation&0xffff0000 == worldParkedPaintTag && uint8(e.Animation>>8) <= 133 && uint8(e.Animation) <= 133 && e.Target&0xffff0000 == worldParkedDirtTag && uint8(e.Target>>8) <= 150 && uint8(e.Target) <= 150
}
func stripParkedAppearance(e *WorldEntity) {
	if parkedAppearanceTagged(*e) {
		e.Health = 0
		e.State = 0
		e.Animation = 0
		e.Target = 0
	}
}
func stampParkedAppearance(e *WorldEntity, now time.Time) {
	if !parkedAppearanceTagged(*e) {
		return
	}
	elapsed := now.Sub(e.Seen)
	sourceAge := time.Duration(uint8(e.Target>>8)) * 4 * time.Millisecond
	if !validParkedAppearanceSource(*e) || e.Seen.IsZero() || elapsed < 0 || elapsed > 600*time.Millisecond-sourceAge {
		stripParkedAppearance(e)
		return
	}
	// Round up source age + relay residence, never making old data younger.
	units := (sourceAge + elapsed + 4*time.Millisecond - 1) / (4 * time.Millisecond)
	e.State = worldParkedAppearanceRelay
	e.Target = (e.Target & 0xffff00ff) | uint32(units)<<8
}
