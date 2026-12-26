"""Disposable Linux restore drill with a fresh, local-only age identity."""
import http.client
import json
import os
from pathlib import Path
import secrets
import socket
import subprocess
import tempfile
from contextlib import contextmanager

root = Path(__file__).resolve().parent


@contextmanager
def service(database):
    with socket.socket() as sock:
        sock.bind(('127.0.0.1',0))
        port = sock.getsockname()[1]
    env = dict(os.environ, LL_TRUST_LOCAL_PROXY='0', LL_COMMUNITY_PORT=str(port),
               LL_COMMUNITY_DATABASE=str(database), LL_COMMUNITY_ADMIN_KEY=secrets.token_urlsafe(32))
    env.pop('LL_COMMUNITY_ENTRY_KEY',None)
    env.pop('LL_COMMUNITY_PUBLIC_ORIGIN',None)
    with subprocess.Popen(['node',root.parent/'server.mjs'],env=env,stdout=subprocess.PIPE) as proc:
        try:
            if not proc.stdout.readline():
                raise RuntimeError('Test service failed to start')
            def call(path, body=None, bearer=None, expected=200):
                client = http.client.HTTPConnection('127.0.0.1',port,timeout=8)
                headers = {'Content-Type':'application/json'}
                if bearer:
                    headers['Authorization']='Bearer '+bearer
                client.request('POST' if body else 'GET',path,json.dumps(body) if body else None,headers)
                response = client.getresponse()
                data = json.loads(response.read())
                client.close()
                if response.status != expected:
                    raise RuntimeError(f'{path} returned {response.status}')
                return data
            yield call
        finally:
            proc.terminate()


with tempfile.TemporaryDirectory() as directory:
    tmp=Path(directory)
    identity=tmp/'test-only.key'
    subprocess.run(['age-keygen','-o',identity],check=True,stderr=subprocess.DEVNULL)
    recipient=subprocess.check_output(['age-keygen','-y',identity],text=True).strip()
    creds={'username':'TestOnly','password':secrets.token_urlsafe(32)}
    db=tmp/'live.sqlite'
    with service(db) as call:
        account=call('/v1/accounts',creds,expected=201)
        subprocess.run(['node',root/'snapshot.mjs',db,tmp/'backup.sqlite'],check=True)
        subprocess.run(['age','-r',recipient,'-o',tmp/'backup.age',tmp/'backup.sqlite'],check=True)
    subprocess.run(['age','-d','-i',identity,'-o',tmp/'restored.sqlite',tmp/'backup.age'],check=True)
    with service(tmp/'restored.sqlite') as call:
        if call('/health')['registrationOpen'] or call('/v1/login',creds)['account']!=account['account']:
            raise RuntimeError('Restore mismatch')
        call('/v1/me',bearer=account['token'],expected=401)
    print('Encrypted backup, fresh restore, login and old session rejection passed')
