# Windows automatic structured diagnostics (RC6)

The Diagnostics page has a new **Automatically send structured error reports** switch. It is off by default on each installation, including Tomáš's PC: consent is local and is not copied automatically from another person or computer. Enabling the switch permits automatic submission of only the structured diagnostics listed below to the specific private LibertyLink repository using an existing GitHub CLI login. No real submission has been exercised during development.

- Schema 1 / build 0.4.0-rc.6 / platform Windows.
- Enumerated phase (module maintenance, preflight, save snapshot, launch, discovery, relay verification, native runtime).
- Enumerated error code (operation failed, one of six pinned native exception classes observed, or native watchdog hang observed).
- For a recognized native module only, a bounded module-relative offset.
- Native exception observations are **not** evidence that the game terminated: the existing Windows logger also reports first-chance exceptions.

No raw lines, exception messages, usernames, nicknames, IP addresses, machine or session IDs, paths, absolute instruction addresses, fault addresses, thread IDs, registers, dumps, screenshots, save files, or credentials are persisted in the report queue or transmitted. GitHub attaches its own account identity and issue creation time to successful submissions. The privacy guarantee applies to payloads produced here, not to the existing manual raw diagnostics export. The repository owner controls future visibility; a private repository is checked immediately before every POST.

The local bounded queue stores only validated typed events and retry metadata (never transmitted). It allows 24 pending events, remembers the last 64 delivered event types, rejects duplicate pending/delivered events across launcher restarts, retries after 1–30 minutes, and waits 30 minutes on a missing or unverified destination/authentication. The periodic worker attempts no more than one due event per 15-second tick. Enabling the switch does not fetch prior logs. Native log collection is limited to complete, exact, allowlisted lines within the final 64 KiB of the newly launched, verified module's current `plugins/iv-coop.log` while the launcher is open; it does not monitor a closed launcher or claim actual crash detection. The launcher reports its existing typed failure phases without changing game launch, install, preflight, or save-protection logic.

A trusted preinstalled Windows GitHub CLI at Program Files or Program Files (x86) is required. The reporter does not install it or initiate sign-in, read a token, use an environment token override, bundle credentials, run a shell, accept a configurable repository, or expose CLI output. Each issue submission first requires a fresh authenticated GET on github.com that matches repository ID 1510728080, full name `thomasek983-maker/LibertyLink`, `private: true`, and `visibility: private`. If unavailable, invalid, public, renamed, unauthenticated, or inaccessible, the event remains queued. As with any remote write, a successful POST whose acknowledgement is lost may be retried; local dedup is not a distributed exactly-once guarantee.

Turning the switch off cancels pending requests, stops collection, and deletes local queued and dedup records; a request delivered before cancellation cannot be recalled. The user sees an error if consent cannot be removed safely.

## Validation

`dotnet run --project tests/windows_structured_diagnostics_fixture/Fixture.csproj -c Release`

The fixture uses the actual launcher-facing reporter, queue, allowlisted parser and private-destination sink with in-memory mock transport. It tests default-off behavior, synthetic secrets and false native lines, bounded dedup/persistence/retry/cap, public/wrong repo rejection, tampered-state rejection and cancellation on opt-out. It makes no network requests and opens no real game files. A Windows win-x64 self-contained launcher publish is a compile check, not an actual in-game or live automatic-upload test.

