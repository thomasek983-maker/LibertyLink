# Closed dedicated Community pilot (not public join)

The server has an explicit, optional **closed tester** ingress for a later real
paired game pilot. The normal listener remains loopback-only. Do not point the
pilot at the existing public account issuer: use a separate locked-registration
issuer, disposable accounts/state and an independently trusted TLS leaf. The
new ingress refuses an issuer whose registration is open, both on start and
before accepting an authenticated session. It cannot itself prove the issuer's
entire roster or profile/save isolation.

An operator must independently verify a static public endpoint, authorized
tester source IPs, closed registration, test-only credentials, certificate
ownership and game/profile acceptance before exposing any port. No actual
source IPs, account secrets, certificates or real game data belong in Git.
No firewall changes or systemd installation are performed by this branch.

Required flags for this isolated pilot:
- -pilot-bind: exact private IPv4 address of the server network interface
- -pilot-identity: approved public IPv4 in the TLS leaf SAN
- -pilot-allow: exact public IPv4 addresses of 1–4 approved testers, no ranges
- -generation-only and -scene-clock; -domain remains disabled
- -cert / -key: independently verified currently valid leaf and private key
- -api / -port: different private issuer and TLS port; issuer stays loopback

Direct incoming TCP source IP is checked before TLS, no proxy/forwarded header
trust, per-source maximum six concurrent handshakes/sockets and 24 accepted
starts per minute, plus existing 12-socket global bound, TLS 1.3, scoped
single-use tickets and four admitted actors. Other sources are refused. The
server supplies the same time and weather to authenticated generations,
never accepts client-authored scene/reward data, and preserves epoch over
reconnect. The scope remains a testing pilot; no public gameplay listing,
jobs, native client binding or GTA save isolation are claimed.

Tests: Go unit/registry, actual loopback Node/Go TLS closed roster, scene and
generation lifecycle, invalid listener config and issuer state. Address gate
tests are policy-level, not a deployed external-network acceptance. Run
verify-scene-clock.py and verify-private-qa.py --pose-only against the
matching native executable. Do not use any existing production account or
state for these tests.
