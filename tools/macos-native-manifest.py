#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Deterministic local source fingerprint; not an authenticity certificate."""
from pathlib import Path
import hashlib
import re
import stat
import sys

TOOLS = ("tools/macos-native-manifest.py", "tools/build-native-mac.sh", "tools/macos-coremath-cache.py",
         "tools/install-native-mac.sh", "tools/fetch-mac-runtime.sh", "tools/patch_liberty_pro_max.py",
         "tools/patch_trainer_permissions.py", "tools/patch_mac_draw_guard.py",
         "tools/patch_macos_save_audit.py", "tools/verify_upstream.py", "tools/grandcoop_export.py",
         "tools/upstream-lock.json", "VERSION")
REQUIRED = """llmp_chat.h llmp_community_frame.h llmp_community_frame.inc
llmp_community_mailbox_pump.h llmp_community_scene_effect.h llmp_community_profile.h llmp_draw_guard.h
llmp_entity_pool.h llmp_traffic_passengers.h llmp_host_world.h llmp_host_car.h
llmp_local_driver.h llmp_menu.h llmp_minigames.h llmp_native_frame.inc
llmp_native_net.h llmp_online_menu.h llmp_save_path_audit.h llmp_social.h
llmp_trainer_policy.h llmp_trainer_ui.h llmp_zombie.h""".split()

# Compiled into the engine as well, at any depth.
PORT = ("game-client/grandcoop", "third_party/grandcoopiv")


def port_files(root):
    names = []
    for folder in PORT:
        found = [p for p in (Path(root) / folder).rglob("*") if p.is_symlink() or not p.is_dir()]
        if not found:
            raise ValueError(f"Required ported source is missing: {folder}")
        names += [p.relative_to(root).as_posix() for p in found]
    return names


def regular(root, name):
    path = root / name
    for part in path.parents:
        if part == root:
            break
        if part.is_symlink():
            raise ValueError(f"Linked source directory: {name}")
    status = path.lstat()
    if not stat.S_ISREG(status.st_mode) or status.st_size > 4 * 1024 * 1024:
        raise ValueError(f"Unsafe manifest input: {name}")
    data = path.read_bytes()
    if len(data) != status.st_size:
        raise ValueError(f"Source changed while reading: {name}")
    return data


def manifest(root):
    root = Path(root).resolve(strict=True)
    adapter = root / "game-adapters/liberty-pro-max"
    if not adapter.is_dir() or adapter.is_symlink() or adapter.parent.is_symlink():
        raise ValueError("Unsafe Mac adapter directory")
    entries = list(adapter.iterdir())
    if not set(REQUIRED).issubset({p.name for p in entries}):
        raise ValueError("Required Mac adapter source is missing")
    files = list(TOOLS) + port_files(root)
    for path in entries:
        if path.suffix not in (".h", ".inc") or not path.name.startswith("llmp_"):
            raise ValueError(f"Unexpected Mac adapter entry: {path.name}")
        files.append(path.relative_to(root).as_posix())
    contents = {name: regular(root, name) for name in sorted(files)}
    version = contents["VERSION"].decode("ascii").splitlines()
    if (len(version) != 3 or not re.fullmatch(r"LibertyLink=[0-9]+\.[0-9]+\.[0-9]+", version[0])
            or version[1] != "Protocol=LLN3"
            or not re.fullmatch(r"AdapterRevision=[A-Za-z0-9._-]{1,80}", version[2])):
        raise ValueError("Invalid native VERSION")
    digest = hashlib.sha256(b"LibertyLink Mac source manifest v1\0")
    for name, data in contents.items():
        digest.update(name.encode("ascii") + b"\0" + hashlib.sha256(data).digest())
    return "\n".join([*version, "MacAdapterSHA256=" + digest.hexdigest()]) + "\n"


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: macos-native-manifest.py <project root>")
    try:
        sys.stdout.write(manifest(sys.argv[1]))
    except (OSError, ValueError) as exc:
        raise SystemExit(str(exc))
