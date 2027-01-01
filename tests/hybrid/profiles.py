"""Loopback test of real CFW client, daemon and Sport Display profile parser.

Usage: python3 tests/hybrid/profiles.py --cfw CHECKOUT --out RESULTS [--hybrid HOST_DAEMON]
No device, firmware, public ports, customer data or on-car code execution.
The native port simulates the host bridge boundary, not QNX itself.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import csv
import os
from pathlib import Path
import socket
import subprocess as sp
import sys
import threading
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
REV = "04f5e782d31370ae34793741cfe1baa986d2d863"
HEX = bytes.fromhex
LOOPBACK = "127.0.0.1"


def build(cfw, out, *programs):
    out.mkdir(parents=True, exist_ok=True)
    git = ["git", "-C", cfw]
    assert sp.check_output(git + ["rev-parse", "HEAD"], text=True).strip() == REV
    sp.run(git + ["diff", "--exit-code", "HEAD", "--", "include", "src"], check=True)
    cc = [os.getenv("CC", "cc"), "-std=gnu99", "-O2", "-I", cfw/"include",
          "-I", cfw/"src", "-iquote", ROOT/"app"]
    src = cfw/"src/diag"
    # The macOS build takes the upstream clock fallback.
    clock = ["-Dpthread_condattr_setclock(a,b)=(-1)"] if sys.platform=="darwin" else []
    sp.run(cc + clock + [src/"diagd.c", src/"moip.c", "-lpthread", "-o", out/"stock"], check=True)
    for program in programs:
        sp.run(cc + [HERE/(program+".c"), ROOT/"app/live/profile.c", ROOT/"app/live/definitions.c",
                     src/"client.c", src/"moip.c", "-lm", "-lpthread", "-o", out/program], check=True)


def frame(sock):
    data = b""
    while len(data)<2 or len(data)<int.from_bytes(data[:2], "big"):
        size = 2 if len(data)<2 else int.from_bytes(data[:2], "big")
        chunk = sock.recv(size-len(data))
        if not chunk:
            raise EOFError
        data += chunk
    return data


def bound():
    s = socket.socket()
    s.bind((LOOPBACK, 0))
    return s


class Endpoint:
    """Simulated 06/FA and 06/F7 registry. No network access outside loopback."""

    def __init__(self, listener, reply):
        self.socket = listener
        self.reply = reply
        self.requests = []
        self.errors = []
        self.sessions = 0
        self.thread = threading.Thread(target=self.accept, daemon=True)
        listener.listen(4)
        listener.settimeout(.1)
        self.thread.start()

    def accept(self):
        while self.socket.fileno()!=-1:
            try:
                conn, _ = self.socket.accept()
            except socket.timeout:
                continue
            except OSError:
                return
            self.sessions += 1
            try:
                with conn:
                    self.serve(conn)
            except (EOFError, ConnectionError):
                pass
            except Exception as error:
                self.errors.append(repr(error))

    def serve(self, c):
        c.settimeout(25)
        frame(c)
        frame(c)
        c.sendall(HEX("000806db00010002 00040304 001402db000002000a010c00 000006f7000006fa"))
        tester = frame(c)[6]
        assert tester in (0xfa, 0xf7)
        while True:
            packet = frame(c)
            target, q = packet[13], packet[14:]
            assert q[0] in (0x1a, 0x21, 0x22, 0x2c) and packet[12]==tester
            self.requests.append((target, q.hex()))
            answer = self.reply(target, q)
            if answer is None:
                continue
            size = (len(answer)+14).to_bytes(2, "big")
            c.sendall(size + bytes([2, 0xdb, 0, 0, 6, tester, 0, 0x50, 0x0c, 0, target, tester]) + answer)


@contextmanager
def service(exe, route, reply, work):
    """Run one daemon with private dynamic ports. An unused port stays bound but unlistened."""
    with bound() as normal, bound() as native, bound() as port:
        endpoint = Endpoint(native if route=="native" else normal, reply)
        listen = port.getsockname()[1]
        command = [exe, "-l", str(listen), "-p", str(normal.getsockname()[1])]
        if route!="stock":
            command += ["-m", "auto", "-n", str(native.getsockname()[1])]
        port.close()
        with sp.Popen(command, cwd=work, stdout=sp.DEVNULL, stderr=sp.DEVNULL) as daemon:
            try:
                for _ in range(200):
                    assert daemon.poll() is None, f"service exited {daemon.returncode}"
                    try:
                        with socket.create_connection((LOOPBACK, listen), .15):
                            break
                    except ConnectionRefusedError:
                        time.sleep(.01)
                else:
                    raise TimeoutError("service unavailable")
                yield listen, endpoint, daemon
            finally:
                if daemon.poll() is None:
                    daemon.terminate()
                daemon.wait(timeout=4)
                endpoint.socket.close()
                endpoint.thread.join(timeout=1)
                assert not endpoint.thread.is_alive() and not endpoint.errors, endpoint.errors


class ECU:
    def __init__(self, line):
        self.index, self.name, target, identity, *jobs = line.split()
        self.target, self.identity = int(target, 16), HEX(identity)
        self.id_query = HEX("1a80") if self.identity[0]==0x5a else HEX("22f150")
        self.jobs = {}
        self.plan = []
        self.block = ()
        for item in jobs:
            requests, payload = item.split("=")
            sequence = tuple(map(HEX, requests.split(",")))
            self.jobs[sequence] = HEX(payload)
            self.plan.extend(sequence)
        assert self.plan and len(self.jobs)==len(jobs)

    def reply(self, target, q):
        if target==self.target and q==self.id_query:
            return self.identity
        reject = bytes([0x7f, q[0], 0x31])
        if target!=self.target or q in (HEX("1a80"), HEX("22f150")):
            return reject
        key = self.block + (q,)
        if key in self.jobs:
            self.block = ()
            return self.jobs[key]
        if any(x[:len(key)]==key for x in self.jobs):
            self.block = key
            return b"\x6c" + q[1:4]
        self.block = ()
        return reject


def exercise(exe, route, line, out):
    ecu = ECU(line)
    with service(exe, route, ecu.reply, out) as (port, endpoint, daemon):
        run = sp.run([out/"profiles", str(port), ecu.index], cwd=out,
                     capture_output=True, text=True, timeout=32)
        assert run.returncode==0 and daemon.poll() is None, (route, ecu.name, ecu.index, run.stderr)
        jobs, values = map(int, run.stdout.split())
        assert jobs==len(ecu.jobs)
        expected = [(ecu.target, q.hex()) for q in [ecu.id_query, *ecu.plan]]
        assert endpoint.requests[-len(expected):]==expected, (route, ecu.name, endpoint.requests)
        blocks = Counter(seq[0][:2].hex() for seq in ecu.jobs if len(seq)>1)
        return [route, ecu.index, ecu.name, "%02x"%ecu.target, jobs, values, blocks["2cf0"], blocks["2c03"]]


def options(extended=False):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cfw", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--hybrid", type=Path, help="Host bridge driver, only for synthetic inputs")
    parser.add_argument("--workers", type=int, default=16)
    if extended:
        parser.add_argument("--seconds", default=180, type=int)
        parser.add_argument("--sdk", required=True, type=Path)
        parser.add_argument("--vehicles", action="store_true", help="Run cold-start fixtures instead of concurrent drive")
        parser.add_argument("--check-idle", action="store_true", help="Wait for idle session and daemon shutdown")
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.cfw = args.cfw.resolve()
    args.routes = {"stock": args.out/"stock"}
    if args.hybrid:
        args.routes.update(auto=args.hybrid.resolve(), native=args.hybrid.resolve())
    return args


if __name__=="__main__":
    args = options()
    build(args.cfw, args.out, "profiles")
    fixtures = sp.check_output([args.out/"profiles"], text=True).splitlines()
    assert len(fixtures)==182 and len({line.split()[1] for line in fixtures})==85
    assert len({tuple(line.split()[2:4]) for line in fixtures})==182
    assert sum(line.split()[2]=="13" for line in fixtures)==14
    with (args.out/"profiles.csv").open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["route","index","profile","target","jobs","readings","kwp_f0","uds_dynamic"])
        for route, exe in args.routes.items():
            with ThreadPoolExecutor(max_workers=args.workers) as workers:
                results = workers.map(lambda line: exercise(exe, route, line, args.out), fixtures)
                rows = list(results)
            totals = [sum(row[n] for row in rows) for n in range(4, 8)]
            assert totals==[909, 1091, 139, 127], (route, totals)
            assert sum(row[2]=="EDME82" and row[4:6]==[1,1] for row in rows)==1
            writer.writerows(rows)
            f.flush()
            print(route, "85 profiles, 182 IDs, jobs / values / F0 / UDS",
                  *totals, "(includes one pedal-only control)", flush=True)
