#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The Mac join gate refuses everything it can not prove, and never starts a
story or LAN game instead. No GTA, account, network or player data.
Usage: mac_community_join_gate.py [<pinned Liberty Pro Max checkout>]"""
import os, pathlib, shutil, socket, struct, subprocess, sys, tempfile, time, uuid
ROOT=pathlib.Path(__file__).resolve().parents[1]
JOIN='--llmp-community-join'
LEAVES=('data','home','tmp','config','cache')
READY='state Waiting'

class Case:
    def __init__(self,work):
        self.top=work/uuid.uuid4().hex[:8];self.top.mkdir()
        self.story=self.top/'story/gtaiv';self.story.mkdir(parents=True);(self.story/'SGTA400').write_bytes(b'story canary')
        self.game=self.top/'game';self.game.mkdir()
        self.root=self.top/'app/community-sessions'/str(uuid.uuid4());self.root.parent.mkdir(parents=True,mode=0o700);self.root.mkdir(mode=0o700)
        self.env={'PATH':'/usr/bin:/bin','LLMP_COMMUNITY_ISOLATED_ROOT':str(self.root),'LLMP_COMMUNITY_PROFILE_PROBE':'1'}
        for key,leaf in zip(('XDG_DATA_HOME','HOME','TMPDIR','XDG_CONFIG_HOME','XDG_CACHE_HOME'),LEAVES):
            (self.root/leaf).mkdir(mode=0o700);self.env[key]=str(self.root/leaf)
        for key in ('SAVE_SYNC','ACHIEVEMENTS','STEAM_ACHIEVEMENTS','TRAINER','CONTINUE','SKIP_INTRO','MODS'):self.env['GTAIV_'+key]='0'
        self.hand=self.top/'h';self.hand.mkdir(mode=0o700);self.server=None;self.offer()
    def offer(self,pid=None,left=60000,magic=b'LCP1'):
        if self.server:self.server.close();(self.hand/self.name).unlink()
        self.name='llct1-'+uuid.uuid4().hex;self.server=socket.socket(socket.AF_UNIX);self.server.bind(str(self.hand/self.name));(self.hand/self.name).chmod(0o600);self.server.listen(1)
        d=self.hand/'descriptor';d.write_bytes(magic+struct.pack('<IQQ',pid or os.getpid(),7,int(time.monotonic()*1000)+left)+self.name.encode()+b'\0\0');d.chmod(0o600)
    def args(self):return [JOIN,str(self.hand),'--game-dir',str(self.game)]
    def start(self,args=None,env=None):
        """(exit code, None) for a refusal, or (None, first line) once running."""
        p=subprocess.Popen([str(BIN),*(self.args() if args is None else args)],env=self.env if env is None else env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True)
        try:
            line=p.stdout.readline().strip()
            if line:return None,line
            return p.wait(5),None
        finally:
            p.kill();p.wait();p.stdin.close();p.stdout.close()
    def untouched(self):
        assert (self.story/'SGTA400').read_bytes()==b'story canary' and sorted(p.name for p in self.story.iterdir())==['SGTA400']
    def refused(self,what,args=None,env=None):
        got=self.start(args,env);assert got==(2,None),(what,got)
        self.server.setblocking(False)
        try:self.server.accept();raise AssertionError(what+': connected')
        except BlockingIOError:pass
        self.untouched();global count;count+=1
count=0

with tempfile.TemporaryDirectory(prefix='llg',dir='/tmp') as work:
    work=pathlib.Path(work).resolve();BIN=work/'join'
    subprocess.run([sys.executable,str(ROOT/'tests/community_preview_session_fixture/build.py'),'mac-join',str(BIN)],check=True)
    c=Case(work);assert c.start()==(None,READY);c.untouched()
    assert (c.root/'data/gtaiv/save').read_text()=='community','new progress stays in the one-use profile'
    c.offer();c.refused('profile already used once')
    # Anything but the exact request. Without any request it is a normal start.
    c=Case(work)
    assert c.start([],{})==(3,None) and c.start(['--no-launcher'],{'LLMP_NATIVE_HOST':'127.0.0.1'})==(3,None)
    for name,args in {'no mode':[],'story start':['--no-launcher','--game-dir',str(c.game)],'short':c.args()[:4-1],'extra':c.args()+['--'],
        'order':['--game-dir',str(c.game),JOIN,str(c.hand)],'probe and join':[JOIN,'--llmp-community-profile-probe','--game-dir',str(c.game)],
        'relative game':c.args()[:3]+['game'],'missing game':c.args()[:3]+[str(c.top/'none')],'game in profile':c.args()[:3]+[str(c.root/'data')],
        'game holds profile':c.args()[:3]+[str(c.top/'app')],'game is handoff':c.args()[:3]+[str(c.hand)],'handoff in profile':[JOIN,str(c.root/'tmp'),*c.args()[2:]],
        'handoff missing':[JOIN,str(c.top/'none'),*c.args()[2:]],'handoff alias':[JOIN,str(c.hand)+'/../h',*c.args()[2:]]}.items():c.refused(name,args)
    c.refused('join without any profile',env={})
    lan={'LLMP_NATIVE_HOST':'127.0.0.1','LLMP_NATIVE_PORT':'27777'}
    for change in (lan,{'LLMP_SYNC_HOST_WORLD':'1'},{'LLMP_UPSTREAM_PLAYERS':'1'},{'LL_COMMUNITY_ORIGIN':'https://example.invalid'},{'TOKEN':'x'},
        {'XDG_DATA_HOME':str(c.story.parent)},{'HOME':str(c.top)},{'GTAIV_SAVE_SYNC':'1'},{'GTAIV_TRAINER':'1'},{'GTAIV_MODS':'1'},{'GTAIV_GFX':'metal'},
        {'LLMP_COMMUNITY_PROFILE_PROBE':'0'},{'LLMP_COMMUNITY_ISOLATED_ROOT':str(c.top)}):c.refused(str(change),env=c.env|change)
    for key in c.env:c.refused('missing '+key,env={k:v for k,v in c.env.items() if k!=key})
    assert c.start()==(None,READY),'the same untouched profile is still good'
    def broken(what,change):
        c=Case(work);change(c);c.refused(what)
    def link(path,to):
        shutil.rmtree(path);path.symlink_to(to,target_is_directory=True)
    broken('story save in profile',lambda c:shutil.copytree(c.story,c.root/'data/gtaiv'))
    broken('data linked to story',lambda c:link(c.root/'data',c.story.parent))
    broken('profile readable by others',lambda c:c.root.chmod(0o755))
    broken('extra profile entry',lambda c:(c.root/'x').write_text(''))
    broken('handoff readable by others',lambda c:c.hand.chmod(0o755))
    def among_profiles(c):
        c.server.close();shutil.rmtree(c.hand);c.hand=c.root.parent/'h';c.hand.mkdir(mode=0o700);c.server=None;c.offer()
    broken('valid handoff among profiles',among_profiles)
    broken('extra handoff entry',lambda c:(c.hand/'x').write_text(''))
    broken('no descriptor',lambda c:(c.hand/'descriptor').unlink())
    broken('descriptor readable by others',lambda c:(c.hand/'descriptor').chmod(0o644))
    broken('descriptor link',lambda c:((c.hand/'descriptor').rename(c.top/'d'),(c.hand/'descriptor').symlink_to(c.top/'d')))
    broken('expired offer',lambda c:c.offer(left=-1))
    broken('offer too long',lambda c:c.offer(left=301000))
    broken('unknown format',lambda c:c.offer(magic=b'LCP2'))
    broken('another launcher process',lambda c:c.offer(pid=1))
    broken('no socket',lambda c:((c.hand/c.name).unlink(),(c.hand/c.name).write_text('')))
    broken('socket open to others',lambda c:(c.hand/c.name).chmod(0o666))
    broken('game path is a link',lambda c:link(c.game,c.story))
print(f'MAC COMMUNITY JOIN GATE PASSED: {count} refusals without a connection, story canary untouched, one-use profile')

# Production startup must continue refusing live Community launches. The
# fixture-only join gate may not be transformed into engine main/WAIT/frame.
for source in ('tools/patch_liberty_pro_max.py','game-adapters/liberty-pro-max/llmp_community_frame.inc','desktop/macos/package.sh'):
    text=(ROOT/source).read_text()
    assert all(v not in text for v in ('mac_join_gate.h','llmp_community_join.h','join_startup(argc,argv)','llmp_community::joined()')),source
print("MAC COMMUNITY JOIN SOURCE CONTRACT: test-only gate, production startup/native dispatch unchanged")
