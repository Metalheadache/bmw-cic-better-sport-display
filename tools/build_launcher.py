"""Build the small stock CFW native launcher for the separate Sport Link process."""
import configparser
import io
import os
from pathlib import Path
import re
import tempfile

from build import ROOT, STOCK, check_version, digest, files, require
from build_probe import TARGET, run

SOURCE = ROOT / "companion"
MODULE_SHA = "38fbe5ffc73b854a85e2b68f94a3b84143345f2cbdae7dc2887310bd3eff30ae"
RUNTIME_SHA = "7c1a8d0db2997d6feb90a414f12aa7d90cc25b531d16941c9205369fbf5cb845"
IMPORTS = {"pthread_create", "pthread_detach", "snprintf", "strcmp",
           "waitpid", "__get_errno_ptr", "usleep", "kill", "getpid"}


def imports(path):
    syms = run(TARGET + "readelf", "--dyn-syms", "-W", path)
    return set(re.findall(r"\bGLOBAL +DEFAULT +UND +(\S+)", syms))


def audit(image):
    readelf = TARGET + "readelf"
    header = run(readelf, "-hW", image)
    require(all(v in header for v in ("ELF32", "little endian", "DYN (Shared object file)",
                                     "SuperH SH", "0x9, sh4")), "Wrong native launcher ABI")
    program = run(readelf, "-lW", image)
    require("INTERP" not in program and "RWE" not in program and "GNU_STACK" in program,
            "Unexpected native launcher program headers")
    dyn = run(readelf, "-dW", image)
    require(re.findall(r"Shared library: \[(.+?)\]", dyn) == ["libc.so.2"] and
            "(HASH)" in dyn and "TEXTREL" not in dyn, "Unexpected launcher dependencies")
    require(imports(image) == IMPORTS, "Unexpected launcher imports")
    syms = run(readelf, "--dyn-syms", "-W", image)
    exports = re.findall(r"\bFUNC +GLOBAL +DEFAULT +\d+ +(\S+)", syms)
    require(exports == ["cicfw_module_query"], "Unexpected launcher exports")
    reloc = run(readelf, "-rW", image)
    require(set(re.findall(r"R_SH_\w+", reloc)) == {"R_SH_JMP_SLOT", "R_SH_RELATIVE"},
            "Unexpected launcher relocations")


def build(folder, stock, sdk=None):
    """Return only the audited plugin bytes. No link-time libc code ships."""
    sdk = Path(sdk or os.environ["SDK"])
    require(digest((sdk / "include/cicfw/module.h").read_bytes()) == MODULE_SHA,
            "Expected the pinned stock CFW module interface")
    manifest = configparser.ConfigParser()
    manifest.read(SOURCE / "plugin.ini")
    version = manifest["plugin"]["version"]
    check_version(version)
    require(dict(manifest["plugin"]) == dict(
        id="sport-link", name="Sport Link", version=version, type="native", lib="link.so",
        min_framework="7", autostart="1", menu="Settings"), "Unexpected launcher manifest")
    stock_data = Path(stock).read_bytes()
    require(digest(stock_data) == STOCK, "Expected the unmodified CFW 0.12.7 USB archive")
    base = files(io.BytesIO(stock_data))
    require(digest(base["CFW/runtime.so"]) == RUNTIME_SHA, "Unverified QNX process ABI")
    cc = os.environ.get("SH_CC", "sh4-linux-gnu-gcc")
    require(run(cc, "-dumpfullversion").strip() == "14.2.0", "Use SH GCC 14.2.0")
    require("shlelf_nto" in run(TARGET + "ld", "-V").split() and
            "2.43.1" in run(TARGET + "as", "--version").splitlines()[0], "Use NTO binutils 2.43.1")
    with tempfile.TemporaryDirectory(dir=folder) as tmp:
        tmp = Path(tmp)
        for name in ("runtime.so", "cicfw-app"):
            (tmp / name).write_bytes(base["CFW/" + name])
        require(IMPORTS - {"getpid"} <= imports(tmp / "runtime.so") and
                "getpid" in imports(tmp / "cicfw-app"), "Missing launcher API in stock binaries")
        opts = [TARGET + "ld", "-EL", "-m", "shlelf_nto", "--hash-style=sysv",
                "-shared", "-z", "max-page-size=4096", "-z", "noexecstack", "-z", "defs", "-z", "now"]
        asm = [TARGET + "as", "-little", "--isa=sh4"]
        table = ".text\n.align 2\n" + "".join(
            f".global {s}\n.type {s},@function\n{s}:\n rts\n nop\n" for s in sorted(IMPORTS))
        (tmp / "symbols.s").write_text(table)
        run(*asm, "-o", tmp / "symbols.o", tmp / "symbols.s")
        run(*opts, "-soname", "libc.so.2", "-o", tmp / "libc.so.2", tmp / "symbols.o")
        run(cc, "-m4", "-ml", "-std=gnu11", "-O2", "-ffreestanding", "-nostdinc", "-fPIC",
            "-fvisibility=hidden", "-fno-builtin", "-fno-stack-protector", "-fno-unwind-tables",
            "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
            "-I", sdk / "include", "-isystem", run(cc, "-print-file-name=include").strip(),
            '-DLINK_VERSION="' + version + '"', "-S", SOURCE / "launcher.c", "-o", tmp / "launcher.s")
        run(*asm, "-o", tmp / "launcher.o", tmp / "launcher.s")
        image = tmp / "link.so"
        run(*opts, "-soname", image.name, "-o", image, tmp / "launcher.o", tmp / "libc.so.2")
        run(TARGET + "strip", "--strip-unneeded", image)
        audit(image)
        return image.read_bytes()
