#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Offline, explicit-input summary of four exact LAN QA log formats.
No external access, raw output, identifier, time stamp, path, or automatic scan.
"""
import argparse
import json
import os
import re
import stat
import sys

MAX_BYTES = 32 * 1024 * 1024
MAX_LINE = 4096
NUM = r"[0-9]{1,20}"
CUTS = ("idle", "sent", "pool refused", "entity unreadable", "pool changed",
        "not sent", "no relay status", "unknown")
POOLS = ("none", "memory unreadable", "pool not created", "implausible header",
         "used counter differs from live slots", "invalid slot generation",
         "game rejects an enumerated handle", "known entity absent from pool",
         "no independent witness yet", "pool changed during read", "unknown")
# Convert source spellings into finite diagnostic codes. The source phrase
# 'entities not on screen' describes native readback, not visual proof.
BLOCKS = {"not a free-roam guest": "not_free_roam_guest",
          "guest not freely playing": "guest_busy", "guest wanted": "guest_wanted",
          "host silent": "host_silent", "no whole host scene": "no_current_scene",
          "host left entities out": "host_omitted", "host scene too small or too far": "region_gap",
          "entities not on screen": "native_readback_missing",
          "car occupants not confirmed": "seats_unconfirmed"}

def alternatives(values):
    return "(?:" + "|".join(re.escape(v) for v in values) + ")"

def number(name):
    return "(?P<" + name + ">" + NUM + ")"

CUT = alternatives(CUTS)
POOL = alternatives(POOLS)
# WarnF on Mac starts with 'warning: '; Windows spdlog has bracketed metadata.
# Strip bounded prefixes only, never retain or return their contents.
PREFIX = re.compile(r"^(?:warning: |(?:\[[^\]\r\n]{1,128}\] ?){1,4})?")
WORLD = re.compile(r"LLMP shared world: (?P<detail>[^\[\r\n]{1,95}) \[cut (?P<cut>" + CUT + r"), sent " + number("peds") + r"\+" + number("cars") + r", readback " + number("applied") + r"/" + number("offered") + r", drivers " + number("drivers") + r" passengers " + number("passengers") + r"\]")
HOST_ACK = re.compile(r"HOST / relay ack, " + number("peds") + r" peds, " + number("cars") + r" cars")
HOST_WAIT = re.compile(r"HOST / not confirmed \((?P<cut>" + CUT + r")\)")
GUEST_CURRENT = re.compile(r"GUEST / readback " + number("applied") + r"/" + number("offered") + r"(?P<partial> partial)?; density (?P<density>request|no req)")
HOST_CUT = re.compile(r"LLMP: host world cut (?P<cut>" + CUT + r") \(pool (?P<pool>" + POOL + r")\); live peds=" + number("live_peds") + r" vehicles=" + number("live_cars") + r"; attempted peds=" + number("attempted_peds") + r" vehicles=" + number("attempted_cars") + r" radius=" + number("radius_m") + r"; sent seq=" + NUM + r" relay committed=" + NUM + r" confirmed=(?P<confirmed>0|1|false|true); left pool=" + NUM + r" withdrawn=" + NUM + r" renewed=" + NUM + r"; guest receipts=" + number("receipt_count") + r"; passes=" + number("passes") + r" joined=" + NUM + r" left=" + NUM + r" outside contract=" + number("omitted") + r" \(people " + number("outside_peds") + r", vehicles " + number("outside_cars") + r"\)")
# Sequence/cut numbers, example model and position are intentionally uncaptured.
RECEIPT = re.compile(r"LLMP: guest verified " + number("applied") + r" of " + number("eligible") + r" eligible host records \(cut " + NUM + r"\)")
MIRROR = re.compile(r"LLMP mirror rehearsal: ready " + number("ready_percent") + r"% of " + number("sampled_frames") + r" sampled frames, longest gap " + number("gap_ms") + r" ms(?:; mostly: (?P<block>" + alternatives(BLOCKS) + r")(?: \(" + number("block_count") + r"\))?(?:; e\.g\. (?:person|vehicle) model " + NUM + r" at -?" + NUM + r" m)?)?(?:; prior incomplete windows discarded: " + number("discarded_windows") + r", longest unobserved span " + number("unknown_ms") + r" ms)?")
MARKERS = ("LLMP shared world:", "LLMP: host world cut ", "LLMP: guest verified ", "LLMP mirror rehearsal:")
FIXED_WORLD = {"OFF in the launcher": "off", "Waiting for the game and a session": "waiting",
               "Host not known yet": "host_unknown", "GUEST / no host world received yet": "no_host_world",
               "GUEST / held cut, current unverified": "held_unverified"}

def integers(match, *names):
    result = {name: int(match[name]) for name in names if match[name] is not None}
    if any(v > 2**64 - 1 for v in result.values()):
        raise ValueError("out of bounds")
    return result

def parse_world(m):
    vals = integers(m, "peds", "cars", "applied", "offered", "drivers", "passengers")
    if vals["applied"] > vals["offered"]:
        return None
    detail = m["detail"]
    if detail in FIXED_WORLD:
        state = FIXED_WORLD[detail]
        # Suppress stale replica counts on non-current/unknown states.
        return {"state": state}
    inner = HOST_ACK.fullmatch(detail)
    if inner:
        n = integers(inner, "peds", "cars")
        if any(n[k] != vals[k] for k in n):
            return None
        return {"state": "host_relay_ack", "sent_peds": n["peds"], "sent_cars": n["cars"]}
    inner = HOST_WAIT.fullmatch(detail)
    if inner:
        return {"state": "host_unconfirmed", "cut_status": m["cut"]} if inner["cut"] == m["cut"] else None
    inner = GUEST_CURRENT.fullmatch(detail)
    if inner:
        n = integers(inner, "applied", "offered")
        if any(n[k] != vals[k] for k in n) or (n["applied"] < n["offered"] and not inner["partial"]):
            return None
        return {"state": "guest_current_partial" if inner["partial"] else "guest_current_readback",
                **n, "driver_replica_count": vals["drivers"], "passenger_replica_count": vals["passengers"],
                "density_request": inner["density"] == "request"}
    return None

def parse_payload(payload):
    """Return only finite code + typed count fields; malformed data is ignored."""
    try:
        if (m := WORLD.fullmatch(payload)):
            record = parse_world(m)
            return ("shared_world", record) if record is not None else None
        if (m := HOST_CUT.fullmatch(payload)):
            n = integers(m, "live_peds", "live_cars", "attempted_peds", "attempted_cars", "radius_m", "receipt_count", "passes", "omitted", "outside_peds", "outside_cars")
            return "host_cut", {"cut_status": m["cut"], "pool_status": m["pool"], "relay_confirmed": m["confirmed"] in ("1", "true"), **n}
        if (m := RECEIPT.fullmatch(payload)):
            n = integers(m, "applied", "eligible")
            return ("guest_receipt", n) if n["applied"] <= n["eligible"] else None
        if (m := MIRROR.fullmatch(payload)):
            n = integers(m, "ready_percent", "sampled_frames", "gap_ms", "block_count", "discarded_windows", "unknown_ms")
            if not n["sampled_frames"] or n["ready_percent"] > 100 or (n["ready_percent"] == 100 and m["block"]):
                return None
            n.update(block=BLOCKS.get(m["block"], "none_reported"),
                     discarded_windows=n.get("discarded_windows", 0), unknown_ms=n.get("unknown_ms", 0))
            return "mirror_rehearsal", n
    except ValueError:
        pass
    return None


def read_summary(path):
    # Explicit regular files only; no directory traversal, stdin, globbing,
    # automatic discovery, symlinks or special files. No output filenames.
    fd = os.open(path, os.O_RDONLY | getattr(os, "O_BINARY", 0) | getattr(os, "O_NONBLOCK", 0) | getattr(os, "O_NOFOLLOW", 0))
    with os.fdopen(fd, "rb") as stream:
        info = os.fstat(stream.fileno())
        if not stat.S_ISREG(info.st_mode) or info.st_size > MAX_BYTES:
            raise ValueError("unsupported file")
        counts = {k: 0 for k in ("shared_world", "host_cut", "guest_receipt", "mirror_rehearsal")}
        latest = {}
        invalid = 0
        total = 0
        while (raw := stream.readline(MAX_LINE + 1)):
            total += len(raw)
            if total > MAX_BYTES:
                raise ValueError("input limit")
            if len(raw) > MAX_LINE:
                # Discard the whole oversized line; do not treat its tail as
                # a separate record. Bound each read even for growing input.
                while not raw.endswith(b"\n"):
                    raw = stream.readline(MAX_LINE + 1)
                    total += len(raw)
                    if total > MAX_BYTES:
                        raise ValueError("input limit")
                    if not raw:
                        break
                continue
            try:
                line = raw.rstrip(b"\r\n").decode("ascii")
            except UnicodeDecodeError:
                continue
            payload = line[PREFIX.match(line).end():]
            if not payload.startswith(MARKERS):
                continue
            pair = parse_payload(payload)
            if pair is None:
                invalid += 1
                continue
            key, record = pair
            counts[key] += 1
            latest[key] = record
        return {"record_counts": counts, "latest": latest, "invalid_recognized_lines": invalid}


def summarize(host, guest):
    report = {"schema": "libertylink-lan-qa-summary/1", "host_input": host, "guest_input": guest,
              "verdict": "rendered_world_unverified", "evidence": "insufficient_for_gameplay_acceptance"}
    steps = []
    h = (host or {}).get("latest", {})
    g = (guest or {}).get("latest", {})
    hs, gs = h.get("shared_world", {}).get("state"), g.get("shared_world", {}).get("state")
    hc, gm = h.get("host_cut", {}), g.get("mirror_rehearsal", {})
    if hs not in ("host_relay_ack", "host_unconfirmed") or gs not in ("guest_current_partial", "guest_current_readback", "held_unverified", "no_host_world"):
        steps.append("Chybí nebo nesouhlasí poslední role: ověřte párovou relaci a zopakujte oba lokální záznamy.")
    if not hc or hs != "host_relay_ack" or not hc.get("relay_confirmed"):
        steps.append("Hostitel: zkontrolujte LLN3 a řádek F10 Sdílený svět; zatím není doloženo potvrzení relay.")
    if hc.get("omitted", 0):
        steps.append("Hostitel vynechal záznamy; nejde o úplný svět. Zůstaňte blízko, venku a mimo misi.")
    if gs != "guest_current_readback":
        steps.append("Hostující hráč: ověřte aktuální řez a částečný readback; připojení ani držený řez nestačí.")
    if not gm:
        steps.append("Chybí souvislé pětisekundové diagnostické okno; zopakujte krátký klidný test ve dvou.")
    elif gm.get("block") == "seats_unconfirmed":
        steps.append("Neověřená sedadla: zdokumentujte řidiče a spolujezdce na obou obrazovkách.")
    elif gm.get("block") != "none_reported":
        steps.append("Převládá diagnostická mezera; zkontrolujte uvedený typ na obou obrazovkách.")
    if gm.get("discarded_windows", 0) or gm.get("unknown_ms", 0) or gm.get("gap_ms", 0):
        steps.append("Zaznamenány přerušené nebo neověřené úseky; nevyvozujte z procent stabilitu.")
    steps.append("Ověřte stejné NPC, auta, řidiče, spolujezdce a pohyb na obou obrazovkách; samotný 100% readback ani vzorek neprokazuje vykreslení nebo stejný svět. Nezapínejte další experimentální příznaky.")
    report["next_qa_steps_cs"] = steps
    report["limits_cs"] = "Poslední validní řádky každého typu mohou patřit různým relacím; bez časů a identifikátorů je nelze přesně spárovat. Čísla řidičů/spolujezdců nejsou důkaz obsazení sedadel."
    return report


class QuietParser(argparse.ArgumentParser):
    def error(self, message):
        # Never echo supplied paths/unknown arguments in error diagnostics.
        self.exit(2, "Neplatné argumenty. Použij --help.\n")


def main(argv=None):
    parser = QuietParser(prog="summarize_lan_qa", description="Lokální souhrn výslovně zadaných textových logů LAN QA (bez odesílání).")
    parser.add_argument("--host-log", metavar="FILE")
    parser.add_argument("--guest-log", metavar="FILE")
    args = parser.parse_args(argv)
    if args.host_log is None and args.guest_log is None:
        parser.error("explicit file required")
    try:
        # Windows does not provide O_NOFOLLOW. Reject a symlink explicitly
        # before open on both systems; fstat checks that the result is regular.
        def one(path):
            if path is None:
                return None
            if os.path.islink(path):
                raise ValueError("symlink")
            return read_summary(path)
        result = summarize(one(args.host_log), one(args.guest_log))
    except (OSError, ValueError):
        print("Vstup se nepodařilo bezpečně přečíst. Vyber běžný textový soubor do 32 MiB.", file=sys.stderr)
        return 2
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
