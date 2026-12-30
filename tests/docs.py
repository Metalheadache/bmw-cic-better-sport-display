"""Check local links, translations, asset inventory and published performance rows."""
from pathlib import Path
import csv
import re
import sys
import subprocess
import configparser

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
from build import CFW_VERSION
cfg = configparser.ConfigParser()
cfg.read(root / "app/plugin.ini")
version = cfg["plugin"]["version"]
for page in [*root.glob("*.md"), *root.glob("docs/*.md")]:
    for href in re.findall(r"\]\(([^)]+)\)", page.read_text()):
        if href.startswith(("http://", "https://", "#")):
            continue
        assert (page.parent / href.split("#")[0]).is_file(), (page, href)
expected = (root / "docs/assets.csv").read_text()
actual = subprocess.check_output([sys.executable, root / "tools/assets.py"], text=True)
assert actual == expected, "Stale asset inventory"
rows = list(csv.DictReader((root / "docs/performance.csv").open()))
assert len(rows) == 6
assert set(rows[0]) == {"theme", "frames_checked", "changed_images", "mean_fps", "modeled_cpu_pct"}
for r in rows:
    assert f"{int(r['changed_images'])/3600:.2f}" == r["mean_fps"]
total = sum(int(r['frames_checked']) for r in rows)
for name in ["README.md", "README.zh-CN.md", "docs/performance.md"]:
    text = (root / name).read_text()
    if name.startswith("docs/"):
        assert f"All {total:,} reference comparisons passed." in text
    for r in rows:
        fps, cpu = float(r["mean_fps"]), float(r["modeled_cpu_pct"])
        line = f"| {r['theme']} | {fps:.1f} |"
        if name.startswith("docs/"):
            line += f" {cpu:.1f}% |"
        elif line not in text.splitlines():
            # A whole-FPS estimate must be marked approximate and still
            # match the one-decimal summary in the performance notes.
            assert round(fps, 1).is_integer()
            line = f"| {r['theme']} | ≈{round(fps, 1):.2f} |"
        assert line in text.splitlines(), (name, line)
    if name.startswith("README"):
        assert all(s in text for s in ("0.2.2-rc.2", "0.2.2-rc.3", f"Update to {version}",
                                       "CFWINSTALL.TXT", "APP_KEPT sport-display"))
        assert text.count("](docs/images/") == 6
        assert f"Sport-Display-{version}-app.zip" in text
        assert f"Sport-Display-{version}-with-CFW-{CFW_VERSION}.zip" in text
print("Documentation, version labels, images, assets and performance rows passed")
