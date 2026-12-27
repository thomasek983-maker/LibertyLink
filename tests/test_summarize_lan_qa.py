# SPDX-License-Identifier: GPL-3.0-only
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import summarize_lan_qa as qa

TOOL = Path(qa.__file__)
HOST = "LLMP: host world cut sent (pool none); live peds=3 vehicles=2; attempted peds=3 vehicles=2 radius=65; sent seq=99123457 relay committed=99123456 confirmed=true; left pool=1 withdrawn=0 renewed=1; guest receipts=1; passes=2 joined=0 left=0 outside contract=2 (people 1, vehicles 0)"
ACK = "LLMP shared world: HOST / relay ack, 3 peds, 2 cars [cut sent, sent 3+2, readback 0/0, drivers 0 passengers 0]"
READBACK = "LLMP shared world: GUEST / readback 2/4 partial; density no req [cut idle, sent 0+0, readback 2/4, drivers 1 passengers 1]"
HELD = "LLMP shared world: GUEST / held cut, current unverified [cut idle, sent 0+0, readback 0/0, drivers 1 passengers 1]"
RECEIPT = "LLMP: guest verified 2 of 4 eligible host records (cut 99123456)"
MIRROR = "LLMP mirror rehearsal: ready 80% of 150 sampled frames, longest gap 121 ms; mostly: entities not on screen (2); e.g. person model 99123455 at 41 m; prior incomplete windows discarded: 2, longest unobserved span 1500 ms"
SEATS = "LLMP mirror rehearsal: ready 90% of 150 sampled frames, longest gap 300 ms; mostly: car occupants not confirmed"

