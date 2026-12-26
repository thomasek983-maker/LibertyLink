#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Local technical operator for the Community account/control plane only.

No player privilege, public gameplay, transport, registration opening, game
files, raw account data, or credentials in command arguments/output.
"""
import argparse
import http.client
import json
import os
from pathlib import Path
import re
import stat
import sys

CONFIG = Path("/etc/libertylink/community.env")
MAX_RESPONSE = 16384

class ControlError(RuntimeError):
    pass

def config(path=CONFIG, owner_uid=0):
    # The service's root-controlled EnvironmentFile is parsed as data, never
    # sourced into a shell. Reject unsupported/ambiguous key syntax.
    try:
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC)
        with os.fdopen(fd, "rb") as f:
            info = os.fstat(f.fileno())
            if not stat.S_ISREG(info.st_mode) or info.st_uid != owner_uid or info.st_mode & 0o077 or info.st_nlink != 1 or info.st_size > 8192:
                raise ControlError("Operator credentials file must be private, regular, and owned by the operator.")
            raw = f.read(8193)
        if len(raw) > 8192:
            raise ControlError("Operator credentials file is too large.")
        lines = raw.decode("utf-8").splitlines()
    except (OSError, UnicodeError) as e:
        raise ControlError("Could not read the private operator credentials file.") from e
    keys = {}
    for line in lines:
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        k, sep, v = line.partition("=")
        if k not in ("LL_COMMUNITY_ADMIN_KEY", "LL_COMMUNITY_PORT"):
            if sep and k.strip() in ("LL_COMMUNITY_ADMIN_KEY", "LL_COMMUNITY_PORT"):
                raise ControlError("Ambiguous operator configuration.")
            continue
        if not sep or k in keys:
            raise ControlError("Ambiguous operator configuration.")
        keys[k] = v
    key = keys.get("LL_COMMUNITY_ADMIN_KEY", "")
    if not re.fullmatch(r"[A-Za-z0-9_-]{32,128}", key):
        raise ControlError("Operator admin key has an unsupported format.")
    port = keys.get("LL_COMMUNITY_PORT", "8080")
    if not re.fullmatch(r"[0-9]{4,5}", port) or not 1024 <= int(port) <= 65535:
        raise ControlError("Invalid local Community service port.")
    return key, int(port)

def call(port, method, path, key=None, body=None):
    if (method,path) not in {
        ("GET","/health"),("GET","/v1/servers"),("GET","/v1/admin/settings"),("PATCH","/v1/admin/settings")
    }:
        raise ControlError("Unsupported operator action.")
    admin = path == "/v1/admin/settings"
    if admin != (key is not None):
        raise ControlError("Invalid operator request scope.")
    headers = {"Accept":"application/json","X-Real-IP":"127.0.0.1"}
    if admin:
        headers["Authorization"] = "Bearer " + key
    data = None
    if body is not None:
        headers["Content-Type"] = "application/json"
        data = json.dumps(body, ensure_ascii=False).encode("utf-8")
    connection = http.client.HTTPConnection("127.0.0.1",port,timeout=5)
    try:
        connection.request(method,path,body=data,headers=headers)
        response = connection.getresponse()
        if response.status != 200:
            raise ControlError(f"Local Community service refused the request (HTTP {response.status}).")
        if response.getheader("Content-Type","").split(";")[0].lower() != "application/json":
            raise ControlError("Unexpected local response type.")
        raw = response.read(MAX_RESPONSE+1)
        if len(raw) > MAX_RESPONSE:
            raise ControlError("Local response exceeded the expected size.")
        value = json.loads(raw)
        if not isinstance(value,dict):
            raise ControlError("Unexpected local response shape.")
        return value
    except (OSError,http.client.HTTPException,ValueError) as e:
        raise ControlError("Could not verify the local Community service.") from e
    finally:
        connection.close()

def validate_settings(value):
    expected={"name","description","mode","maxPlayers","allowRegistration"}
    if (set(value)!=expected or not isinstance(value["name"],str) or not value["name"].strip() or
        len(value["name"])>64 or not isinstance(value["description"],str) or len(value["description"])>280 or
        value["mode"]!="Freeroam" or type(value["maxPlayers"]) is not int or not 1<=value["maxPlayers"]<=4 or
        type(value["allowRegistration"]) is not bool):
        raise ControlError("Local settings response could not be verified.")
    return value

def status(key,port):
    health=call(port,"GET","/health")
    directory=call(port,"GET","/v1/servers")
    settings=validate_settings(call(port,"GET","/v1/admin/settings",key))
    rows=directory.get("servers")
    row=rows[0] if isinstance(rows,list) and len(rows)==1 and isinstance(rows[0],dict) else {}
    if (health.get("status")!="ok" or health.get("service")!="libertylink-community" or
        health.get("registrationOpen") is not settings["allowRegistration"] or row.get("id")!="official-community" or
        any(row.get(k)!=settings[k] for k in ("name","description","mode","maxPlayers")) or
        row.get("persistent") is not True or row.get("campaign") is not False or
        row.get("equalPlayerAccess") is not True or row.get("playerOperators") is not False or
        row.get("privilegedTrainer") is not False or row.get("online") is not False or
        row.get("joinable") is not False or row.get("players") is not None):
        raise ControlError("Directory/health disagree or gameplay policy changed; review manually.")
    return {"controlPlane":"healthy","settings":settings,"gameplay":"notVerified","playerAdmin":False,
            "trainer":False,"story":False,"playerCount":None}

def change(key,port,patch):
    # Never open registration through this maintenance command and never allow
    # a free-form key/mode/environment change.
    if not patch or set(patch)-{"name","description","maxPlayers","allowRegistration"}:
        raise ControlError("No supported settings changes requested.")
    if "allowRegistration" in patch and patch["allowRegistration"] is not False:
        raise ControlError("Registration opening requires separate staging review.")
    before=status(key,port)["settings"]
    validate_settings({**before,**patch})
    try:
        validate_settings(call(port,"PATCH","/v1/admin/settings",key,patch))
    except ControlError:
        # A lost response might have committed; never silently repeat a mutation.
        raise ControlError("Settings change was refused or unconfirmed. Check status before retrying.")
    after=status(key,port)
    if any(after["settings"][k]!=v for k,v in patch.items()):
        raise ControlError("Settings were not confirmed. Check status before retrying.")
    return after

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    sub=parser.add_subparsers(dest="action",required=True)
    sub.add_parser("status",help="Verify local control plane and settings (read-only)")
    edit=sub.add_parser("set",help="Change directory name, description or capacity only")
    edit.add_argument("--name");edit.add_argument("--description");edit.add_argument("--max-players",type=int)
    sub.add_parser("close-registration",help="Close registration; no open command exists")
    args=parser.parse_args()
    try:
        if os.geteuid()!=0:
            raise ControlError("Run as the technical operator (sudo); the key remains private.")
        key,port=config()
        if args.action=="status":
            result=status(key,port)
        elif args.action=="close-registration":
            result=change(key,port,{"allowRegistration":False})
        else:
            result=change(key,port,{k:v for k,v in (("name",args.name),("description",args.description),("maxPlayers",args.max_players)) if v is not None})
        print(json.dumps(result,ensure_ascii=False,indent=2))
    except ControlError as e:
        print(str(e),file=sys.stderr)
        return 1
    return 0

if __name__=="__main__":
    sys.exit(main())
