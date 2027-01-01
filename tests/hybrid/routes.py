"""Exercise a real service via CFW requests and local scripted car peers."""
import argparse
import socket
import struct
import subprocess
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

hx = bytes.fromhex
KWP = hx("5a8000000866441000040001323320120506080000000a1301000000ffffff")
RPM = hx("22f40c")
ID = hx("1a80")
LOCAL = "127.0.0.1"


def reserved():
    s = socket.socket()
    s.bind((LOCAL, 0))
    return s


def frame(s):
    b = b""
    while len(b) < 2 or len(b) < int.from_bytes(b[:2], "big"):
        n = 2 if len(b) < 2 else int.from_bytes(b[:2], "big")
        part = s.recv(n-len(b))
        if not part:
            raise EOFError
        b += part
    return b


def send(c, data):
    c.sendall(struct.pack(">H", len(data)+2)+data)


class Peer:
    def __init__(self, behavior, rpm):
        self.behavior, self.rpm = behavior, rpm
        self.errors, self.seen, self.reg, self.count = [], [], [], 0
        self.sock = reserved()
        self.port = self.sock.getsockname()[1]
        self.sock.settimeout(.1)
        self.stop = False
        self.worker = None
        if behavior != "absent":
            self.start()

    def start(self):
        self.sock.listen()
        self.worker = threading.Thread(target=self.listen, daemon=True)
        self.worker.start()

    def listen(self):
        while not self.stop:
            try:
                c, _ = self.sock.accept()
            except socket.timeout:
                continue
            except OSError:
                return
            with c:
                self.count += 1
                c.settimeout(15)
                try:
                    self.serve(c)
                except (EOFError, OSError):
                    pass
                except Exception as exc:
                    self.errors.append(repr(exc))

    def close(self):
        self.stop = True
        self.sock.close()
        if self.worker:
            self.worker.join(1)
        assert not self.errors, self.errors

    def serve(self, c):
        assert frame(c) == hx("000806db00010002")
        assert frame(c) == hx("00040109")
        gm = self.behavior not in ("moip", "off", "drop", "silent", "body")
        if self.behavior == "bad":
            send(c, hx("070100020000000006f7"))
            return
        if gm:
            send(c, hx("070100030000011106f7011106fa011106f2" if self.behavior == "f2" else "070100020000011106f7011106fa"))
            send(c, hx("0500"))
        else:
            send(c, hx("0305" if self.behavior == "off" else "0304"))
            if self.behavior == "off":
                return
            send(c, hx("02db000002000a010c00000006f7000006fa"))
        reg = frame(c)
        tester = reg[6]
        assert reg[:6] == hx("000801000506") and reg[7] == (0xdb if gm else 0)
        self.reg.append(tester)
        if gm:
            assert frame(c) == hx("00040501")
        while True:
            b = frame(c)
            t, q = b[13], b[14:]
            assert b[11] == int(gm) and b[7] == tester == b[12]
            assert q in (ID, RPM, hx("22f150"), hx("21f0"), hx("2cf004"), hx("2cf0020102aabb01")), q.hex()
            self.seen.append((tester,t,q))
            if self.behavior == "drop" or (self.behavior == "id-only-drop" and q == RPM):
                return
            if self.behavior == "silent" or (self.behavior == "body" and t == 0x12):
                continue
            if self.behavior == "f2" and tester != 0xf2:
                continue
            if self.behavior == "alternate" and tester == 0xf7:
                continue
            if self.behavior == "remote" and b[4:6] != hx("0111"):
                continue
            if self.behavior == "secondary" and t != 0x13:
                continue
            if self.behavior == "uds" and q == ID:
                data = hx("7f1a11")
            elif self.behavior == "short" and q in (ID,hx("22f150")):
                data = hx("5a80") if q == ID else hx("62f150")
            elif q == ID:
                data = KWP
            elif q == hx("22f150"):
                data = hx("62f1500f1810")
            elif q == RPM:
                data = hx("62f40c")+struct.pack(">H",self.rpm*4)
            elif q[0] == 0x2c:
                data = hx("6cf0")
            else:
                data = hx("61f00ca8")
            head = hx("02010000" if gm else "02db0000")+bytes([6,tester,0,80,12,0])
            send(c,head+bytes([t,tester])+data)


def query(s, *steps, age=0, target=0x12):
    msg = struct.pack(">3sBBIH",b"CQ\1",target,len(steps),age,200)
    send(s,msg + b"".join(bytes([len(step)])+step for step in steps))
    r = frame(s)
    assert r[2:5] == b"CR\1"
    return r[5],r[6],r[12:]


