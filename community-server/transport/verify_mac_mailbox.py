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
import time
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
                launcher.settimeout(10)
                parent_pid = os.getpid() + (1 if mode == "wrong-parent" else 0)
                p = subprocess.Popen([str(binary), str(native.fileno()), str(parent_pid), mode],
                                     env=env, cwd=str(root), pass_fds=(native.fileno(),))
                native.close()
                try:
                    try:
                        yield launcher
                    except (TimeoutError, EOFError) as error:
                        # Make the failure class visible without exposing the profile or secrets.
                        raise AssertionError(f"Native fixture {mode} did not complete IPC, exit={p.poll()}") from error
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
                        # Synthetic frames no longer rely on scheduler sleeps;
                        # observe the relay's actual 100 ms sender pacing explicitly.
                        time.sleep(.13)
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
        # Synthetic negative IPC test: no explicit suspend or revoke, simply
        # stop game-frame callbacks while the response is withheld.
        with child_session("stalled") as local:
            local.sendall(b"CIP1")
            assert exact(local,13)[:1] == b"P"
            assert local.recv(1) == b"", "stalled heartbeat must close IPC"
        assert canary.read_bytes() == b"untouched"
    print("MAC MAILBOX IPC PASS: ACTUAL ENTRY/TLS witness -> launcher socketpair -> native mailbox; "
          "launcher logout, bounded cancellation, unsafe frame suspension, stalled heartbeat, malformed S, profile/PID refusal")

