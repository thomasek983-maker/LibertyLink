# Optional LAN server display names (LLN3 discovery only)

The dedicated relay accepts `--name "North Liberty 2"`; omission defaults
to `Liberty City`. Names must be 1–32 ASCII bytes, begin/end with
an ASCII letter or digit, and contain only letters, digits, spaces, hyphens
or underscores. Use a descriptive non-personal title, not a real name, address,
account identifier or password. A title is untrusted display metadata, never
an authenticated identity, role or gameplay permission.

The existing 24-byte `LLN3FIND` and 32-byte `LLN3HERE` wire formats and
diagnose path are unchanged. Named discovery uses a separate 24-byte
`LLN3NAME` query (8-byte magic, independent 16-byte random nonce) and a
34–65-byte `LLN3NAMR` response: same 32-byte layout as LLN3HERE except for
magic, followed by a one-byte name length and exactly that many ASCII bytes.
Oversized, malformed, wrong-nonce, public sender/endpoint, and remote loopback
advertisements are rejected.

The discover command sends the legacy probe first, receiving immediately,
and then separately sends the named query after at least 40 ms to respect
the existing relay's 20 ms response throttle. The original scan deadline
still bounds both phases. A row must be established by the legacy reply.
A valid named reply can only attach a title to the *same* advertised IP and
port from the *same* responder and discovery source port. It cannot create a
row, replace count, cap, game port, IP, ping, or assert authority. Output is
deduplicated by IP:port and bounded to 256 rows. Older relay/tool combinations
continue working: `name` is omitted from JSON if an extension response cannot
be paired. New launchers should use a generic fallback in that case. No LLN3
gameplay or Community protocol changes are involved. The old and new
discovery paths retain the existing trusted-private-LAN-only boundary;
this is not authentication and must not be exposed publicly.

Run `go test -run 'TestNamedDiscovery|TestDirectDiscovery|TestDiscoverResponse' -race`
from this directory to exercise exact wire validation and real local UDP.
