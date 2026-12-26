#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Local-only PE32 import inventory for the Windows trainer input audit.

No game execution, injection, hooks, file modification, credentials, key events,
coordinates or network. A static import is NOT evidence of live API use or
exclusive gameplay input ownership.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct

MAX_FILE = 128 * 1024 * 1024
MAX_DESCRIPTORS = 1024
MAX_THUNKS = 16384
MAX_STRING = 256

# Report only these fixed names, never arbitrary imports or strings from a game.
APIS = {
    "user32.dll": {
        "getrawinputdata", "getrawinputbuffer", "registerrawinputdevices",
        "getregisteredrawinputdevices", "defrawinputproc", "getasynckeystate",
        "getkeystate", "getkeyboardstate", "getcursorpos", "setcursorpos",
        "clipcursor", "setcapture", "releasecapture", "getcapture",
        "getmessagea", "getmessagew", "peekmessagea", "peekmessagew",
        "dispatchmessagea", "dispatchmessagew", "setwindowlonga",
        "setwindowlongw", "setwindowlongptra", "setwindowlongptrw",
    },
    "dinput8.dll": {"directinput8create"},
    "dinput.dll": {"directinputcreatea", "directinputcreatew", "directinputcreateex"},
    "winmm.dll": {"joygetpos", "joygetposex"},
    "kernel32.dll": {"getprocaddress", "loadlibrarya", "loadlibraryw", "loadlibraryexa", "loadlibraryexw"},
    "kernelbase.dll": {"getprocaddress", "loadlibrarya", "loadlibraryw", "loadlibraryexa", "loadlibraryexw"},
}
for suffix in ("1_1", "1_2", "1_3", "1_4", "9_1_0"):
    APIS[f"xinput{suffix}.dll"] = {"xinputgetstate", "xinputgetkeystroke"}

class InvalidPE(ValueError):
    pass

