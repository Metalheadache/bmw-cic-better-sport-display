"""Relink the actual probe objects against mocked OS calls for GNU sim/sh."""
import argparse
import configparser
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "tools"))
from build_probe import PROBE, build, run

def main(sim, stock):
    cfg = configparser.ConfigParser()
    cfg.read(PROBE/"plugin.ini")
    version = cfg["plugin"]["version"]
    with tempfile.TemporaryDirectory() as name:
        tmp = Path(name)
        # build() leaves the two original target objects in its scratch directory.
        build(tmp, version, stock)
        for h in ["string.h","assert.h","stdio.h","stdlib.h"]:
            (tmp/h).touch()
        defs = re.findall(r"^#define (\w+) (fake_\w+)$", (HERE/"qnx_mock.h").read_text(), re.M)
        aliases = [f"-Wl,--defsym,{system}={fake}" for system,fake in defs]
        cc = os.environ.get("SH_CC","sh4-linux-gnu-gcc")
        exe = tmp/"check.elf"
        run(cc, "-ml", "-m4", "-Wa,--isa=sh4", "-O2", "-ffreestanding",
            "-fno-pic", "-fno-pie", "-fno-builtin", "-fno-stack-protector",
            "-fno-unwind-tables", "-nostdlib", "-nostdinc", "-static", "-no-pie",
            "-I", tmp, "-I", PROBE, "-I", HERE, "-Dmain=run_tests",
            '-DPROBE_VERSION="'+version+'"', "-Wl,-T,"+str(HERE/"sim/bare.ld"),
            "-Wl,--build-id=none", "-Wl,--defsym,probe_main=main", *aliases,
            HERE/"sim/start.S", tmp/"qnx.o", tmp/"session.o",
            "-include", HERE/"sim/support.h", HERE/"mock.c", "-lgcc", "-o", exe)
        subprocess.run([sim, exe], check=True, timeout=45)
        print("SH-4 process tests passed using the target objects with mocked OS calls")

if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sim", type=Path)
    parser.add_argument("--cfw-usb", required=True, type=Path)
    args = parser.parse_args()
    main(args.sim, args.cfw_usb)
