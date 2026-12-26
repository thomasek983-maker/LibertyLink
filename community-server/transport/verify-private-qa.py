#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual closed QA roster using real Node/Go and independent TCP forwards."""
import argparse, contextlib, importlib.util, json, os, socket, ssl, sqlite3, struct, time
from pathlib import Path

HERE=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('shared',HERE/'verify-private-stage.py')
shared=importlib.util.module_from_spec(spec);spec.loader.exec_module(shared)
from verify_domain import claim, command, exact, closed, SCOPE
module=shared.module
HOST=module.HOST

def no_domain_schema(stage):
    db=stage['der'].parent/'stage.sqlite'
    with contextlib.closing(sqlite3.connect(db.as_uri()+'?mode=ro',uri=True)) as c:
        tables={name for name, in c.execute("SELECT name FROM sqlite_master WHERE type='table'")}
        assert 'community_profiles' in tables
        assert not any(name.startswith(('community_activity_','community_property_')) for name in tables),tables
        assert c.execute("SELECT count(*) FROM community_profiles WHERE world_state IS NOT NULL").fetchone()[0]==0

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('go',type=Path);parser.add_argument('--pose-only',action='store_true');args=parser.parse_args()
    a,b=module.free_port(),module.free_port()
    while a==b:b=module.free_port()
    with module.stage(args.go.resolve(strict=True),a,b,qa_users=2,pose_only=args.pose_only) as stage,contextlib.ExitStack() as stack:
        ap=shared.forward(stack,a);rp=shared.forward(stack,b)
        ctx=ssl.create_default_context(cafile=str(stage['pem']))
        assert len(stage['testers'])==2
        files=stage['testers']
        if os.name=='posix':
            assert all((p.stat().st_mode&0o777)==0o600 for p in files)
        credentials=[json.loads(p.read_bytes()) for p in files]
        assert len({x['username'] for x in credentials})==2
        assert len({x['password'] for x in credentials})==2
        assert all(set(x)=={'username','password'} for x in credentials)
        # One intentionally silent TLS client may hold its own slot but not
        # serialize an independent authorized client's HTTPS handshake.
        with socket.create_connection((HOST,ap),timeout=5):
            time.sleep(.25)
            before=time.monotonic()
            assert shared.api(ctx,ap,'/health')['registrationOpen'] is False
            elapsed=time.monotonic()-before
            assert elapsed<3.0, f'single idle TLS connection blocked API: {elapsed:.2f}s'
        listing=shared.api(ctx,ap,'/v1/servers')['servers'][0]
        assert listing['maxPlayers']==2 and not listing['online'] and not listing['joinable']
        assert listing['equalPlayerAccess'] and not listing['playerOperators'] and not listing['privilegedTrainer']
        shared.api(ctx,ap,'/v1/accounts',{'username':'unauthorized','password':'not-a-real-password'},expected=403)
        shared.api(ctx,ap,'/v1/admin/settings',expected=404)
        shared.api(ctx,ap,'/internal/v1/redeem',{},expected=404)
        sessions=[shared.api(ctx,ap,'/v1/login',x) for x in credentials]
        tokens=[x['token'] for x in sessions]
        # Valid roster credentials do not authorize legacy slot-only admission.
        with ctx.wrap_socket(socket.create_connection((HOST,rp),timeout=5),server_hostname=HOST) as old:
            assert exact(old,4)==b'LCT1'
            challenge=exact(old,43).decode()
            ticket=shared.api(ctx,ap,'/v1/entry',dict(SCOPE,challenge=challenge,previous=None),tokens[0])['ticket']
            closed(old,b'J'+ticket.encode())
        one,k1,bind1=shared.join(stack,ctx,ap,rp,tokens[0])
        two,k2,bind2=shared.join(stack,ctx,ap,rp,tokens[1])
        assert k1[:16]==k2[:16] and k1!=k2
        assert shared.pose(one,1,1)=={}
        assert shared.pose(two,1,2)=={k1:(1,1.,0.,0.)}
        time.sleep(.16);assert shared.pose(one,2,1)=={k2:(1,2.,0.,0.)}
        # A separate authenticated user cannot borrow another live binding.
        with ctx.wrap_socket(socket.create_connection((HOST,rp),timeout=5),server_hostname=HOST) as forged:
            assert exact(forged,4)==b'LCT1'
            challenge=exact(forged,43).decode()
            shared.api(ctx,ap,'/v1/entry',dict(SCOPE,challenge=challenge,previous=bind1),tokens[1],expected=403)
        # Same virtual rules for both. No cross-account claim or release,
        # physical effects, trusted actor evidence or client point awards.
        if args.pose_only:
            assert command(one,1,status=503) is None
            assert claim(one,3,0,'stage-apartment',503) is None
            assert command(two,2,status=503) is None
            assert stage['poseOnly'] is True
            no_domain_schema(stage)
        else:
            assert command(one,1)['revision']==command(two,1)['revision']==0
            first=claim(one,3,0,'stage-apartment')
            assert first['revision']==1 and first['nativeEffects'] is False
            claim(two,3,0,'stage-apartment',409)
            claim(two,5,0,first['apartment']['ownershipId'],403)
        assert command(one,7,status=503) is None
        assert command(two,9,status=503) is None
        # Reconnect only the original binding with fresh generation.
        one.close();time.sleep(.2)
        again,k3,bind3=shared.join(stack,ctx,ap,rp,tokens[0],bind1)
        assert k3[:16]==k1[:16] and int.from_bytes(k3[16:],'big')>int.from_bytes(k1[16:],'big')
        assert bind3!=bind1
        if args.pose_only:
            assert command(again,1,status=503) is None
            assert claim(again,3,0,'stage-apartment',503) is None
            assert claim(two,3,0,'stage-apartment',503) is None
            # New connection can still produce real generation samples; no
            # domain success or progression is required to participate.
            # Domain denial probes can exceed the allowed two-second pose
            # gap; reconnect explicitly rather than pretending stale poses live.
            two.close()
            two,k4,_=shared.join(stack,ctx,ap,rp,tokens[1],bind2)
            assert k4!=k2 and k4[:16]==k3[:16]
            shared.pose(again,1,3)
            time.sleep(.16)
            assert shared.pose(two,1,2)=={k3:(1,3.,0.,0.)}
        else:
            state=command(again,1);assert state==first
            assert claim(again,5,1,first['apartment']['ownershipId'])['apartment'] is None
            other=claim(two,3,0,'stage-apartment')
            assert other['revision']==1 and other['nativeEffects'] is False
        shared.api(ctx,ap,'/v1/logout',{},tokens[0])
        # Revocation immediately fails the next game frame, no post-logout output.
        closed(again,b'P'+struct.pack('!Ifff',2 if args.pose_only else 1,1.,0.,0.))
        closed(two,b'Q')
        assert stage['node'].poll() is None and stage['transport'].poll() is None
        if args.pose_only:no_domain_schema(stage)
        root=stage['der'].parent
        print('PASS two isolated roster logins, generation-only TLS, reciprocal poses, reconnect, '+('domain unavailable' if args.pose_only else 'virtual property equality')+', no rewards, logout and responsive HTTPS')
    assert not root.exists() and all(not p.exists() for p in files)
    assert stage['node'].poll() is not None and stage['transport'].poll() is not None
    for port in (a,b):
        with socket.socket() as s:
            s.settimeout(.5)
            assert s.connect_ex((HOST,port))!=0
    print('PASS isolated service, credential files, certificate and ports cleaned up')

if __name__=='__main__':main()
