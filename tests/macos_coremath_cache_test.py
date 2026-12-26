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
    # Bounded clean-up of one own build tree: intermediates go, results stay.
    tree=builds/'native.Ab12Cd34';release=tree/'out/build/release'
    for d in ('generated','out/build/release/lto-cache','out/build/release/CMakeFiles','out/build/release/x86recomp/CMakeFiles','out/build/release/Liberty Pro Max.app','out/build/release/_deps/coremath-src'):
        (tree/d).mkdir(parents=True);(tree/d/'f').write_text('x'*9000)
    (release/'x86recomp/librecomp.dylib').write_text('lib');(release/'gtaiv').symlink_to(source/'LICENSE')
    assert cache.prune(tree)>=4*8192
    assert not (tree/'generated').exists() and not (release/'lto-cache').exists() and not (release/'CMakeFiles').exists()
    assert (release/'x86recomp/librecomp.dylib').exists() and (release/'Liberty Pro Max.app/f').exists() and (release/'_deps/coremath-src/f').exists()
    assert (release/'gtaiv').is_symlink() and (source/'LICENSE').exists()
    reject(lambda:cache.prune(work));reject(lambda:cache.prune(home))
    # A refusing server falls through to the next one; the content decides.
    import contextlib,io
    subprocess.run(['git','-C',str(source),'config','uploadpack.allowAnySHA1InWant','true'],check=True)
    parent=work/'cache-parent';parent.mkdir()
    with contextlib.redirect_stderr(io.StringIO()) as said:
        bare=cache.obtain(parent,(str(work/'no-such-server'),str(source)),pin,tree=git(source,'rev-parse','HEAD^{tree}'))
        assert bare==parent/cache.CACHE_NAME and 'not available' in said.getvalue()
        assert len(cache.exact_files(bare,pin,git(source,'rev-parse','HEAD^{tree}')))==2
        other=work/'other-parent';other.mkdir()
        reject(lambda:cache.obtain(other,(str(source),),pin,'0'*40));assert not any(other.iterdir())
    # The installer refuses low-space before any archive copy or download.
    with patch.object(cache.shutil,'disk_usage',return_value=type('Disk',(),{'free':cache.MIN_FREE-1})()):
        reject(lambda:cache.check_space(work))
    with patch.object(cache.shutil,'disk_usage',return_value=type('Disk',(),{'free':cache.MIN_FREE})()):
        cache.check_space(work)
    assert list(cache.candidates(work/'missing-home',work/'other'))==[]
    assert git(source,'status','--porcelain')==''
    # All volume metadata is synthetic. No real /Volumes path or disk writes.
    import plistlib
    volumes = work / 'fixture-volumes'; volumes.mkdir()
    mount = volumes / 'External Fixture'; mount.mkdir()
    chosen = mount / 'Dedicated Builds'; chosen.mkdir()
    game = mount / 'Game'; game.mkdir()
    uuid = '11111111-2222-3333-4444-555555555555'
    metadata = {'FilesystemType':'apfs','MountPoint':str(mount),'Internal':False,'WritableVolume':True,'VolumeUUID':uuid}
    def selected(**kwargs):
        return cache.external_root(chosen,game,volume_base=volumes,**kwargs)
    def diskutil(args,**kwargs):
        assert args == ['/usr/sbin/diskutil','info','-plist',str(mount)]
        return plistlib.dumps(metadata)
    def free(n):
        return patch.object(cache.shutil,'disk_usage',return_value=type('Disk',(),{'free':n})())
    with patch.object(cache.subprocess,'check_output',side_effect=diskutil), free(cache.MIN_FREE):
        result=selected();assert result==(str(chosen),uuid,str(chosen.stat().st_ino))
        assert selected(expected_uuid=uuid,expected_inode=result[2],reserve=False)==result
        reject(lambda:selected(expected_uuid='00000000-0000-0000-0000-000000000000'))
        reject(lambda:selected(expected_inode='0'))
        reject(lambda:cache.external_root(mount,game,volume_base=volumes))
        reject(lambda:cache.external_root(game,game,volume_base=volumes))
        link=mount/'alias';link.symlink_to(chosen,target_is_directory=True)
        reject(lambda:cache.external_root(link,game,volume_base=volumes))
        metadata['FilesystemType']='exfat';reject(selected);metadata['FilesystemType']='apfs'
        metadata['Internal']=True;reject(selected);metadata['Internal']=False
        metadata['WritableVolume']=False;reject(selected);metadata['WritableVolume']=True
        metadata['VolumeUUID']='not-a-uuid';reject(selected);metadata['VolumeUUID']=uuid
        old=mount/'old-folder';chosen.rename(old);chosen.mkdir()
        reject(lambda:selected(expected_uuid=uuid,expected_inode=result[2],reserve=False))
    with patch.object(cache.subprocess,'check_output',side_effect=diskutil), free(cache.MIN_FREE-1):
        reject(selected)
        # Successful build may have consumed the reserve: post-build volume and inode
        # verification does not reject merely because free space is now below 10 GiB.
        assert selected(expected_uuid=uuid,expected_inode=str(chosen.stat().st_ino),reserve=False)[1]==uuid
print('CORE-MATH cache and external APFS admission synthetic fixtures PASS (no actual external disk writes)')
