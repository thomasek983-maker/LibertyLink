#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Real localhost relay; delay/reorder only held-membership ACKs.
import heapq, select, socket, subprocess, threading, time, sys, tempfile
from pathlib import Path
assert len(sys.argv)==3, "usage: script relay fixture"
relay_exe,fixture=map(lambda p:str(Path(p).resolve()),sys.argv[1:])
from run_native_regressions import start_relay, stop as stop_relay
for mode in ('no-callback','fast-known','fast-unknown','slow-known','slow-reordered','expiry-edge'):
 folder=tempfile.TemporaryDirectory(prefix='held-lease-slow-ack-')
 relay,port=start_relay(Path(relay_exe),Path(folder.name))
 face=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);face.bind(('127.0.0.1',0));up=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);up.connect(('127.0.0.1',port));stop=threading.Event()
 stats={'sent_lease':0,'received_lease_ack':0,'delivered_lease_ack':0,'client_pkt':0};edges=[]
 def proxy():
  target=None;queue=[];k=0
  while not stop.is_set():
   for s in select.select([face,up],[],[],0.005)[0]:
    if s is face:
     payload,target=face.recvfrom(65536)
     stats['client_pkt']+=1
     if payload[:8]==b'LLN3KU00':
      stats['sent_lease']+=1;edges.append(('tx',int.from_bytes(payload[28:32],'big'),time.monotonic()))
     up.send(payload)
    else:
     payload=up.recv(65536)
     if target is None:continue
     if payload[:8]==b'LLN3KD00':
      stats['received_lease_ack']+=1
      k+=1
      delay=.085
      if mode=='slow-reordered' and k%2:delay=.80
      if mode=='expiry-edge' and k<=8:delay=3.50
      heapq.heappush(queue,(time.monotonic()+delay,k,payload,target))
      if mode=='slow-reordered':
       heapq.heappush(queue,(time.monotonic()+delay+.021,k+1000,payload,target))
     else:face.sendto(payload,target)
   while queue and queue[0][0]<=time.monotonic():
    _,_,payload,target=heapq.heappop(queue);face.sendto(payload,target);stats['delivered_lease_ack']+=1;edges.append(('rx',int.from_bytes(payload[28:32],'big'),time.monotonic()))
 thread=threading.Thread(target=proxy);thread.start()
 try:
  r=subprocess.run([fixture,str(face.getsockname()[1]),str(port),mode],capture_output=True,text=True,timeout=18)
  print(r.stdout.strip(),flush=True)
  print(mode,stats,flush=True)
  if edges:
   base=edges[0][2];print('ack edges',[(a,b,round(c-base,3)) for a,b,c in edges[:16]],flush=True)
   if mode in ('slow-known','slow-reordered','expiry-edge'):
    assert stats['received_lease_ack']>=5 and stats['delivered_lease_ack']>=5
   received=[seq for kind,seq,at in edges if kind=='rx']
   if mode=='slow-reordered':
    assert received.index(2)<received.index(1) and received.count(2)>=2
   if mode=='expiry-edge':
    assert received[0]==9
  if mode=='no-callback':assert stats['sent_lease']==0
  if r.returncode:raise RuntimeError('probe failed: '+r.stderr)
 finally:
  stop.set();thread.join();face.close();up.close();stop_relay(relay);folder.cleanup()
