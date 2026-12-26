# Community gameplay domain integration candidate

The activity and property modules are now composed with the real Entry-v1
issuer and account SQLite database in the opt-in `createCommunity` domain
adapter. A disposable trusted adapter can execute persistent virtual property
claims, atomic garage transfers and verified job/race progression over the loopback-only internal
`POST /internal/v1/domain` endpoint. The adapter envelope is
`{actor, action, payload}`; actor is the bound Entry-v1 scope with account ID and
binding from the trusted relay, never a player-supplied identity.

A separate random domain service key is required and must be distinct from
admin and Entry credentials. Browser origins, forwarded requests, foreign or
revoked bindings and client completion/reward operations are rejected. The
existing public account API and server list are unchanged. The production CLI
does not configure this domain endpoint: it remains off unless a trusted
process constructs the service explicitly with reviewed route/catalog data.

The activity engine is independently off until `verifiedNativeAdapter` is
enabled by the trusted operator. It accepts only fresh, server-validated
native evidence; the adapter stamps its own monotonic receipt time. The
current synthetic LCT1 P/S pose transport lacks actual driver, vehicle and
world evidence, so it cannot be connected to these reward operations.
Neither a virtual property claim nor a reward receipt is a native spawn,
teleport or garage entry. No fictional map locations or online counts are
published. Physical world effects and real cross-platform play remain behind
the native profile and gameplay acceptance gates.

Run `node --test community-server/*.test.mjs` to validate the existing accounts
and the actual internal adapter lifecycle, two-account denial, restart
persistence, receipt idempotence and logout revocation. Test routes and
catalogues are explicitly disposable fixture data.
