# LibertyLink virtual apartment & consensual visits prototype

Protocol-neutral server state, derived from Muse's virtual apartment design
and independently hardened against stale invitations, occupancy claims and
physical relocation side effects. No socket/wire IDs, game API, actual
teleport, interior loading, game save, persistence or economy. It is not
yet wired to LLM1 or playable.

## Adapter contract

- Fresh authenticated session epoch, disabled by default. Only a trusted
  relay dispatch enables apartment mode after explicit host choice and
  independent confirmation of compatible free roam and safe interior
  conditions. Disable before story/mission/mode/host changes or teardown.
  Host migration/disconnect disables and revokes all grants. No client
  message can call trusted mode or observation methods directly.
- Actor is the relay's verified player ID, canonical endpoint and nonzero
  peer generation; never read it from a visit packet. Duplicate endpoints
  and disconnected identity reuse are refused. No ownership recovery by
  reconnecting with a gameplay ID. At most four lifetime identities per
  engine; an authenticated reconnect protocol or rebinding would need
  separate review. Adapter rejects stale epoch/command replay and
  rate-limits all requests.
- Claim only with actual explicit player action at a verified allowlisted
  building/interior from the adapter (nonzero immutable descriptor, not
  user-supplied arbitrary coordinates). Unique ID and location for the
  session; released IDs/locations are tombstones, not recycled. Limit
  release/new claim rather than allow stale ownership replay.
- Owner must be observed present to invite. ObserveOwnerEntered is trusted
  actual arrival following owner's explicit entry, using a monotonic
  nonzero trusted **entry token** for that player's presence incarnation.
  Exact repeated observation is idempotent and old entry/exit tokens
  cannot overwrite a newer incarnation. No forced relocation.
- Owner invite command carries a monotonically increasing request ID per
  apartment/guest. Repeated or reordered request IDs cannot open another
  invite or refresh TTL. A single pending invite per pair, new exact
  server InviteID for new invitations, bounded total invitations. Only
  specified verified guest may explicitly accept or decline that exact ID.
- AcceptInvite reserves capacity, not presence. The guest still needs a
  normal, voluntary verified actual arrival. ObserveVisitorEntered is
  trusted observed interior state matching exact invite ID, actor
  generation and descriptor, not just an ACK. No remote teleport or spawn.
  Only confirmed occupancy appears in Visitors. Owner's normal exit,
  expiration, cancellation, release, disconnect or mode loss revokes
  permission. Revocation does **not** assert actual exit; occupancy and
  capacity remain blocked until trusted ObserveExit for that same actor,
  apartment and occupancy token verifies true absence. Guest token is the
  exact invite ID; owner token is its actual entry token.
- On owner departure revoke pending invites and visits (including
  reservations). Guests' old tokens cannot resume on re-entry. Never
  translate revocation events to arbitrary player movement; suppress
  access and await voluntary observed departure. If actual arrival/exit
  cannot be validated, keep the feature disabled; do not fake a result.
- CloseSession logically disables/revokes all access; the native adapter
  separately ends its observation/effect registry before a new epoch.
  Package does not touch player positions. Bind observations to accepted
  stable authenticated state, do not manufacture a fresh observation
  from an old request being retried.
- Broadcast only bounded virtual information for the authorized session,
  not endpoint or other private records. Consume returned expiry events
  even if a simultaneous command returns an error.

## Bounds

Default four live apartments, one per owner, three guests per apartment,
60-second invitation and 30-second reservation-arrival window. Hard caps:
four player identities, max 16 live apartments, max 128 lifetime apartment
IDs/unique locations (default 64), max 1024 invitations (default 256), max
three guests; TTL <=10m, arrival <=1m. Reserved/revoked-but-not-confirmed
exits consume capacity, cannot be shared across apartments. Terminal
invitation token cannot accept/revoke a newer visit. Mutex serializes
competing acceptances.

## Tests

Go 1.23.12, stdlib-only: go vet and go test -race -count=1 -v passed
seven suites: explicit consent + observed arrival/exit, replay and TTL
quarantine, owner re-entry tokens and closure, identity/owner authority,
concurrent last-place reservation/single occupancy, host/mode and bounded
tombstones, config and close. Existing Muse tests assumed immediate physical
presence; new tests deliberately verify stricter semantics.

Still required: native safe door/interior recognition, actual consensual
entry/exit hooks, compatible LLM1 adapter and UI, real two-platform
gameplay/mission transition tests. This module is not physical apartment
support or safehouse save persistence.
