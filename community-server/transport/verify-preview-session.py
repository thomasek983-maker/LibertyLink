#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Preview session against the REAL issuer (Node) and REAL relay (Go) over TLS.

Game side: the shipped preview tick, FrameBridge and PipeClient (or the Mac
pump), compiled with faked GTA natives and OS calls. The launcher here is a
Python reference of CommunityTransport/CommunityNativePipe: it proves the
protocol and server behaviour, NOT the C# or Swift code. Loopback only.
With --managed Fixture.dll the real C# transport and pump replace it (see
tests/community_preview_managed_launcher; Linux with the .NET 8 SDK).
mac-join starts the game the way the Mac launcher must: one-use profile, exact
environment and arguments, the offline-only gate and full synthetic scene witness into the real client pump.
Usage: verify-preview-session.py <go relay binary> [--managed dll] [windows|mac|mac-join] [scenario ...]
"""
import concurrent.futures, uuid, contextlib, http.client, json, os, pathlib, queue, secrets, select, socket, ssl, struct
import subprocess, sys, tempfile, threading, time
from verify_domain import HOST, ROOT, ISSUER, SCOPE, free_port, start, post, exact
REPO=ROOT.parents[1]
FIX=REPO/'tests/community_preview_session_fixture'

class Pinned(Exception):pass # signed-out or switched account: terminal
class HttpError(Exception):
    def __init__(self,status):super().__init__(status);self.status=status
def call(api,path,payload,bearer):
    c=http.client.HTTPConnection(HOST,api,timeout=5)
    try:
        c.request('POST',path,json.dumps(payload),{'Content-Type':'application/json','Authorization':'Bearer '+bearer})
        r=c.getresponse();data=r.read()
        if r.status!=200:raise HttpError(r.status)
        return json.loads(data)
    finally:c.close()

class Wire:
    """TCP hop between launcher and relay that can delay, blackhole or cut."""
    def __init__(self,target):
        self.target=target;self.delay=0.;self.drop_up=False;self.pairs=[]
        self.sock=socket.create_server((HOST,0));self.port=self.sock.getsockname()[1]
        threading.Thread(target=self.accept,daemon=True).start()
    def accept(self):
        while True:
            try:a,_=self.sock.accept()
            except OSError:return
            b=socket.create_connection((HOST,self.target));self.pairs.append((a,b))
            for s in (a,b):s.setsockopt(socket.IPPROTO_TCP,socket.TCP_NODELAY,1)
            threading.Thread(target=self.pump,args=(a,b,True),daemon=True).start()
            threading.Thread(target=self.pump,args=(b,a,False),daemon=True).start()
    def pump(self,a,b,up):
        try:
            while True:
                data=a.recv(4096)
                if up and self.drop_up:
                    if not data:return          # neither Q nor FIN gets through
                    continue
                if not up and self.delay:time.sleep(self.delay)
                if not data:break
                b.sendall(data)
        except OSError:pass
        if not (up and self.drop_up):
            with contextlib.suppress(OSError):b.shutdown(socket.SHUT_WR)
    def cut(self):
        for pair in self.pairs:
            for s in pair:
                with contextlib.suppress(OSError):s.shutdown(socket.SHUT_RDWR)
        self.pairs.clear()
    def close(self):self.sock.close();self.cut()

class Transport:
    """Same decisions as CommunityTransport.EnterPreviewAsync/LeavePreviewAsync."""
    def __init__(self,stack,token):
        self.s=stack;self.token=token;self.binding=None;self.key=None;self.sock=None
        self.outcome='NotConnected';self.admissions=[] # (code, binding, key)
        self.max_gap=0.
    identity=True # the C# transport pins account, origin and sign-in generation
    hold=None # test hook: the issuer's answer arrives only when this is set
    asked=0
    def ticket(self,challenge,previous):
        self.asked+=1
        if self.hold:self.hold.wait(20)
        return call(self.s.api,'/v1/entry',dict(SCOPE,challenge=challenge,previous=previous),self.token)['ticket']
    def enter(self):
        if not self.identity:raise Pinned
        raw=socket.create_connection((HOST,self.s.wire.port),timeout=6)
        self.sock=self.s.tls.wrap_socket(raw,server_hostname=HOST);self.sock.settimeout(8)
        try:
            assert exact(self.sock,4)==b'LCT1';challenge=exact(self.sock,43).decode()
            prior=self.binding;previous=None if self.outcome=='ServerEnded' else prior
            try:ticket=self.ticket(challenge,previous)
            except HttpError as e:
                if prior is None or e.status!=(409 if previous is None else 403):raise
                previous=prior if previous is None else None
                ticket=self.ticket(challenge,previous)
            # The account may have changed while the issuer was answering.
            if not self.identity:raise Pinned
            code='r' if previous else 'j'
            self.sock.sendall((code+(previous or '')+ticket).encode());self.binding=None;self.outcome='Uncertain'
            assert exact(self.sock,1)==b'B';key=exact(self.sock,24);binding=exact(self.sock,43).decode()
        except BaseException:self.sock.close();self.sock=None;raise
        assert key!=self.key and binding!=prior
        self.key=key;self.binding=binding;self.last_sent=0.;self.last_reply=0.;self.seq=0
        self.admissions.append((code,binding,key));return key
    def recv(self,n,until,game):
        """Reply bytes, or None when the game says Q (or vanished) first."""
        data=b''
        while len(data)<n:
            if time.monotonic()>until:raise TimeoutError
            if select.select([game],[],[],0)[0]:
                op=game.recv(1);assert op in (b'',b'Q'),op;return None
            self.sock.settimeout(.005)
            try:chunk=self.sock.recv(n-len(data))
            except (TimeoutError,ssl.SSLWantReadError):continue
            if not chunk:raise EOFError('relay ended the stream')
            data+=chunk
        return data
    def pose(self,body,game):
        if not self.identity:self.binding=None;raise Pinned
        time.sleep(max(0,.110-(time.monotonic()-self.last_reply)))
        now=time.monotonic()
        if self.last_sent:
            if now-self.last_sent>1.7:raise TimeoutError('pose expired')
            self.max_gap=max(self.max_gap,now-self.last_sent)
        self.last_sent=now;self.seq+=1
        self.sock.sendall(b'P'+struct.pack('!I',self.seq)+body)
        head=self.recv(2,now+8,game)
        if head is None:return None
        assert head[:1]==b'T' and head[1]<=3
        rows=self.recv(40*head[1],now+8,game) if head[1] else b''
        if rows is None:return None
        self.last_reply=time.monotonic();return head+rows
    def scene(self,game):
        self.sock.sendall(b'W');return self.recv(36,time.monotonic()+.5,game)
    def leave(self):
        if not self.sock:return
        written=ended=False
        try:
            self.sock.settimeout(1);self.sock.sendall(b'Q');written=True
            until=time.monotonic()+3
            while time.monotonic()<until:
                self.sock.settimeout(max(.01,until-time.monotonic()))
                if not self.sock.recv(256):ended=True;break
        except TimeoutError:pass
        except OSError:ended=written
        self.sock.close();self.sock=None
        self.outcome='ServerEnded' if written and ended else 'Uncertain'

class Launcher:
    def __init__(self,stack,token,directory):
        self.s=stack;self.dir=directory;self.transport=Transport(stack,token)
        self.names=[];self.fatal=None;self.poses=0;self.on=True;self.trace=[]
        self.thread=threading.Thread(target=self.run,daemon=True);self.thread.start()
    def switch(self):self.transport.identity=False
    def run(self):
        while self.on:
            name='llct1-'+secrets.token_hex(16);self.names.append(name)
            server=socket.socket(socket.AF_UNIX);server.bind(str(self.dir/name));(self.dir/name).chmod(0o600);server.listen(1);server.settimeout(.1)
            # Same bytes as CommunityPreviewRendezvous.Encode.
            tick=int(time.monotonic()*1000);raw=b'LCP1'+struct.pack('<IQQ',self.s.launcher_pid,7,tick+299000)+name.encode()+b'\0\0'
            (self.dir/'tmp').write_bytes(raw);(self.dir/'tmp').chmod(0o600);os.replace(self.dir/'tmp',self.dir/'descriptor')
            try:
                while self.on:
                    try:game,_=server.accept();break
                    except TimeoutError:continue
                else:return
                server.close()
                with game:self.session(game)
            except HttpError as e:
                self.trace.append(f'http {e.status}')
                if e.status not in (409,429) and e.status<500:self.fatal=e.status;return
            except Pinned:self.fatal=1;return
            except (OSError,EOFError,AssertionError) as e:self.trace.append(type(e).__name__)
            finally:
                self.transport.leave();server.close()
                with contextlib.suppress(OSError):(self.dir/'descriptor').unlink()
                with contextlib.suppress(OSError):(self.dir/name).unlink()
            time.sleep(.25)
    def session(self,game):
        t=self.transport;game.sendall(b'CWS2'+t.enter())
        game.settimeout(15)
        while True:
            op=game.recv(1)
            if op in (b'',b'Q'):self.trace.append('Q' if op else 'EOF');return
            reply=t.pose(exact(game,12),game) if op==b'P' else t.scene(game)
            if reply is None:self.trace.append('early');return
            game.sendall(reply);self.poses+=op==b'P'

class ManagedLauncher:
    """The real C# transport and pump, driven through its line protocol."""
    def __init__(self,stack,token,directory):
        import types
        self.transport=types.SimpleNamespace(admissions=[],outcome='NotConnected',sock=None,max_gap=0.,identity=True)
        self.names=[];self.fatal=None;self.poses=0;self.trace=[]
        self.p=subprocess.Popen(['dotnet',managed,str(directory),str(stack.api),str(stack.wire.port),str(stack.dir/'c.pem')],
            stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True,bufsize=1)
        self.p.stdin.write(token+'\n');self.p.stdin.flush()
        self.thread=threading.Thread(target=self.read,daemon=True);self.thread.start()
    def read(self):
        t=self.transport
        for line in self.p.stdout:
            kind,*rest=line.split()
            if kind=='pose':self.poses+=1
            elif kind=='handoff':self.names.append(rest[0])
            elif kind=='admitted':t.admissions.append((rest[0],rest[1],bytes.fromhex(rest[2])));t.sock=True
            elif kind=='trace':self.trace+=['Q','early'] if rest==['Q'] else rest
            elif kind=='left':t.outcome=rest[0];t.sock=None
            elif kind=='fatal':self.fatal=int(rest[0])
    def switch(self):self.p.stdin.write('identity\n');self.p.stdin.flush()
    @property
    def on(self):return self.p.poll() is None
    @on.setter
    def on(self,value):self.p.kill();self.p.wait()
