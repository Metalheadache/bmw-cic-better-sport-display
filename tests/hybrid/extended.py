"""Concurrent Sport Display and synthetic background client on loopback.

python3 tests/hybrid/extended.py --cfw CHECKOUT --sdk SDK --out RESULTS \
    [--hybrid HOST_DAEMON] [--seconds 180] [--check-idle] [--vehicles]
The clock and all daemon timeouts run at actual speed. No frame rendering.
"""
import csv
import os
import subprocess as sp
from concurrent.futures import ThreadPoolExecutor
import time

from profiles import build, options, service, ECU, HERE, ROOT, HEX


def compile_app(cfw, out, sdk):
    host = (cfw/"src/app/host.c").read_text()
    worker = "".join(line + "\n" for line in host.splitlines()
                     if line.startswith(("#define JOBS ", "static volatile sig_atomic_t stopped;")))
    worker += host[host.index("static struct { CfwJobFn work, done;"):host.index("/* ---- car ----")]
    (out/"stock-worker.inc").write_text(worker)
    adapter = host[host.index("static int answer(int rc, const CicFwDiagReply"):host.index("/* ---- files ----")]
    (out/"stock-adapter.inc").write_text(adapter)
    app = ROOT/"app"
    sp.run([os.getenv("CC", "cc"), "-std=gnu99", "-O2", "-DLV_CONF_INCLUDE_SIMPLE",
            "-I", cfw/"include", "-I", cfw/"src", "-I", sdk/"include", "-I", app,
            "-I", out, HERE/"extended.c", *sorted((app/"live").glob("*.c")), app/"src/telemetry.c",
            cfw/"src/diag/client.c", cfw/"src/diag/moip.c", "-lpthread", "-lm", "-o", out/"extended"],
           check=True)


class Car(ECU):
    def __init__(self, line):
        super().__init__(line)
        if self.name=="MSS60":
            self.jobs[tuple(map(HEX, ("2cf004", "2cf0020102580201", "21f0")))] = HEX("61f00dfe")
        self.rpms = []
        self.unexpected = []

    def reply(self, target, q):
        if target==0x40:
            return HEX("5a80")+bytes(29)
        if target==0x60:
            return {HEX("210a"): HEX("610a08c0000008c0076e01"), HEX("2121"): HEX("612138ba"),
                    HEX("22d10d"): HEX("62d10d05ce")}[q]
        if target==0x12 and q==HEX("22f442"):
            return HEX("62f44238ba")
        answer = super().reply(target, q)
        if answer==HEX("61f007d0"):
            rpm = 850+(47*len(self.rpms))%6200
            self.rpms.append(rpm)
            return HEX("61f0")+rpm.to_bytes(2, "big")
        if answer[0]==0x7f and q not in (HEX("1a80"), HEX("22f150")):
            self.unexpected.append((target, q.hex()))
        return answer


def drive(out, route, port, ecu, seconds, phase):
    path = out/f"{route}-{phase}.csv"
    initial = len(ecu.rpms)
    with path.open("w") as f:
        sp.run([out/"extended", str(port), str(seconds*1000)], stdout=f, check=True,
               cwd=out, timeout=seconds+8)
    with path.open() as f:
        rows = list(csv.DictReader(f))
    complete = [r for r in rows if all(r.values())]
    cold = phase.startswith("cold-")
    # The first client waits for route discovery. The concurrent drive joins
    # a session that the ownership and cache tests have already established.
    deadline = 27000 if cold and route=="native" else 8000
    assert complete and int(complete[0]["ms"])<deadline, (route, rows[-1])
    assert all(all(r.values()) for r in rows if int(r["ms"])>=deadline), (route, "stale data")
    observed = [float(r["rpm"]) for r in complete]
    if ecu.name=="MSS60":
        assert len(set(observed))>seconds and set(observed)<=set(ecu.rpms[initial:])
    else:
        assert set(observed)=={2000}
    for r in complete:
        assert r["profile"]==ecu.name, r
        assert abs(float(r["coolant"])-85)<.5 and abs(float(r["oil"])-95)<.5, r
        assert float(r["volts"])==14.522 and abs(float(r["fuel"])-0x076e/128)<.001, r
        assert 20<=float(r["speed"])<120 and float(r["range"])==777, r
    return len(rows), complete[0]["ms"], len(ecu.rpms)-initial


def cold_start(args, route, fixtures, label, name):
    ecu = Car(next(r for r in fixtures if r.split()[1]==name))
    with service(args.routes[route], route, ecu.reply, args.out) as (port, endpoint, daemon):
        rows, first, _ = drive(args.out, route, port, ecu, 34, "cold-"+label)
        assert endpoint.sessions==1 and daemon.poll() is None
        assert not ecu.unexpected, (label, ecu.unexpected[:10])
        print(route, label, name, "ticks / first complete ms", rows, first, flush=True)


def exercise(args, route, line):
    out, seconds = args.out, args.seconds
    ecu = Car(line)
    with service(args.routes[route], route, ecu.reply, out) as (port, endpoint, daemon):
        with sp.Popen([out/"clients", str(port), str(seconds*1000)], cwd=out,
                      stdout=sp.PIPE, text=True) as other:
            try:
                assert other.stdout.readline().strip()=="ready", (route, endpoint.errors)
                assert endpoint.requests.count((0x60,"2121"))==1
                assert endpoint.requests.count((0x12,"21f0"))==2
                stats = drive(out, route, port, ecu, seconds, "drive")
                assert other.wait(timeout=8)==0
                background = int(other.stdout.readline())
                assert background>seconds
            finally:
                if other.poll() is None:
                    other.terminate()
        assert endpoint.sessions==1 and daemon.poll() is None
        print(route, "seconds / ticks / first complete ms / RPM jobs / co-client jobs",
              seconds, *stats, background, flush=True)
        if args.check_idle:
            time.sleep(18)
            assert daemon.poll() is None
            restart = drive(out, route, port, ecu, 10, "restart")
            assert endpoint.sessions==2
            assert daemon.wait(timeout=68)==0
            print(route, "session reopened, clean idle exit, restart", *restart, flush=True)
        assert not ecu.unexpected, ecu.unexpected[:10]


if __name__=="__main__":
    args = options(extended=True)
    assert args.seconds>=10
    build(args.cfw, args.out, "profiles", "clients")
    compile_app(args.cfw, args.out, args.sdk)
    fixtures = sp.check_output([args.out/"profiles"], text=True).splitlines()
    if args.vehicles:
        # Synthetic positive replies for these ECU combinations. They do
        # not establish fitment or signal availability for a specific car.
        models = [("E84-K", "MEVD174K"), ("E84-U", "MEVD1724"), ("E90", "MSS60"),
                  ("E89-N52", "MSV80"), ("E89-N54", "MSD80")]
        with ThreadPoolExecutor(args.workers) as workers:
            jobs = [workers.submit(cold_start, args, route, fixtures, label, name)
                    for route in args.routes for label, name in models]
            for job in jobs:
                job.result()
    else:
        line = next(r for r in fixtures if r.split()[1]=="MSS60")
        with ThreadPoolExecutor(len(args.routes)) as workers:
            list(workers.map(lambda route: exercise(args, route, line), args.routes))
