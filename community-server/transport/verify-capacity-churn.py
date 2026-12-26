#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Real four-player disposable TLS/Entry capacity and churn acceptance."""
import concurrent.futures
import contextlib
import json
import os
from pathlib import Path
import secrets
import socket
import sqlite3
import ssl
import struct
import subprocess
import sys
import tempfile
import time

from verify_domain import HOST, ROOT, SCOPE, free_port, start, post, exact, closed, command, claim

if not __debug__:
    raise RuntimeError("Run with assertions enabled")

ISSUER = """
import { createCommunity } from './server.mjs';
const apartment = n=>({id:'unit-'+n,label:'Fixture apartment '+n});
const catalog={apartments:[0,1,2,3,4].map(apartment),garages:[],vehicleModels:[]};
const routes=[{id:'fixture-sprint',kind:'CheckpointSprint',checkpoints:[[0,0,0],[60,0,0]],radiusM:5,timeLimitMs:30000,points:25}];
// Only this temporary fixture instance exposes the empty ledger. No native
// authority or observe calls are installed; all P samples remain untrusted.
const domainConfig={key:process.env.LL_COMMUNITY_DOMAIN_KEY,catalog,routes,verifiedNativeAdapter:true};
const server=createCommunity({database:process.env.FIXTURE_DB,adminKey:process.env.LL_COMMUNITY_ADMIN_KEY,
 entryKey:process.env.LL_COMMUNITY_ENTRY_KEY,domainConfig});
server.listen(Number(process.env.FIXTURE_API),'127.0.0.1',()=>console.log('fixture ready'));
"""

def connect(stack, ctx, port):
    raw = stack.enter_context(socket.create_connection((HOST, port), timeout=6))
    sock = stack.enter_context(ctx.wrap_socket(raw, server_hostname=HOST))
    assert sock.version() == 'TLSv1.3' and exact(sock, 4) == b'LCT1'
    return sock, exact(sock, 43).decode()

def admit(stack, ctx, api, port, token, previous=None, denied=False):
    sock, challenge = connect(stack, ctx, port)
    ticket = post(api, '/v1/entry', dict(SCOPE, challenge=challenge, previous=previous), token)['ticket']
    sock.sendall((('r'+previous if previous else 'j')+ticket).encode())
    if denied:
        closed(sock)
        sock.close()
        return None
    assert exact(sock, 1) == b'B'
    peer = exact(sock, 24)
    assert int.from_bytes(peer[16:], 'big') > 0
    return sock, peer, exact(sock, 43).decode()

class Peer:
    def __init__(self, index, admission):
        self.index = index
        self.sock, self.key, self.binding = admission
        self.sequence = 0
        self.last_seen = {}

    @staticmethod
    def sample(index, sequence):
        # Exact binary float coordinates, bounded movement and identity marker.
        phase = (sequence-1) % 30
        return struct.pack('!Ifff', sequence, float(4*min(phase,30-phase)), float(index*10), 0.)

    def exchange(self, sequence):
        self.sock.sendall(b'P'+self.sample(self.index, sequence))
        assert exact(self.sock, 1) == b'T'
        count = exact(self.sock, 1)[0]
        assert count <= 3
        result = {}
        for _ in range(count):
            key = exact(self.sock, 24)
            assert key != self.key and key not in result
            result[key] = exact(self.sock, 16)
        return result

