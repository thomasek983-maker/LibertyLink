"""Linux/OpenSSL fixture: the production Rust transport queries a real disposable
Community Node API through HTTPS. Trust only a fresh local fixture certificate
via a child-process environment variable, never a global certificate store."""
import json
import os
from pathlib import Path
import secrets
import ssl
import subprocess
import sys
import tempfile
import threading
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

repository = Path(__file__).resolve().parents[3]
probe = Path(sys.argv[1]).resolve()
requests = []

with tempfile.TemporaryDirectory() as temporary:
    cert = Path(temporary) / "fixture.pem"
    key = Path(temporary) / "fixture.key"
    subprocess.run(["openssl", "req", "-x509", "-nodes", "-newkey", "rsa:2048",
                    "-days", "1", "-subj", "/CN=LibertyLink isolated test",
                    "-addext", "subjectAltName=IP:127.0.0.1",
                    "-keyout", str(key), "-out", str(cert)],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    node = subprocess.Popen(
        ["node", "--input-type=module", "-e",
         "import { createCommunity } from './community-server/server.mjs'; "
         "const s=createCommunity({database:':memory:',adminKey:process.env.FIXTURE_KEY,registrationLocked:true}); "
         "s.listen(0,'127.0.0.1',()=>console.log(s.address().port));"],
        cwd=repository, env={**os.environ, "FIXTURE_KEY": secrets.token_hex(24)},
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        upstream = int(node.stdout.readline().strip())

        class Edge(BaseHTTPRequestHandler):
            mode = "proxy"
            def log_message(self, *_): pass
            def do_GET(self):
                requests.append(self.path)
                assert not self.headers.get("Authorization")
                assert not self.headers.get("Cookie")
                if self.mode == "redirect":
                    self.send_response(302)
                    self.send_header("Location", "/v1/admin/settings")
                    self.end_headers()
                elif self.mode == "oversized":
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.send_header("Content-Length", "65537")
                    self.end_headers()
                else:
                    with urllib.request.urlopen(f"http://127.0.0.1:{upstream}{self.path}", timeout=5) as response:
                        body = response.read()
                        self.send_response(response.status)
                        self.send_header("Content-Type", response.headers["Content-Type"])
                        self.send_header("Content-Length", str(len(body)))
                        self.end_headers()
                        self.wfile.write(body)

        edge = ThreadingHTTPServer(("127.0.0.1", 0), Edge)
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.load_cert_chain(cert, key)
        edge.socket = tls.wrap_socket(edge.socket, server_side=True)
        threading.Thread(target=edge.serve_forever, daemon=True).start()
        try:
            origin = f"https://127.0.0.1:{edge.server_port}"
            env = {**os.environ, "LL_COMMUNITY_ORIGIN": origin}
            for var in ["SSL_CERT_FILE", "SSL_CERT_DIR"]:
                env.pop(var, None)
            untrusted = subprocess.run([probe], env=env, capture_output=True, text=True, timeout=20)
            assert untrusted.returncode != 0 and not requests, untrusted
            trusted = {**env, "SSL_CERT_FILE": str(cert)}
            result = subprocess.run([probe], env=trusted, capture_output=True, text=True, timeout=20, check=True)
            data = json.loads(result.stdout)
            assert requests == ["/health", "/v1/servers"], requests
            assert data["registrationOpen"] is False
            world = data["servers"][0]
            assert world["id"] == "official-community"
            assert world["online"] is False and world["players"] is None and world["joinable"] is False
            assert world["campaign"] is False and world["privilegedTrainer"] is False
            Edge.mode = "redirect"
            requests.clear()
            redir = subprocess.run([probe], env=trusted, capture_output=True, text=True, timeout=20)
            assert redir.returncode != 0 and requests == ["/health"], (redir, requests)
            Edge.mode = "oversized"
            requests.clear()
            big = subprocess.run([probe], env=trusted, capture_output=True, text=True, timeout=20)
            assert big.returncode != 0 and "size limit" in big.stderr and requests == ["/health"], (big, requests)
            print("PASS: Real Node directory over HTTPS; untrusted cert, redirect and oversized response rejected")
        finally:
            edge.shutdown()
            edge.server_close()
    finally:
        node.terminate()
        node.wait(timeout=5)
