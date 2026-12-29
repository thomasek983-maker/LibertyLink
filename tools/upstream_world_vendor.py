#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Copy byte-identical pinned MIT world core and wire the native target only."""
from pathlib import Path
import hashlib,json,shutil
ROOT=Path(__file__).resolve().parents[1]
VENDOR=ROOT/'game-adapters/upstream/ivcoop'
PIN='06741b5e0c63e21d58bf7e876d3283e82753828d'
TREE='e3e84cbce23d1634b6fd6dfb3434efea19ea429d'
SOURCES=('src/features/world_sync/world_sync_service.cpp','src/features/vehicle_sync/vehicle_sync_service.cpp','src/net/snapshot_buffer.cpp')
ANCHORS={'windows':('iv-coop','target_include_directories(iv-coop PRIVATE src)'), 'macos':('gtaiv','  target_include_directories(gtaiv PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/generated")')}
def verify_vendor():
 p=json.loads((VENDOR/'PROVENANCE.json').read_text());files=p['files'];actual={str(x.relative_to(VENDOR)).replace('\\','/') for x in VENDOR.rglob('*') if x.is_file()}
 if p['commit']!=PIN or p['tree']!=TREE or p['license']!='MIT' or len(files)!=19 or actual!=set(files)|{'PROVENANCE.json'}:raise ValueError('Upstream world source manifest identity mismatch')
 for name,spec in files.items():
  path=VENDOR/name
  if path.is_symlink() or not path.is_file():raise ValueError('Upstream world file not regular: '+name)
  b=path.read_bytes()
  if len(b)!=spec['size'] or hashlib.sha256(b).hexdigest()!=spec['sha256']:raise ValueError('Upstream world source drift: '+name)
 return p

def transform_cmake(source,platform):
 target,anchor=ANCHORS[platform]
 if source.count(anchor)!=1 or 'LLMP_UPSTREAM_MIRROR_BUILD' in source:raise ValueError('Unknown/modified upstream world target '+platform)
 pad='  ' if platform=='macos' else ''
 paths='\n'.join(pad+'  src/llmp_upstream_vendor/'+p for p in SOURCES)
 extension=f'\n{pad}target_compile_definitions({target} PRIVATE LLMP_UPSTREAM_MIRROR_BUILD=1)\n{pad}target_include_directories({target} PRIVATE src/llmp_upstream_vendor/src)\n{pad}target_sources({target} PRIVATE\n{paths})'
 return source.replace(anchor,anchor+extension,1)

def install(repo,platform):
 verify_vendor();repo=Path(repo);dest=repo/'src/llmp_upstream_vendor';hdr=repo/'src/llmp_upstream_world_mirror.h';cmake=repo/'CMakeLists.txt'
 if dest.exists() or hdr.exists():raise ValueError('Upstream world adapter already present')
 cm=transform_cmake(cmake.read_text(),platform)
 shutil.copytree(VENDOR,dest);shutil.copyfile(ROOT/'game-adapters/liberty-pro-max/llmp_upstream_world_mirror.h',hdr);cmake.write_text(cm)