def batch(pool, peers, expected, period=.25, complete=True, retiring=None):
    """Concurrent writes/reads; no overlapping operations on one TLS stream."""
    before = time.monotonic()
    peer_by_key = {p.key:p for p in peers}
    assert len(peer_by_key) == len(peers)
    for p in peers:
        p.sequence += 1
    futures = {p:pool.submit(p.exchange, p.sequence) for p in peers}
    for p, future in futures.items():
        state = future.result(timeout=7)
        allowed = expected - {p.key}
        assert state.keys() <= allowed, 'unexpected or retired peer identity'
        if complete:
            assert state.keys() == allowed, 'fresh peer missing from bounded snapshot'
        for key, wire in state.items():
            if retiring is not None and key == retiring.key:
                assert wire == Peer.sample(retiring.index,retiring.sequence), 'idle snapshot altered'
                continue
            other = peer_by_key[key]
            seen = struct.unpack('!I', wire[:4])[0]
            assert max(1, other.sequence-1) <= seen <= other.sequence, 'stale or future sequence'
            assert wire == Peer.sample(other.index, seen), 'cross-peer pose mixup'
            assert seen >= p.last_seen.get(key, 0), 'sequence regressed'
            p.last_seen[key] = seen
    delay = period-(time.monotonic()-before)
    if delay > 0:
        time.sleep(delay)

def verify_grant(api, key, account, binding, status=200):
    return post(api, '/internal/v1/inspect', dict(SCOPE, accountId=account, binding=binding), key, status=status)

