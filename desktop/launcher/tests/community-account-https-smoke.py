"""Actual native AccountClient <-> disposable Node API over HTTPS. A browser-like
request creates the same identity. No production access, personal credentials,
global trust-store writes, public listeners, game launch, or gameplay claims.
Run with a locally built community-directory examples/account_probe executable."""
import http.client
import json
import os
from pathlib import Path
import secrets
import selectors
import ssl
import subprocess
import sys
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

repository = Path(__file__).resolve().parents[3]
probe = Path(sys.argv[1]).resolve(strict=True)
username = "Fixture_" + secrets.token_hex(4)
password = "fixture pass " + secrets.token_hex(12)
new_password = "fixture changed " + secrets.token_hex(12)
admin = secrets.token_hex(32)
recorded = []  # method/path/bearer *presence* only
last_native_bearer = None  # disposable test secret, never printed
upstream = None

def read_line(stream, timeout=25):
    with selectors.DefaultSelector() as sel:
        sel.register(stream, selectors.EVENT_READ)
        assert sel.select(timeout), "fixture timed out"
        line = stream.readline()
    assert line, "fixture terminated early"
    return line

with tempfile.TemporaryDirectory() as temporary:
    cert = Path(temporary) / "fixture.pem"
    key = Path(temporary) / "fixture.key"
    subprocess.run(["openssl","req","-x509","-nodes","-newkey","rsa:2048","-days","1",
        "-subj","/CN=LibertyLink isolated account test","-addext","subjectAltName=IP:127.0.0.1",
        "-keyout",str(key),"-out",str(cert)], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    class Edge(BaseHTTPRequestHandler):
        mode = "proxy"
        def log_message(self, *_): pass
        def do_GET(self): self.forward()
        def do_POST(self): self.forward()
        def do_PATCH(self): self.forward()
        def do_OPTIONS(self): self.forward()
        def forward(self):
            global last_native_bearer
            method, path = self.command, self.path
            bearer = self.headers.get("Authorization")
            origin_header = self.headers.get("Origin")
            recorded.append((method, path, bool(bearer), bool(origin_header)))
            assert self.headers.get("Cookie") is None
            public = {("GET","/health"),("GET","/v1/servers"),("POST","/v1/accounts"),
                ("POST","/v1/login"),("GET","/v1/me"),("PATCH","/v1/me"),("POST","/v1/logout"),
                ("POST","/v1/logout-all"),("POST","/v1/password")}
            assert (method,path) in public, "unexpected route from client"
            if path in ("/health","/v1/servers","/v1/login","/v1/accounts"): assert not bearer
            if bearer and not origin_header: last_native_bearer = bearer
            length = int(self.headers.get("Content-Length","0"))
            assert length <= 8192
            data = self.rfile.read(length) if length else None
            if self.mode == "invalid_directory" and path == "/health":
                self.respond(200,b'{"status":"ok","service":"wrong","version":1,"registrationOpen":true}')
                return
            if self.mode == "identity_mismatch" and path == "/v1/login":
                self.respond(200,json.dumps({"account":{"id":"a"*32,"username":username},"preferredMode":"Freeroam","token":"A"*43,"expiresIn":604800}).encode())
                return
            if self.mode == "identity_mismatch" and path == "/v1/me":
                self.respond(200,json.dumps({"id":"b"*32,"username":username,"preferredMode":"Freeroam"}).encode())
                return
            if self.mode == "redirect" and path == "/v1/login":
                self.send_response(302); self.send_header("Location","/v1/admin/settings"); self.end_headers()
                return
            if self.mode == "oversized" and path == "/v1/login":
                self.send_response(200); self.send_header("Content-Type","application/json")
                self.send_header("Cache-Control","no-store"); self.send_header("Content-Length","65537"); self.end_headers()
                return
            headers = {"X-Real-IP":"127.0.0.1"}
            for name in ("Authorization","Origin","Content-Type","Accept","Cache-Control"):
                if (value := self.headers.get(name)) is not None: headers[name] = value
            conn = http.client.HTTPConnection("127.0.0.1", upstream, timeout=5)
            try:
                conn.request(method,path,body=data,headers=headers)
                response=conn.getresponse(); payload=response.read(65537)
                assert len(payload)<=65536
                self.send_response(response.status)
                for name in ("Content-Type","Cache-Control","Access-Control-Allow-Origin","Vary"):
                    if (value:=response.getheader(name)): self.send_header(name,value)
                self.send_header("Content-Length",str(len(payload))); self.end_headers()
                self.wfile.write(payload)
            finally: conn.close()
        def respond(self,status,payload):
            self.send_response(status); self.send_header("Content-Type","application/json")
            self.send_header("Cache-Control","no-store"); self.send_header("Content-Length",str(len(payload)))
            self.end_headers(); self.wfile.write(payload)

    edge = ThreadingHTTPServer(("127.0.0.1",0),Edge)
    tls=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); tls.load_cert_chain(cert,key)
    edge.socket=tls.wrap_socket(edge.socket,server_side=True)
    origin=f"https://127.0.0.1:{edge.server_port}"
    # Proxy mode and exact web origin mimic the public contract. Registration
    # is opened and closed solely on the disposable fixture's private API.
    node=subprocess.Popen(["node","--input-type=module","-e",
        "import {createCommunity} from './community-server/server.mjs';"
        "const s=createCommunity({database:':memory:',adminKey:process.env.FIXTURE_ADMIN,proxy:true,publicOrigin:process.env.FIXTURE_ORIGIN});"
        "s.listen(0,'127.0.0.1',()=>console.log(s.address().port));"],
        cwd=repository,env={**os.environ,"FIXTURE_ADMIN":admin,"FIXTURE_ORIGIN":origin},
        stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True)
    child = None
    started=False
    try:
        upstream=int(read_line(node.stdout).strip())
        def registration(opened):
            conn=http.client.HTTPConnection("127.0.0.1",upstream,timeout=5)
            try:
                conn.request("PATCH","/v1/admin/settings",json.dumps({"allowRegistration":opened}),
                    {"Authorization":"Bearer "+admin,"Content-Type":"application/json","X-Real-IP":"127.0.0.1"})
                response=conn.getresponse(); assert response.status==200
                assert json.loads(response.read())["allowRegistration"] is opened
            finally: conn.close()
        registration(True)
        threading.Thread(target=edge.serve_forever,daemon=True).start();started=True
        context=ssl.create_default_context(cafile=str(cert))

        def browser(method,path,data=None,token=None):
            conn=http.client.HTTPSConnection("127.0.0.1",edge.server_port,context=context,timeout=5)
            headers={"Origin":origin,"Accept":"application/json","Cache-Control":"no-store"}
            if data is not None: headers["Content-Type"]="application/json"
            if token is not None: headers["Authorization"]="Bearer "+token
            try:
                conn.request(method,path,json.dumps(data) if data is not None else None,headers)
                response=conn.getresponse()
                assert response.getheader("Access-Control-Allow-Origin")==origin
                return response.status,json.loads(response.read())
            finally: conn.close()

        def start_probe(trusted=True):
            env={**os.environ,"LL_COMMUNITY_ORIGIN":origin,"HTTPS_PROXY":"http://127.0.0.1:1","https_proxy":"http://127.0.0.1:1","NO_PROXY":"","no_proxy":""}
            for name in ["SSL_CERT_FILE","SSL_CERT_DIR"]: env.pop(name,None)
            if trusted: env["SSL_CERT_FILE"]=str(cert)
            return subprocess.Popen([probe],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True,env=env)

        def command(process,action,**args):
            process.stdin.write(json.dumps({"action":action,**args})+"\n"); process.stdin.flush()
            line=read_line(process.stdout)
            # Test-only credentials and tokens must never appear in the native
            # public reply. Do not print the reply if a test fails.
            assert password not in line and new_password not in line
            assert '"token"' not in line and '"password"' not in line
            return json.loads(line)

        def view(result,kind):
            assert result.get("ok") is True and result["view"]["kind"]==kind
            return result["view"]
        def fail(result,code):
            assert result=={"ok":False,"code":code}, "unexpected fixed error code"

        # Untrusted cert must not even reach the HTTP edge, much less send a secret.
        untrusted=start_probe(False)
        try:
            fail(command(untrusted,"login",username=username,password=password),"directory_unavailable")
            assert not recorded
        finally: untrusted.terminate();untrusted.wait(timeout=5)

        status, registered=browser("POST","/v1/accounts",{"username":username,"password":password})
        assert status==201
        identity=registered["account"]; browser_token=registered["token"]
        child=start_probe()
        view(command(child,"me"),"signedOut")
        recorded.clear()
        signed=view(command(child,"login",username=username.lower(),password=password),"signedIn")
        assert signed["account"]==identity and signed["preferredMode"]=="Freeroam"
        assert recorded==[("GET","/health",False,False),("GET","/v1/servers",False,False),
            ("POST","/v1/login",False,False),("GET","/v1/me",True,False)]
        first_native=last_native_bearer.removeprefix("Bearer ")
        assert first_native!=browser_token
        assert view(command(child,"preference",preferredMode="Jobs"),"signedIn")["preferredMode"]=="Jobs"
        assert browser("GET","/v1/me",token=browser_token)[1]["preferredMode"]=="Jobs"
        view(command(child,"logout"),"signedOut")
        assert browser("GET","/v1/me",token=first_native)[0]==401
        assert browser("GET","/v1/me",token=browser_token)[0]==200
        assert view(command(child,"login",username=username,password=password),"signedIn")["account"]==identity
        view(command(child,"logoutAll"),"signedOut")
        assert browser("GET","/v1/me",token=browser_token)[0]==401

        status,logged=browser("POST","/v1/login",{"username":username,"password":password})
        assert status==200
        browser_token=logged["token"]
        view(command(child,"login",username=username,password=password),"signedIn")
        fail(command(child,"password",currentPassword="wrong fixture password",newPassword=new_password),"wrong_password")
        assert view(command(child,"me"),"signedIn")["account"]==identity
        view(command(child,"password",currentPassword=password,newPassword=new_password),"signedOut")
        assert browser("GET","/v1/me",token=browser_token)[0]==401
        fail(command(child,"login",username=username,password=password),"invalid_credentials")
        assert view(command(child,"login",username=username,password=new_password),"signedIn")["account"]==identity
        # External browser logout-all revokes the native account too.
        status,logged=browser("POST","/v1/login",{"username":username,"password":new_password})
        assert status==200
        assert browser("POST","/v1/logout-all",{},logged["token"])[0]==200
        fail(command(child,"me"),"session_expired")
        view(command(child,"me"),"signedOut")

        # In the opposite direction, registration through the native client
        # also creates a real account usable by a browser-like request.
        second_name="Native_"+secrets.token_hex(4)
        second=view(command(child,"register",username=second_name,password=new_password),"signedIn")
        assert second["account"]["username"]==second_name
        status,second_browser=browser("POST","/v1/login",{"username":second_name,"password":new_password})
        assert status==200 and second_browser["account"]==second["account"]
        # If explicit logout cannot contact a verified service, discard only
        # the native token and report revocation unconfirmed, not successful.
        second_native=last_native_bearer.removeprefix("Bearer ")
        Edge.mode="invalid_directory"
        fail(command(child,"logout"),"logout_unconfirmed")
        view(command(child,"me"),"signedOut")
        Edge.mode="proxy"
        assert browser("GET","/v1/me",token=second_native)[0]==200

        registration(False); recorded.clear()
        fail(command(child,"register",username="OtherFixture",password=new_password),"registration_closed")
        assert recorded==[("GET","/health",False,False),("GET","/v1/servers",False,False)]
        Edge.mode="invalid_directory"; recorded.clear()
        fail(command(child,"login",username=username,password=new_password),"directory_unavailable")
        assert not any(method=="POST" for method,*_ in recorded)
        Edge.mode="redirect"; recorded.clear()
        fail(command(child,"login",username=username,password=new_password),"operation_failed")
        assert [path for _,path,_,_ in recorded]==["/health","/v1/servers","/v1/login"]
        Edge.mode="oversized"
        fail(command(child,"login",username=username,password=new_password),"invalid_response")
        view(command(child,"me"),"signedOut")
        Edge.mode="identity_mismatch"
        fail(command(child,"login",username=username,password=new_password),"invalid_response")
        view(command(child,"me"),"signedOut")
        print("PASS: actual shared website/native account identity, preference, logout, all-device revoke, password rotation, cross-session revocation, closed registration, local logout uncertainty, wrong account identity, HTTPS certificate, fixed origin, redirect/proxy and bounded response")
    finally:
        if child is not None: child.terminate();child.wait(timeout=5)
        if started: edge.shutdown()
        edge.server_close()
        node.terminate();node.wait(timeout=5)
