#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Delay only real observed world-age status responses on localhost.
import heapq, select, socket, subprocess, threading, time, sys, tempfile
from pathlib import Path
assert len(sys.argv)==3,"usage: harness relay fixture"
relay_exe,fixture=map(lambda p:Path(p).resolve(),sys.argv[1:])
from run_native_regressions import start_relay, stop
for mode in ('ordered','reordered'):
 with tempfile.TemporaryDirectory() as folder:
  relay,port=start_relay(relay_exe,Path(folder))
  face=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);face.bind(('127.0.0.1',0))
  up=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);up.connect(('127.0.0.1',port));closing=threading.Event()
  stats={'queries':0,'ack_received':0,'ack_delivered':0};edges=[]
  def proxy():
   target=None;queue=[];k=0
   while not closing.is_set():
    for s in select.select([face,up],[],[],0.005)[0]:
     if s is face:
      payload,target=face.recvfrom(65536)
      if payload[:8]==b'LLW2QRY2':
       stats['queries']+=1;edges.append(('tx',int.from_bytes(payload[24:28],'big'),time.monotonic()))
      up.send(payload)
     else:
      payload=up.recv(65536)
      if target is None:continue
      if payload[:8]==b'LLW2DN02':
       stats['ack_received']+=1;k+=1
       delay=.085
       if mode=='reordered' and k%2:delay=.46
       heapq.heappush(queue,(time.monotonic()+delay,k,payload,target))
       if mode=='reordered':heapq.heappush(queue,(time.monotonic()+delay+.021,k+1000,payload,target))
      else:face.sendto(payload,target)
    while queue and queue[0][0]<=time.monotonic():
     _,_,payload,target=heapq.heappop(queue);face.sendto(payload,target);stats['ack_delivered']+=1;edges.append(('rx',int.from_bytes(payload[36:40],'big'),time.monotonic()))
  thread=threading.Thread(target=proxy);thread.start()
  try:
   r=subprocess.run([str(fixture),str(port),str(face.getsockname()[1])],capture_output=True,text=True,timeout=25)
   print(r.stdout,flush=True);print(stats,flush=True)
   base=edges[0][2];print('age status edges',[(a,b,round(c-base,3)) for a,b,c in edges[:36]],flush=True)
   assert stats['ack_received']>=10 and stats['ack_delivered']>=10
   if mode=='reordered':
    order=[seq for kind,seq,at in edges if kind=='rx']
    assert any(order[i]>order[i+1] for i in range(len(order)-1)) and len(order)>len(set(order))
   if r.returncode:raise RuntimeError('probe failed: '+r.stderr)
  finally:
   closing.set();thread.join();face.close();up.close();stop(relay)