def main():
    executable = sys.argv[1:] or ['./community-transport']
    with tempfile.TemporaryDirectory(prefix='ll-capacity-') as tmp:
        tmp = Path(tmp)
        cert, key = tmp/'cert.pem', tmp/'key.pem'
        subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-subj','/CN=fixture',
                        '-addext','subjectAltName=IP:127.0.0.1','-days','1','-keyout',key,'-out',cert],
                        check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        ctx = ssl.create_default_context(cafile=str(cert))
        entry, domain, admin = (secrets.token_urlsafe(32) for _ in range(3))
        db = tmp/'fixture.sqlite'
        api, port = free_port(), free_port()
        while port == api:
            port = free_port()
        env = dict(PATH=os.environ['PATH'], LL_COMMUNITY_ENTRY_KEY=entry,
                   LL_COMMUNITY_DOMAIN_KEY=domain, LL_COMMUNITY_ADMIN_KEY=admin,
                   FIXTURE_DB=str(db), FIXTURE_API=str(api))
        with contextlib.ExitStack() as stack:
            start(stack,['node','--input-type=module','-e',ISSUER],env,cwd=ROOT.parent)
            start(stack,executable+['-api',str(api),'-port',str(port),'-cert',str(cert),'-key',str(key),'-domain'],env)
            pool = stack.enter_context(concurrent.futures.ThreadPoolExecutor(max_workers=4))
            passwords = [secrets.token_urlsafe(24) for _ in range(5)]
            users = [post(api,'/v1/accounts',dict(username='capacity-'+str(i),password=passwords[i]),status=201)
                     for i in range(5)]
            tokens = [u['token'] for u in users]
            accounts = [u['account']['id'] for u in users]
            assert len(set(accounts)) == 5
            # Race four distinct admissions into the full room.
            # Socket registration stays on the main thread; only wire redeem
            # runs concurrently, avoiding a shared ExitStack race.
            pending = [connect(stack,ctx,port) for _ in range(4)]
            tickets = [post(api,'/v1/entry',dict(SCOPE,challenge=ch,previous=None),tokens[i])['ticket']
                       for i,(_,ch) in enumerate(pending)]
            def redeem(i):
                sock = pending[i][0]
                sock.sendall(('j'+tickets[i]).encode())
                assert exact(sock,1) == b'B'
                return sock, exact(sock,24), exact(sock,43).decode()
            peers = [Peer(i, f.result(timeout=7)) for i,f in enumerate([pool.submit(redeem,i) for i in range(4)])]
            all_keys = {p.key for p in peers}
            epoch = peers[0].key[:16]
            assert len(all_keys) == 4 and all(p.key[:16] == epoch for p in peers)
            grants = [verify_grant(api,entry,accounts[p.index],p.binding) for p in peers]
            profiles = [g['profile'] for g in grants]
            assert len(set(profiles)) == 4
            assert all(g['accountId'] == accounts[i] and g['saveKey'] == 'community/v1/'+profiles[i]+'/world'
                       and g['permissions'] == dict(lanHost=False,trainer=False,op=False,campaign=False,admin=False)
                       for i,g in enumerate(grants))
            for i,p in enumerate(peers):
                verify_grant(api,entry,accounts[(i+1)%4],p.binding,403)
            admit(stack,ctx,api,port,tokens[4],denied=True)
            ownership = []
            for p in peers:
                state = claim(p.sock,3,0,'unit-'+str(p.index))
                assert state['revision'] == 1 and state['apartment']['id'] == 'unit-'+str(p.index)
                ownership.append(state['apartment']['ownershipId'])
            assert len(set(ownership)) == 4
            for p in peers:
                assert command(p.sock,1)['apartment']['ownershipId'] == ownership[p.index]
                claim(p.sock,5,1,ownership[(p.index+1)%4],403)
            batch(pool,peers,all_keys,complete=False)
            # Sustained genuine four-way traffic. No fabricated benchmark:
            # record completed exchanges and elapsed time, bound each round.
            begin = time.monotonic()
            rounds = 0
            while time.monotonic()-begin < 36:
                batch(pool,peers,all_keys)
                rounds += 1
            elapsed = time.monotonic()-begin
            assert 36 <= elapsed < 45 and rounds >= 120
            print(f'PASS four simultaneous peers: {rounds*4} verified P/T exchanges in {elapsed:.1f} s',flush=True)
            def no_reward(p):
                assert command(p.sock,9) == dict(points=0,completions=0,best=[])
                assert command(p.sock,8) == dict(active=None,lastResult=None)
            list(pool.map(no_reward,peers))
            # All other sockets may not have recent samples after domain reads.
            batch(pool,peers,all_keys,complete=False)
            # Exact generation replacement while full: the old socket closes,
            # and its observation is absent even before the new actor sends P.
            old = peers[1]
            peers[1] = Peer(1,admit(stack,ctx,api,port,tokens[1],old.binding))
            newer = peers[1]
            assert newer.key[:16] == epoch and newer.key not in all_keys and newer.binding != old.binding
            closed(old.sock)
            verify_grant(api,entry,accounts[1],old.binding,403)
            assert verify_grant(api,entry,accounts[1],newer.binding)['profile'] == profiles[1]
            all_keys.add(newer.key)
            active = [p for p in peers if p is not newer]
            active_keys = {p.key for p in active}
            batch(pool,active,active_keys)
            admit(stack,ctx,api,port,tokens[4],denied=True)
            assert command(newer.sock,1)['apartment']['ownershipId'] == ownership[1]
            batch(pool,peers,{p.key for p in peers},complete=False)
            batch(pool,peers,{p.key for p in peers})
            # Q frees exactly one reservation; new fifth user can then join.
            quitter = peers[3]
            closed(quitter.sock,b'Q')
            fifth = Peer(4,admit(stack,ctx,api,port,tokens[4]))
            assert fifth.key[:16] == epoch and fifth.key not in all_keys
            all_keys.add(fifth.key)
            verify_grant(api,entry,accounts[3],quitter.binding,403)
            fifth_grant = verify_grant(api,entry,accounts[4],fifth.binding)
            assert fifth_grant['profile'] not in profiles
            peers[3] = fifth
            assert command(fifth.sock,1) == dict(revision=0,apartment=None,garage=None,vehicles=[],nativeEffects=False)
            claim(fifth.sock,5,0,ownership[3],403)
            state = claim(fifth.sock,3,0,'unit-4')
            ownership.append(state['apartment']['ownershipId'])
            assert state['revision'] == 1 and state['apartment']['id'] == 'unit-4'
            batch(pool,peers,{p.key for p in peers},complete=False)
            batch(pool,peers,{p.key for p in peers})
            # Logout revokes a still-connected exact binding. It must vanish
            # from every live snapshot and release its slot without a Q.
            revoked = peers.pop(2)
            post(api,'/v1/logout',{},tokens[2])
            verify_grant(api,entry,accounts[2],revoked.binding,403)
            batch(pool,peers,{p.key for p in peers})
            closed(revoked.sock)
            returned = Peer(3,admit(stack,ctx,api,port,tokens[3]))
            assert returned.key[:16] == epoch and returned.key not in all_keys
            all_keys.add(returned.key)
            assert verify_grant(api,entry,accounts[3],returned.binding)['profile'] == profiles[3]
            assert command(returned.sock,1)['apartment']['ownershipId'] == ownership[3]
            peers.append(returned)
            batch(pool,peers,{p.key for p in peers},complete=False)
            batch(pool,peers,{p.key for p in peers})
            # Do not accelerate either clock. A silent actor's observation
            # becomes stale, its socket closes at 20 s but its reservation
            # intentionally persists until the 90 s unrenewed lease expires.
            idle = peers.pop(0)
            last = time.monotonic()
            live_keys = {p.key for p in peers}
            flags = set()
            while time.monotonic()-last < 96:
                age = time.monotonic()-last
                if age < 2.5:
                    # The previous sample can still be fresh; explicitly drain it.
                    batch(pool,peers,live_keys|{idle.key},complete=False,period=.5,retiring=idle)
                else:
                    batch(pool,peers,live_keys,period=.5)
                if age >= 23 and 'socket' not in flags:
                    closed(idle.sock)
                    flags.add('socket')
                if age >= 30 and 'reserved' not in flags:
                    verify_grant(api,entry,accounts[0],idle.binding)
                    # A fifth account has a valid new bearer but cannot take a
                    # disconnected, still-reserved seat until the real lease expires.
                    tokens[2] = post(api,'/v1/login',dict(username='capacity-2',password=passwords[2]))['token']
                    admit(stack,ctx,api,port,tokens[2],denied=True)
                    post(api,'/v1/entry',dict(SCOPE,challenge=secrets.token_urlsafe(32),previous=None),tokens[0],status=409)
                    flags.add('reserved')
                if age >= 94:
                    verify_grant(api,entry,accounts[0],idle.binding,403)
                    flags.add('expired')
            assert flags == {'socket','reserved','expired'}
            renewed = Peer(0,admit(stack,ctx,api,port,tokens[0]))
            assert renewed.key[:16] == epoch and renewed.key not in all_keys
            assert verify_grant(api,entry,accounts[0],renewed.binding)['profile'] == profiles[0]
            assert command(renewed.sock,1)['apartment']['ownershipId'] == ownership[0]
            peers.append(renewed)
            batch(pool,peers,{p.key for p in peers},complete=False)
            batch(pool,peers,{p.key for p in peers})
            # Account 0's synthetic P samples traversed both route checkpoints
            # during sustained traffic, but P/T provides no job/reward authority.
            for p in peers:
                assert command(p.sock,9) == dict(points=0,completions=0,best=[])
                command(p.sock,10,b'fixture-sprint',409)
                assert command(p.sock,8) == dict(active=None,lastResult=None)
                assert command(p.sock,9) == dict(points=0,completions=0,best=[])
                assert command(p.sock,1)['apartment']['ownershipId'] == ownership[p.index]
                closed(p.sock,b'Q')
        with sqlite3.connect(db) as conn:
            actual = conn.execute('SELECT account_id,profile FROM community_profiles').fetchall()
            assert dict(actual) == dict(zip(accounts,profiles+[fifth_grant['profile']]))
            actual = conn.execute('SELECT account_id,profile,revision,apartment_id,apartment_ownership FROM community_property_accounts').fetchall()
            assert set(actual) == {(accounts[i],(profiles+[fifth_grant['profile']])[i],1,'unit-'+str(i),ownership[i]) for i in range(5)}
            assert conn.execute('SELECT COUNT(*) FROM community_activity_receipts').fetchone() == (0,)
            assert conn.execute('SELECT COUNT(*) FROM community_property_vehicles').fetchone() == (0,)
        print('PASS full fifth denial, exact reconnect, Q/revoke release, real idle expiry, isolated five profiles, zero rewards')

if __name__ == '__main__':
    main()
