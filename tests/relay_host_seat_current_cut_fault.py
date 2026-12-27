#!/usr/bin/env python3
# Run exact C++ host/guest via loopback-only proxy. Drop later seat rosters,
# preserving the committed positional snapshots, regions and status replies.
import socket,subprocess,sys,time,select,struct,threading
from pathlib import Path
if len(sys.argv)!=3:raise SystemExit('usage: script relay-binary compiled-fixture')
relay_bin,fixture=map(lambda p:str(Path(p).resolve()),sys.argv[1:])
def sock():
 s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);s.bind(('127.0.0.1',0));assert s.getsockname()[1] not in(27890,27891);return s
q=sock();rp=q.getsockname()[1];q.close();front=sock();back=sock();back.connect(('127.0.0.1',rp));stop=threading.Event();client=None;first=None;dropped=0;failure=[]
relay=subprocess.Popen([relay_bin,'--bind','127.0.0.1','--port',str(rp),'--discovery-port','0'])
def proxy():
 global client,first,dropped
 try:
  while not stop.is_set():
   for s in select.select([front,back],[],[],.05)[0]:
    try:
     if s is front:
      b,client=front.recvfrom(65535);back.send(b)
     else:
      b=back.recv(65535)
      if b[:8]==b'LLW2SD00' and len(b)>=44:
       commit=struct.unpack_from('!I',b,36)[0]
       if first is None:first=commit
       if commit!=first:dropped+=1;continue
      if client:front.sendto(b,client)
    except ConnectionRefusedError:continue # listener startup race, client retransmits
 except Exception as e:failure.append(e)
t=threading.Thread(target=proxy);t.start();time.sleep(.35)
try:
 subprocess.run([fixture,str(rp),str(front.getsockname()[1])],check=True,timeout=25)
 assert dropped>0 and not failure,(dropped,failure)
 print('Dropped newer seat datagrams',dropped)
finally:
 stop.set();t.join();front.close();back.close();relay.terminate();relay.wait(timeout=5)
