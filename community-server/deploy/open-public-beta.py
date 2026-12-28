#!/usr/bin/env python3
"""Operator-approved public authenticated pose/scene beta, not a game release.
Install only on the exact LibertyLink Oracle host. Preserve account data and
the account API. No public admin, domain, rewards, trainer or LAN relay.
"""
import argparse, base64, hashlib, os, pathlib, re, secrets, shutil, subprocess, tempfile
from pathlib import Path
IP='144.24.204.196'
BIND='10.0.0.162'
PORT=9443
SOURCE='d346ea4cc9e376df3c7b32be60c29cb88677959f'
ENTRY_BLOB='6d6ebb0ec2168ff94037236f9677325f4740e76c'
BINARY_SHA='9a97352880667a0dcb14ed1c9a72bfaabad8718f9e417735d248c4c3f5143672'
BASE=Path('/etc/libertylink')
ENV=BASE/'public-beta.env'
TLS=BASE/'public-beta-tls'
BIN=Path('/usr/local/bin/libertylink-lct1-public-beta')
REFRESH=Path('/usr/local/libexec/libertylink-beta-tls-refresh')
UNIT=Path('/etc/systemd/system/libertylink-public-beta.service')
REFUNIT=Path('/etc/systemd/system/libertylink-public-beta-refresh.service')
TIMER=Path('/etc/systemd/system/libertylink-public-beta-refresh.timer')
DROP=Path('/etc/systemd/system/libertylink-community.service.d/94-public-beta-entry.conf')
CADDY=Path('/etc/caddy/Caddyfile')
BACKUP=Path('/root/libertylink-public-beta-before.Caddyfile')
RULE=['-d',BIND+'/32','-p','tcp','--dport',str(PORT),'-m','comment','--comment','libertylink-public-beta','-j','ACCEPT']
def run(*a,timeout=120,**kw):
    return subprocess.run(a,check=True,timeout=timeout,**kw)
def capture(*a):
    return subprocess.check_output(a,timeout=30)
def put(p,content,mode):
    p.parent.mkdir(parents=True,exist_ok=True)
    fd,tmp=tempfile.mkstemp(prefix='.'+p.name+'.',dir=p.parent)
    try:
        with os.fdopen(fd,'wb') as f:f.write(content if isinstance(content,bytes) else content.encode())
        os.chmod(tmp,mode);os.replace(tmp,p)
    finally:
        if os.path.exists(tmp):os.unlink(tmp)
