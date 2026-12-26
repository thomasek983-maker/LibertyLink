#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read-only public Pages readiness, no credentials or new account. No redirects."""
import http.client,json,ssl,sys
API='144.24.204.196'
PORTAL='https://thomasek983-maker.github.io'
def call(method,path,origin=PORTAL,extra=None):
    c=http.client.HTTPSConnection(API,timeout=8,context=ssl.create_default_context())
    try:
        c.request(method,path,headers={'Origin':origin,**(extra or {})});r=c.getresponse();raw=r.read(65537)
        if len(raw)>65536:raise RuntimeError('oversized response')
        return r.status,{k.lower():v for k,v in r.getheaders()},raw
    finally:c.close()
def require(value,message):
    if not value:raise RuntimeError(message)
def allowed(headers,portal):
    require(headers.get('access-control-allow-origin')==portal,'wrong or missing allowed origin')
    require('origin' in [x.strip().lower() for x in headers.get('vary','').split(',')],'missing Vary: Origin')
def verify(request,portal):
    for path in ['/health','/v1/servers']:
        st,h,b=request('GET',path,portal);require(st==200,path+' not healthy');allowed(h,portal);j=json.loads(b)
        if path=='/health':
            require(j.get('status')=='ok' and j.get('service')=='libertylink-community' and j.get('registrationOpen') is True,'public signup not confirmed')
        else:
            ss=j.get('servers');require(isinstance(ss,list) and len(ss)==1,'unexpected directory')
            require(ss[0].get('id')=='official-community' and ss[0].get('joinable') is False and ss[0].get('mode')=='Freeroam' and ss[0].get('campaign') is False,'unexpected public gameplay state')
    tested=[('/v1/accounts','POST','content-type'),('/v1/login','POST','content-type'),('/v1/me','GET','authorization'),('/v1/me','PATCH','content-type,authorization'),('/v1/logout','POST','authorization'),('/v1/logout-all','POST','authorization'),('/v1/password','POST','content-type,authorization')]
    for path,method,names in tested:
        st,h,b=request('OPTIONS',path,portal,extra={'Access-Control-Request-Method':method,'Access-Control-Request-Headers':names})
        require(st==204,path+' did not pass preflight');allowed(h,portal)
        ms={v.strip().upper() for v in h.get('access-control-allow-methods','').split(',')}
        hs={v.strip().lower() for v in h.get('access-control-allow-headers','').split(',')}
        require(method in ms and set(names.split(','))<=hs,path+' permissions missing')
    st,h,_=request('GET','/v1/me',portal);require(st==401,'profile route not authenticated');allowed(h,portal)
    require('no-store' in [x.strip().lower() for x in h.get('cache-control','').split(',')],'profile caching enabled')
    st,h,_=request('OPTIONS','/v1/accounts','https://unrelated.invalid',{'Access-Control-Request-Method':'POST','Access-Control-Request-Headers':'content-type'})
    require(st==403 and 'access-control-allow-origin' not in h,'unrelated origin was not refused')
    for path in ['/v1/admin/settings','/v1/entry','/internal/v1/redeem']:
        require(request('GET',path,portal)[0]==404,'unexpected route '+path)
    return True
if __name__=='__main__':
    try:
        verify(call,PORTAL);print('PUBLIC PAGES API PREFLIGHT PASSED (read-only, not a live browser signup)')
    except (OSError,ValueError,TypeError,RuntimeError,http.client.HTTPException) as e:
        print('NOT READY: '+str(e),file=sys.stderr);sys.exit(1)
