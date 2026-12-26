#!/usr/bin/env python3
"""Restart the actual disposable loopback relay while native clients stay alive."""
import queue
import socket
import subprocess
import sys
import threading
import time


def lines(process):
    output = queue.Queue()

    def read():
        try:
            for line in process.stdout:
                output.put(line.rstrip())
        finally:
            output.put(None)

    threading.Thread(target=read, daemon=True).start()
    return output


def stop(process):
    if process is not None and process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=5)


def run(relay, fixture):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]

    def start():
        proc = subprocess.Popen([relay, "--bind", "127.0.0.1", "--port", str(port),
                                 "--discovery-port", "0"], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True)
        output = lines(proc)
        try:
            assert output.get(timeout=5).startswith("LLMP LLN3 native server listening"), "relay not ready"
        except Exception:
            stop(proc)
            raise
        return proc

    server = start()
    client = None
    try:
        client = subprocess.Popen([fixture, str(port)], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  text=True, bufsize=1)
        output = lines(client)
        for _ in range(2):
            marker = output.get(timeout=20)
            assert marker is not None and marker.startswith("RESTART "), marker
            began = time.monotonic()
            stop(server)
            server = start()
            assert time.monotonic() - began < 1.5, "restart exceeded fast-restart test window"
            client.stdin.write("READY\n")
            client.stdin.flush()
        result = output.get(timeout=20)
        assert result is not None and result.startswith("PASS "), result
        assert client.wait(timeout=5) == 0
        print(result)
    finally:
        stop(client)
        stop(server)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: verify_relay_acl_restart.py RELAY_BINARY CLIENT_FIXTURE")
    run(*sys.argv[1:])
