#!/usr/bin/env python3
"""Private source regression harness. No game, VM, runner or release operations."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import signal
import socket
import subprocess
import tempfile
import time

# Explicit reviewable list. Never glob and run unknown native tests.
PURE = (
    "minigame_menu_test", "online_minigame_view_test",
    "online_menu_controller_test", "online_modules_client_test",
    "trainer_permission_policy_test", "local_avatar_audit_test",
    "trainer_vehicle_dirt_test", "trainer_vehicle_paint_test", "zombie_mode_test", "cops_target_cue_test", "verified_taxi_job_client_test", "human_taxi_job_client_test", "ambient_motion_test", "moving_traffic_test",
    "vehicle_driver_mount_test", "remote_body_observation_test",
    "peer_player_markers_test", "environment_sampling_test",
    "remote_aim_orientation_test", "relay_mission_route_integration",
    "relay_mission_coordinates_integration", "relay_mission_actors_integration",
    "relay_verified_mission_hits_integration", "native_save_event_observer_test",
    "relay_mission_result_integration",
)
# Every listed test is reviewed to consume exactly one explicit loopback port.
RELAY = (
    "online_modules_client_test", "relay_mission_route_integration",
    "relay_mission_coordinates_integration", "relay_mission_actors_integration",
    "relay_verified_mission_hits_integration", "relay_mission_hits_integration",
    "relay_locomotion_stale_integration", "relay_passenger_revocation_integration",
    "relay_mission_vehicle_seats_integration", "relay_host_visual_ped_integration",
    "environment_sampling_test", "relay_mission_result_integration", "verified_taxi_job_client_test", "human_taxi_job_client_test",
)
COMPILE_ONLY = ("native_menu_test",)
MODULES = ("dedicated-server", "community-server/transport")
FORBIDDEN_PORTS = {27890, 27891}
SKIPPED = re.compile(r"(?m)^\s*(?:SKIP(?:PED)?(?:\b|:)|---\s+SKIP:|\[SKIP\])")

def require_source(root):
    for name in sorted(set(PURE + RELAY + COMPILE_ONLY + ("native_frame_compile",))):
        if not (root/"tests"/(name+".cpp")).is_file():
            raise RuntimeError("required test source missing: "+name)
    for module in MODULES:
        if not (root/module/"go.mod").is_file():
            raise RuntimeError("required Go module missing: "+module)
    evidence = root/"SOURCE-EVIDENCE.json"
    if evidence.is_file():
        doc=json.loads(evidence.read_text())
        for rel,want in doc["files_sha256"].items():
            f=(root/rel).resolve()
            if not f.is_relative_to(root) or not f.is_file() or hashlib.sha256(f.read_bytes()).hexdigest()!=want:
                raise RuntimeError("source evidence mismatch: "+rel)
        print("SOURCE-EVIDENCE verified:",len(doc["files_sha256"]),"members, map",doc["source_map_sha256"],flush=True)

def executable(name):
    exe=shutil.which(name)
    if not exe:
        raise RuntimeError("required installed executable not available: "+name)
    return str(Path(exe).resolve())

def stop_process(p):
    if p.poll() is None:
        try:
            os.killpg(p.pid,signal.SIGTERM)
        except ProcessLookupError:
            pass
        try:
            p.wait(timeout=3)
        except subprocess.TimeoutExpired:
            try: os.killpg(p.pid,signal.SIGKILL)
            except ProcessLookupError: pass
            p.wait(timeout=3)

def run(label,args,cwd,env,seconds=180,json_go=False):
    p=subprocess.Popen(args,cwd=cwd,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                       text=True,start_new_session=True)
    try:
        output,_=p.communicate(timeout=seconds)
    except subprocess.TimeoutExpired:
        stop_process(p)
        raise RuntimeError(label+" timed out")
    if json_go:
        events=[]
        for line in output.splitlines():
            try: events.append(json.loads(line))
            except json.JSONDecodeError:
                raise RuntimeError(label+" produced non-JSON test output: "+line[:200])
        if not events or not any(e.get("Action")=="pass" and not e.get("Test") for e in events):
            raise RuntimeError(label+" missing package pass evidence")
        skipped=[e.get("Test",e.get("Package","?")) for e in events if e.get("Action")=="skip"]
        if skipped:
            raise RuntimeError(label+" contains skipped tests: "+", ".join(skipped))
    elif SKIPPED.search(output):
        raise RuntimeError(label+" emitted SKIP: "+output[-1500:])
    if p.returncode:
        raise RuntimeError(label+" failed (exit "+str(p.returncode)+"): "+output[-5000:])
    if not json_go and output.strip():
        print(output.rstrip(),flush=True)
    print("PASS",label,flush=True)

def new_port():
    # Keep the OS choice explicit, never probe or bind a user's existing relay.
    # Do not retry on startup failure: the selection/launch gap can race.
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as probe:
        probe.bind(("127.0.0.1",0))
        port=probe.getsockname()[1]
    if port<1024 or port>65535 or port in FORBIDDEN_PORTS:
        raise RuntimeError("OS selected forbidden or invalid relay port")
    return port

def relay_test(name,exe,relay,root,env,work):
    port=new_port()
    logfile=work/(name+".relay.log")
    with logfile.open("w") as log:
        proc=subprocess.Popen([str(relay),"--bind","127.0.0.1","--port",str(port),"--discovery-port","0"],
                              cwd=work,env=env,stdout=log,stderr=subprocess.STDOUT,start_new_session=True)
        try:
            deadline=time.monotonic()+10
            ready="LLMP LLN3 native server listening 127.0.0.1:"+str(port)+" "
            while time.monotonic()<deadline:
                if proc.poll() is not None:
                    raise RuntimeError(name+" relay exited before readiness: "+logfile.read_text()[-1500:])
                if ready in logfile.read_text():
                    break
                time.sleep(.025)
            else:
                raise RuntimeError(name+" relay readiness timeout")
            run(name+" isolated UDP",[str(exe),str(port)],root,env,seconds=45)
            if proc.poll() is not None:
                raise RuntimeError(name+" relay exited during test")
        finally:
            stop_process(proc)
    if "Discovery UDP" in logfile.read_text():
        raise RuntimeError(name+" unexpectedly started discovery")

def clean_environment(work):
    # No real profiles/saves, network toolchain downloads or LLMP game options.
    env={k:v for k,v in os.environ.items() if not k.startswith(("LLMP","GTAIV_","GTA_IV_","GO","CGO_","GIT_","XDG_"))}
    for path in ("home","tmp","cache"):
        (work/path).mkdir()
    env.update(HOME=str(work/"home"),TMPDIR=str(work/"tmp"),XDG_CACHE_HOME=str(work/"cache"),
               GOCACHE=str(work/"cache"/"go"),GOMODCACHE=str(work/"cache"/"gomod"),
               GOPROXY="off",GOSUMDB="off",GOTOOLCHAIN="local",GOENV="off",GOWORK="off",GOFLAGS="",
               CGO_ENABLED="1",LC_ALL="C")
    return env

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source",type=Path,default=Path(__file__).resolve().parents[1])
    parser.add_argument("--go",default="go")
    parser.add_argument("--cxx",default="clang++")
    parser.add_argument("--check-plan",action="store_true",help="Only validate required source paths/evidence and print test plan; NOT a pass")
    args=parser.parse_args()
    root=args.source.resolve()
    require_source(root)
    if args.check_plan:
        print("PLAN ONLY; NO TESTS EXECUTED")
        print("Pure:",", ".join(PURE))
        print("Relay:",", ".join(RELAY))
        print("Compile-only, never execute:",", ".join(COMPILE_ONLY))
        print("Go vet/full race, reject skips:",", ".join(MODULES))
        return 0
    if os.name!="posix":
        raise RuntimeError("this isolated regression entrypoint requires a POSIX host; Windows target compilation remains separate")
    go=executable(args.go);cxx=executable(args.cxx)
    with tempfile.TemporaryDirectory(prefix="libertylink-private-regression-") as tmp:
        work=Path(tmp);env=clean_environment(work)
        version=subprocess.run([cxx,"--version"],env=env,text=True,capture_output=True,check=True,timeout=10).stdout
        if "clang" not in version.lower():
            raise RuntimeError("clang++ required for strict no-downgrade regression build")
        for module in MODULES:
            cwd=root/module
            run(module+" go vet",[go,"vet","./..."],cwd,env,seconds=300)
            run(module+" go test -race",[go,"test","-json","-race","-count=1","./..."],cwd,env,seconds=300,json_go=True)
        relay=work/"relay"
        run("exact relay build",[go,"build","-o",str(relay),"."],root/"dedicated-server",env,seconds=300)
        flags=[cxx,"-std=c++20","-Wall","-Wextra","-Werror","-UNDEBUG","-pthread"]
        bins={}
        for name in sorted(set(PURE+RELAY+COMPILE_ONLY)):
            out=work/name
            run(name+" strict compile",flags+[str(root/"tests"/(name+".cpp")),"-o",str(out)],root,env)
            bins[name]=out
        run("native-frame strict syntax",flags+["-fsyntax-only",str(root/"tests/native_frame_compile.cpp")],root,env)
        for name in PURE:
            run(name+" pure",[str(bins[name])],root,env,seconds=30)
        for name in RELAY:
            relay_test(name,bins[name],relay,root,env,work)
    print("PASS: all explicitly listed source tests completed; no skips. This is not a linked/gameplay/release certification.",flush=True)
    return 0

if __name__=="__main__":
    try:
        raise SystemExit(main())
    except (RuntimeError, OSError, subprocess.SubprocessError, ValueError) as e:
        print("FAIL:",str(e),file=__import__("sys").stderr,flush=True)
        raise SystemExit(1)