def certs():
    base=Path('/var/lib/caddy/.local/share/caddy/certificates')
    matches=[]
    for crt in base.glob('**/'+IP+'.crt'):
        key=crt.with_suffix('.key')
        if not (crt.is_file() and key.is_file()) or crt.is_symlink() or key.is_symlink():continue
        try:
            run('openssl','x509','-in',str(crt),'-checkip',IP,'-noout',stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            run('openssl','x509','-in',str(crt),'-checkend','14400','-noout',stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            run('openssl','verify','-verify_ip',IP,'-untrusted',str(crt),str(crt),stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            if capture('openssl','x509','-in',str(crt),'-pubkey','-noout')!=capture('openssl','pkey','-in',str(key),'-pubout'):continue
            matches.append((crt.read_bytes(),key.read_bytes()))
        except (subprocess.CalledProcessError,OSError):continue
    if len(matches)!=1:raise RuntimeError('Expected exactly one currently trusted Caddy IP certificate/key')
    return matches[0]
def refresh(restart):
    crt,key=certs()
    TLS.mkdir(mode=0o700,parents=True,exist_ok=True)
    if TLS.is_symlink() or TLS.stat().st_uid!=0 or TLS.stat().st_mode&0o077:raise RuntimeError('Unsafe TLS directory')
    changed=not (TLS/'relay.crt').exists() or not (TLS/'relay.key').exists() or (TLS/'relay.crt').read_bytes()!=crt or (TLS/'relay.key').read_bytes()!=key
    if changed:
        put(TLS/'relay.crt',crt,0o600);put(TLS/'relay.key',key,0o600)
        if restart:run('systemctl','restart','libertylink-public-beta.service')
def server_status():
    for unit in ('libertylink-community','caddy','libertylink-public-beta'):run('systemctl','is-active','--quiet',unit)
    if f'{BIND}:{PORT}'.encode() not in capture('ss','-lnt'):raise RuntimeError('Beta listener did not bind')
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary',type=Path);parser.add_argument('--apply',action='store_true');parser.add_argument('--refresh',action='store_true')
    a=parser.parse_args()
    if os.getuid()!=0:raise RuntimeError('Root required')
    os.umask(0o077)
    if a.refresh:
        if a.apply or a.binary:raise RuntimeError('Invalid refresh invocation')
        try:refresh(True)
        except BaseException:
            subprocess.run(['systemctl','stop','libertylink-public-beta.service'],check=False)
            raise
        return
    if not a.apply or not a.binary:raise RuntimeError('Explicit --apply --binary required')
    if pathlib.Path('/opt/libertylink/QA-SOURCE.txt').read_text().strip()!=SOURCE:raise RuntimeError('Unexpected live service source; no change')
    entry=Path('/opt/libertylink/community-server/entry.mjs').read_bytes()
    if hashlib.sha1(f'blob {len(entry)}\0'.encode()+entry).hexdigest()!=ENTRY_BLOB:raise RuntimeError('Live Entry protocol differs')
    if capture('uname','-m').strip()!=b'aarch64' or BIND.encode() not in capture('ip','-4','-o','addr','show'):raise RuntimeError('Incorrect server architecture/interface')
    if not a.binary.is_file() or a.binary.is_symlink() or hashlib.sha256(a.binary.read_bytes()).hexdigest()!=BINARY_SHA:raise RuntimeError('Relay binary SHA256 mismatch')
    if any(p.exists() or p.is_symlink() for p in (ENV,TLS,BIN,REFRESH,UNIT,REFUNIT,TIMER,DROP,BACKUP)):raise RuntimeError('Beta already installed or conflicting files; do not overwrite')
    for unit in ('libertylink-community','caddy'):run('systemctl','is-active','--quiet',unit)
    orig=CADDY.read_bytes();text=orig.decode()
    if CADDY.stat().st_uid!=0 or CADDY.is_symlink() or 'header_up -Authorization' in text or '/v1/entry' in text:raise RuntimeError('Unexpected proxy configuration')
    matches=list(re.finditer(r'(?m)^([ \t]*@public path[^\r\n]* /v1/login[^\r\n]*)$',text))
    if len(matches)!=1 or '/health' not in matches[0].group(1):raise RuntimeError('Account proxy allowlist changed')
    new=text[:matches[0].end()]+' /v1/entry'+text[matches[0].end():]
    # DynamicUser must traverse the executable's parent. Avoid creating a root-only libexec with umask 077.
    run('runuser','-u','nobody','--','/usr/bin/test','-x',str(BIN.parent))
    # Check certificate and backup before making any change.
    certs();run('systemctl','start','libertylink-backup.service',timeout=180)
    state=capture('systemctl','show','libertylink-backup.service','-p','Result','--value').strip()
    if state!=b'success':raise RuntimeError('Encrypted backup did not succeed')
    put(BACKUP,orig,0o600)
    pending=[]
    rule_added=False
    try:
        secret=base64.urlsafe_b64encode(secrets.token_bytes(32)).decode().rstrip('=')
        for p,content,mode in [
            (ENV,'LL_COMMUNITY_ENTRY_KEY='+secret+'\n',0o600),
            (DROP,'[Service]\nEnvironmentFile='+str(ENV)+'\n',0o644),
            (BIN,a.binary.read_bytes(),0o755),
            (REFRESH,Path(__file__).read_bytes(),0o700),
            (UNIT,f'''[Unit]
Description=LibertyLink authenticated Community beta transport
After=network-online.target libertylink-community.service
Requires=libertylink-community.service
[Service]
Type=simple
DynamicUser=yes
EnvironmentFile={ENV}
LoadCredential=relay.crt:{TLS}/relay.crt
LoadCredential=relay.key:{TLS}/relay.key
ExecStart={BIN} -api 8080 -port {PORT} -cert %d/relay.crt -key %d/relay.key -generation-only -scene-clock -public-beta-bind {BIND} -public-beta-identity {IP}
Restart=on-failure
RestartSec=5
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes
PrivateDevices=yes
ProtectKernelTunables=yes
ProtectControlGroups=yes
RestrictAddressFamilies=AF_INET AF_UNIX
CapabilityBoundingSet=
LimitCORE=0
UMask=0077
[Install]
WantedBy=multi-user.target
''',0o644),
            (REFUNIT,f'[Unit]\nDescription=Refresh LibertyLink beta TLS leaf from Caddy\n[Service]\nType=oneshot\nExecStart=/usr/bin/python3 {REFRESH} --refresh\n',0o644),
            (TIMER,'[Unit]\nDescription=Refresh Community beta certificate hourly\n[Timer]\nOnCalendar=hourly\nPersistent=true\n[Install]\nWantedBy=timers.target\n',0o644)
        ]:
            put(p,content,mode);pending.append(p)
        refresh(False)
        put(CADDY,new,CADDY.stat().st_mode&0o777)
        run('caddy','validate','--config',str(CADDY),'--adapter','caddyfile')
        run('systemctl','daemon-reload');run('systemctl','restart','libertylink-community');run('systemctl','reload','caddy')
        run('systemctl','enable','--now','libertylink-public-beta.service','libertylink-public-beta-refresh.timer')
        import time;time.sleep(2);server_status()
        # Verify only deployment status; no identities, tickets, accounts or
        # game tests. The directory intentionally remains not joinable until
        # the native launch coordinator is ready.
        hc=capture('curl','-fsS','--max-time','10','--connect-to',IP+':443:127.0.0.1:443','https://'+IP+'/health')
        import json
        if json.loads(hc).get('status')!='ok':raise RuntimeError('Account health unavailable')
        if subprocess.run(['iptables','-C','INPUT',*RULE],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL).returncode!=0:
            run('iptables','-I','INPUT','1',*RULE);rule_added=True
        run('netfilter-persistent','save')
        print('PUBLIC BETA TRANSPORT ACTIVE: '+IP+':'+str(PORT))
        print('OCI ingress TCP 9443 must be enabled separately if not already present.')
        print('Account service preserved. Native GTA join is not yet implemented; no gameplay claim.')
    except BaseException:
        if rule_added:
            subprocess.run(['iptables','-D','INPUT',*RULE],check=False)
            subprocess.run(['netfilter-persistent','save'],check=False)
        subprocess.run(['systemctl','disable','--now','libertylink-public-beta.service','libertylink-public-beta-refresh.timer'],check=False)
        for p in reversed(pending):p.unlink(missing_ok=True)
        for p in (TLS/'relay.crt',TLS/'relay.key'):p.unlink(missing_ok=True)
        if TLS.exists():TLS.rmdir()
        put(CADDY,orig,CADDY.stat().st_mode&0o777)
        run('systemctl','daemon-reload');run('systemctl','restart','libertylink-community');run('systemctl','reload','caddy')
        raise
if __name__=='__main__':main()
