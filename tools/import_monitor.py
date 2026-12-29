"""Refresh the vendored decoder from a clean, pinned Live Monitor checkout."""
from pathlib import Path
import subprocess
import sys
from coverage_table import render

PIN = "4a17b4ca6ef362873eacf34f42a8b29d29266153"
ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "app/live"
CREDIT = "/* Adapted from josemalm32/cic-live-monitor, see licenses/Live-Monitor-NOTICE.txt. */\n"


def main(source):
    def git(*args):
        return subprocess.check_output(["git", "-C", source, *args])
    if git("rev-parse", "HEAD").decode().strip() != PIN:
        raise SystemExit("Expected Live Monitor v0.9.1 at " + PIN)

    def read(name):
        return git("show", PIN + ":" + name).decode()

    def extract(name, start, end):
        text = read("src/" + name)
        i = text.index(start)
        return text[i:text.index(end, i)]

    files = {name: read("include/" + name) for name in ("n57/diag.h", "n57/core.h")}
    files["profile.c"] = read("src/profile.c")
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
    files["speed.c"] = CREDIT + "#include <stdio.h>\n" + extract(
        "place.c", "/* The text of a string Parcel", "static int whole") + extract(
        "place.c", "int n57_place_speed", "int n57_place_read")
    table = render(read, files["profiles/ef.inc"])
    (ROOT / "docs/profiles.md").write_text(table)
    for name, text in files.items():
        (OUT / name).write_text(text)
    (ROOT / "licenses/Live-Monitor-NOTICE.txt").write_text(read("NOTICE.md"))
    (ROOT / "LICENSE.md").write_text(read("LICENSE.md"))


if __name__ == "__main__":
    main(Path(sys.argv[1]))
