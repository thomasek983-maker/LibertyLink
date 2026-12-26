# Restricted signup rehearsal — account service only

This feature is for a **private** owner/Martin test after deploying the reviewed candidate with the existing encrypted backup and rollback procedure. No new public game port, Entry key, domain key, player operator or trainer is needed. The official gameplay row must stay offline/nonjoinable, and account registration does not change it.

The account server accepts two optional environment variables only together and only in trusted-proxy mode:

- `LL_COMMUNITY_REGISTRATION_TEST_IPV4`: one to four comma-separated exact IPv4 addresses of the approved testers (no CIDRs, no wildcard). Use their actual current external address, provided privately; never publish the addresses in issues or logs. Local loopback also remains available for the technical operator.
- `LL_COMMUNITY_REGISTRATION_TEST_UNTIL`: absolute Unix epoch milliseconds no more than 15 minutes ahead when the service starts. Wall or monotonic clock rollback/expiry permanently retires the trial for that process. An expired setting never reopens on restart.

When either variable is present, invalid configuration refuses startup. Public `/health` is registration-closed for every other address, and `/v1/accounts` independently enforces the same gate before and after password hashing. Registration can be enabled only with the explicit operator environment gate and local authenticated PATCH; that approval is in memory only. Trial startup clears any old durable public-open flag. Removing the temporary trial configuration or restarting does not carry its approval into unrestricted registration. Ordinary accounts created in the trial retain their normal account identity and can log in afterward. All passwords remain user-entered; no credentials in issue, logs or chat.

## Deployment checklist (owner-authorized VPS, not automatic)

1. Verify complete approved source bundle, current SQLite backup/restore proof, only localhost service access, Caddy overwriting `X-Real-IP` directly from the connection, and HTTPS validation from Windows and Mac. Keep Entry/domain keys absent. Use the existing closed upgrade procedure. Do not copy game/source credentials to a public repo.
2. Confirm installed service is the **new** reviewed pilot-capable source with `/health` closed for local and external requesters. Do not enable the registration flag on an older server. On a disposable loopback fixture first run `node --test pilot-registration.test.mjs server.test.mjs` and verify the actual HTTPS edge.
3. Set both trial variables and `LL_ENABLE_REGISTRATION=1` in a temporary `/run` systemd EnvironmentFile that is loaded after the normal root-only EnvironmentFile. Do not edit the persistent lock; keep it at `LL_ENABLE_REGISTRATION=0`. Restart the service, verify the trial still begins closed, and use only the local authenticated admin settings request to open the trial. Before asking the testers to sign up, verify `/health` true from each approved external IP and false from an unapproved address. No public admin routes.
4. Test signup, duplicate name, login on both platform launchers, account preferences, password rotation and sign-out using the accounts created by the testers, without sending passwords or bearer tokens to the operator. Testers use their own unique passwords, never GTA/Rockstar credentials. New account does not confer any privilege or enable game entry.
5. Close the local admin flag, remove temporary `/run` configuration, reload systemd/restart and verify `/health` false from every location. The hard deadline and process-local approval fail closed even if cleanup is interrupted. Verify account login and directory stay functional, public admin and internal routes stay 404 and the gameplay row remains offline.

No production deployment has been performed by these tests. Public game activation requires separate actual isolated native-process, TLS transport, actor ownership and save-profile acceptance, not merely a working account.
