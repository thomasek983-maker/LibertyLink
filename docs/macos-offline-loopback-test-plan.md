# Updated Mac-only isolated validation — no Parallels actions

The owner declined copying or modifying the existing Parallels VM. **Cancel all Windows/VM steps in the earlier runbook. Do not boot, clone, snapshot, install to, change, or otherwise use that VM.** A Mac-only test must not be reported as Mac↔Windows gameplay verification. The Windows native/relay CI result remains build evidence only. The owner still permits a new isolated local Mac build in the approved Seagate scratch and independent testing in a disposable profile. The coordinator must give the go-ahead after exact candidate CI is complete and the current game/runner is inactive. Do not run these commands against the production game/app/save or active work.

## Stronger offline process barrier

The earlier synthetic filesystem isolation was extended to **deny all direct network activity** for the first single Mac smoke. This exact profile was tested with newly created synthetic files: reading an authorized external module allowed; writing outside the test root denied; protected normal-home reads denied; UDP binding/sending denied; protected/external fixture bytes unchanged. The actual configured owned 1.0.8.0 `GTAIV.exe` and its required `pc`/`common` layout were then opened read-only inside this policy and the SHA-256 matched the pinned lock. No game execution or writes to the approved external volume or actual save paths occurred. This proves required owned game file reading under the policy, not successful game launch, graphics or runtime behavior. The future candidate Mac app will also live outside the real home; verify its actual binary hash/read within this same policy when built. If a necessary graphics/audio/system dependency fails due to sandbox restrictions, stop rather than broadening permissions and silently exposing ordinary user data.

Use a new empty canonical internal 0700 test HOME/XDG/TMP root as described in `macos-sandbox-runtime-test-plan.md`. Protect actual home(s) and verify the ordinary data root resolves within the protected real home, no XDG override/redirect to another volume and the game and candidate app are deliberately outside that home. Do not copy real saves or use normal Steam/Rockstar login. All cloud and achievement features explicitly unset/off (`GTAIV_SAVE_SYNC=0`, `GTAIV_ACHIEVEMENTS=0`, `GTAIV_STEAM_ACHIEVEMENTS=0`); `--no-launcher`, `GTAIV_CONTINUE=0`, fresh data only. Clear inherited `LLMP_*` by using the whitelisted `env -i` invocation in the earlier plan. For the offline smoke, omit `LLMP_NATIVE_HOST`, `LLMP_NATIVE_PORT`, `LLMP_AUTO_JOIN` and all sync/replica options entirely. The `sandbox-exec` profile is:

```scheme
(version 1)
(allow default)
(deny file-read* (subpath (param "REAL_HOME")))
(deny file-write* (require-not (subpath (param "TEST_ROOT"))))
(deny network*)
```

Use `sandbox-exec -D REAL_HOME=<canonical real home> -D TEST_ROOT=<fresh test root> -f <profile> <exact candidate binary> --no-launcher --game-dir <approved owned game>` inside the same clean environment. Capture stdout/stderr only locally in the new test root; do not upload logs. Network denial is an independent restriction on direct socket activity, not proof about arbitrary privileged system processes; cloud/achievement sync flags remain off and normal file access stays denied. Actual in-game runtime must still be inspected. First aim for a 5–10 minute fresh-campaign playable offline smoke of window/audio/input/F4, no unsupported mutation or actual save acceptance test. If the isolated game cannot run or no playable fresh session can be achieved, report BLOCKED/FAIL, not tested. No automatic relaunch, weaker profile, other account data, or production app pointer modification.

## Optional second-stage: same-Mac two-client **loopback only**

Only after an actual stable standalone smoke, coordinator approval, inactive CI, no active user game and enough internal temporary space and memory. This is optional and still **Mac↔Mac**, not Windows. Use two different newly created canonical private test HOME/XDG/TMP roots, no data sharing or copying between them. The same candidate binary is read-only from both; both process sandboxes independently deny real-home reads and writes outside their own root. Start the intended host first on a new private relay bound strictly to `127.0.0.1:<unused local UDP port>` with discovery disabled, then the second game. Test host election, current identities and the intended explicit joins via F10, and observe guest replication. Never reuse a normal profile or an existing relay/test root. Separate game windows may contend for input/GPU and the engine may not support two real instances safely; if so stop and retain the single-client result. No VM work, no public exposure or firewall/router changes.

The optional profile extends the previous deny-all-network rule with only built-in localhost endpoint allowances. The parameter value must use the parser's supported literal `localhost:<chosen relay port>` notation — not an arbitrary remote address or `*:port`. The following exact form was independently validated on the same Mac with synthetic external/protected files and two ephemeral localhost UDP sockets: an ordinary connected datagram round trip to the specified test endpoint passed, the other localhost port was denied and its listener received no datagram, protected file reading and external file writing were still denied, and the synthetic input bytes were unchanged. No actual game or VM was started. Do not widen these allow rules to nonloopback networking.

```scheme
(version 1)
(allow default)
(deny file-read* (subpath (param "REAL_HOME")))
(deny file-write* (require-not (subpath (param "TEST_ROOT"))))
(deny network*)
(allow network-bind (local ip "localhost:*"))
(allow network-inbound (local ip "localhost:*"))
(allow network-outbound (remote ip (param "RELAY_ENDPOINT")))
```

For each instance set `RELAY_ENDPOINT=localhost:<same approved test relay port>` as a separate `sandbox-exec -D` parameter, keep `LLMP_NATIVE_HOST=127.0.0.1`, `LLMP_NATIVE_PORT=<that port>`, manual F10 first (`LLMP_AUTO_JOIN=0`), vehicles off, other optional story/ambient/environment/weather/camera modes disabled, and use neutral synthetic nicknames such as HostTest and GuestTest. All other data, cloud flags, and launch precautions remain unchanged. Bind the independent verified matching local Go relay to 127.0.0.1 only, not a physical LAN interface, and stop only that relay after closing both test games. If the strict loopback endpoint rule does not support actual game startup or sockets, report it as blocked; don't grant broad network access to make the test pass. No Windows smoke or cross-platform claim substitutes for the canceled Parallels guest.

The limited ladder is: new isolated offline playable baseline; optionally two native Mac processes in strict loopback, first join/reconnected fresh identity and outdoor/interior cases, followed only if stable by the supported trainer/replication checks from `actual-crossplay-verification-runbook.md`. All evidence remains local and sanitized. Round 5 does not contain a verified live save handle/reload witness, so do not mark actual host/guest save persistence or complete story replication as proven. Do not activate local avatar replacement or unverified teleport. Closing the exact known test PIDs leaves the normal installation/selection and user data unchanged; retain isolated root only until coordinator-approved cleanup.
