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
assert f'#define SPORT_DISPLAY_VERSION "{version}"' in (root / 'app/status_view.h').read_text()
for page in [*root.glob("*.md"), *root.glob("docs/*.md")]:
    for href in re.findall(r"\]\(([^)]+)\)", page.read_text()):
        if href.startswith(("http://", "https://", "#")):
            continue
        assert (page.parent / href.split("#")[0]).is_file(), (page, href)
expected = (root / "docs/assets.csv").read_text()
actual = subprocess.check_output([sys.executable, root / "tools/assets.py"], text=True)
assert actual == expected, "Stale asset inventory"


def results(path):
    rows = list(csv.DictReader((root / path).open()))
    assert len(rows) == 6
    assert set(rows[0]) == {"theme", "frames_checked", "changed_images", "mean_fps", "modeled_cpu_pct"}
    for r in rows:
        assert f"{int(r['changed_images'])/3600:.2f}" == r["mean_fps"]
        assert 0 < float(r["modeled_cpu_pct"]) <= 100
    return rows


def summary(r):
    fps = float(r["mean_fps"])
    if r["theme"] == "Segment" and round(fps, 1) == 30:
        return "≈30.00"
    return f"{fps:.1f}"


standard = results("docs/performance.csv")
turbo = results("docs/performance-turbo.csv")
total = sum(int(r['frames_checked']) for r in standard + turbo)
for name in ["README.md", "README.zh-CN.md", "docs/performance.md"]:
    text = (root / name).read_text()
    if name.startswith("docs/"):
        assert f"All {total:,} reference comparisons passed." in text
    for s, t in zip(standard, turbo, strict=True):
        assert s["theme"] == t["theme"]
        if name.startswith("docs/"):
            line = (f"| {s['theme']} | {s['mean_fps']} | {t['mean_fps']} | "
                    f"{s['modeled_cpu_pct']}% | {t['modeled_cpu_pct']}% |")
        else:
            line = f"| {s['theme']} | {summary(s)} | {summary(t)} |"
        assert line in text.splitlines(), (name, line)
    if name.startswith("README"):
        assert 'docs/diagnostics.md' in text and ('tilt right' in text or '向右推' in text)
        assert all(s in text for s in ("0.2.2-rc.2", "0.2.2-rc.3", f"Update to {version}",
                                       "CFWINSTALL.TXT", "APP_KEPT sport-display"))
        assert text.count("](docs/images/") == 6
        assert f"Sport-Display-{version}-app.zip" in text
        assert f"Sport-Display-{version}-with-CFW-{CFW_VERSION}.zip" in text
print("Documentation, version labels, images, assets and performance rows passed")