managed=None

class Game:
    def __init__(self,binary,directory):
        self.p=subprocess.Popen([str(binary)],env=dict(os.environ,LL_FIXTURE_DIR=str(directory),LL_FIXTURE_LAUNCHER=str(os.getpid())),stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True,bufsize=1)
        self.state='';self.ends=[];threading.Thread(target=self.read,daemon=True).start()
    def read(self):
        for line in self.p.stdout:
            kind,_,text=line.strip().partition(' ')
            if kind=='state':self.state=text
            elif kind=='ended':self.ends.append(text)
    def do(self,*commands):
        for c in commands:self.p.stdin.write(c+'\n')
        self.p.stdin.flush()

def profile(base):
    """Same layout and environment as MacCommunityProfile.prepare."""
    root=base/'community-sessions'/str(uuid.uuid4());root.parent.mkdir(mode=0o700,exist_ok=True);root.mkdir(mode=0o700)
    env={'PATH':'/usr/bin:/bin','LLMP_COMMUNITY_ISOLATED_ROOT':str(root),'LLMP_COMMUNITY_PROFILE_PROBE':'1'}
    for key,leaf in zip(('XDG_DATA_HOME','HOME','TMPDIR','XDG_CONFIG_HOME','XDG_CACHE_HOME'),('data','home','tmp','config','cache')):
        (root/leaf).mkdir(mode=0o700);env[key]=str(root/leaf)
    for key in ('SAVE_SYNC','ACHIEVEMENTS','STEAM_ACHIEVEMENTS','TRAINER','CONTINUE','SKIP_INTRO','MODS'):env['GTAIV_'+key]='0'
    return root,env
