#!/usr/bin/env python3
"""Exercise the same native startup guard without a game binary or user data."""
import os, pathlib, subprocess, sys, tempfile, uuid
probe = pathlib.Path(sys.argv[1]).resolve()

def result(env, *args):
    return subprocess.run([str(probe),*args],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,check=False).returncode

with tempfile.TemporaryDirectory() as work:
    root = pathlib.Path(work).resolve()
    story = root/'story'/'gtaiv'
    story.mkdir(parents=True)
    save=story/'SGTA400'
    save.write_bytes(b'original fixture')
    category=root/'community-sessions'
    category.mkdir(mode=0o700)
    env={"PATH":"/usr/bin:/bin"}
    leaves=('data','home','tmp','config','cache')
    account=root/'community-sessions'/str(uuid.uuid4())
    account.mkdir(mode=0o700)
    for leaf in leaves:
        (account/leaf).mkdir(mode=0o700)
    env.update(zip(('XDG_DATA_HOME','HOME','TMPDIR','XDG_CONFIG_HOME','XDG_CACHE_HOME'),
                   (str(account/leaf) for leaf in leaves)))
    env['LLMP_COMMUNITY_ISOLATED_ROOT']=str(account)
    env['LLMP_COMMUNITY_PROFILE_PROBE']='1'
    for k in ('GTAIV_SAVE_SYNC','GTAIV_ACHIEVEMENTS','GTAIV_STEAM_ACHIEVEMENTS',
              'GTAIV_TRAINER','GTAIV_CONTINUE','GTAIV_SKIP_INTRO','GTAIV_MODS'):
        env[k]='0'
    arg='--llmp-community-profile-probe'
    assert result(env,arg)==0
    assert result(env)==2 and result(env,'--no-launcher')==2
    assert result({},arg)==2 and result({})==3
    for changes in ({'GTAIV_TRAINER':'1'},{'GTAIV_SAVE_SYNC':'1'},{'LLMP_NATIVE_HOST':'127.0.0.1'},
                    {'XDG_DATA_HOME':str(story)},{'HOME':str(root)},{'GTAIV_LOG':str(save)},
                    {'LLMP_COMMUNITY_PROFILE_PROBE':'0'},{'LL_COMMUNITY_ORIGIN':'https://example.invalid'},
                    {'TOKEN':'fixture-secret'},{'UNEXPECTED':'fixture'},{'PATH':'/tmp:/usr/bin'},
                    {'LC_CTYPE':'x'*257},{'LD_PRELOAD':'/nonexistent'}):
        assert result(env|changes,arg)==2,changes
    assert result(env|{'LANG':'C','TZ':'UTC'},arg)==0
    for key in ('PATH','HOME','GTAIV_MODS'):
        assert result({k:v for k,v in env.items() if k!=key},arg)==2
    (account/'data'/'story').mkdir()
    assert result(env,arg)==2
    (account/'data'/'story').rmdir()
    (account/'cache').chmod(0o755)
    assert result(env,arg)==2
    (account/'cache').chmod(0o700)
    category.chmod(0o755)
    assert result(env,arg)==2
    category.chmod(0o700)
    (account/'data').rmdir()
    (account/'data').symlink_to(story,target_is_directory=True)
    assert result(env,arg)==2
    (account/'data').unlink()
    (account/'data').mkdir(mode=0o700)
    (account/'unexpected').write_text('fixture')
    assert result(env,arg)==2
    (account/'unexpected').unlink()
    assert result(env,arg)==0
    assert save.read_bytes()==b'original fixture'
print('MAC COMMUNITY PROFILE PROBE PASSED: fresh paths, owner/mode, symlink, old files, no fallback, campaign canary untouched')
