#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run compiled verified-hit fixture through a loopback-only receipt fault proxy.
Usage: relay_verified_hit_receipt_proxy.py <exact relay> <compiled fixture>
Drops first receipt, duplicates that older receipt immediately before the second
receipt. No fixed listen/discovery port or external traffic.
"""
import selectors,socket,subprocess,sys,time
from pathlib import Path

def udp():
    s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);s.bind(('127.0.0.1',0));return s

def main():
    if len(sys.argv)!=3: raise SystemExit(__doc__)
    relay,fixture=map(lambda p:str(Path(p).resolve()),sys.argv[1:]);s=udp();rp=s.getsockname()[1];s.close();assert rp not in (27890,27891)
    server=subprocess.Popen([relay,'--bind','127.0.0.1','--port',str(rp),'--discovery-port','0'],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
    clients={};proxy=udp();port=proxy.getsockname()[1];assert port not in (27890,27891,rp);sel=selectors.DefaultSelector();sel.register(proxy,selectors.EVENT_READ,None);child=None
    old=None;first_seq=None;first_packet=None;first_count=0;dropped=0;duplicated=0
    try:
        ready=server.stdout.readline();assert f'listening 127.0.0.1:{rp}' in ready,ready
        child=subprocess.Popen([fixture,str(port)],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
        deadline=time.monotonic()+40
        while child.poll() is None and time.monotonic()<deadline:
            for key,_ in sel.select(.02):
                if key.data is None:
                    data,addr=proxy.recvfrom(65535);assert addr[0]=='127.0.0.1'
                    if addr not in clients:
                        upstream=udp();upstream.connect(('127.0.0.1',rp));clients[addr]=upstream;sel.register(upstream,selectors.EVENT_READ,addr)
                    if data[:8]==b'LLS9HIT1':
                        seq=data[24:32]
                        if first_seq is None:first_seq=seq;first_packet=data
                        if seq==first_seq:assert first_packet==data;first_count+=1
                    clients[addr].send(data)
                else:
                    addr=key.data;data=key.fileobj.recv(65535)
                    if data[:8]==b'LLS9RCP1':
                        seq=data[24:32]
                        if first_seq==seq and not dropped:old=data;dropped=1;continue
                        if old is not None and seq!=first_seq and not duplicated:proxy.sendto(old,addr);duplicated=1
                    proxy.sendto(data,addr)
        assert child.poll() is not None,'fixture timeout';out=child.stdout.read();print(out.strip());assert child.returncode==0,out
        assert dropped==1 and duplicated==1 and first_count>=2,(dropped,duplicated,first_count)
        print(f'Actual proxy PASS: dropped first receipt, retransmitted immutable event {first_count} times, injected one stale receipt')
    finally:
        if child and child.poll() is None:child.terminate();child.wait(timeout=5)
        for upstream in clients.values():upstream.close()
        sel.close();proxy.close();server.terminate();server.wait(timeout=5)
if __name__=='__main__':main()