class JoinGame(Game):
    def __init__(self,binary,directory):
        base=directory.parent/(directory.name+'-app');base.mkdir();game=base/'game';game.mkdir()
        self.root,env=profile(base.resolve())
        until('offer before start',lambda:(directory/'descriptor').exists(),5)
        self.p=subprocess.Popen([str(binary),'--llmp-community-join',str(directory.resolve()),'--game-dir',str(game.resolve())],
            env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True,bufsize=1)
        self.state='';self.ends=[];threading.Thread(target=self.read,daemon=True).start()
game_type=Game

class Stack:
    """One disposable issuer + relay + certificate + slow wire."""
    def __init__(self,ctx,relay,tmp,launcher_pid):
        self.ctx=ctx;self.launcher_pid=launcher_pid;self.dir=tmp;cert,key=tmp/'c.pem',tmp/'k.pem'
        subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-subj','/CN=fixture','-addext','subjectAltName=IP:127.0.0.1',
            '-days','1','-keyout',str(key),'-out',str(cert)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        with ports:
            self.api,self.relay=free_port(),free_port()
            self.entry=secrets.token_urlsafe(32)
            env=dict(PATH=os.environ['PATH'],LL_COMMUNITY_ENTRY_KEY=self.entry,LL_COMMUNITY_DOMAIN_KEY=secrets.token_urlsafe(32),
                LL_COMMUNITY_ADMIN_KEY=secrets.token_urlsafe(32),FIXTURE_DB=str(tmp/'db.sqlite'),FIXTURE_API=str(self.api))
            start(ctx,['node','--no-warnings','--input-type=module','-e',ISSUER],env,cwd=ROOT.parent)
            start(ctx,[relay,'-api',str(self.api),'-port',str(self.relay),'-cert',str(cert),'-key',str(key),'-generation-only','-scene-clock'],env)
        self.tls=ssl.create_default_context(cafile=str(cert));self.tls.minimum_version=ssl.TLSVersion.TLSv1_3
        self.wire=Wire(self.relay);ctx.callback(self.wire.close)
    def account(self,name):
        a=post(self.api,'/v1/accounts',{'username':name,'password':secrets.token_urlsafe(24)},status=201)
        return a['account']['id'],a['token']
    def live(self,account,binding):
        """The issuer's own answer. Only Q, revocation or 90 s end a binding."""
        try:call(self.api,'/internal/v1/inspect',dict(SCOPE,accountId=account,binding=binding),self.entry);return True
        except HttpError as e:assert e.status==403,e.status;return False
    def game(self,binary,name='player'):
        account,token=self.account(name);d=self.dir/name;d.mkdir(mode=0o700)
        launcher=(ManagedLauncher if managed else Launcher)(self,token,d);game=game_type(binary,d)
        def stop():
            launcher.on=False;game.p.kill();game.p.wait();launcher.thread.join(12)
        self.ctx.callback(stop);return account,token,launcher,game
