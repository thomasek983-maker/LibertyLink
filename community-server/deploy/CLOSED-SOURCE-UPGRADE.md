# Closed Community source upgrade — operator review and rollback

This is a **source-only control-plane** runbook for an existing owner-approved
Ubuntu Linux VPS. It is not a game release, registration approval, production
change authorization, or permission to execute commands on a real host. The
service remains closed to new registrations and public gameplay. Keep the
existing account database, profile data, service environment, Caddy
configuration and recovery material outside the application source tree.

## 1. First run the non-privileged, disposable plan

Obtain the exact reviewed commit, **independently approved archive SHA256**,
archive and both reviewed operator Python files from the trusted approval
channel. An archive's own commit marker or checksum list is not proof of its
origin. Keep the Python files together; they are not trusted from inside the
archive. Do not use sudo.

```sh
python3 rehearse_control_plane_bundle.py --archive <approved-archive> \
  --source-sha <approved-commit> --archive-sha256 <approved-sha256>

# The default is a read-only archive validation and JSON plan:
python3 plan_control_plane_upgrade.py --archive <approved-archive> \
  --source-sha <approved-commit> --archive-sha256 <approved-sha256>

# Explicitly request the isolated, synthetic source-swap rehearsal:
python3 plan_control_plane_upgrade.py --archive <approved-archive> \
  --source-sha <approved-commit> --archive-sha256 <approved-sha256> --simulate

# Optional deliberate failure demonstration; expected exit status is 2
# and the report must confirm the original source was restored:
python3 plan_control_plane_upgrade.py --archive <approved-archive> \
  --source-sha <approved-commit> --archive-sha256 <approved-sha256> \
  --simulate --fail-at health
```

The simulator validates the same source-only archive and canonical manifest
as the rehearsal. Only `--simulate` creates a fresh private /tmp directory
containing two source directories, a **synthetic** private environment and
SQLite database outside both directories, and a synthetic SQLite online
backup. It runs the reviewed actual Node and disposable operator fixtures
(ephemeral loopback HTTP and temporary state only), performs a real Linux
`renameat2(RENAME_EXCHANGE)` directory exchange plus directory fsync, and
checks previous bytes, private state and the **simulated** closed health
gate. Failure before exchange refuses; failure after exchange reverses it.
`--fail-at backup|candidate|post-swap|health` tests the refusal/rollback
path. The entire temporary tree is removed. No root mode, live path,
systemd control, production database or actual service exchange is
implemented. A test host that lacks atomic exchange capability refuses
rather than falling back to a two-rename gap.

Require `status: simulation-passed` for the exact proposed archive,
`previousSourcePreserved: true`, `syntheticPrivateStateUnchanged: true`, and
a successful actual disposable source QA result. For the injected health
failure require `status: simulation-refused`, `rollbackPerformed: true`,
and matching `activeSourceDigest` / `previousSourceDigest`. These are
fixture results, not evidence about the VPS backup, live database schema,
installed source, real health or availability of a specific filesystem.
The tools never return deployment authorization.

## 2. Future maintenance approval and live preflight (separate operator review)

**Stop here until the owner explicitly authorizes the exact source, host,
maintenance window and reviewed live rollback procedure.** Do not paste
configuration, bearer tokens, database contents or private recovery material
into chat or a public repository.

Privately confirm on the approved host:

- Node.js 24 at /usr/bin/node, supported architecture and enough free disk
  for source, previous source, private rollback and encrypted backup.
- `libertylink-community.service` is the expected account/control-plane unit,
  with WorkingDirectory=/opt/libertylink/community-server, existing root-owned
  environment outside that tree and service-owned persistent state outside
  the tree. Inspect `systemctl show libertylink-community` privately with only
  reviewed properties (e.g. FragmentPath, WorkingDirectory, DynamicUser,
  StateDirectory); do not dump Environment or credentials. If the actual
  installation differs, stop and review a host-specific plan.
- Confirm /opt/libertylink is a **dedicated, real source-only directory**:
  neither symlinks nor mounts nor unrelated software, state, saves, backups,
  private material or generated files inside it. Do not exchange a combined
  installation. Confirm /opt and the candidate use the same filesystem and
  are root controlled. Preserve an exact private inventory/hash of the
  current source, including its actual version/commit where known.
- Privately verify the effective registration switch is off and the Entry
  key/public gameplay configuration remains disabled. Only after the
  separate maintenance authorization, close the stored registration flag:

```sh
sudo python3 /opt/libertylink/community-server/deploy/community-ctl.py status
sudo python3 /opt/libertylink/community-server/deploy/community-ctl.py close-registration
```

If either check fails, do not continue. Do not change environment settings
to open registration, bring up public gameplay or bypass TLS. The commands
above are for a technical operator on the reviewed host, never the
simulator.

Before staging, verify the encrypted off-host backup and isolated restore
described in [CHECKLIST.md](CHECKLIST.md). Run its disposable age/SQLite
backup drill, and verify the **real** backup separately under the approved
recovery process. Preserve a recoverable rollback of the actual database
that is compatible with the previous source. A session-revoked encrypted
recovery snapshot and exact pre-upgrade state serve different purposes.
If the newer source might migrate the schema, require an explicit tested
state rollback; source rollback alone is not enough. Never copy only a live
SQLite file or mix WAL/SHM sidecars across restore sets.

## 3. Future root-owned staging (only after separate live review)

