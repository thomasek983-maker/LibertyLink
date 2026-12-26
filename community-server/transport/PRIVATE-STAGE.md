# Private Community stage through SSH local forwards

For an explicitly authorized test VPS window, with **no production credentials, database or game files**. This implementation creates real isolated Node account/Entry service, Go TLS transport, a TLS API edge, separate temporary SQLite and one short-lived self-signed loopback leaf per run. It binds only `127.0.0.1`. It never opens a public firewall port or touches the installed production service. Directory always says offline/nonjoinable, and physical gameplay/reward handlers stay disabled. Virtual metadata/ownership and two authenticated peers are testable. Do **not** enter your normal LibertyLink, Rockstar, Steam or platform credentials in this disposable service.

## Operator start (first review the exact source and host)

```sh
# In a reviewed separate source checkout, as an unprivileged user.
cd community-server/transport
go build -trimpath -o /tmp/libertylink-private-stage-lct1 .
python3 private-stage.py --go-binary /tmp/libertylink-private-stage-lct1 \
  --api-port 19443 --transport-port 19444 --minutes 15
```

The process displays only loopback ports, the approved **public DER** path, SHA256 and expiry. It creates private keys in a mode-0700 ephemeral directory; never copy those keys, the database, or the admin/Entry/domain environment out of it. Copy only `public.der` over already authorized SSH while the stage is running and confirm the digest through a separate trusted operator channel. Stage closes after 1–30 minutes, on signal or a child failure and removes temporary state. It must not be used as a background persistent system service. If interrupted unexpectedly, confirm the stage is stopped; do not broaden access to clean up.

## Testers

Use an existing, separately authorized **restricted SSH forwarding identity**; the owner must review SSH access for any other person. Do not share the VPS owner's login/private key or automatically change sshd. Configure a test identity permitting only the two exact local destinations, no interactive shell/other forwarding. From Windows or Mac:

```sh
ssh -N -T -o ExitOnForwardFailure=yes \
  -L 127.0.0.1:19443:127.0.0.1:19443 \
  -L 127.0.0.1:19444:127.0.0.1:19444 \
  <approved-user>@<approved-vps>
```

Keep normal SSH host-key verification enabled. The inner TLS protocol additionally validates 127.0.0.1, the exact out-of-band public certificate, expiry, TLS 1.3 and per-account challenge. The managed stage-only client uses a process-local custom trust anchor and requires the exact leaf; no OS trust-store installation or permissive certificate override. The Apple channel already pins the exact DER. `tests/community_private_stage_client` is a test executable, not the production launcher. It reads disposable username/password on stdin (use a private test harness, not terminal history), verifies the closed stage directory and only exposes `POSE`, `PROPERTIES`, `PROFILE`, `QUIT`. Profile returns unavailable because activities are deliberately disabled. No native game process is started. The existing Swift peer can use a disposable bearer from the isolated API and the public DER; never obtain a production bearer for this purpose.

Run the reproducible local acceptance first:

```sh
python3 verify-private-stage.py /tmp/libertylink-private-stage-lct1
# Optional compiled native test clients:
python3 verify-private-stage.py /tmp/libertylink-private-stage-lct1 --managed /path/to/Fixture.dll
python3 verify-private-stage.py /tmp/libertylink-private-stage-lct1 --swift /path/to/swift-peer
```

This test uses independent loopback TCP forwarding sockets, the byte-forwarding topology of the SSH local forwards, not a live VPS/SSH daemon. Validates actual TLS and distinct authenticated peer samples, rejects untrusted cert/internal routes, confirms virtual-only ownership and disabled activity rewards. Running this test does not authorize or prove public or live GTA gameplay. Actual owners still need separate, legitimate GTA installation and OS save/cloud isolation acceptance before the native worker or Community join is enabled.