ports=threading.Lock()
def until(what,test,seconds):
    end=time.monotonic()+seconds
    while time.monotonic()<end:
        if test():return
        time.sleep(.02)
    raise AssertionError('timeout: '+what)
def connected(l,g,n,seconds=14):
    until(f'admission {n}',lambda:len(l.transport.admissions)==n and g.state=='Connected',seconds)
    before=l.poses;until('fresh poses',lambda:l.poses>before+3,4)

def leaves_and_returns(begin,end=(),quick=True,code='j'):
    def run(s,binary):
        account,_,l,g=s.game(binary);connected(l,g,1);_,old,key=l.transport.admissions[0]
        assert s.live(account,old);t0=time.monotonic();g.do(*begin)
        until('issuer closed the old binding',lambda:not s.live(account,old),2.6 if quick else 8);took=time.monotonic()-t0
        until('launcher outcome',lambda:l.transport.outcome=='ServerEnded',4)
        assert 'Q' in l.trace or 'early' in l.trace,l.trace
        g.do(*end);connected(l,g,2)
        kind,new,fresh=l.transport.admissions[1]
        # New admission, new server generation in the same epoch, new local handoff.
        assert kind==code and new!=old and fresh[:16]==key[:16] and fresh[16:]>key[16:] and len(set(l.names))==len(l.names)>=2
        assert s.live(account,new) and not s.live(account,old)
        assert g.ends[0].endswith('leave sent'),g.ends
        return f'{took:.2f}s; {g.ends[0]}'
    return run
