#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Disposable real catalog retirement: Node SQLite, Go TLS, C# and Swift/CID2.

The first issuer registers a throwaway account with a configured model. After
it stops, an offline test-only trusted award fixture uses the real Entry and
properties APIs to seed one entitlement. Restart with the model removed.
No new network award verb, production config, account data or native effects.
"""
import contextlib
import os
from pathlib import Path
import secrets
import ssl
import subprocess
import sys
import tempfile
import time

from verify_domain import ROOT, HOST, ISSUER, free_port, start, post, join, command, closed
from importlib.machinery import SourceFileLoader
import importlib.util

def fixture_module(name, filename):
    spec = importlib.util.spec_from_loader(name, SourceFileLoader(name,str(ROOT/filename)))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module

mac = fixture_module("retired_mac_helpers","verify-macos-swift-domain.py")
win = fixture_module("retired_win_helpers","verify-windows-domain-client.py")

SEED = """
import assert from 'node:assert/strict';
import { DatabaseSync } from 'node:sqlite';
import { randomBytes } from 'node:crypto';
import { createEntry } from './entry.mjs';
import { createProperties } from './properties.mjs';
const db=new DatabaseSync(process.env.FIXTURE_DB);
db.exec('PRAGMA foreign_keys=ON');
const accountId=process.env.FIXTURE_ACCOUNT;
const hashed=db.prepare('SELECT hash FROM sessions WHERE account_id=?').get(accountId).hash;
const scope={version:1,server:'official-community',context:'Community',mode:'Freeroam'};
const challenge=randomBytes(32).toString('base64url');
const reject=(status,msg)=>{throw Object.assign(new Error(msg),{status});};
const entry=createEntry(db,Date.now,reject,()=>performance.now());
const input={...scope,challenge,previous:null};
const {ticket}=entry.issue(input,{account:{id:accountId},hashed});
const grant=entry.redeem({...input,ticket});
const actor={...scope,accountId,binding:grant.binding};
const catalog={apartments:[{id:'unit-a',label:'Fixture apartment A'},{id:'unit-b',label:'Fixture apartment B'}],
 garages:[{id:'garage-a',label:'Fixture garage A',capacity:2},{id:'garage-b',label:'Fixture garage B',capacity:2}],
 vehicleModels:[{id:'model-a',label:'Fixture model A'}]};
