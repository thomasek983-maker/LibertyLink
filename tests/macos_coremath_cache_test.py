#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Deterministic source-only tests; no real user cache, game, network or saves."""
from pathlib import Path
import importlib.util
import os
import subprocess
import tempfile
from unittest.mock import patch

helper = Path(__file__).resolve().parents[1] / 'tools/macos-coremath-cache.py'
spec = importlib.util.spec_from_file_location('cache', helper)
cache = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cache)

def git(source, *args):
    return subprocess.check_output(['git', '-C', str(source), *args], env=dict(os.environ, GIT_AUTHOR_NAME='Fixture', GIT_AUTHOR_EMAIL='fixture@example.invalid', GIT_COMMITTER_NAME='Fixture', GIT_COMMITTER_EMAIL='fixture@example.invalid')).decode().strip()

def reject(fn):
    try: fn()
    except (ValueError, OSError): return
    raise AssertionError('Expected refusal')

with tempfile.TemporaryDirectory() as work:
    work = Path(work).resolve()
    home = work / 'home'
    builds = home / 'Library/Application Support/LibertyLink/builds'
    source = builds / 'native.fixture/out/build/release/_deps/coremath-src'
    source.mkdir(parents=True)
    git(source,'init','-q')
    (source/'src').mkdir()
    (source/'src/fixture.c').write_text('int fixture(void){return 1;}\n')
    (source/'LICENSE').write_text('fixture license\n')
    git(source,'add','.')
    git(source,'commit','-qm','fixture')
    pin=git(source,'rev-parse','HEAD');tree=git(source,'rev-parse','HEAD^{tree}')
    entries=cache.exact_files(source,pin,tree)
    assert len(entries)==2
    assert list(cache.candidates(home,work/'other'))==[source]
    reject(lambda:cache.exact_files(source,'0'*40,tree))
    reject(lambda:cache.exact_files(source,pin,'0'*40))
    link=builds/'native.link';link.symlink_to(builds/'native.fixture',target_is_directory=True)
    assert list(cache.candidates(home,work/'other'))==[source]
    assert list(cache.candidates(home,builds/'native.fixture'))==[]
    (source/'untracked').write_text('dirty')
    reject(lambda:cache.exact_files(source,pin,tree));(source/'untracked').unlink()
    (source/'src/fixture.c').write_text('changed')
    reject(lambda:cache.exact_files(source,pin,tree));git(source,'checkout','--','src/fixture.c')
    target=work/'destination';target.mkdir();cache.materialize(source,target,entries,pin)
    assert (target/'src/fixture.c').read_bytes()==(source/'src/fixture.c').read_bytes()
    assert (target/'LICENSE').read_bytes()==(source/'LICENSE').read_bytes()
    assert not (target/'.git').exists()
    reject(lambda:cache.materialize(source,target,entries,pin))
    target2=work/'bad';target2.mkdir()
    broken=dict(entries);oid,size,mode=broken['src/fixture.c'];broken['src/fixture.c']=('0'*40,size,mode)
    reject(lambda:cache.materialize(source,target2,broken,pin))
    # The installer refuses low-space before any archive copy or download.
    with patch.object(cache.shutil,'disk_usage',return_value=type('Disk',(),{'free':cache.MIN_FREE-1})()):
        reject(lambda:cache.check_space(work))
    with patch.object(cache.shutil,'disk_usage',return_value=type('Disk',(),{'free':cache.MIN_FREE})()):
        cache.check_space(work)
    assert list(cache.candidates(work/'missing-home',work/'other'))==[]
    assert git(source,'status','--porcelain')==''
print('CORE-MATH synthetic cache exact pin/tree, archive blob validation, dirty/link/low-space refusal PASS')
