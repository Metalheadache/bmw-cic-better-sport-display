"""Build the experimental shared service from a pinned upstream source snapshot.
No in-place edits to the framework or to any installer. No device access.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
HYBRID = ROOT / "hybrid"
REV = "04f5e782d31370ae34793741cfe1baa986d2d863"
FILES = ("src/diag/diagd.c", "src/diag/moip.c", "src/diag/net.h",
         "src/runtime/logfile.h", "include/cicfw/diag.h", "include/cicfw/diagc.h")


def prepare(repo, work):
    for name in FILES:
        path = work / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(subprocess.check_output(
            ["git", "-C", repo, "show", REV + ":" + name]))
    subprocess.run(["git", "apply", "--no-index", "--whitespace=error",
                    HYBRID / "cfw-0.12.7.patch"], cwd=work, check=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cfw", type=Path, required=True)
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--host", type=Path, help="Host-only simulated service")
    mode.add_argument("--qnx", type=Path, help="QNX 6.3 SH-4 development build with native SDP")
    ap.add_argument("--sanitize", action="store_true")
    args = ap.parse_args()
    out = (args.host or args.qnx).resolve()
    if args.qnx and args.sanitize:
        ap.error("--sanitize requires --host")
    if args.qnx:
        compiler = os.environ.get("NTO_CC", "ntosh-gcc-3.3.5")
        strip = os.environ.get("NTO_STRIP", "ntosh-strip")
        missing = [tool for tool in (compiler, strip) if not shutil.which(tool)]
        if missing:
            ap.error("The complete CFW daemon needs the QNX SH-4 SDP. Missing " + ", ".join(missing))
    with tempfile.TemporaryDirectory() as name:
        work = Path(name)
        prepare(args.cfw.resolve(), work)
        if args.host:
            cc = [os.environ.get("CC","cc"), "-O2", "-DHYBRID_TEST"]
            if sys.platform == "darwin":
                cc += ["-Dpthread_condattr_setclock(a,b)=(-1)"]
            if args.sanitize:
                cc += ["-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
        else:
            cc = [compiler, "-m4", "-ml", "-Os", "-D_QNX_SOURCE"]
        cmd = [*cc, "-std=gnu99", "-Wall", "-Wextra", "-Iinclude", "-Isrc", "-I", HYBRID,
               "src/diag/diagd.c", "src/diag/moip.c", "-o", out]
        subprocess.run(cmd + (["-lpthread"] if args.host else ["-lsocket"]), cwd=work, check=True)
        if args.qnx:
            subprocess.run([strip, out], check=True)
    print("Built", out, "for", "host simulation" if args.host else "QNX SH-4 development")


if __name__ == "__main__":
    main()
