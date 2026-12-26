# Verified native driver-seat and traffic capture

Unknown native maximum passenger count is not a real zero-seat vehicle.
Nor may a reported count above the eight supported passenger seats be clamped
to eight and advertised as a complete observation. Both native adapters now
initialize the actual 0x554014F1 output to an invalid sentinel, require the
getter and actual vehicle, and fail closed for absent or out-of-range results.

The local driver seat publisher captures the exact current locally driven
model/handle and actual capacity before inspecting seats; a second read must
still agree afterward. Unknown/change/exit invalidates the current source
and the next valid observation receives a new nonzero generation. Even a
capacity change on the same recorded handle/model increments generation.
A genuinely observed zero remains valid and has no available passenger seats.
Publishing a seat with an existing remote replica as available requires that
the actual occupied ped is a current fresh matching nonhuman peer visual, not
a human, stale, retired or model-reused handle. Unknown occupants stay blocked.
No new claim of a passenger seat, warp, removal or vehicle mutation is created.

Ambient moving traffic is accepted only from an actual documented civilian
driver in the exact scanned vehicle, using the existing driver/inside-car
native readbacks, excluding local player and tracked replicas. The complete
supported passenger capacity must be observed and every seat free. After
reading the coordinates, confirm the same actual driver, vehicle model,
capacity and passenger emptiness before publishing. Failed observations retire
the existing host-local network record via its existing WorldVehicle cleanup.
Parked capture likewise rechecks actual emptiness/model after position read.

Windows seat classification and boarding bounds now use the same raw capacity:
unknown or above eight is not considered an available supported set. Existing
actual retirement and driver/occupant role checks remain unchanged. No wire
fields, server, engine API contracts, physical vehicle effects or save changes.

The deterministic extracted frame fixture tests both actual native adapters:
capacity 0, normal, unknown/unwritten, >8, changed capacity and generation;
driver absence, movement to another car, local human, tracked replica, missing
native; occupied seat, stale peer/model/human mismatches; driver/capacity/model/
occupancy changes during position read. It does not execute GTA. Real-world
traffic and seat synchronization still require actual two-player testing.
