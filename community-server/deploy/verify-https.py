"""Linux staging regression with a disposable SQLite DB and loopback-only certificate."""
from contextlib import ExitStack
from pathlib import Path
import http.client
import json
import os
import secrets
import socket
import shutil
import ssl
import subprocess
import tempfile
import time

root = Path(__file__).resolve().parent
portal = 'https://portal.example'


def port():
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        return sock.getsockname()[1]


def wait_ready(proc, number):
    for _ in range(100):
        if proc.poll() is not None:
            raise RuntimeError('Service stopped before accepting connections')
        try:
            with socket.create_connection(('127.0.0.1', number), timeout=1):
                return
        except OSError:
            time.sleep(.1)
    raise TimeoutError('Service did not start')


def check(conn, method, path, status, headers=None, body=None):
    conn.request(method, path, headers=headers or {}, body=body)
    res = conn.getresponse()
    res.read()
    if res.status != status:
        raise RuntimeError(f'{method} {path} expected {status}, got {res.status}')
    return res


with tempfile.TemporaryDirectory() as d, ExitStack() as stack:
    local = Path(d)
    cert = local / 'cert.pem'
    key = local / 'key.pem'
    env = dict(os.environ, XDG_DATA_HOME=d, XDG_CONFIG_HOME=d,
               LL_API_HOST='staging.invalid', DOTNET_CLI_TELEMETRY_OPTOUT='1')
    subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-days','1',
                    '-subj','/CN=127.0.0.1','-addext','subjectAltName=IP:127.0.0.1',
                    '-keyout',key,'-out',cert], check=True, stderr=subprocess.DEVNULL)
    subprocess.run(['caddy','validate','--config',root/'Caddyfile','--adapter','caddyfile'],
                   env=env, check=True)
    api = port()
    secret = secrets.token_urlsafe(32)
    node = stack.enter_context(subprocess.Popen(['node',root.parent/'server.mjs'],env=dict(env,
        LL_TRUST_LOCAL_PROXY='1', LL_ENABLE_REGISTRATION='1', LL_COMMUNITY_ENTRY_KEY=secrets.token_urlsafe(32), LL_COMMUNITY_PORT=str(api), LL_COMMUNITY_ADMIN_KEY=secret,
        LL_COMMUNITY_DATABASE=str(local/'accounts.sqlite'), LL_COMMUNITY_PUBLIC_ORIGIN=portal)))
    stack.callback(node.terminate)
    wait_ready(node, api)
    edge = port()
    site = (root/'Caddyfile').read_text().replace('127.0.0.1:8080',f'127.0.0.1:{api}')
    site = site.replace('{$LL_API_HOST} {',f'https://127.0.0.1:{edge} {{\n bind 127.0.0.1\n tls {cert} {key}')
    config = local/'Caddyfile'
    config.write_text('{\n admin off\n auto_https disable_redirects\n}\n'+site)
    proxy = stack.enter_context(subprocess.Popen(['caddy','run','--config',config,'--adapter','caddyfile'],env=env))
    stack.callback(proxy.terminate)
    wait_ready(proxy, edge)
    context = ssl.create_default_context(cafile=str(cert))
    # Reuse the read-only public readiness checker while TLS trust is scoped
    # to this exact disposable fixture certificate.
    import importlib.util
    spec=importlib.util.spec_from_file_location('public_check',root/'check-public.py')
    checker=importlib.util.module_from_spec(spec);spec.loader.exec_module(checker)
    observed=checker.verification(f'https://127.0.0.1:{edge}',portal,context=context)
    assert observed['https']=='verified' and observed['portalCORS']=='verified'
    assert observed['registrationOpen'] is False and observed['gameplayJoinable'] is False
    assert observed['publicAdminRoutes']=='hidden' and observed['actualGameplayVerified'] is False
    print('Public HTTPS readiness checker passed without sending any credential.')

    public = http.client.HTTPSConnection('127.0.0.1',edge,context=context,timeout=5)
    check(public,'GET','/health',200,{'X-Real-IP':'invalid'})
    check(public,'GET','/v1/admin/settings',404)
    check(public,'POST','/v1/room/join',404)
    for op in ['redeem','check','close']:
        check(public,'POST','/internal/v1/'+op,404)
    check(public,'OPTIONS','/v1/accounts',403,{'Origin':'https://untrusted.example'})
    preflight = check(public,'OPTIONS','/v1/accounts',204,{'Origin':portal,'Access-Control-Request-Method':'POST'})
    if preflight.getheader('Access-Control-Allow-Origin') != portal:
        raise RuntimeError('Unexpected allowed origin')
    check(public,'POST','/v1/accounts',403,{'Content-Type':'application/json'},
          json.dumps(dict(username='Closed',password=secrets.token_hex(16))))
    direct = http.client.HTTPConnection('127.0.0.1',api,timeout=5)
    check(direct,'PATCH','/v1/admin/settings',200,{'X-Real-IP':'127.0.0.1',
        'Authorization':'Bearer '+secret,'Content-Type':'application/json'},'{"allowRegistration":true}')
    direct.close()
    if shutil.which('swiftc'):
        source = (root.parents[1]/'desktop/macos/LauncherDashboard.swift').read_text()
        code = source[source.index('// BEGIN CommunityEntryV1'):source.index('@MainActor final class CommunityAccount')]
        swift = local/'Client.swift'
        swift.write_text('import Foundation\n#if canImport(FoundationNetworking)\nimport FoundationNetworking\n#endif\n'+code+(root/'client/EntryProbe.swift').read_text())
        subprocess.run(['swiftc','-swift-version','5','-parse-as-library',swift,
                        '-o',local/'swift-entry'],check=True)
        subprocess.run([local/'swift-entry'],check=True,env=env)
    else:
        print('Swift probe skipped (swiftc unavailable)')
    public.close()
    subprocess.run(['dotnet','build',root/'client/Probe.csproj','--artifacts-path',local/'build'],
                   check=True,env=env)
    probe = next((local/'build/bin').rglob('Probe.dll'))
    subprocess.run(['dotnet',probe],check=True,env=dict(env,SSL_CERT_FILE=str(cert),
        NO_PROXY='127.0.0.1',no_proxy='127.0.0.1',LL_COMMUNITY_ORIGIN=f'https://127.0.0.1:{edge}'))