class PE32:
    def __init__(self, data: bytes):
        if not 64 <= len(data) <= MAX_FILE or data[:2] != b"MZ":
            raise InvalidPE("not a supported bounded PE file")
        self.data = data
        pe = self.u32(0x3c)
        if pe < 64 or pe + 24 > len(data) or data[pe:pe+4] != b"PE\0\0":
            raise InvalidPE("invalid PE signature")
        machine, count, _, _, _, opt_size, _ = self.unpack("<HHIIIHH", pe+4)
        opt = pe+24
        if machine != 0x14c or not 1 <= count <= 96 or opt_size < 96 or opt+opt_size > len(data) or self.u16(opt) != 0x10b:
            raise InvalidPE("requires an x86 PE32 image")
        self.image_base = self.u32(opt+28)
        self.headers = self.u32(opt+60)
        if not opt+opt_size <= self.headers <= len(data):
            raise InvalidPE("invalid PE header size")
        n = self.u32(opt+92)
        if n > 16 or 96+8*n > opt_size:
            raise InvalidPE("invalid data directory table")
        self.dirs = [self.unpack("<II", opt+96+8*i) for i in range(n)]
        self.sections = []
        for i in range(count):
            off = opt+opt_size+40*i
            if off+40 > self.headers:
                raise InvalidPE("section table outside headers")
            virtual_size, rva, raw_size, raw = self.unpack("<IIII", off+8)
            if raw_size:
                if raw < self.headers or raw+raw_size > len(data) or rva < self.headers or rva+max(raw_size, virtual_size) > 0x100000000:
                    raise InvalidPE("section outside file/image")
                self.sections.append((rva, raw_size, raw))
        for i,(rva,size,raw) in enumerate(self.sections):
            for other,other_size,other_raw in self.sections[:i]:
                if max(rva,other)<min(rva+size,other+other_size) or max(raw,other_raw)<min(raw+size,other_raw+other_size):
                    raise InvalidPE("overlapping raw sections")

    def unpack(self, fmt, off):
        size = struct.calcsize(fmt)
        if off < 0 or off + size > len(self.data):
            raise InvalidPE("truncated PE structure")
        return struct.unpack_from(fmt, self.data, off)

    def u16(self, off):
        return self.unpack("<H", off)[0]

    def u32(self, off):
        return self.unpack("<I", off)[0]

    def span(self, rva, size):
        if not 0 <= rva < 0x100000000 or size < 0 or rva+size > 0x100000000:
            raise InvalidPE("invalid RVA")
        if rva < self.headers and rva+size <= self.headers:
            return rva, self.headers-rva
        for base,length,raw in self.sections:
            if base <= rva < base+length and rva+size <= base+length:
                return raw+rva-base, base+length-rva
        raise InvalidPE("RVA outside file-backed image")

    def string(self, rva):
        off, avail = self.span(rva, 1)
        stop = self.data.find(b"\0", off, off+min(avail, MAX_STRING))
        if stop == -1 or stop == off:
            raise InvalidPE("unterminated or empty import name")
        try:
            name = self.data[off:stop].decode("ascii")
        except UnicodeDecodeError as err:
            raise InvalidPE("invalid import name") from err
        if any(ord(c)<32 or ord(c)>126 for c in name):
            raise InvalidPE("invalid import name")
        return name.lower()

    def to_rva(self, value, is_rva):
        if is_rva:
            return value
        if value < self.image_base:
            raise InvalidPE("invalid delay-import virtual address")
        return value-self.image_base

    def imports(self, index, stride, delay=False):
        if index >= len(self.dirs):
            return set(), set()
        base,size = self.dirs[index]
        if base == 0 and size == 0:
            return set(), set()
        if not base or size < stride or size//stride > MAX_DESCRIPTORS:
            raise InvalidPE("invalid import descriptor directory")
        self.span(base, size)
        modules, matches = set(), set()
        for i in range(size//stride):
            off,_ = self.span(base+i*stride, stride)
            vals = self.unpack("<" + "I"*(stride//4),off)
            if not any(vals):
                return modules,matches
            if delay:
                attr,name,_,iat,intable,_,_,_ = vals
                if attr not in (0,1):
                    raise InvalidPE("unknown delay-import attributes")
                conv = lambda v:self.to_rva(v, bool(attr))
                name, thunk = conv(name), conv(intable or iat)
            else:
                original,_,_,name,iat = vals
                thunk=original or iat
            if not name or not thunk:
                raise InvalidPE("missing import name or lookup table")
            dll=self.string(name)
            if dll not in APIS:
                continue
            modules.add(dll)
            for j in range(MAX_THUNKS):
                toff,_ = self.span(thunk+4*j,4)
                item=self.u32(toff)
                if not item:
                    break
                if item & 0x80000000:
                    continue  # Ordinal imports are not guessed.
                name_rva=conv(item) if delay else item
                self.span(name_rva,3)
                sym=self.string(name_rva+2)
                if sym in APIS[dll]:
                    matches.add(dll+"!"+sym)
            else:
                raise InvalidPE("unterminated bounded import lookup table")
        raise InvalidPE("unterminated import descriptor directory")

    def report(self):
        modules,direct=self.imports(1,20)
        delayed_modules,delayed=self.imports(13,32,True)
        return {
            "format":"PE32-x86",
            "static_import_modules":sorted(modules),
            "static_input_api_imports":sorted(direct),
            "delay_import_modules":sorted(delayed_modules),
            "delay_input_api_imports":sorted(delayed),
            "actual_gameplay_input_verified":False,
            "exclusive_capture_verified":False,
            "notes":"Allowlisted static imports only. API absence or ordinal/dynamic loading is inconclusive; no gameplay or pointer ownership proof.",
        }

def scan(data):
    return PE32(data).report()

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("game_executable",type=Path,help="owner-approved local x86 PE32 game executable; never uploaded")
    args=ap.parse_args()
    try:
        with args.game_executable.open("rb") as f:
            data=f.read(MAX_FILE+1)
        print(json.dumps(scan(data),indent=2,sort_keys=True))
    except (OSError, InvalidPE):
        # Never output private computer paths or arbitrary strings from the file.
        ap.exit(2,"Input audit unavailable: unreadable or unsupported PE32 import layout. No file was modified.\n")

if __name__ == "__main__":
    main()
