# Mac Swift → inherited CIP2 native pump regression (no game)

Tom's corrected no-game fixture at 52aa0e7d3f0c939b864d421e547c57fc82b39062 uses an inherited one-use socketpair and native `MailboxPump`; our prior standalone Swift test used a private named AF_UNIX endpoint. Both use the same CIP2 grammar. This regression connects the *actual existing* Swift generation transport to Tom's actual compiled no-game fixture without touching production launcher, native game startup, frame hook, profile, real account, save, runner or trust store. The child receives only a freshly prepared disposable profile probe environment and fixture args, not account/session/ticket/binding data. `POSIX_SPAWN_CLOEXEC_DEFAULT` plus explicit `dup2` to fd9 passes one inherited socketpair end to the direct child; parent and duplicate descriptors are closed. Native fixture checks expected parent PID and peer UID and exact fake empty profile. The launcher retains synthetic admission and full epoch/generation key. No listener or fallback.

Swift sends `CIP2` + exact admitted full 24-byte key; native pump's P is forwarded via Swift's actual generation-mode LCT1 P/T actor. The actual Go transport's T witness row contains a separate full key and known synthetic coordinates (7,2,3). Before and after P/T, the launcher explicitly confirms unchanged admission. No local slot mapping. Tom's native worker intentionally closes its socket after the observed frame, rather than emitting Q; the fixture requires exact EOF and successful child exit0, then Swift sends Q to terminate its issuer grant. Any error terminates the actor without reconnect or new join. Fake ordinary campaign file is unreadable during the probe and worker and verified unchanged at the end. This is a standalone synthetic IPC integration, not real native GTA authority, actual campaign isolation or production account/playability proof.

## Reproduction on disposable macOS

Require integrated bac21753b5de79572f08ac7337e8078d9036d420 source and exact two corrected fixture files from 52aa0e7d (community-server/transport/verify_mac_mailbox.py and tests/mac_community_mailbox_ipc_fixture.cpp); prior Mac Swift generation fixture is also required.

```sh
set -eu
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
clang++ -std=c++20 -Wall -Wextra -Werror -pthread tests/mac_community_mailbox_ipc_fixture.cpp -o "$scratch/native-pump"
xcrun swiftc -swift-version 5 -parse-as-library desktop/macos/CommunityLCT1Test.swift desktop/macos/MacCommunityProfile.swift tests/macos_community_inherited_pump_test.swift -o "$scratch/swift-pump"
(cd community-server/transport && GOTOOLCHAIN=local go build -trimpath -buildvcs=false -o "$scratch/go-bac" .)
python3 tests/macos_community_lct1_go_fixture.py "$scratch/swift-pump" "$scratch/go-bac" "$scratch/native-pump" 2
```

Verified corrected fixture SHA256 `7b27e777c757cb26065bcd364237c9e271f4410b43aeaba859bb261accc23c5d`, Swift CommunityLCT1Test `5047fd2f9decf7609c6b998a43ac1c3613e7c31b446acabc89b2d3d4405fb9de`, actual bac Go main `b31f7ce98c39794f160d7fefd0d8218ff852902c36ffffadb8f52b9045959460`, domain.go `f45967ed03e19e4da216b85824c755fd6f9f8ab65994db89ee9df77287f92afd`. Fixture uses a mock issuer (no real Node/account credentials), default-off domain adapter and no D/d action. The prior 52aa actual hosted Mac validation separately passed actual Entry/TLS CIP1/CIP2 mailbox and exact pinned hook/source compile. No actual game launch. Swift D/d launcher-domain consumer does not yet exist; future schema validation, revision handling, and serialization with P are separate work and must not expose account/virtual-property data to native IPC.