def scenario(exe, case):
    name, mode, standard, native, want = case
    a, b = Peer(standard,710), Peer(native,780)
    with reserved() as sock:
        port = sock.getsockname()[1]
    with tempfile.TemporaryDirectory() as d:
        cfg = Path(d)/"SPORT.ROUTE"
        cfg.write_bytes(mode.encode()+b"\r\n")
        cmd = [exe,"-p",str(a.port),"-n",str(b.port),"-l",str(port),"-c",cfg]
        with subprocess.Popen(cmd, cwd=d) as p:
            try:
                for _ in range(120):
                    if p.poll() is not None:
                        raise RuntimeError((name,p.returncode))
                    try:
                        s = socket.create_connection((LOCAL,port),timeout=45)
                        break
                    except OSError:
                        time.sleep(.03)
                else:
                    raise AssertionError("service did not start")
                with s:
                    if name == "cold":
                        a.behavior = "moip"
                        threading.Timer(.7,a.start).start()
                    rc,nrc,info = query(s)
                    if not want:
                        assert rc == 255, (name,rc,info)
                    else:
                        assert rc == 0, (name,rc,nrc,info)
                        target = 0x13 if name == "secondary" else 0x12
                        assert query(s,hx("22f150") if name=="uds" else ID,target=target)[0] == 0
                        assert query(s,RPM,target=target) == (0,0,hx("62f40c")+struct.pack(">H",want*4))
                        if name in ("recover","recover-native","id-only-drop","outage"):
                            assert query(s,hx("2cf004"),hx("2cf0020102aabb01"),hx("21f0"))[0] == 0
                            if name == "recover":
                                a.behavior = "drop"
                            elif name in ("recover-native","id-only-drop"):
                                a.behavior = "moip"
                                a.start()
                                b.behavior = "drop" if name == "recover-native" else name
                            else:
                                a.behavior = "silent"
                            got = False
                            until = time.monotonic() + (80 if name=="outage" else 25)
                            while time.monotonic() < until:
                                rc,_,data = query(s,RPM)
                                if not rc and data == hx("62f40c")+struct.pack(">H",(710 if want==780 else 780)*4):
                                    got = True
                                    break
                                time.sleep(.18)
                            assert got, (name,"lost route",a.reg,b.reg)
                            assert query(s,hx("21f0"))[:2] == (1,0x31), "stale block ownership"
                    if mode=="native":
                        assert not a.count
                    if name in ("preferred","cold","force-standard","net-off"):
                        assert not b.count
                    if name == "alternate":
                        assert b.reg == [0xf7,0xfa]
                    assert p.poll() is None
            finally:
                p.terminate()
                p.wait(timeout=5)
                a.close()
                b.close()
    print("PASS", name, flush=True)


CASES = [
    ("preferred","auto","moip","gmtp",710),
    ("cold","auto","absent","gmtp",710),
    ("fallback","auto","absent","gmtp",780),
    ("force-standard","standard","absent","gmtp",0),
    ("force-native","native","moip","gmtp",780),
    ("native-moip","native","moip","moip",780),
    ("net-off","auto","off","gmtp",0),
    ("remote","native","moip","remote",780),
    ("alternate","native","moip","alternate",780),
    ("f2","native","moip","f2",780),
    ("secondary","native","moip","secondary",780),
    ("uds","native","moip","uds",780),
    ("unknown","native","moip","short",0),
    ("malformed","native","moip","bad",0),
    ("neither","auto","absent","absent",0),
    ("recover","auto","moip","gmtp",710),
    ("recover-native","auto","absent","gmtp",780),
    ("id-only-drop","auto","absent","gmtp",780),
    ("outage","auto","moip","gmtp",710),
]

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("service",type=Path)
    ap.add_argument("cases",nargs="*")
    args=ap.parse_args()
    exe=args.service.resolve()
    cases=[c for c in CASES if not args.cases or c[0] in args.cases]
    assert cases and set(args.cases).issubset(c[0] for c in cases)
    with ThreadPoolExecutor(max_workers=16) as pool:
        tasks=[pool.submit(scenario,exe,c) for c in cases]
        for task in tasks:
            task.result()
    for value in (b"native\0standard",b"foo",b"native\nnative",b"x"*17):
        with tempfile.TemporaryDirectory() as d:
            cfg = Path(d)/"config"
            cfg.write_bytes(value)
            rc = subprocess.run([exe,"-c",cfg],timeout=3).returncode
            assert rc == 3
    print("Rejected four invalid override files.")
    print(len(cases), "synthetic route and recovery cases passed.")
