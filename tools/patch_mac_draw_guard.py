#!/usr/bin/env python3
"""Pin and narrowly harden the Mac native CRT draw-copy callsite."""
import hashlib
from pathlib import Path

CRT_SHA256 = '30d147ef2792ff937023054ec8c9e08cffeba61f23df8ecdadc450a646085adb'

def transform(source: bytes) -> str:
    if hashlib.sha256(source).hexdigest() != CRT_SHA256:
        raise ValueError('Unsupported Mac CRT source: draw-copy guard requires exact pinned crt_math.cpp')
    s=source.decode('utf-8')
    anchor='#include "runtime/lifted.h"'
    if s.count(anchor)!=1:
        raise ValueError('Missing Mac CRT include anchor')
    s=s.replace(anchor,'#include <atomic>\n#include "llmp_draw_guard.h"\n'+anchor,1)
    original='  if (n) std::memmove(GPtr(dst), GPtr(src), n);'
    guarded='''  // Only 00863286's direct draw-record copy (return 0086328B), not arbitrary memmove.
  // Match the audited 0x370 render record and a NULL *source*; do not hide invalid destinations.
  static const bool lan = [] {
    const char* host = std::getenv("LLMP_NATIVE_HOST"); return host && *host;
  }();
  if (n == llmp_draw_guard::record_size && !src && g_proc &&
      llmp_draw_guard::substitute(lan, Rd32(c.esp), dst, src, n, g_proc->mem.size(),
          [](uint64_t page) {
            return g_proc->mem.IsCommitted(page) &&
                (static_cast<unsigned>(g_proc->mem.QueryProt(page)) & static_cast<unsigned>(Prot::W));
          })) {
    std::memset(GPtr(dst), 0, n);
    static std::atomic_flag reported = ATOMIC_FLAG_INIT;
    if (!reported.test_and_set(std::memory_order_relaxed))
      std::fprintf(stderr, "LLMP: Mac draw-copy guard substituted missing render data (0x370)\\n");
  } else if (n) std::memmove(GPtr(dst), GPtr(src), n);'''
    if s.count(original)!=1:
        raise ValueError('Missing Mac CRT memmove anchor')
    return s.replace(original, guarded, 1)