def drive(s,binary):
    account,_,l,g=s.game(binary);connected(l,g,1);g.do('untouched 1','car 1','speed 40');time.sleep(4);g.do('speed 0','car 0');time.sleep(1.5)
    assert len(l.transport.admissions)==1 and not g.ends and l.transport.max_gap<1.7;return f'max gap {l.transport.max_gap:.2f}s'
def slow_but_safe(s,binary):
    account,_,l,g=s.game(binary);connected(l,g,1);s.wire.delay=.45;before=l.poses;time.sleep(5)
    assert l.poses>before+3 and len(l.transport.admissions)==1 and not g.ends,(l.trace,g.ends);return f'max gap {l.transport.max_gap:.2f}s'
def late_reply(s,binary):
    # Replies stop for 8 s. The game must leave within its budget although P
    # (or W) is blocked, and the server must see Q long before any lease end.
    account,_,l,g=s.game(binary);connected(l,g,1);old=l.transport.admissions[0][1]
    s.wire.delay=8;time.sleep(.5);n=l.poses;t0=time.monotonic();time.sleep(.2);assert l.poses==n,'P must really be blocked'
    g.do('mission 1')
    until('Q processed during blocked reply',lambda:not s.live(account,old),3);took=time.monotonic()-t0
    s.wire.delay=0;until('uncertain or ended',lambda:l.transport.outcome!='NotConnected' and l.transport.sock is None,12)
    # The confirming end of stream was delayed too: must not be reported as ended.
    assert l.transport.outcome=='Uncertain' and 'early' in l.trace,(l.transport.outcome,l.trace)
    g.do('mission 0');connected(l,g,2,40)
    assert l.transport.admissions[1][0]=='j' # resume refused with 403, issuer proved the old binding gone
    return f'Q done after {took:.2f}s; {g.ends[0]}'
def lost_q(s,binary):
    account,_,l,g=s.game(binary);connected(l,g,1);old=l.transport.admissions[0][1]
    s.wire.drop_up=True;g.do('mission 1')
    until('launcher gave up',lambda:l.transport.sock is None,9);assert l.transport.outcome=='Uncertain'
    time.sleep(1.5);assert s.live(account,old),'nobody closed it, so the binding must still be live'
    s.wire.drop_up=False;g.do('mission 0');t0=time.monotonic();connected(l,g,2,30);took=time.monotonic()-t0
    kind,new,_=l.transport.admissions[1];assert kind=='r' and s.live(account,new) and not s.live(account,old)
    return f'resumed after {took:.1f}s instead of 90s'
def cut(s,binary):
    account,_,l,g=s.game(binary);connected(l,g,1);old=l.transport.admissions[0][1];s.wire.cut()
    connected(l,g,2,30);assert l.transport.admissions[1][0]=='r' and not s.live(account,old);return g.ends[0]
