"""List the exact rendering assets shipped in the isolated app."""
from pathlib import Path
import csv
import hashlib
import sys

assets = Path(__file__).resolve().parents[1] / "app/assets"
out = csv.writer(sys.stdout, lineterminator="\n")
out.writerow(["file", "bytes", "sha256", "origin"])
for path in sorted(assets.iterdir()):
    if path.name.startswith("."):
        continue
    group = ("project cache" if path.name == "rails.bin" else
             "custom design" if path.name.startswith(("BracketNum-", "DialScript-")) else "SIL OFL 1.1")
    out.writerow((path.name, path.stat().st_size, hashlib.sha256(path.read_bytes()).hexdigest(), group))
