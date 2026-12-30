"""Export only numeric benchmark traces, reference counts and notices."""
from pathlib import Path
import re
import configparser
import sys
import zipfile
import measure

root = Path(__file__).resolve().parents[1]
source = Path(sys.argv[1])
cfg = configparser.ConfigParser()
cfg.read(root / "app/plugin.ini")
version = cfg["plugin"]["version"]
out = root / "dist" / f"Sport-Display-{version}-traces.zip"
out.parent.mkdir(exist_ok=True)
with zipfile.ZipFile(out, "w") as archive:
    def add(name, data):
        info = zipfile.ZipInfo("traces/" + name)
        info.create_system = 3
        info.external_attr = 0o100644 << 16
        archive.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED)
    for mode in ("standard", "turbo"):
        for i in measure.THEMES:
            path = source / mode / f"hybrid-{i}.csv"
            header, data = path.read_bytes().split(b"\n", 1)
            if (not re.fullmatch(rb"[a-z0-9_,]+", header) or
                    not re.fullmatch(rb"[0-9.,\n-]+", data)):
                raise ValueError("Unexpected trace content")
            add(mode + "/" + path.name, header + b"\n" + data)
            checks = re.findall(r"^reference,\d+,\d+,0,0,0$", path.with_suffix(".log").read_text(), re.M)
            if len(checks) != 1 or checks[0].split(",")[1] != checks[0].split(",")[2]:
                raise ValueError("Unexpected reference log")
            add(mode + "/" + path.stem + ".log", checks[0] + "\n")
    for path in [root / "LICENSE.md", root / "NOTICE.md", root / "docs/performance.csv",
                 root / "docs/performance-turbo.csv", root / "docs/performance.md",
                 root / "tools/measure.py", *sorted((root / "licenses").iterdir())]:
        if path.is_file() and not path.name.startswith("."):
            add(str(path.relative_to(root)), path.read_bytes())
print(out.name)
