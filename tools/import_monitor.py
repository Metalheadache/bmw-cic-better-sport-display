"""Stage and test the decoder from a pinned Live Monitor checkout."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
from coverage_table import render

VERSION = "0.9.7"
PIN = "7dffd43ae2063d2e068143fa66140e3bbbebd8d2"
ROOT = Path(__file__).resolve().parents[1]
CREDIT = "/* Adapted from josemalm32/cic-live-monitor, see licenses/Live-Monitor-NOTICE.txt. */\n"


def stage(bundle, check):
    """Reject incompatible headers, profiles and definitions before updating any file."""
    with tempfile.TemporaryDirectory(dir=ROOT) as folder:
        tmp = Path(folder)
        for name, text in bundle.items():
            path = tmp / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        exe = tmp / "profile_import"
        live = tmp / "app/live"
        subprocess.run([os.environ.get("HOST_CC", "cc"), "-std=gnu99", "-iquote", tmp / "app",
                        ROOT / "tests/profile_import.c", live / "profile.c", live / "definitions.c",
                        live / "jobs.c", "-lm", "-o", exe], check=True)
        subprocess.run([exe], check=True, cwd=tmp)
        changes = [name for name in bundle if not (ROOT / name).is_file()
                   or (ROOT / name).read_bytes() != (tmp / name).read_bytes()]
        if check and changes:
            raise SystemExit("Stale Live Monitor files: " + ", ".join(changes))
        for name in changes:
            (tmp / name).replace(ROOT / name)


def main(source, check=False):
    def git(*args):
        return subprocess.check_output(["git", "-C", source, *args])
    if git("rev-parse", "HEAD").decode().strip() != PIN:
        raise SystemExit(f"Expected Live Monitor v{VERSION} at {PIN}")

    def read(name):
        return git("show", PIN + ":" + name).decode()

    def extract(name, start, end):
        text = read("src/" + name)
        i = text.index(start)
        return text[i:text.index(end, i)]

    files = {name: read("include/" + name) for name in ("n57/diag.h", "n57/core.h")}
    if f'#define N57_VERSION "{VERSION}"' not in files["n57/core.h"].splitlines():
        raise ValueError("The header version does not match the selected Live Monitor release")
    if read("LICENSE.md") != (ROOT / "LICENSE.md").read_text():
        raise ValueError("Review changed upstream license before importing")
    # The upstream unsigned 'seen' loses signal bits 32 and above, including battery.
    parser = read("src/profile.c")
    seen = "unsigned fields=0,seen=0;"
    if parser.count(seen) != 1:
        raise ValueError("Review the profile signal mask before updating the parser")
    files["profile.c"] = CREDIT + parser.replace(seen, "unsigned fields=0;N57Mask seen=0;")
    files["profiles/ef.inc"] = read("profiles/ef.inc")
    engine = extract("engine.h", "typedef struct", "static void engine_ident_profile")
    marker = " if(best || !kwp)return best;"
    if engine.count(marker) != 1:
        raise ValueError("Review the KWP revision guard before updating the engine lookup")
    engine = engine.replace(marker, marker + "\n if(diag==0xffffu)return NULL; /* No fallback for an unset index. */")
    files["engine.h"] = CREDIT + engine.replace("../profiles/", "profiles/") + """/* Classify the result returned by engine_lookup for this reply. */
static inline int engine_used_fallback(const EngineDef *e,const N57Response *r)
{
 return e && e->kwp && r->size>=14 && r->bytes[0]==0x5a && r->bytes[1]==0x80 &&
        e->diag<r->bytes[10]*256u+r->bytes[11];
}
"""
    header = CREDIT + '#include "n57/diag.h"\n'
    files["definitions.c"] = header + extract("core.c", "const N57Definition n57_definition", "\n};") + "\n};\n"
    files["jobs.c"] = header + "#include <string.h>\n" + extract(
        "transport.c", "/* Reply size used by a direct read", "enum {ALONE,").rstrip() + "\n"
    # The legacy text speed decoder is maintained separately from engine profiles.
    bundle = {"app/live/" + name: text for name, text in files.items()}
    bundle["docs/profiles.md"] = render(read, files["profiles/ef.inc"], VERSION, PIN)
    bundle["licenses/Live-Monitor-NOTICE.txt"] = read("NOTICE.md")
    stage(bundle, check)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path)
    cli.add_argument("--check", action="store_true", help="validate without replacing files")
    args = cli.parse_args()
    main(args.source, args.check)
