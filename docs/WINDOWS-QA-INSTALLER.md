# Windows installer acceptance (internal QA)

The native launcher/ASI and primary Tauri dashboard must be built and verified
before the package is assembled. `integrate-dashboard.ps1` performs the exact
managed LAN bridge probe and copies the dashboard; the package owner records the
exact reviewed integration source in `QA-SOURCE.txt`.

`tools/windows-qa-installer.ps1 -SourceSHA <exact checkout>` is an explicit
**ephemeral GitHub-hosted Windows runner only** check. It requires the portable
package in `dist-windows/portable`, verifies the source marker, release VERSION,
native executable version and payload protocol, downloads the pinned/hash-checked
portable Inno compiler, and compiles the installer with the verified version.
It installs only in a unique runner temporary directory, compares installed
launcher, relay, ASI, loader and checksums to the input bytes, invokes the
non-game `--tauri-lan-probe`, then silently uninstalls. It never starts GTA IV,
reads a normal player's profiles or sends any diagnostic data. It refuses to run
on a personal or self-hosted Windows computer. The installed shortcut is Tauri
when the integrated bridge and dashboard are present.

Actual installer and OS/link verification do not establish GTA game acceptance,
notarization/signing trust, public Community registration, or 1.0 readiness.
Keep QA artifacts internal until full release evidence is approved.
