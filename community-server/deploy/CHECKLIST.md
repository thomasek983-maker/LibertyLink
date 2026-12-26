# Community accounts deployment and recovery

The deployment target is a dedicated, owner-approved Linux host. The application has no paid dependencies. No resources have been provisioned.

## Before copying files

- [ ] The owner controls the hosting account, completes identity verification personally and confirms that compute, persistent disk, IPv4/IPv6, DNS, traffic and backup storage are all free for the actual allocation. Stop if any cost is uncertain. Do not upgrade an account or book resources. Plan for unavailable capacity and unexpected shutdown.
- [ ] Use an eligible ARM64 Ubuntu or other supported Linux image with security updates. Check uname -m, node --version (24.x), node -p process.arch and /usr/bin/node. Install distribution-compatible Node, Python 3, age, Caddy and systemd. Never copy binaries compiled for a different architecture. No .NET or Swift SDK is needed on the server.
- [ ] Confirm the DNS hostname and its A and optional AAAA records point only to this machine. Use one HTTPS origin without paths. Keep the hostname private until staging is ready. Restrict SSH to the operator. Expose only HTTPS and ports needed for the chosen certificate challenge. Keep 8080, proxy administration and game UDP unreachable from the Internet. Apply firewall rules to IPv6 too.
- [ ] Review the exact source commit. Place community-server/ and website/ under /opt/libertylink, root owned and read-only to the service. Exclude .env, data, builds, diagnostic files, development databases and key material. Use a persistent filesystem for /var/lib/libertylink-community. Run one process and one writer per SQLite database. Check free space and system time.
- [ ] On a test machine run node --test, python3 deploy/verify-https.py and python3 deploy/verify-backup.py from community-server/. The HTTPS test uses OpenSSL, Caddy and .NET 8. Swift is optional. With Python Playwright and Chromium installed, run python3 deploy/verify-portal.py for the web account flow. LL_TEST_CHROMIUM optionally selects a local browser executable. The backup drill generates a disposable age identity and throws it away. Never use that identity in production.

## Fail-closed startup

- [ ] Create /etc/libertylink/community.env as root, mode 0600. Supply LL_COMMUNITY_ADMIN_KEY from a secret manager with 32 random bytes encoded as base64url. Keep LL_ENABLE_REGISTRATION=0. Leave LL_COMMUNITY_ENTRY_KEY absent. Use LL_COMMUNITY_PUBLIC_ORIGIN only for an approved exact HTTPS web origin. All applications on the same origin share browser trust, including other Pages repositories. Prefer a dedicated origin. Do not share keys in chat, Git, shell arguments, logs or client configuration.
- [ ] Install libertylink-community.service in /etc/systemd/system. Verify the unit on the target, reload systemd, enable and start it. The unit provides LL_TRUST_LOCAL_PROXY=1 and the persistent absolute database path. Do not override them. Check service status locally without publishing logs. Keep all external routes closed.
- [ ] Check /health directly on 127.0.0.1:8080 with X-Real-IP set to 127.0.0.1. Expect registrationOpen false. Explicitly set allowRegistration false with a local authenticated PATCH to /v1/admin/settings, also on upgrades. The operator switch masks any previous true setting. Confirm a registration returns 403. A missing database on a previously initialized host is an incident. Stop and restore before allowing traffic.
- [ ] Set LL_API_HOST in the Caddy process environment. Validate the Caddyfile before reload. The direct edge overwrites X-Real-IP. Do not put an unreviewed forwarding proxy in front. Apply free per-client ingress limits and monitor aggregate 429s, 5xx, latency, disk pressure and certificate expiry. Do not record bodies, bearer headers or account identifiers.
- [ ] From a separate approved client verify the certificate chain and hostname, HTTPS redirects, /health, /v1/servers, exact-origin CORS and foreign-origin refusal. Public /internal/*, /v1/admin/* and /v1/room/* must return 404. /v1/entry stays disabled. The official listing must stay offline without an invented count.

## Encrypted backup and recovery

- [ ] Before migrations and at least daily, use a trusted operator with live database access. Use a private encrypted scratch volume or tmpfs with sufficient space. Set umask 077. Create a new empty 0700 directory owned by the operator for each snapshot. Keep the age private identity offline on a separate device. Verify its public recipient independently.
- [ ] The following example assumes absolute paths, a new destination and preapproved free off-host storage. The snapshot uses the SQLite online backup API including committed WAL transactions. It removes all sessions, closes registration and checks integrity. Never copy just the live .sqlite file.

```sh
umask 077
node deploy/snapshot.mjs "$LIVE_DATABASE" "$PRIVATE_DIR/accounts.sqlite"
age -r "$VERIFIED_AGE_RECIPIENT" -o "$NEW_ARCHIVE" "$PRIVATE_DIR/accounts.sqlite"
```

- [ ] Transfer only the encrypted archive to owner-controlled storage. Verify its checksum and recoverability before disposing of scratch files. Keep a bounded rotation within the free quota. Alert the operator on any failure. Test restoration regularly in isolation with ingress closed. Decrypt to a new path with age -d -i "$OFFLINE_IDENTITY" -o "$NEW_FILE" "$ARCHIVE". Check integrity, account count, registration state, preferences and profile continuity with an approved test account.
- [ ] For actual recovery stop ingress, the game verifier and the service. Preserve the old directory including WAL and SHM as a separate rollback set. Never mix old sidecars with a restored database. Install the verified restore in a fresh service-owned state directory with original systemd ownership semantics and mode 0600 for the file. Keep registration locked, rotate operator secrets, restart and verify revoked tokens fail. A snapshot predating a password change can restore the old password. Keep affected access suspended until those accounts are reconciled securely. Do not reopen automatically.

## Restricted trial and go-live decision

- [ ] Allow only the approved test group. After verifying the database flag is false, set LL_ENABLE_REGISTRATION=1, restart, then enable allowRegistration via local administration. Test registration, duplicate username, login, password rotation, sign out everywhere, restart and recovery. Include native Windows and macOS account controls against the actual certified hostname. Close both registration controls immediately after the trial.
- [ ] Confirm abuse handling, a private support channel, retention, recovery and deletion procedures before public signup. No email collection, password reset or automatic account recovery is implemented. Never ask for game credentials. Keep signup closed while protection or support is missing.
- [ ] Only after approval configure LL_COMMUNITY_ORIGIN on launchers and publish the tested portal plus community-config.js via a separate Pages-only PR. Keep secrets out of both. On rollback disable ingress and registration, revert the origin, preserve private data and revalidate. Hosting accounts does not authorize public gameplay.
