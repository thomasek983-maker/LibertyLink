#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual closed-roster Node + Go TLS scene-clock QA (not actual GTA)."""
import argparse, contextlib, importlib.util, json, socket, ssl, struct, time
from pathlib import Path
HERE=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('shared',HERE/'verify-private-stage.py')
shared=importlib.util.module_from_spec(spec);spec.loader.exec_module(shared)
from verify_domain import exact,closed,command
module=shared.module
HOST=module.HOST

def scene(s,key):
    s.sendall(b'W')
    data=exact(s,36)
    assert data[:1]==b'w' and data[1:25]==key
    tick,minute,weather=struct.unpack('!QHB',data[25:])
    assert minute==(480+tick//2)%1440 and weather==(tick//360)%3
    return tick,minute,weather

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('go',type=Path);parser.add_argument('--managed',type=Path);args=parser.parse_args()
    binary=args.go.resolve(strict=True)
    a,b=module.free_port(),module.free_port()
    while a==b:b=module.free_port()
    with module.stage(binary,a,b,qa_users=2,pose_only=True,scene_clock=True) as stage,contextlib.ExitStack() as stack:
        ap=shared.forward(stack,a);rp=shared.forward(stack,b)
        ctx=ssl.create_default_context(cafile=str(stage['pem']))
        assert stage['sceneClock'] and stage['poseOnly']
        listing=shared.api(ctx,ap,'/v1/servers')['servers'][0]
        assert not listing['online'] and not listing['joinable']
        credentials=[json.loads(p.read_bytes()) for p in stage['testers']]
        tok=[shared.api(ctx,ap,'/v1/login',x)['token'] for x in credentials]
        # Request before authentication must never get a scene.
        with ctx.wrap_socket(socket.create_connection((HOST,rp),timeout=5),server_hostname=HOST) as unauthed:
            assert exact(unauthed,4)==b'LCT1';exact(unauthed,43)
            closed(unauthed,b'W')
        one,k1,b1=shared.join(stack,ctx,ap,rp,tok[0])
        two,k2,b2=shared.join(stack,ctx,ap,rp,tok[1])
        assert k1[:16]==k2[:16] and k1!=k2
        t1=scene(one,k1);t2=scene(two,k2)
        assert 0<=t2[0]-t1[0]<=1,(t1,t2)
        if t2[0]==t1[0]:assert t1==t2
        time.sleep(1.05)
        # Pose exchange continues on the same connection; scene is read-only.
        assert shared.pose(one,1,1)=={}
        assert shared.pose(two,1,2)=={k1:(1,1.,0.,0.)}
        t3=scene(one,k1);t4=scene(two,k2)
        assert t3[0]>t1[0] and 0<=t4[0]-t3[0]<=1
        if t4[0]==t3[0]:assert t3==t4
        # A caller cannot send its own time/weather. Unknown trailing command
        # closes the exact socket and the other player's scene remains server-owned.
        closed(one,b'X'+struct.pack('!QHB',0,0,255))
        time.sleep(.6)
        again,k3,b3=shared.join(stack,ctx,ap,rp,tok[0],b1)
        assert k3[:16]==k1[:16] and k3!=k1 and b3!=b1
        t5=scene(again,k3);assert t5[0]>=t3[0]
        other=scene(two,k2);assert 0<=other[0]-t5[0]<=1
        # Rate-limit the scene request; it does not create another session.
        closed(again,b'W')
        time.sleep(.6)
        again,k4,b4=shared.join(stack,ctx,ap,rp,tok[0],b3)
        assert k4[:16]==k1[:16] and k4!=k3
        assert scene(again,k4)[0]>=t5[0]
        assert command(two,7,status=503) is None
        shared.api(ctx,ap,'/v1/logout',{},tok[0])
        time.sleep(.6);closed(again,b'W')
        # Other account remains connected, even after revoked peer's W.
        assert scene(two,k2)[0]>=other[0]
        assert stage['node'].poll() is None and stage['transport'].poll() is None
        closed(two,b'Q')
        root=stage['der'].parent
        print('PASS: closed-roster TLS, one server clock/weather, two authenticated generations, mutation refused, pose continuity, reconnect, rate limit, logout revocation, no rewards')
    assert not root.exists()
    # Opt-in: identical default pose-only stage does not accept W.
    with module.stage(binary,a,b,qa_users=2,pose_only=True) as stage,contextlib.ExitStack() as stack:
        ctx=ssl.create_default_context(cafile=str(stage['pem']))
        cred=json.loads(stage['testers'][0].read_bytes())
        tok=shared.api(ctx,a,'/v1/login',cred)['token']
        peer,_,_=shared.join(stack,ctx,a,b,tok)
        closed(peer,b'W')
    print('PASS: default stage refuses W; no public endpoint or native gameplay activated')
    if args.managed:
        with module.stage(binary,a,b,qa_users=2,pose_only=True,scene_clock=True) as stage,contextlib.ExitStack() as stack:
            ap=shared.forward(stack,a);rp=shared.forward(stack,b)
            credentials=[json.loads(p.read_bytes()) for p in stage['testers']]
            argv=['dotnet',str(args.managed.resolve(strict=True)),str(ap),str(rp),str(stage['der']),stage['sha256'],'--scene-clock']
            clients=[shared.child(stack,argv,x['username']+'\n'+x['password']+'\n','READY') for x in credentials]
            def managed_scene(client,query="SCENE"):
                label,tick,minute,weather=client(query).split()
                tick,minute,weather=map(int,(tick,minute,weather))
                assert label=='SCENE' and minute==(480+tick//2)%1440 and weather==(tick//360)%3
                return tick,minute,weather
            first=managed_scene(clients[0]);second=managed_scene(clients[1])
            assert 0<=second[0]-first[0]<=1
            if first[0]==second[0]:assert first==second
            assert clients[0]('POSE')=='PEERS 0'
            assert clients[1]('POSE')=='PEERS 1'
            later=managed_scene(clients[0],'SCENEPOSE');assert later[0]>=first[0]
            other=managed_scene(clients[1]);assert 0<=other[0]-later[0]<=1
            assert clients[0]('POSE')=='PEERS 1'
            assert clients[0]('PROFILE')=='PROFILE DISABLED'
            assert clients[0]('QUIT')=='QUIT' and clients[1]('QUIT')=='QUIT'
            print('PASS: two compiled managed Windows transport clients against actual Node/Go TLS; same scene clock, pose continuity and disabled rewards')

if __name__=='__main__':main()
