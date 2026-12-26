# macOS: exact native source freshness

A development launcher must not silently launch an older locally built game
adapter just because both source revisions still say `1.0-dev.1`. Changes to
menu, synchronization, permissions or any Mac adapter source now change the
`MacAdapterSHA256` fingerprint, even when the public version stays unchanged.

`tools/macos-native-manifest.py` hashes the actual packaged adapter headers and
sources, pinned upstream lock, adapter patch/build/install scripts and VERSION.
It emits the same three version/protocol fields plus one source fingerprint.
No game binary, personal location, save file or secret contributes to the hash.
A build package contains that exact `NATIVE-MANIFEST`. The local native install
recalculates the fingerprint before and after the build, refuses changed inputs,
and copies the verified manifest into the newly created native app before the
transactional pointer update. Old local builds are retained, not overwritten.

The launcher compares the full expected manifest with the installed build's
marker. A legacy marker or a different source fingerprint requires the user to
rebuild the native game in Game setup before LAN play; ordinary offline remains
available under the existing policy. This freshness check is not an entitlement
or evidence that a specific game binary or cloud save has passed acceptance.

`python3 tests/macos_native_manifest_test.py` checks deterministic copies, source
and missing-file changes, linked-file refusal and (on macOS) the real Swift
matcher against older markers and a future version. The packaged app version
comes from the validated VERSION file. The actual translated game is rebuilt
locally only from the user's legitimate installation; it is never shipped.