The following is a **manual command sequence for a future authorized
operator**, not an automation to execute on the server now. It assumes the
layout above and an immutable, independently approved archive. Set the
three shell variables from that approval; never obtain the expected hash
from the file you are about to trust. A failed step stops the operation.

```sh
# Run in a normal user's shell on the approved host; these are not secrets.
# APPROVED_ARCHIVE=/absolute/path/to/approved-archive.tar.gz
# SOURCE_SHA=<40-lowercase-hex-approved-commit>
# ARCHIVE_SHA256=<64-lowercase-hex-approved-archive-digest>
#
# These unique names avoid overwrites. Record the actual values privately:
ROOT_ARCHIVE=$(sudo mktemp /opt/libertylink-approved.XXXXXXXX.tar.gz)
CANDIDATE=$(sudo mktemp -d /opt/libertylink-stage.XXXXXXXX)
sudo cp -- "$APPROVED_ARCHIVE" "$ROOT_ARCHIVE"
sudo chmod 0600 "$ROOT_ARCHIVE"
printf '%s  %s\n' "$ARCHIVE_SHA256" "$ROOT_ARCHIVE" | sudo sha256sum --strict -c -
```

**Only** if the digest is exactly the one whose bytes already passed the
independent source validator and rehearsal, and the root-owned copy is
private, extract into the newly created **empty** candidate. Never run tar
against /opt/libertylink here. No existing files are replaced.

```sh
sudo tar --extract --gzip --file "$ROOT_ARCHIVE" --directory "$CANDIDATE" \
  --strip-components=1 --no-same-owner --no-same-permissions
sudo sh -c 'cd "$1" && sha256sum --strict -c SHA256SUMS.txt &&
  test "$(cat QA-SOURCE.txt)" = "$2"' sh "$CANDIDATE" "$SOURCE_SHA"
# Only the already validated candidate is changed, never the existing tree.
sudo find "$CANDIDATE" -xdev -type d -exec chmod 0755 {} +
sudo find "$CANDIDATE" -xdev -type f -exec chmod 0644 {} +
```

Verify the candidate is root owned, the full manifest still matches, and
only approved source files exist. Confirm the service account can read the
source but cannot write it. No unit, configuration, Caddy, database or
backup files are installed from the archive. Stop if those procedures
would change on this version.

## 4. Future activation and exact rollback decision

Arrange a maintenance response/closed ingress using the existing reviewed
Caddy/firewall process, **without changing TLS trust or broadening any port
rule**. Stop the control-plane service and verify it is inactive and no
writer has access to the state. Preserve the approved exact state rollback
set (including applicable WAL/SHM state) and keep the encrypted backup
separate. Do not proceed if the database is missing or if any writer,
dynamic-user ownership or migration detail is unresolved.

```sh
# Future approved maintenance steps, after ingress and backup gates:
sudo systemctl stop libertylink-community.service
sudo systemctl is-active libertylink-community.service
```

The latter is expected to report inactive (nonzero status); verify no
writer separately. The **live** source exchange requires a technical
operator to review both actual directory identities and the filesystem's
atomic-exchange support. The simulator does not provide a live exchange
helper. If the installed GNU `mv --help` explicitly supports both
`--exchange` and `--no-copy`, and those exact options have been tested on
that filesystem using disposable directories, the future separately
approved manual command is:

```sh
# Stop if the flags are unavailable, the layout differs, or any check failed.
# Do not run without verifying CANDIDATE and /opt/libertylink are the
# two intended, existing, same-filesystem, root-owned source directories.
sudo mv --exchange --no-copy --no-target-directory -- "$CANDIDATE" /opt/libertylink
sudo sync -f /opt
```

Some Ubuntu installations do not supply that option. If absent, **stop and
obtain a separately reviewed live renameat2(RENAME_EXCHANGE) helper**. Do
not substitute two `mv` commands, in-place overwrites or a symlink
repoint. The candidate path becomes the retained previous source only
after a verified successful atomic exchange. Verify both trees against
their approved inventories before starting anything. If a command or
durability check is interrupted, treat the layout as uncertain and inspect
both source identities with the service stopped; never blindly exchange
again.

Once the exact new source and previous source are confirmed, and only
while registration and public gameplay remain closed, start the unchanged
service and privately check local health/directory/settings:

```sh
sudo systemctl start libertylink-community.service
sudo systemctl is-active libertylink-community.service
sudo python3 /opt/libertylink/community-server/deploy/community-ctl.py status
```

Require expected version/source, closed registration, official directory
offline, no fabricated population, no trainer/player-admin authority, no
public Entry/game transport. If a check is uncertain or fails, keep
ingress closed and stop the service. Identify the currently active source
and retained previous directory by their verified inventories. Only after
reviewing whether the new source modified state, restore the previous
source with the same reviewed atomic exchange method. If database
compatibility is uncertain, restore the **separately approved** private
state rollback set using the recovery procedure; never let an old source
open an incompatible migrated database. Retest the previous closed
service before changing ingress.

If local health succeeds, have a separate approved client run the
reviewed read-only HTTPS checks before declaring the control-plane upgrade
complete:

```sh
python3 check-public.py https://<approved-api-host>
```

Do not open registration or enable gameplay in response to a green health
check. Preserve the previous source and encrypted backup through the
approved rollback period; do not automatically remove either. A closed
control-plane upgrade is not LibertyLink 1.0 or an authenticated public GTA
server.