const awardId='a'.repeat(32);
const verifyAward=({awardId})=>({awardId,accountId,profile:grant.profile,modelId:'model-a'});
const p=createProperties(db,{catalog,reject,authorize:a=>entry.inspect(a),verifyAward});
p.command(actor,'claimGarage',{revision:0,catalogId:'garage-a'});
const before=p.awardVehicle(actor,{revision:1,awardId});
assert.equal(before.vehicles[0].model.id,'model-a');
assert.equal(before.revision,2);
const retired=createProperties(db,{catalog:{...catalog,vehicleModels:[]},reject,authorize:a=>entry.inspect(a),verifyAward});
assert.deepEqual(retired.view(actor).vehicles[0].model,{id:'model-a',label:'Unavailable catalog entry',available:false});
assert.throws(()=>retired.awardVehicle(actor,{revision:2,awardId:'b'.repeat(32)}),{status:403});
assert.equal(retired.view(actor).revision,2);
console.log(JSON.stringify({vehicle:before.vehicles[0].vehicleId,ownership:before.garage.ownershipId}));
db.close();
"""

def run(binary, client, native=None):
    with tempfile.TemporaryDirectory(prefix='ll-retired-') as work, contextlib.ExitStack() as stack:
        tmp=Path(work)
        cert,key,der=mac.cert_pair(tmp,'test')
        api,relay=free_port(),free_port()
        assert api!=relay
        env=dict(PATH=os.environ['PATH'],LL_COMMUNITY_ENTRY_KEY=secrets.token_urlsafe(32),
            LL_COMMUNITY_DOMAIN_KEY=secrets.token_urlsafe(32),LL_COMMUNITY_ADMIN_KEY=secrets.token_urlsafe(32),
            FIXTURE_DB=str(tmp/'fixture.sqlite'),FIXTURE_NATIVE='1',FIXTURE_API=str(api))
        # Initial operator configuration really includes the model. One offline
        # trusted award is seeded; no player or domain action grants vehicles.
        with contextlib.ExitStack() as initial:
            start(initial,['node','--input-type=module','-e',ISSUER.replace('vehicleModels:[]',
                "vehicleModels:[{id:'model-a',label:'Fixture model A'}]")],env,cwd=ROOT.parent)
            created=post(api,'/v1/accounts',{'username':'retired-fixture','password':secrets.token_urlsafe(24)},status=201)
        import json
        account,token=created['account']['id'],created['token']
        old=json.loads(subprocess.check_output(['node','--input-type=module','-e',SEED],env=dict(env,FIXTURE_ACCOUNT=account),cwd=ROOT.parent,text=True))
        start(stack,['node','--input-type=module','-e',ISSUER],env,cwd=ROOT.parent)
        start(stack,[binary,'-cert',str(cert),'-key',str(key),'-api',str(api),'-port',str(relay),'-domain'],env)
        ctx=ssl.create_default_context(cafile=str(cert))
        s,_,_=join(stack,ctx,api,relay,token)
        prior=command(s,1)
        assert prior['revision']==2 and prior['garage']['ownershipId']==old['ownership']
        assert prior['vehicles']==[{'vehicleId':old['vehicle'],'model':{'id':'model-a','label':'Unavailable catalog entry','available':False},'status':'virtual-entitlement'}]
        assert command(s,2)['vehicleModels']==[]
        closed(s,b'Q')
        time.sleep(.3)
        serverctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        serverctx.minimum_version=ssl.TLSVersion.TLSv1_3
        serverctx.load_cert_chain(cert,key)
        if native is None:
            https=win.edge(stack,serverctx,api)
            args=['dotnet',client,'--retired-domain',str(relay)]
            clientenv=dict(os.environ,SSL_CERT_FILE=str(cert),LL_COMMUNITY_ORIGIN=f'https://{HOST}:{https}')
            data=token+'\n'
        else:
            import threading
            proxy=mac.http.server.ThreadingHTTPServer((HOST,0),mac.Proxy)
            proxy.issuer=api
            proxy.socket=serverctx.wrap_socket(proxy.socket,server_side=True)
            worker=threading.Thread(target=proxy.serve_forever,daemon=True);worker.start()
            def stop_proxy():
                proxy.shutdown();proxy.server_close();worker.join(timeout=5)
            stack.callback(stop_proxy)
            args=[client,str(proxy.server_port),str(relay),str(der),str(cert),native]
            clientenv={'PATH':os.environ['PATH']}
            data=account+'\n'+token+'\n'
        result=subprocess.run(args,input=data,text=True,env=clientenv,stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=65)
        assert token not in result.stdout and token not in result.stderr
        assert result.returncode==0,(result.returncode,result.stderr)
        print(result.stdout.strip())
        time.sleep(.3)
        s,_,_=join(stack,ctx,api,relay,token)
        after=command(s,1)
        assert after['revision']==3 and after['garage']['id']=='garage-b'
        assert after['garage']['ownershipId']!=old['ownership'] and after['vehicles']==prior['vehicles']
        assert after['nativeEffects'] is False and command(s,9)=={'points':0,'completions':0,'best':[]}
        closed(s,b'Q')
        print('PASS real retired model read/transfer and exact durable entitlement through independent TLS peer')

if __name__=='__main__':
    if len(sys.argv)!=5:
        raise SystemExit('usage: verify-retired-model.py <Go binary> <C# Fixture.dll> <Swift fixture> <C++ native child>')
    go,winclient,swift,child=[str(Path(p).resolve(strict=True)) for p in sys.argv[1:]]
    run(go,winclient);run(go,swift,child)
