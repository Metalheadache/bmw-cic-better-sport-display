"""Build a separate, opt-in CFW exec. Never load it into the dashboard."""
import argparse
import configparser
import io
import os
from pathlib import Path
import re
import subprocess
import tempfile
import zipfile
from build import APP, DIST, ROOT, STOCK, check_version, digest, files, require

PROBE = ROOT / "probe"
IMPORTS = {
    "libc.so.2": ("_init_libc exit clock_gettime dlopen dlsym usleep name_open name_close "
                  "TimerTimeout MsgSend_r close memset write fopen fclose fread fwrite").split(),
    "libsocket.so.2": ["socket", "bind"],
}
# Runtime capability checks are additional dependencies beyond direct imports.
WATCHDOG = {"pthread_create", "_exit"}
APP_HOST = "673c1f25cfdf8b3aafc9b991dd3646ffb644246ac531f00ac7d083dd7480df81"
TARGET = "sh-unknown-nto-"
MARKER = b"SPORT-MTP-TEST\n"


def run(*args):
    return subprocess.check_output(args, text=True, env={**os.environ, "LC_ALL": "C"})


def verify_watchdog(exe, stock):
    """Require both runtime APIs in the pinned, unmodified 0.12.7 app host."""
    data = stock.read_bytes()
    require(digest(data) == STOCK, "Expected original CFW-0.12.7-usb.zip")
    host = files(io.BytesIO(data))["CFW/cicfw-app"]
    require(digest(host) == APP_HOST, "Unexpected CFW/cicfw-app")
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)/"cicfw-app"
        path.write_bytes(host)
        symbols = run(TARGET+"readelf", "--dyn-syms", "-W", path)
    imports = set(re.findall(r"\bFUNC +GLOBAL +DEFAULT +UND +(\S+)", symbols))
    require(WATCHDOG <= imports, "Missing stock APIs: " + repr(WATCHDOG - imports))

    # The normal ELF check cannot see names passed to dlsym. Keep the two
    # explicit lookups visible in source, the compiled file and the build log.
    source = "\n".join(path.read_text() for path in PROBE.glob("*.c"))
    names = re.findall(r'\bdlsym\s*\(\s*self\s*,\s*"(\w+)"\s*\)', source)
    require(source.count("dlsym") == 1 + len(WATCHDOG) and sorted(names) == sorted(WATCHDOG),
            "Unreviewed runtime lookup")
    image = exe.read_bytes()
    for name in sorted(WATCHDOG):
        require(name.encode()+b"\0" in image, "Missing runtime name: " + name)
        print(f"Runtime lookup {name} confirmed in CFW 0.12.7 cicfw-app imports ({APP_HOST})")


def build(folder, version, stock):
    require("shlelf_nto" in run(TARGET+"ld", "-V").split(), "Need the NTO linker")
    require("2.43.1" in run(TARGET+"as", "--version").splitlines()[0], "Use binutils 2.43.1")
    cc = os.environ.get("SH_CC", "sh4-linux-gnu-gcc")
    require(run(cc, "-dumpfullversion").strip() == "14.2.0", "Use SH GCC 14.2.0")

    def assemble(stem, code):
        out = folder/(stem+".o")
        run(TARGET+"as", "-little", "--isa=sh4", "-o", out, code)
        return out

    linker = [TARGET+"ld", "-EL", "-m", "shlelf_nto", "--hash-style=sysv",
              "-z", "max-page-size=4096", "-z", "noexecstack", "-z", "defs", "-z", "now"]
    objects = [assemble("start", PROBE/"start.S")]
    for stem in ["session", "qnx"]:
        asm = folder/(stem+".s")
        run(cc, "-m4", "-ml", "-std=c99", "-O2", "-ffreestanding", "-fno-builtin",
            "-fno-pic", "-fno-pie", "-fno-stack-protector", "-fno-unwind-tables",
            "-fno-asynchronous-unwind-tables", "-nostdinc", "-Wall", "-Wextra", "-Werror",
            '-DPROBE_VERSION="'+version+'"', "-S", PROBE/(stem+".c"), "-o", asm)
        objects.append(assemble(stem, asm))

    # Resolve only the listed QNX dynamic imports. These link-time symbol tables
    # contain no QNX implementation and never enter the archive.
    for lib, symbols in IMPORTS.items():
        source = folder/(lib+".s")
        source.write_text(".text\n.align 2\n"+"".join(
            f".global {s}\n.type {s},@function\n{s}:\n rts\n nop\n" for s in symbols))
        opts = []
        if lib == "libsocket.so.2":
            script = folder/"socket.ver"
            script.write_text("libsocket.so.2 { global: socket; bind; local: *; };\n")
            opts = ["--version-script", script]
        run(*linker, "-shared", "-soname", lib, *opts, "-o", folder/lib, assemble(lib, source))
        objects.append(folder/lib)
    exe = folder/"mtp-test"
    run(*linker, "-dynamic-linker", "/usr/lib/ldqnx.so.2", "-e", "_start", "-o", exe, *objects)
    run(TARGET+"strip", "--strip-unneeded", exe)
    verify(exe)
    verify_watchdog(exe, stock)
    return exe.read_bytes()


