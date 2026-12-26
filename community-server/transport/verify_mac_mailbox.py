# SPDX-License-Identifier: GPL-3.0-only
"""Optional no-game mailbox fixture driven by verify.py's actual Entry/TLS launcher.

No Swift launcher or production Mac IPC implementation is claimed here.
The test owns one inherited socketpair end, never exposes a listening local
socket or gives the native child the TLS/session/account/binding credentials.
CIP1 is the existing repository's fixture grammar.
"""
import contextlib
import math
import os
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import uuid


def profile_environment(category):
    root = category / str(uuid.uuid4())
    root.mkdir(mode=0o700)
    env = {"PATH": "/usr/bin:/bin", "LLMP_COMMUNITY_ISOLATED_ROOT": str(root),
           "LLMP_COMMUNITY_PROFILE_PROBE": "1"}
    for leaf, key in zip(("data", "home", "tmp", "config", "cache"),
                         ("XDG_DATA_HOME", "HOME", "TMPDIR", "XDG_CONFIG_HOME", "XDG_CACHE_HOME")):
        path = root / leaf
        path.mkdir(mode=0o700)
        env[key] = str(path)
    for key in ("GTAIV_SAVE_SYNC", "GTAIV_ACHIEVEMENTS", "GTAIV_STEAM_ACHIEVEMENTS",
                "GTAIV_TRAINER", "GTAIV_CONTINUE", "GTAIV_SKIP_INTRO", "GTAIV_MODS"):
        env[key] = "0"
    return env


def run(binary, tokens, join, post, exact, pose, closed):
    """Use existing actual Node Entry callback, Go LCT1 and TLS test helpers.
    This replaces the ordinary Go fixture scenarios only when explicitly selected.
    """
    binary = Path(binary).resolve(strict=True)
    if not binary.is_file() or not os.access(binary, os.X_OK):
        raise ValueError("Provide the compiled no-game fixture executable")
    with tempfile.TemporaryDirectory() as temporary:
        root = Path(temporary).resolve()
        story = root / "story"
        story.mkdir(mode=0o700)
        canary = story / "fake-campaign-save"
        canary.write_bytes(b"untouched")
        category = root / "community-sessions"
        category.mkdir(mode=0o700)

        @contextlib.contextmanager
        def child_session(mode):
            env = profile_environment(category)
            if mode == "bad-profile":
                env["HOME"] = str(story)
            with contextlib.ExitStack() as stack:
                # socketpair() endpoints are non-inheritable by default. Only
                # the child end is explicitly inherited by this direct child.
                launcher, native = socket.socketpair()
                stack.enter_context(launcher)
                stack.enter_context(native)
                launcher.settimeout(4)
                parent_pid = os.getpid() + (1 if mode == "wrong-parent" else 0)
                p = subprocess.Popen([str(binary), str(native.fileno()), str(parent_pid), mode],
                                     env=env, cwd=str(root), pass_fds=(native.fileno(),))
                native.close()
                try:
                    yield launcher
                    assert p.wait(timeout=4) == 0, f"Native fixture failed: {mode}"
                finally:
                    launcher.close()
                    if p.poll() is None:
                        p.kill()
                        p.wait(timeout=4)

        # No service admission or IPC greeting when local profile/launcher
        # validation fails. A child rejection cannot authorize any P.
        for mode in ("bad-profile", "wrong-parent"):
            with child_session(mode) as local:
                assert local.recv(1) == b"", mode

        # Actual second TLS-authenticated peer emits a position that must
        # traverse Go S -> launcher-owned socketpair -> native mailbox.
        witness, witness_slot, _ = join(tokens[0])
        witness.sendall(pose(1, 7))
        assert exact(witness, 2) == b"S\0"
        cases = ("normal", "cancel", "suspend", "revoked")
        for token, mode in zip(tokens[1:], cases):
            remote, _, _ = join(token)
            try:
                with child_session(mode) as local:
                    # Only the launcher has successfully redeemed a ticket.
                    local.sendall(b"CIP1")
                    packet = exact(local, 13)
                    assert packet[:1] == b"P"
                    coords = struct.unpack("!fff", packet[1:])
                    assert coords == (1., 2., 3.) and all(math.isfinite(x) and abs(x) <= 100000 for x in coords)
                    if mode == "normal":
                        # Refresh the witness just before forwarding the child's
                        # first P: slow fixture startup cannot make it stale.
                        witness.sendall(pose(2,7))
                        assert exact(witness,2) == b"S\0"
                    if mode in ("normal", "revoked"):
                        # Local IPC P has no sequence, account or opaque binding.
                        # The launcher owns the actual LCT1 monotonic sequence.
                        remote.sendall(b"P" + struct.pack("!I", 1) + packet[1:])
                        head = exact(remote, 2)
                        assert head[:1] == b"S" and head[1] <= 3
                        tail = exact(remote, 17 * head[1])
                        seen = set()
                        for i in range(head[1]):
                            slot, sequence, x, y, z = struct.unpack("!BIfff",tail[i*17:(i+1)*17])
                            assert slot <= 3 and slot not in seen and sequence > 0
                            assert all(math.isfinite(v) and abs(v)<=100000 for v in (x,y,z))
                            seen.add(slot)
                        if mode == "normal":
                            assert head == b"S\1" and tail == bytes([witness_slot]) + pose(2,7)[1:]
                            local.sendall(head + tail)
                        else:
                            # Revoke the real launcher account after receiving
                            # S but BEFORE delivering it to the native process.
                            post("logout", {}, token)
                            local.shutdown(socket.SHUT_RDWR)
                    # In cancel/suspend, intentionally withhold S. Native
                    # worker must drain within its bound and close, not retry.
                    if mode != "revoked":
                        assert local.recv(1) == b"", mode
                if mode != "revoked":
                    closed(remote, b"Q")
            finally:
                remote.close()
        witness.close()
        # Extra structural negative vector uses the same CIP1 frame. No real
        # account is needed: the synthetic test launcher deliberately injects
        # a malformed duplicate-slot S to demonstrate terminal validation.
        with child_session("malformed") as local:
            local.sendall(b"CIP1")
            assert exact(local,13)[:1] == b"P"
            row = struct.pack("!BIfff", 1, 1, 7, 2, 3)
            local.sendall(b"S\2" + row + row)
            assert local.recv(1) == b""
        assert canary.read_bytes() == b"untouched"
    print("MAC MAILBOX IPC PASS: ACTUAL ENTRY/TLS witness -> launcher socketpair -> native mailbox; "
          "launcher logout, bounded cancellation, unsafe frame suspension, malformed S, profile/PID refusal")
