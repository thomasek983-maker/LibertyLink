# Four-player loopback Community acceptance

Run against the current source, with Go 1.26, Node.js 24 (SQLite), Python 3
(assertions enabled), and OpenSSL:

```sh
cd community-server/transport
go build -o /tmp/libertylink-capacity-lct1 .
python3 verify-capacity-churn.py /tmp/libertylink-capacity-lct1
```

The fixture starts a real Node/SQLite Entry/domain service and compiled Go
LCT1 TLS server on randomly selected loopback ports with a temporary database,
temporary self-signed IP certificate and independent randomly generated
account/admin/entry/domain credentials. It does not contact the deployed API,
read its account records, or modify server defaults. Its explicit fixture
domain configuration permits inspecting the empty activity ledger, but no
authoritative native observation adapter is installed.

Acceptance:

- Four authenticated account tickets redeemed concurrently; all four receive
  distinct B generations in the same epoch. The fifth account has a valid
  ticket but its fresh socket is denied while full. Exact service grant
  inspection proves distinct account/profile/save identities and equal rights;
  cross-account binding inspection and foreign apartment release fail.
- Four concurrent P/T exchanges per round, at approximately four rounds per
  second for 36 seconds. Each returned identity must be another current peer,
  each sequence current or one behind, each pose exact for its sender, and
  each settled snapshot must contain all three peers. The fixture checks a
  minimum completed exchange count and prints actual observed totals, not
  estimated capacity. Timeouts are bounded.
- Full-room explicit reconnect retires the exact old generation/socket
  without creating a fifth seat; old state cannot appear before the new peer
  sends a sample. Exact Q and authenticated logout each release a slot.
- A silent peer's stale pose disappears from survivors' snapshots before its
  20-second socket read deadline. Its disconnected reservation deliberately
  remains at 30 seconds, and a valid fifth account still cannot enter. After
  the unmodified 90-second lease expires, a fresh admission succeeds with a
  new generation and the same private profile. Other active peers keep
  exchanging P/T throughout this 96-second phase, without accelerating time.
- Account-specific virtual apartment ownership and revisions survive churn;
  the final SQLite tables must match exactly the five intended profiles and
  apartment rows. Synthetic route position samples do not start a job,
  authorize a reward, or mint owned vehicles; activity status/profile and
  durable receipt/vehicle counts remain empty.

Expect roughly two and a half minutes per run. A test pass is only a local
protocol/identity/ledger regression at the default four-player limit, not a
benchmark of the Oracle 1 OCPU VPS, public Internet latency, native GTA IV
gameplay, network crossplay between physical Windows/macOS clients, or actual
job/vehicle effects. Those still need separate acceptance.