def server_retired(s,binary):
    # No client cooperation: the relay itself retires a frozen connection.
    account,_,l,g=s.game(binary);connected(l,g,1);old=l.transport.admissions[0][1]
    s.wire.drop_up=True;time.sleep(3);s.wire.cut();s.wire.drop_up=False
    connected(l,g,2,40);assert l.transport.admissions[1][0]=='r' and not s.live(account,old);return g.ends[0]
def revoked(s,binary):
    account,token,l,g=s.game(binary);connected(l,g,1);old=l.transport.admissions[0][1]
    c=http.client.HTTPConnection(HOST,s.api,timeout=5);c.request('POST','/v1/logout','{}',{'Authorization':'Bearer '+token,'Content-Type':'application/json'});assert c.getresponse().status==200;c.close()
    until('revoked',lambda:not s.live(account,old),2);until('no silent rejoin',lambda:l.fatal in (401,403),25)
    assert len(l.transport.admissions)==1 and g.state!='Connected';return f'terminal http {l.fatal}'
def account_switch(s,binary):
    # The launcher's account changes mid-session: Q for the old admission, and
    # no later rejoin may adopt whichever account is selected by then.
    account,_,l,g=s.game(binary);connected(l,g,1);old=l.transport.admissions[0][1];l.switch()
    until('old admission closed with Q',lambda:not s.live(account,old),3);until('pinned identity is terminal',lambda:l.fatal==1,20)
    time.sleep(7);assert len(l.transport.admissions)==1 and g.state!='Connected';return g.ends[0]
def held(s,binary,resume):
    """A game waiting for its admission, whose ticket is still being issued."""
    account,_,l,g=s.game(binary);t=l.transport
    if not resume:t.hold=threading.Event();until('ticket asked',lambda:t.asked==1,10);return account,l,g,None
    connected(l,g,1);old=t.admissions[0][1];t.hold=threading.Event();s.wire.cut()
    until('resume asked',lambda:t.asked==2,20);return account,l,g,old
def switch_while(resume):
    def run(s,binary):
        account,l,g,old=held(s,binary,resume);l.switch();l.transport.hold.set()
        until('terminal',lambda:l.fatal==1,10);time.sleep(3)
        assert len(l.transport.admissions)==(1 if resume else 0) and g.state!='Connected' and l.transport.asked==(2 if resume else 1)
        return 'no admission for either account'
    return run
def leave_while(resume):
    def run(s,binary):
        account,l,g,old=held(s,binary,resume);n=len(l.transport.admissions);g.p.kill();g.p.wait();l.transport.hold.set()
        until('late admission',lambda:len(l.transport.admissions)==n+1,10);new=l.transport.admissions[n][1]
        until('closed with Q, not left for 90 s',lambda:not s.live(account,new),4)
        assert l.transport.admissions[n][0]==('r' if resume else 'j') and not (old and s.live(account,old));return l.transport.outcome
    return run
