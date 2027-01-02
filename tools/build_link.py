"""Cross-build Sport Link. The only dynamic dependencies are QNX libc and libm."""
import configparser
import os
import re
from build import ROOT, APP, files, require
from build_launcher import build as launcher, imports
from build_probe import TARGET, run, verify

SOURCE = ROOT/"companion"
IMPORTS = {
    "libc.so.2": ("_init_libc exit MsgSend_r TimerTimeout _exit atoi clock_gettime close open "
                  "read lseek isxdigit kill memcmp memcpy memset name_close name_open pthread_create "
                  "snprintf sscanf strcmp strcpy strcspn strlen strncmp strtoul unlink usleep vsnprintf write").split(),
    "libm.so.2": ["floor", "pow"],
}


def build(folder, stock, sdk, version):
    manifest=configparser.ConfigParser()
    manifest.read(SOURCE/"plugin.ini")
    require(manifest["plugin"]["version"]==version, "Mismatched Sport Link version")
    module=launcher(folder,stock,sdk)
    # Require evidence for every import in the pinned host runtime or SDK.
    # Four Neutrino IPC calls follow the Sport Data QNX channel implementation.
    known=set((sdk/"lib/app/symbols.txt").read_text().splitlines())
    reference=folder/"cicfw-app"
    reference.write_bytes(files(stock)["CFW/cicfw-app"])
    known.update(imports(reference))
    native={"MsgSend_r","TimerTimeout","name_open","name_close"}
    missing=set().union(*IMPORTS.values())-known-native
    require(not missing,"Unverified helper import(s): "+repr(missing))
    cc=os.environ.get("SH_CC","sh4-linux-gnu-gcc")
    linker=[TARGET+"ld", "-EL", "-m", "shlelf_nto", "--hash-style=sysv",
            "-z", "max-page-size=4096", "-z", "noexecstack", "-z", "defs", "-z", "now"]

    def assemble(stem, code):
        out=folder/(stem+".o")
        run(TARGET+"as", "-little", "--isa=sh4", "-o", out, code)
        return out

    objects=[assemble("start",ROOT/"probe/start.S")]
    sources=[SOURCE/"link.c", SOURCE/"transport.c", APP/"src/telemetry.c", *sorted((APP/"live").glob("*.c"))]
    for src in sources:
        asm=folder/(src.stem+".s")
        run(cc, "-m4", "-ml", "-std=gnu99", "-Os", "-ffreestanding", "-fno-builtin",
            "-fno-pic", "-fno-pie", "-fno-stack-protector", "-fno-unwind-tables",
            "-fno-asynchronous-unwind-tables", "-nostdinc", "-Wall", "-Wextra", "-Werror",
            "-isystem", sdk/"include-app/libc", "-isystem", run(cc, "-print-file-name=include").strip(),
            "-I", sdk/"include", "-I", APP, "-DLV_CONF_INCLUDE_SIMPLE", "-DSPORT_LINK_HELPER",
            "-S", src, "-o", asm)
        objects.append(assemble(src.stem,asm))
    # Resolve just compiler arithmetic helpers before linking the QNX stubs.
    libgcc=run(cc,"-m4","-ml","-print-libgcc-file-name").strip()
    compiled=folder/"combined.o"
    run(TARGET+"ld","-EL","-m","shlelf_nto","-r","-z","noexecstack","-o",compiled,*objects,libgcc)
    arithmetic=set(re.findall(r"\b[Tt] (__\w+)",run(TARGET+"nm",compiled)))
    require(arithmetic=={"__ashldi3","__lshrdi3","__udivsi3_i4i","__unorddf2","__sdivsi3_i4i","__unpack_d"},
            "Unexpected compiler runtime: "+repr(arithmetic))
    objects=[compiled]
    for lib, symbols in IMPORTS.items():
        code=folder/(lib+".s")
        code.write_text(".text\n.align 2\n"+"".join(
            f".global {s}\n.type {s},@function\n{s}:\n rts\n nop\n" for s in symbols))
        run(*linker, "-shared", "-soname", lib, "-o", folder/lib, assemble(lib, code))
        objects.append(folder/lib)
    exe=folder/"sport-link"
    run(*linker, "-dynamic-linker", "/usr/lib/ldqnx.so.2", "-e", "_start", "-o", exe, *objects)
    run(TARGET+"strip", "--strip-unneeded", exe)
    verify(exe, IMPORTS)
    data={"link.so":module,"sport-link":exe.read_bytes(),"plugin.ini":(SOURCE/"plugin.ini").read_bytes()}
    for path in [ROOT/"LICENSE.md", ROOT/"NOTICE.md", ROOT/"licenses/CFW-NOTICE.txt",
                 ROOT/"licenses/Live-Monitor-NOTICE.txt", ROOT/"licenses/Sport-Data.txt"]:
        data[path.name]=path.read_bytes()
    return {"plugins/sport-link/"+name:body for name,body in data.items()}