def verify(exe, imports=IMPORTS):
    """Reject a Linux image, unexpected startup ABI or unreviewed imports."""
    header = run(TARGET+"readelf", "-hW", exe)
    require(all(key in header for key in ["ELF32", "little endian", "EXEC (Executable",
                                           "SuperH SH", "0x9, sh4"]), "SH-4 EXEC header")
    segments = run(TARGET+"readelf", "-lW", exe)
    require("interpreter: /usr/lib/ldqnx.so.2]" in segments, "QNX dynamic loader")
    loads = [s.split() for s in segments.splitlines() if s.strip().startswith("LOAD ")]
    require(loads and int(loads[0][2], 16) == 0x8040000, "Unexpected image base")
    for row in loads:
        flags = "".join(row[6:-1])
        require("W" not in flags or "E" not in flags, "Writable code")
        require(int(row[-1],16)==4096, "Wrong page size")
    dyn = run(TARGET+"readelf", "-dW", exe)
    require(set(re.findall(r"Shared library: \[(.*?)\]", dyn))==set(imports), "QNX library set")
    require("(HASH)" in dyn and "(JMPREL)" in dyn and "RELA" in dyn and "NOW" in dyn and
            not any(x in dyn for x in ["TEXTREL","RUNPATH","RPATH","GLIBC"]), "Dynamic ABI")
    symbols = run(TARGET+"readelf", "--dyn-syms", "-W", exe)
    required = set(re.findall(r"\bUND +([\w.@]+)", symbols))
    wanted = {s+"@libsocket.so.2" if lib=="libsocket.so.2" else s
              for lib, names in imports.items() for s in names}
    require(required == wanted, "Unexpected imports: " + repr(required ^ wanted))
    reloc = run(TARGET+"readelf", "-rW", exe)
    require(set(re.findall(r"R_SH_\w+",reloc))=={"R_SH_JMP_SLOT"}, "Unexpected relocation")


def package(stock):
    parser = configparser.ConfigParser()
    parser.read(APP/"plugin.ini")
    version = parser["plugin"]["version"]
    check_version(version)
    cfg = configparser.ConfigParser()
    cfg.read(PROBE/"plugin.ini")
    require(dict(cfg["plugin"]) == {"id":"sport-mtp-test", "version":version, "type":"exec",
            "name":"Sport Display MTP Test", "exec":"mtp-test", "min_framework":"7",
            "autostart":"0", "menu":"VehicleInformation"}, "Probe must remain a separate manual exec")
    DIST.mkdir(exist_ok=True)
    filename = f"Sport-Display-{version}-mtp03-test.zip"
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        payload = {"mtp-test": build(tmp, version, stock), "plugin.ini": (PROBE/"plugin.ini").read_bytes(),
                   "NOTICE.md": (PROBE/"NOTICE.md").read_bytes(), "LICENSE.md": (ROOT/"LICENSE.md").read_bytes(),
                   "Sport-Data.txt": (ROOT/"licenses/Sport-Data.txt").read_bytes()}
        expected = {"plugins/sport-mtp-test/"+n: b for n,b in payload.items()}
        expected["MTP03.OK"] = MARKER
        with zipfile.ZipFile(tmp/filename,"w") as z:
            for path,data in sorted(expected.items()):
                info = zipfile.ZipInfo(path)
                info.create_system = 3
                info.external_attr = (0o100755 if path.endswith("/mtp-test") else 0o100644)<<16
                z.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED)
        require(files(tmp/filename) == expected, "Wrong installed files")
        archive = (tmp/filename).read_bytes()
        (DIST/filename).write_bytes(archive)
        print("SH-4 executable", len(payload["mtp-test"]), "bytes", digest(payload["mtp-test"]))
        print(digest(archive), filename)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cfw-usb", required=True, type=Path,
                        help="Original 0.12.7 USB ZIP for runtime API verification only")
    package(parser.parse_args().cfw_usb)