def full_room(s,binary):
    """4/4 with one unclean member. The same account replaces only itself."""
    peers=[s.account(f'peer{i}') for i in range(4)];ts=[Transport(s,t) for _,t in peers]
    quiet,other=socket.socketpair()
    def beat(who):
        for i in who:assert ts[i].pose(struct.pack('!fff',i*10,0,0),quiet) is not None
    for t in ts:t.enter()
    beat(range(4));old=ts[0].binding;ts[0].sock.close();ts[0].sock=None # lost, no Q
    beat([1,2,3]);intruder=Transport(s,s.account('fifth')[1])
    def refused(t,*errors):
        try:t.enter()
        except errors as e:return getattr(e,'status',type(e).__name__)
        raise AssertionError('admission must be refused')
    a=refused(intruder,EOFError,AssertionError,OSError)
    fresh=Transport(s,peers[0][1]);assert refused(fresh,HttpError)==409;beat([1,2,3]) # live binding: no second J
    # Another account can not use, or even name, the lost member's binding.
    thief=Transport(s,peers[1][1]);thief.binding=old;thief.outcome='Uncertain'
    try:thief.ticket(secrets.token_urlsafe(32),old);raise AssertionError('foreign binding')
    except HttpError as e:assert e.status==403
    beat([1,2,3])
    rivals=[ts[0],Transport(s,peers[0][1])];rivals[1].binding=old;rivals[1].outcome='Uncertain';wins=[]
    def attempt(t):
        try:t.enter();wins.append(t)
        except (HttpError,EOFError,AssertionError,OSError):pass
    threads=[threading.Thread(target=attempt,args=(t,)) for t in rivals]
    for t in threads:t.start()
    for _ in range(6):beat([1,2,3]);time.sleep(.1)
    for t in threads:t.join()
    assert len(wins)==1 and wins[0].admissions[-1][0]=='r','exactly one concurrent resume wins'
    assert not s.live(peers[0][0],old) and s.live(peers[0][0],wins[0].binding)
    assert wins[0].pose(struct.pack('!fff',0,0,0),quiet)[1]==3,'three others, never two of one account'
    for i in (1,2,3):
        rows=ts[i].pose(struct.pack('!fff',i*10,0,0),quiet);assert rows[1]==3
        keys={rows[2+40*k:26+40*k] for k in range(3)};assert wins[0].key in keys and len(keys)==3
    assert refused(intruder,EOFError,AssertionError,OSError)
    # A clean leave frees the seat for the fifth account at once.
    wins[0].leave();assert wins[0].outcome=='ServerEnded';beat([1,2,3])
    until('issuer closed',lambda:not s.live(peers[0][0],wins[0].binding),1)
    Transport(s,intruder.token).enter();return f'5th refused ({a}), one resume winner'
SCENARIOS={
 'drive':drive,'slow-but-safe':slow_but_safe,'late-reply':late_reply,'lost-q':lost_q,'tcp-cut':cut,'server-retired':server_retired,
 'revoked':revoked,'account-switch':account_switch,'full-room':full_room,
 'mission':leaves_and_returns(['mission 1'],['mission 0']),'interior':leaves_and_returns(['interior 1'],['interior 0']),
 'pause':leaves_and_returns(['hitch 3000']),'ped-change':leaves_and_returns(['ped 78']),'teleport':leaves_and_returns(['jump 900'])}
MAC={'switch-in-join':switch_while(False),'switch-in-resume':switch_while(True),'exit-in-join':leave_while(False),'exit-in-resume':leave_while(True)}
def main():
    global managed,game_type
    if '--managed' in sys.argv:
        at=sys.argv.index('--managed');managed=str(pathlib.Path(sys.argv[at+1]).resolve(strict=True));del sys.argv[at:at+2]
    relay=str(pathlib.Path(sys.argv[1]).resolve(strict=True));args=sys.argv[2:]
    platform=args.pop(0) if args and args[0] in ('windows','mac','mac-join') else 'windows'
    if platform=='mac-join':game_type=JoinGame
    if platform!='windows':SCENARIOS.update(MAC)
    names=args or list(SCENARIOS);failed=[]
    with tempfile.TemporaryDirectory(prefix='llp',dir='/tmp') as root:
        root=pathlib.Path(root);binary=root/'game'
        subprocess.run([sys.executable,str(FIX/'build.py'),platform,str(binary),*os.environ.get('LL_FIXTURE_FLAGS','').split()],check=True)
        def one(name):
            d=root/name;d.mkdir()
            try:
                with contextlib.ExitStack() as ctx:return name,SCENARIOS[name](Stack(ctx,relay,d,os.getpid() if platform!='windows' else 4242),binary),None
            except Exception as e:return name,'',e
        with concurrent.futures.ThreadPoolExecutor(int(os.environ.get('JOBS','3'))) as pool:
            for name,note,error in pool.map(one,names):
                print(f"{'FAIL' if error else 'PASS'} {name}: {note}{repr(error) if error else ''}",flush=True)
                if error:failed.append(name)
    print(f'{platform}: {len(names)-len(failed)}/{len(names)} real issuer/relay session scenarios; launcher={"C#" if managed else "Python reference"}; no GTA or Swift')
    sys.exit(bool(failed))
if __name__=='__main__':main()
