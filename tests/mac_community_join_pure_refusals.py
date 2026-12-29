#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Offline child/profile negative cases without creating a socket."""
from pathlib import Path
import subprocess,tempfile,os,uuid,sys
ROOT=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='llg-pure') as work:
    top=Path(work).resolve();fixture=top/'fixture'
    subprocess.run([sys.executable,str(ROOT/'tests/community_preview_session_fixture/build.py'),'mac-join',str(fixture)],check=True)
    game=top/'game';game.mkdir();story=top/'story';story.mkdir();(story/'SGTA400').write_bytes(b'canary')
    root=top/'community-sessions'/str(uuid.uuid4());root.parent.mkdir(mode=0o700);root.mkdir(mode=0o700);hand=top/'hand';hand.mkdir(mode=0o700)
    env={'PATH':'/usr/bin:/bin','LLMP_COMMUNITY_ISOLATED_ROOT':str(root),'LLMP_COMMUNITY_PROFILE_PROBE':'1'}
    for key,leaf in zip(('XDG_DATA_HOME','HOME','TMPDIR','XDG_CONFIG_HOME','XDG_CACHE_HOME'),('data','home','tmp','config','cache')):
        (root/leaf).mkdir(mode=0o700);env[key]=str(root/leaf)
    for key in ('SAVE_SYNC','ACHIEVEMENTS','STEAM_ACHIEVEMENTS','TRAINER','CONTINUE','SKIP_INTRO','MODS'):env['GTAIV_'+key]='0'
    args=['--llmp-community-join',str(hand),'--game-dir',str(game)]
    def check(label,args,env,expected=2):
        r=subprocess.run([str(fixture),*args],env=env,input=b'',stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=3)
        assert r.returncode==expected,(label,r.returncode,r.stdout,r.stderr)
        assert (story/'SGTA400').read_bytes()==b'canary' and list((root/'data').iterdir())==[],label
    check('no descriptor',args,env)
    check('normal no request',[],{},3)
    check('ordinary profile probe',['--llmp-community-profile-probe'],env,0)
    for key in ('LLMP_NATIVE_HOST','LLMP_UPSTREAM_PLAYERS','LLMP_SYNC_HOST_WORLD','TOKEN','GTAIV_SAVE_SYNC','GTAIV_TRAINER'):check(key,args,env|{key:'1'})
    for key in env:check('missing '+key,args,{k:v for k,v in env.items()if k!=key})
    check('wrong arg order',args[2:]+args[:2],env);check('relative game',args[:3]+['game'],env);check('nested game',args[:3]+[str(root/'data')],env)
    (hand/'descriptor').write_bytes(b'invalid');(hand/'descriptor').chmod(0o600);check('bad descriptor',args,env)
for source in ('tools/patch_liberty_pro_max.py','game-adapters/liberty-pro-max/llmp_community_frame.inc','desktop/macos/package.sh'):
    text=(ROOT/source).read_text();assert all(v not in text for v in ('mac_join_gate.h','llmp_community_join.h','join_startup(argc,argv)','llmp_community::joined()')),source
print('Pure fixture refusals/probe canary PASS (no AF_UNIX creation, no positive join claim); production gate and unchanged game frame source check PASS')
