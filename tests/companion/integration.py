"""End-to-end loopback study with stock 0.12.7, real foreground provider,
Sport Link process, stock file APIs and synthetic MOIP / QNX message peers."""
import argparse
import csv
import os
from pathlib import Path
import socket
import subprocess as sp
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent/"hybrid"))
from profiles import ROOT, HEX, LOOPBACK, Endpoint, bound, build, frame
from extended import Car, compile_app


def compile_pair(cfw, out, sdk):
    build(cfw, out, "profiles")
    compile_app(cfw, out, sdk)
    host = (cfw/"src/app/host.c").read_text()
    (out/"stock-files.inc").write_text(
        host[host.index("uint32_t cfw_time_ms("):host.index("const char *cfw_app_id(")] +
        host[host.index("/* ---- files ----"):host.index("/* ---- screen ----")])
    app, link = ROOT/"app", ROOT/"companion"
    cc = [os.getenv("CC", "cc"), "-std=gnu99", "-O2", "-DLV_CONF_INCLUDE_SIMPLE", "-I", cfw/"include",
          "-I", cfw/"src", "-I", sdk/"include", "-I", app, "-I", out,
          *sorted((app/"live").glob("*.c")), app/"src/telemetry.c", "-lpthread", "-lm"]
    if os.getenv("SANITIZE"):
        cc += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-g"]
    sp.run(cc + ["-DSPORT_LINK_TEST", HERE.parent/"hybrid/extended.c", cfw/"src/diag/client.c",
                 cfw/"src/diag/moip.c", "-o", out/"dashboard"], check=True)
    sp.run(cc + ["-DLINK_HOST", "-DSPORT_LINK_HELPER", link/"link.c", link/"transport.c",
                 HERE/"ipc.c", "-o", out/"helper"], check=True)


class Reject(Endpoint):
    def serve(self, c):
        frame(c)
        frame(c)
        if self.reply=="off":
            c.sendall(HEX("00040305"))
        elif (self.reply=="late" and self.sessions>2) or (self.reply=="return" and self.sessions>4):
            self.connected(c)

    def connected(self, c):
        c.sendall(HEX("000806db00010002 00040304 001402db000002000a010c00 000006f7000006fa"))
        tester = frame(c)[6]
        while True:
            p = frame(c)
            t, q = p[13], p[14:]
            ans = self.car.reply(t,q)
            c.sendall((14+len(ans)).to_bytes(2,"big")+bytes([2,219,0,0,6,tester,0,80,12,0,t,tester])+ans)


class Native(Endpoint):
    def serve(self,c):
        assert frame(c)==HEX("000806db00010002") and frame(c)==HEX("00040109")
        c.sendall(HEX("0010070100020000011106f7011106fa 00040500"))
        reg=frame(c)
        tester=reg[6]
        self.testers.append(tester)
        assert reg[7]==219 and frame(c)==HEX("00040501")
        while True:
            p=frame(c)
            if p==HEX("00040501"):
                continue
            target, q=p[13],p[14:]
            assert p[11]==1 and p[12]==tester and q[0] in (26,33,34,44)
            self.requests.append((target,q.hex()))
            if self.drop and self.sessions==1 and len(self.requests)>35:
                return
            ans=(bytes([127,q[0],49]) if self.no_gauges and q not in (HEX("1a80"),HEX("22f150"))
                 else self.reply(target,q))
            c.sendall((len(ans)+14).to_bytes(2,"big")+bytes([2,1,0,0,6,tester,0,80,12,1,target,tester])+ans)