class SummaryTests(unittest.TestCase):
    def test_exact_formats(self):
        kind, data = qa.parse_payload(HOST)
        self.assertEqual(kind, "host_cut")
        self.assertEqual(data["omitted"], 2)
        self.assertTrue(data["relay_confirmed"])
        self.assertEqual(qa.parse_payload(HOST.replace("true", "1")), (kind, data))
        self.assertFalse(qa.parse_payload(HOST.replace("true", "0"))[1]["relay_confirmed"])
        self.assertEqual(qa.parse_payload(READBACK)[1]["state"], "guest_current_partial")
        self.assertEqual(qa.parse_payload(HELD)[1], {"state": "held_unverified"})
        self.assertEqual(qa.parse_payload(RECEIPT)[1], {"applied": 2, "eligible": 4})
        mirror = qa.parse_payload(MIRROR)[1]
        self.assertEqual(mirror["block"], "native_readback_missing")
        self.assertEqual(mirror["discarded_windows"], 2)
        self.assertEqual(mirror["unknown_ms"], 1500)
        self.assertNotIn("99123455", json.dumps(mirror))
        self.assertEqual(qa.parse_payload(SEATS)[1]["block"], "seats_unconfirmed")
        for reason in qa.BLOCKS:
            item = qa.parse_payload("LLMP mirror rehearsal: ready 0% of 1 sampled frames, longest gap 5000 ms; mostly: " + reason)
            self.assertEqual(item[1]["block"], qa.BLOCKS[reason])

    def test_malformed(self):
        for line in (READBACK.replace("2/4 partial", "2/4"), READBACK.replace("2/4 partial", "3/4 partial"),
                     RECEIPT.replace("2 of 4", "5 of 4"), MIRROR.replace("80%", "101%"),
                     MIRROR.replace("80%", "100%"), MIRROR.replace("150 sampled", "0 sampled"),
                     HOST.replace("pool none", "pool private_token"), HOST + " private_token",
                     MIRROR + " private_token", HELD.replace("idle", "private_token"),
                     ACK.replace("3+2", "4+2")):
            self.assertIsNone(qa.parse_payload(line), line)

    def test_cli_redaction_and_next_steps(self):
        with tempfile.TemporaryDirectory() as tmp:
            host = Path(tmp) / "PRIVATE_PATH_HOST.txt"
            guest = Path(tmp) / "PRIVATE_PATH_GUEST.txt"
            # Both real source transport prefixes and CRLF/LF. All inputs are
            # synthetic. No real IP, token, model, identity or log used.
            host.write_bytes(("[1999-01-01 01:02:03.123] [test-PRIVATE_LOGGER] [info] " + HOST + "\r\n" +
                              "[1999-01-01 01:02:04.123] [info] " + ACK + "\r\n" + RECEIPT + "\r\n" +
                              "unrelated PRIVATE_PASSWORD 192.0.2.999 PRIVATE_NAME\n" +
                              "not a real prefix " + ACK + "\n" + "X" * qa.MAX_LINE + ACK + "\n").encode())
            guest.write_text("warning: " + READBACK + "\nwarning: " + HELD + "\nwarning: " + MIRROR + "\n" +
                             "warning: " + SEATS + "\nwarning: " + MIRROR + " PRIVATE_TOKEN\n", encoding="ascii")
            r = subprocess.run([sys.executable, str(TOOL), "--host-log", str(host), "--guest-log", str(guest)], capture_output=True, text=True, check=True)
            obj = json.loads(r.stdout)
            self.assertEqual(obj["host_input"]["record_counts"], {"shared_world": 1, "host_cut": 1, "guest_receipt": 1, "mirror_rehearsal": 0})
            self.assertEqual(obj["guest_input"]["latest"]["shared_world"], {"state": "held_unverified"})
            self.assertEqual(obj["guest_input"]["invalid_recognized_lines"], 1)
            self.assertTrue(any("sedadla" in s for s in obj["next_qa_steps_cs"]))
            self.assertTrue(any("vynechal" in s for s in obj["next_qa_steps_cs"]))
            for private in ("PRIVATE_", "192.0.2.999", "99123455", "99123456", "99123457", "1999-01-01", str(tmp)):
                self.assertNotIn(private, r.stdout + r.stderr)
            # A synthetically perfect sample never produces acceptance.
            guest.write_text(READBACK.replace("2/4 partial", "4/4").replace("readback 2/4", "readback 4/4") + "\nLLMP mirror rehearsal: ready 100% of 100 sampled frames, longest gap 0 ms\n", encoding="ascii")
            perfect = json.loads(subprocess.check_output([sys.executable, str(TOOL), "--guest-log", str(guest)], text=True))
            self.assertEqual(perfect["verdict"], "rendered_world_unverified")
            self.assertEqual(perfect["evidence"], "insufficient_for_gameplay_acceptance")
            self.assertIsNone(perfect["host_input"])
            # Missing/oversized/nonregular and malformed CLI input never echo paths.
            missing = Path(tmp) / "PRIVATE_MISSING"
            for args in (["--guest-log", str(missing)], ["--host-log", tmp], ["--unknown", "PRIVATE_ARG"], []):
                bad = subprocess.run([sys.executable, str(TOOL), *args], capture_output=True, text=True)
                self.assertEqual(bad.returncode, 2)
                self.assertNotIn("PRIVATE_", bad.stdout + bad.stderr)
                self.assertNotIn(str(tmp), bad.stdout + bad.stderr)
            with missing.open("wb") as f:
                f.truncate(qa.MAX_BYTES + 1)
            bad = subprocess.run([sys.executable, str(TOOL), "--host-log", str(missing)], capture_output=True, text=True)
            self.assertEqual(bad.returncode, 2)
            if hasattr(Path, "symlink_to"):
                link = Path(tmp) / "PRIVATE_LINK"
                try:
                    link.symlink_to(host)
                except OSError:
                    pass
                else:
                    bad = subprocess.run([sys.executable, str(TOOL), "--host-log", str(link)], capture_output=True, text=True)
                    self.assertEqual(bad.returncode, 2)

if __name__ == "__main__":
    unittest.main()
