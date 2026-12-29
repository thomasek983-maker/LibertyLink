#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run the real portable C++ and loopback Go LAN regression suite.

No GTA binaries, account server, personal saves, public network, or release
are involved. Build exactly the local checkout's relay and native fixtures.
"""
import argparse
import concurrent.futures
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

ROOT=Path(__file__).resolve().parents[1]
PURE=(
    'native_frame_compile','held_lease_receipts_test','host_world_poll_window_test','ambient_vehicle_observation_hold_test','occupied_vehicle_priority_test','zombie_mode_test','minigame_menu_test',
    'online_minigame_view_test','cops_target_cue_test','local_driver_capture_test','native_menu_test','native_named_discovery_test',
    'native_menu_layout_test','native_menu_layout_test_cs','trainer_ui_layout_test','trainer_ui_layout_test_cs','online_menu_controller_test','mac_draw_copy_guard_test',
    'trainer_permission_policy_test','moving_traffic_test','ambient_motion_test','host_car_return_wire_test','host_car_return_client_test','host_car_return_native_test','community_frame_bridge_test','community_session_budget_test',
    'grandcoop_world_port_test','grandcoop_players_test','grandcoop_mac_host_test',
    'community_generation_replicas_test','community_pipe_codec_test','community_native_domain_test',
    'community_menu_test','mac_community_frame_test','native_host_world_test','native_mission_visual_continuity_test','native_entity_pool_test','ambient_nearest_test','host_world_publisher_test','qa_flags_test','guest_population_test','moving_scene_seat_placement_test','remote_vehicle_wire_test','traffic_drivers_test','traffic_passengers_test','host_ped_vitality_test','llv2_exact_replica_regression','environment_verified_age_test','ambient_ped_health_witness_test','ambient_ped_quarantine_test','ambient_ped_observation_hold_test','host_world_status_reorder_test','host_seat_roster_integrity_test',
)
NETWORK=(
    "relay_world_identity_projection_integration",
    "relay_shared_law_integration","relay_wanted_observation_integration",
    'relay_mission_cue_integration','relay_host_visual_ped_integration','relay_mission_route_integration','relay_mission_route_order_age_integration','relay_mission_checkpoint_reorder_integration','relay_mission_checkpoint_age_integration','relay_mission_coordinates_integration','relay_mission_coordinate_reorder_integration','relay_mission_coordinate_age_integration',
    'relay_mission_result_integration','relay_mission_result_expiry_integration','relay_mission_actors_integration','relay_mission_actor_reorder_integration','relay_mission_candidate_actor_rejoin_integration','relay_mission_actor_age_integration','relay_mission_vehicle_seats_integration',
    'relay_mission_hits_integration','relay_verified_mission_hits_integration','online_modules_client_test','host_permissions_client_test',
    'cops_robbers_client_test','relay_scene_camera_integration','relay_scene_camera_age_integration','vip_convoy_client_test',
    'lan_chat_client_test','lan_social_client_test','relay_terminal_lifecycle_integration',
    'relay_host_terminal_reconnect_integration',
    'zombie_preview_client_test','session_admin_client_test','relay_expanded_mission_coverage_integration',
    'taxi_job_client_test','f3_party_race_lifecycle','lan_menu_connection_test','online_minigame_config_relay_test',
    'relay_llv2_passenger_identity_integration_legacy','relay_llv2_passenger_identity_integration_named',
    'relay_waypoint_lifecycle_integration','relay_waypoint_verified_age_integration','f10_permission_visibility_test','f10_permission_visibility_test_cs','relay_host_world_integration','relay_host_ped_vitality_integration','relay_host_ped_health_age_integration','relay_host_world_cut_integration','relay_host_world_close_traffic_integration','relay_guest_replica_capacity_churn','relay_ped_observation_hold_integration','relay_vehicle_observation_hold_integration','relay_host_car_handover_integration','relay_host_car_return_integration','relay_host_car_native_return_integration','relay_host_car_identity_transfer_integration','relay_host_car_return_slow_frame_integration','relay_environment_late_join_integration',
)
# The fault proxy uses POSIX sockets; on Windows it is not built (and not reported as passed).
if os.name!='nt':
    PURE+=('community_preview_connect_test','community_preview_scene_continuity_test',)
    PURE+=('guest_population_placement_guard_test','stalled_membership_test','llv2_capability_lifetime_test','relay_ambient_snapshot_atomic_integration')
    NETWORK+=("session_keep_alive_integration","relay_host_car_return_paused_guest_integration","relay_host_car_return_paused_host_integration","mission_attempt_hold_integration",'relay_world_hits_integration','relay_host_world_status_loss_integration','relay_host_world_snapshot_loss_integration','relay_guest_population_gate_integration','relay_host_world_omission_guard_integration')
RESTART=("relay_acl_restart_integration","relay_acl_epoch_recovery_integration")
FAULT=("relay_host_seat_current_cut_integration","relay_held_lease_slow_ack_integration","relay_host_world_slow_age_integration") if os.name!="nt" else ()
TESTS=PURE+NETWORK+RESTART+FAULT
PORT_LOCK=threading.Lock()
USED_PORTS=set()

def reserve_port():
    with PORT_LOCK:
        for _ in range(32):
            with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
                sock.bind(('127.0.0.1',0))
                port=sock.getsockname()[1]
            if port>=1024 and port not in USED_PORTS:
                USED_PORTS.add(port)
                return port
    raise RuntimeError('Could not reserve unique loopback UDP port.')

def stop(child):
    if child.poll() is None:
        child.terminate()
        try:child.wait(timeout=5)
        except subprocess.TimeoutExpired:child.kill();child.wait(timeout=5)

def start_relay(relay,folder):
    # Startup is proven by the actual listening message, never arbitrary sleeps.
    # Retry only a pre-test address collision, not a failed regression.
    for attempt in range(2):
        port=reserve_port()
        log=folder/f'relay-{attempt}.log'
        with log.open('wb') as stream:
            child=subprocess.Popen([str(relay),'--bind','127.0.0.1','--port',str(port),'--discovery-port','0'],
                cwd=folder,stdout=stream,stderr=subprocess.STDOUT)
        deadline=time.monotonic()+8
        ready=f'native server listening 127.0.0.1:{port} '.encode()
        while time.monotonic()<deadline and child.poll() is None:
            if ready in log.read_bytes():
                return child,port
            time.sleep(.025)
        stop(child)
        error=log.read_text(errors='replace')
        if not any(s in error.lower() for s in ('address already in use','only one usage of each socket address')):
            raise RuntimeError('Relay startup failed: '+error[:500])
    raise RuntimeError('Relay could not obtain a unique port.')

def compile_fixture(compiler,source,exe,folder,log):
    is_cl=Path(compiler).stem.lower() in ('cl','clang-cl')
    grand=(ROOT/'third_party/grandcoopiv/src/client',ROOT/'game-client/grandcoop') if source.stem.startswith('grandcoop_') else ()
    includes=[('/I' if is_cl else '-I')+str(p) for p in grand]
    if is_cl:
        args=[compiler,'/nologo','/std:c++20','/EHsc','/utf-8','/DNOMINMAX','/DWIN32_LEAN_AND_ME',
              '/D_WIN32_WINNT=0x0A00',*includes,str(source),'/Fe:'+str(exe),'Ws2_32.lib']
    else:
        args=[compiler,'-std=c++20','-pthread',str(source),'-o',str(exe)]
        args[2:2]=includes
        if os.name=='nt':args+=['-lws2_32']
    subprocess.run(args,cwd=folder,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=180)

def test_fixture(name,compiler,relay,root):
    folder=root/name;folder.mkdir()
    exe=folder/(name+('.exe' if os.name=='nt' else ''))
    logpath=folder/'test.log'
    child=None
    started=time.monotonic()
    try:
        with logpath.open('wb') as log:
            source_name=name.removesuffix('_cs') if name in ('native_menu_layout_test_cs','f10_permission_visibility_test_cs','trainer_ui_layout_test_cs') else name
            if name in ('relay_llv2_passenger_identity_integration_legacy','relay_llv2_passenger_identity_integration_named'):
                source_name='relay_llv2_passenger_identity_integration'
            compile_fixture(compiler,ROOT/'tests'/f'{source_name}.cpp',exe,folder,log)
            args=[str(exe)]
            if name in RESTART:
                harness='verify_relay_acl_restart.py' if name=='relay_acl_restart_integration' else 'verify_acl_epoch_recovery.py'
                args=[sys.executable,str(ROOT/'tests'/harness),str(relay),str(exe)]
            elif name in FAULT:
                harness={"relay_held_lease_slow_ack_integration":"relay_held_lease_slow_ack_fault.py","relay_host_world_slow_age_integration":"relay_host_world_slow_age_fault.py","relay_host_seat_current_cut_integration":"relay_host_seat_current_cut_fault.py"}[name]
                args=[sys.executable,str(ROOT/"tests"/harness),str(relay),str(exe)]
            elif name in NETWORK:
                child,port=start_relay(relay,folder);args.append(str(port))
                if source_name=='relay_llv2_passenger_identity_integration': args.append(name.rsplit('_',1)[-1])
                if name=='lan_menu_connection_test': args.append(str(folder/'menu-request.txt'))
            env=os.environ.copy()
            if source_name in ('host_car_return_client_test','relay_host_car_return_integration','relay_host_car_native_return_integration','relay_host_car_identity_transfer_integration','relay_host_car_return_slow_frame_integration','relay_host_car_return_paused_guest_integration','relay_host_car_return_paused_host_integration'):
                # Explicit opt-in only for these disposable synthetic processes.
                env['LLMP_SYNC_TAKE_HOST_CARS']='1'
                env.pop('LLMP_SYNC_PED_VITALITY',None)
            if source_name=='relay_host_world_snapshot_loss_integration':
                for flag in ('LLMP_SYNC_AMBIENT_PEDS','LLMP_SYNC_AMBIENT_VEHICLES','LLMP_SYNC_MOVING_TRAFFIC','LLMP_SYNC_PED_VITALITY','LLMP_SYNC_TAKE_HOST_CARS'):
                    env[flag]='0'
            if source_name in ('native_menu_layout_test','f10_permission_visibility_test','trainer_ui_layout_test'):
                env['LLMP_UI_LANGUAGE']='cs' if name.endswith('_cs') else 'en'
            subprocess.run(args,cwd=folder,stdout=log,stderr=subprocess.STDOUT,check=True,env=env,
                timeout=120 if name in NETWORK+RESTART+FAULT else 40)
            if name=='native_named_discovery_test':
                env['LL_NATIVE_F10_DISCOVERY_PROBE']=str(exe)
                subprocess.run(['go','test','-count=1','-run','^TestNativeF10DiscoveryFixture$','-v'],cwd=ROOT/'dedicated-server',
                    stdout=log,stderr=subprocess.STDOUT,env=env,check=True,timeout=60)
        return {'name':name,'passed':True,'seconds':round(time.monotonic()-started,2)}
    except (OSError,RuntimeError,subprocess.SubprocessError) as error:
        return {'name':name,'passed':False,'seconds':round(time.monotonic()-started,2),
                'error':str(error),'log':logpath.read_text(errors='replace')[-6000:] if logpath.exists() else ''}
    finally:
        if child:stop(child)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--list',action='store_true',help='List portable cases without running them.')
    parser.add_argument('--case',action='append',choices=TESTS,help='Run selected case(s), otherwise all.')
    parser.add_argument('--jobs',type=int,default=3,choices=range(1,5),help='Bounded parallel fixtures (1-4).')
    parser.add_argument('--compiler',default='cl' if os.name=='nt' else 'c++',help='C++20 compiler; Windows requires VS Developer PowerShell.')
    parser.add_argument('--report',type=Path,help='Save JSON report (no game or personal data).')
    args=parser.parse_args()
    if args.list:
        for case in TESTS:print(case)
        return 0
    cases=list(dict.fromkeys(args.case or TESTS))
    compiler=shutil.which(args.compiler)
    if compiler is None:parser.error('C++20 compiler not available; on Windows use a VS Developer PowerShell.')
    if shutil.which('go') is None:parser.error('Go toolchain required.')
    with tempfile.TemporaryDirectory(prefix='ll-native-regressions-') as name:
        work=Path(name)
        relay=work/('relay.exe' if os.name=='nt' else 'relay')
        if any(c in NETWORK+RESTART+FAULT for c in cases):
            subprocess.run(['go','build','-trimpath','-o',str(relay),'.'],cwd=ROOT/'dedicated-server',check=True,timeout=180)
        results=[]
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            futures=[pool.submit(test_fixture,case,compiler,relay,work) for case in cases if case!='native_named_discovery_test' and not case.endswith('_age_integration')]
            for future in concurrent.futures.as_completed(futures):
                result=future.result();results.append(result)
                print(('PASS' if result['passed'] else 'FAIL'),result['name'],flush=True)
                if not result['passed']:print(result['error'],result['log'],flush=True)
        # These measure ages against peer leases of three seconds. Compilers running
        # beside them stretched their sleeps past that on a hosted Mac.
        for case in cases:
            if case.endswith('_age_integration'):
                result=test_fixture(case,compiler,relay,work);results.append(result)
                print(('PASS' if result['passed'] else 'FAIL'),case,flush=True)
                if not result['passed']:print(result['error'],result['log'],flush=True)
        # The named Browser cross-language test uses the real discovery port.
        # Run it after the parallel native fixtures to avoid cross-test UDP traffic.
        if 'native_named_discovery_test' in cases:
            result=test_fixture('native_named_discovery_test',compiler,relay,work);results.append(result)
            print(('PASS' if result['passed'] else 'FAIL'),result['name'],flush=True)
            if not result['passed']:print(result['error'],result['log'],flush=True)
        results.sort(key=lambda result:cases.index(result['name']))
        report={'suite':'portableNativeLoopback','total':len(results),'passed':sum(r['passed'] for r in results),'cases':results,
                'actualGameplayVerified':False}
        if args.report:
            args.report.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
        print(f"{report['passed']}/{report['total']} portable fixtures passed; actual GTA gameplay not verified.")
        return 0 if report['passed']==report['total'] else 1

if __name__=='__main__':
    raise SystemExit(main())