def case(out, line, name, mode, seconds):
    car=Car(line)
    work=out/name
    data=work/"sport-display"
    data.mkdir(exist_ok=True,parents=True)
    for p in ("link32.req","link32.dat"):
        (data/p).unlink(missing_ok=True)
    with ExitStack() as stack:
        ms, ns, port=[stack.enter_context(bound()) for _ in range(3)]
        moip=native=None
        if mode=="stock":
            moip=Endpoint(ms,car.reply)
        elif mode!="absent":
            moip=Reject(ms,mode)
            moip.car=car
        if mode!="both":
            native=Native(ns,car.reply)
            native.drop=mode in ("loss","return")
            native.testers=[]
            native.no_gauges=mode=="idonly"
        listen=port.getsockname()[1]
        port.close()
        def start(cmd, cwd, logfile):
            log=stack.enter_context((work/logfile).open("w"))
            env=dict(os.environ,MOCK_MTP=str(ns.getsockname()[1]) if native else "0")
            if mode=="hang":
                env["MOCK_STALL"]="1"
            proc=stack.enter_context(sp.Popen(cmd,cwd=cwd,stdout=log,stderr=sp.STDOUT,env=env))
            stack.callback(lambda: proc.terminate() if proc.poll() is None else None)
            return proc
        daemon=start([out/"stock","-l",str(listen),"-p",str(ms.getsockname()[1])],work,"stock.log")
        for _ in range(200):
            assert daemon.poll() is None
            try:
                with socket.create_connection((LOOPBACK,listen),.15):
                    break
            except ConnectionRefusedError:
                time.sleep(.01)
        helper=None if mode=="alone" else start([out/"helper",str(os.getpid())],data,"helper.log")
        with (work/"samples.csv").open("w") as f:
            sp.run([out/"dashboard",str(listen),str(seconds*1000)],cwd=work,stdout=f,
                   env=dict(os.environ,TURBO_DRIVE="1") if mode=="turbo" else os.environ,
                   timeout=seconds+8,check=True)
        assert daemon.poll() is None,name
        if mode=="hang":
            assert helper.poll()==124,name
        elif helper:
            assert helper.poll() is None,name
        if mode in ("rollover","loss","reopen"):
            if mode=="rollover":
                assert (data/"link32.req").stat().st_size<36*32
            if mode=="reopen":
                with (work/"second.csv").open("w") as f:
                    sp.run([out/"dashboard",str(listen),"14000"],cwd=work,stdout=f,timeout=22,check=True)
                with (work/"second.csv").open() as f:
                    last=list(csv.DictReader(f))[-1]
                assert last["route"]=="MTP03" and last["rpm"] and native.testers==[247,247],last
            time.sleep(3)
            assert not (data/"link32.dat").exists()
    for peer in [native,moip]:
        if peer:
            peer.thread.join(1)
            assert not peer.errors,(name,peer.errors)
    with (work/"samples.csv").open() as f:
        rows=list(csv.DictReader(f))
    routes=set(r["route"] for r in rows)
    rpm=[r for r in rows if r["rpm"]]
    full=[r for r in rpm if all(r[k] for k in ("oil","coolant","fuel","volts","speed","range"))]
    print(name,mode,car.name,"stock",moip.sessions if moip else 0,"native",native.sessions if native else 0,
          sorted(routes),"first RPM",rpm[0]["ms"] if rpm else "-", "full",full[0]["ms"] if full else "-",
          flush=True)
    assert all(r["speed"] and r["range"]=="777.000" for r in rows[1:]),name
    if mode in ("off","alone","both","hang","idonly"):
        assert not rpm and "MTP03" not in routes and (mode=="idonly" or not native or not native.sessions),name
        assert ("MTP03 TRY" in routes)==(mode!="off"),name
        if mode=="idonly":
            assert native.sessions and rows[-1]["route"]=="MOIP",name
        return
    if mode=="return":
        assert native.sessions==1 and rpm[0]["route"]=="MTP03" and rpm[-1]["route"]=="MOIP",name
    elif mode in ("stock","late"):
        assert routes=={"MOIP"} and not native.sessions,name
    else:
        assert any(int(r["reason"])==0x81 and r["network"]=="UNKNOWN" for r in rows),name
        assert "MTP03" in routes and all(r["route"]=="MTP03" for r in rpm),name
        if mode=="loss":
            assert native.testers==[247,250] and any(r["route"]=="MOIP" and not r["rpm"]
                         for r in rows if int(r["ms"])>int(rpm[0]["ms"])),name
    assert full and full[-1]==rows[-1],(name,rows[-1])
    if mode=="turbo":
        peaks=[int(r["ms"]) for r in full if r["boost"] and r["iat"] and r["peak"]]
        assert peaks and peaks[0]<9000 and peaks[-1]>10000, (name,"missing turbo",rows[-1])
        assert any(not r["peak"] for r in full if 9000<int(r["ms"])<9500),name
        for r in full:
            if r["boost"]: assert abs(float(r["boost"])-.15)<.015,r
            if r["peak"]: assert abs(float(r["peak"])-.15)<.015,r
            if r["iat"]: assert abs(float(r["iat"])-30)<1,r
    for r in full:
        assert r["profile"]==car.name and abs(float(r["coolant"])-85)<.5 and abs(float(r["oil"])-95)<.5,r
        assert float(r["volts"])==14.522 and abs(float(r["fuel"])-0x076e/128)<.001,r
        assert float(r["rpm"]) in (car.rpms if car.name=="MSS60" else [2000]),r


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for arg in ("cfw","out","sdk"):
        p.add_argument("--"+arg,type=Path,required=True)
    p.add_argument("--quick",action="store_true")
    args=p.parse_args()
    out=args.out.resolve()
    compile_pair(args.cfw,out,args.sdk)
    lines=sp.check_output([out/"profiles"],text=True).splitlines()
    jobs=[("E89-N20","MEVD174K","reject",12),("healthy","MSS60","stock",9),
          ("E70-Turbo","MEVD17KW","turbo",14),("E84-Turbo","MEVD174K","turbo",14)]
    if not args.quick:
        jobs += [("E84-K","MEVD174K","absent",48),("E84-5A4A","MEVD174K:58","reject",14),
                 ("F11-N47","D73N57E0:9","reject",16),("E70-N55","MEVD17KW","reject",16),("E84-U","MEVD1724","reject",16),
                 ("E89-U","MEVD1724","absent",48),("E89-N52","MSV80","reject",16),
                 ("E89-N54","MSD80","reject",16),("E90-M3","MSS60","reject",16),
                 ("network-off","MEVD174K","off",16),("late-stock","MEVD174K","late",16),
                 ("no-link","MEVD174K","alone",18),("no-route","MEVD174K","both",18),
                 ("reconnect","MEVD174K","loss",58),("rollover","MEVD174K","rollover",54),
                 ("reopen","MEVD174K","reopen",11),("stock-returns","MEVD174K","return",21),
                 ("ID-no-readings","MEVD174K","idonly",19),("blocked-IPC","MSS60","hang",17)]
    with ThreadPoolExecutor(16) as workers:
        futures=[workers.submit(case,out,next(r for r in lines if r.split()[1]==ecu.split(":")[0] and
                                          (":" not in ecu or r.split()[0]==ecu.split(":")[1])),name,mode,secs)
                 for name,ecu,mode,secs in jobs]
        errors=[]
        for future in futures:
            try:
                future.result()
            except Exception as e:
                errors.append(e)
        if errors:
            for e in errors:
                print(repr(e))
            raise errors[0]
        print("PASS",len(futures),"end-to-end scenarios")