def run_generation(binary, tokens, join_generation, post, exact, pose, closed):
    """Actual authenticated B/T sessions; a fresh child per CIP2 admission."""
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
                launcher, native = socket.socketpair()
                stack.enter_context(launcher)
                stack.enter_context(native)
                launcher.settimeout(10)
                parent_pid = os.getpid() + (1 if mode == "wrong-parent" else 0)
                p = subprocess.Popen([str(binary), str(native.fileno()), str(parent_pid), "gen-"+mode],
                                     env=env, cwd=str(root), pass_fds=(native.fileno(),))
                native.close()
                try:
                    try:
                        yield launcher
                    except (TimeoutError, EOFError) as error:
                        # Make the failure class visible without exposing the profile or secrets.
                        raise AssertionError(f"Native fixture {mode} did not complete IPC, exit={p.poll()}") from error
                    assert p.wait(timeout=4) == 0, f"Native generation fixture failed: {mode}"
                finally:
                    launcher.close()
                    if p.poll() is None:
                        p.kill()
                        p.wait(timeout=4)

        def native_position(local, own_key):
            assert len(own_key) == 24 and any(own_key[:16]) and int.from_bytes(own_key[16:], "big")
            local.sendall(b"CIP2" + own_key)
            packet = exact(local, 13)
            assert packet[:1] == b"P" and struct.unpack("!fff", packet[1:]) == (1., 2., 3.)
            return packet

        def get_snapshot(remote, n, payload):
            remote.sendall(b"P" + struct.pack("!I", n) + payload)
            head = exact(remote, 2)
            assert head[:1] == b"T" and head[1] <= 3
            tail = exact(remote, 40 * head[1])
            return head + tail

        for mode in ("bad-profile", "wrong-parent"):
            with child_session(mode) as local:
                assert local.recv(1) == b"", mode

        for malformed_greeting in (b"CIP1", b"CIP2" + bytes(24), b"CIP2" + b"e"*16 + bytes(8)):
            with child_session("bad-greeting") as local:
                local.sendall(malformed_greeting)
                assert local.recv(1) == b""

        # Both endpoints really redeem account tickets. Neither key is a
        # credential; the rotating binding and account bearer stay in Python.
        witness, first_witness, witness_binding = join_generation(tokens[0])
        remote, first_remote, remote_binding = join_generation(tokens[1])
        assert first_witness[:16] == first_remote[:16] and first_witness != first_remote
        with child_session("normal") as local:
            packet = native_position(local, first_remote)
            assert get_snapshot(witness, 1, pose(1,7)[5:]) == b"T\0"
            frame = get_snapshot(remote, 1, packet[1:])
            assert frame == b"T\1" + first_witness + pose(1,7)[1:]
            local.sendall(frame)
            assert local.recv(1) == b""

        # Reconnect rotates both server generation keys. The old native
        # socket is closed before a brand-new child is permitted to see T.
        # Both old observations must vanish, even though account IDs persist.
        replacement, second_remote, next_remote_binding = join_generation(tokens[1], remote_binding)
        assert second_remote[:16] == first_remote[:16] and second_remote != first_remote
        assert int.from_bytes(second_remote[16:], "big") > int.from_bytes(first_remote[16:], "big")
        assert next_remote_binding != remote_binding
        closed(remote)
        second, second_witness, next_witness_binding = join_generation(tokens[0], witness_binding)
        assert second_witness[:16] == first_witness[:16] and second_witness != first_witness
        assert next_witness_binding != witness_binding
        closed(witness)
        with child_session("normal") as local:
            packet = native_position(local, second_remote)
            assert get_snapshot(second, 1, pose(1,7)[5:]) == b"T\0"
            frame = get_snapshot(replacement, 1, packet[1:])
            assert frame == b"T\1" + second_witness + pose(1,7)[1:]
            assert first_witness not in frame and first_remote not in frame
            local.sendall(frame)
            assert local.recv(1) == b""
        closed(replacement, b"Q")
        closed(second, b"Q")

        for token, mode in zip(tokens[2:], ("cancel", "suspend", "revoked")):
            remote, self_key, _ = join_generation(token)
            try:
                with child_session(mode) as local:
                    packet = native_position(local, self_key)
                    if mode == "revoked":
                        assert get_snapshot(remote, 1, packet[1:]) == b"T\0"
                        post("logout", {}, token)
                        local.shutdown(socket.SHUT_RDWR)
                    else:
                        # Withheld response, bounded native cancellation.
                        assert local.recv(1) == b"", mode
                if mode != "revoked":
                    closed(remote, b"Q")
                else:
                    closed(remote)
            finally:
                remote.close()

        # Actual fresh TLS admission with a real T available, but no more
        # native frame callbacks. Never deliver the pending T after heartbeat
        # expiry. No explicit revoke/suspend is supplied to this child.
        stalled, stalled_key, _ = join_generation(tokens[0])
        try:
            with child_session("stalled") as local:
                packet = native_position(local, stalled_key)
                withheld = get_snapshot(stalled, 1, packet[1:])
                assert withheld[:1] == b"T"
                assert local.recv(1) == b"", "stalled heartbeat must close native IPC"
            closed(stalled, b"Q")
        finally:
            stalled.close()

        # Deliberately malformed fixture launcher frames; native must refuse
        # duplicates, self, another epoch, zero generation/sequence or S.
        self_key = b"e"*16 + struct.pack("!Q", 1)
        peer = b"e"*16 + struct.pack("!Q", (1<<40)+2)
        row = peer + pose(1,7)[1:]
        bad = (b"T\2"+row+row, b"T\1"+self_key+pose(1,7)[1:],
               b"T\1"+b"x"*16+peer[16:]+pose(1,7)[1:],
               b"T\1"+peer[:16]+bytes(8)+pose(1,7)[1:],
               b"T\1"+peer+pose(0,7)[1:], b"S\0")
        for frame in bad:
            with child_session("malformed") as local:
                native_position(local, self_key)
                local.sendall(frame)
                assert local.recv(1) == b""
        assert canary.read_bytes() == b"untouched"
    print("MAC CIP2 MAILBOX PASS: actual B/T TLS -> inherited IPC -> native; "
          "rotating reconnect, logout, cancellation, unsafe frame, stalled heartbeat, malformed keys and no downgrade")
