#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read-only public HTTPS readiness check for LibertyLink Community.

No account creation, password, token, admin key, gameplay packet, configuration
change, or insecure TLS option. This is a control-plane check, not game proof.
"""
import argparse
import http.client
import json
import ssl
import sys
from urllib.parse import urlsplit

class CheckError(RuntimeError): pass

def origin(value):
    parsed=urlsplit(value)
    try: port=parsed.port
    except ValueError as e:raise CheckError('Invalid HTTPS origin.') from e
    if (parsed.scheme!='https' or not parsed.hostname or parsed.username or parsed.password or
        parsed.path or parsed.query or parsed.fragment or port==0 or any(c.isspace() for c in value) or
        not parsed.netloc.isascii()):
        raise CheckError('Use an exact HTTPS origin without path, credentials or trailing slash.')
    return parsed

def verification(endpoint, portal=None, *, context=None):
    target=origin(endpoint)
    approved=origin(portal) if portal else None
    trusted=context or ssl.create_default_context()
    if trusted.verify_mode!=ssl.CERT_REQUIRED or not trusted.check_hostname:
        raise CheckError('Certificate verification is required.')
    def request(method,path,headers=None):
        connection=http.client.HTTPSConnection(target.hostname,target.port or 443,context=trusted,timeout=8)
        try:
            connection.request(method,path,headers=headers or {})
            result=connection.getresponse()
            raw=result.read(65537)
            if len(raw)>65536:raise CheckError('Unexpected public response size.')
            return result.status,{k.lower():v for k,v in result.getheaders()},raw
        except (OSError,http.client.HTTPException) as e:
            raise CheckError('HTTPS connection or certificate could not be verified from this computer.') from e
        finally:connection.close()
    def json_get(path):
        status,headers,raw=request('GET',path)
        if status!=200 or headers.get('content-type','').split(';')[0].lower()!='application/json':
            raise CheckError(f'{path} did not return a verified JSON response.')
        try: return json.loads(raw.decode('utf-8','strict'))
        except (ValueError,UnicodeError) as e:raise CheckError('Malformed public response.') from e
    health=json_get('/health');directory=json_get('/v1/servers')
    rows=directory.get('servers') if isinstance(directory,dict) else None
    row=rows[0] if isinstance(rows,list) and len(rows)==1 and isinstance(rows[0],dict) else {}
    if (not isinstance(health,dict) or health.get('status')!='ok' or health.get('service')!='libertylink-community' or
        type(health.get('registrationOpen')) is not bool or row.get('id')!='official-community' or
        row.get('mode')!='Freeroam' or row.get('persistent') is not True or row.get('campaign') is not False or
        row.get('equalPlayerAccess') is not True or row.get('playerOperators') is not False or
        row.get('privilegedTrainer') is not False or row.get('online') is not False or row.get('joinable') is not False or row.get('players') is not None):
        raise CheckError('Public directory does not match the current staged Community contract.')
    for path in ('/v1/admin/settings','/internal/v1/redeem','/internal/v1/domain','/v1/room/frame'):
        status,_,_=request('GET',path)
        if status!=404:
            raise CheckError(f'Private route unexpectedly exposed: {path} (HTTP {status}).')
    cors='notChecked'
    if approved:
        allowed_status,allowed_headers,_=request('OPTIONS','/v1/accounts',{
            'Origin':portal,'Access-Control-Request-Method':'POST','Access-Control-Request-Headers':'content-type'})
        if allowed_status==204 and allowed_headers.get('access-control-allow-origin')==portal:
            cors='verified'
        elif allowed_status==403 and 'access-control-allow-origin' not in allowed_headers:
            cors='notConfigured'
        else:raise CheckError('Unexpected approved origin policy.')
        foreign='https://untrusted.invalid'
        if foreign==portal:foreign='https://another-untrusted.invalid'
        denied,deny_headers,_=request('OPTIONS','/v1/accounts',{
            'Origin':foreign,'Access-Control-Request-Method':'POST'})
        if denied!=403 or 'access-control-allow-origin' in deny_headers:
            raise CheckError('Foreign browser origin was not refused.')
    return {'https':'verified','controlPlane':'healthy','officialServer':'verifiedDirectoryOnly',
            'registrationOpen':health['registrationOpen'],'gameplayJoinable':False,'publicAdminRoutes':'hidden',
            'portalCORS':cors,'actualGameplayVerified':False}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('endpoint',help='Approved HTTPS API origin, e.g. https://api.example.test')
    parser.add_argument('--portal',help='Exact approved HTTPS browser origin')
    parser.add_argument('--require-portal',action='store_true',help='Fail if the approved portal is not enabled')
    args=parser.parse_args()
    if args.require_portal and not args.portal:parser.error('--require-portal requires --portal')
    try:
        result=verification(args.endpoint,args.portal)
        print(json.dumps(result,indent=2))
        if result['registrationOpen'] or (args.require_portal and result['portalCORS']!='verified'):
            print('Registration or portal settings require operator review; no changes were made.',file=sys.stderr)
            return 2
        return 0
    except CheckError as error:
        print(str(error),file=sys.stderr);return 1
if __name__=='__main__':sys.exit(main())
