"""Summarize one-hour changed-image benchmark traces. Standard library only."""
from pathlib import Path
import csv
import sys
import re

DURATION = 3_600_000
THEMES = {0: "Sport", 1: "Race", 2: "Segment", 3: "Stuttgart", 5: "Amber", 6: "M Track"}


def measure(folder, key):
    path = folder / f"hybrid-{key}.csv"
    checks = re.search(r"^reference,(\d+),\1,0,0,0$", path.with_suffix(".log").read_text(), re.M)
    if not checks:
        raise ValueError("No clean reference result for " + path.name)
    changes = instructions = expected = rendered = 0
    with path.open() as data:
        for row in csv.DictReader(data):
            start = int(row["start_ms"])
            if start != expected or start >= DURATION:
                raise ValueError("Broken clock in " + path.name)
            expected = start + int(row["period_ms"])
            renderer = int(row["sh4_job"])
            rendered += int(renderer > 0)
            instructions += renderer + 1.35 * sum(
                int(row[k]) for k in ("arm_app", "arm_lv", "arm_backend"))
            # Budget the modelled 0.5 ms job dispatch on the full core.
            if renderer and not int(row["app_render"]):
                instructions += .5 * 594000 * .90
            at = start + float(row["main_ms"])
            if int(row["flush"]) and at < DURATION:
                changes += 1
    if expected < DURATION or rendered != int(checks[1]):
        raise ValueError("Truncated trace " + path.name)
    return (THEMES[key], rendered, changes, f"{changes/3600:.2f}",
            f"{instructions*100/(594000*.90*DURATION):.2f}")


def main(folder):
    rows = [measure(folder, key) for key in THEMES]
    csvout = csv.writer(sys.stdout, lineterminator="\n")
    csvout.writerow(("theme", "frames_checked", "changed_images", "mean_fps", "modeled_cpu_pct"))
    csvout.writerows(rows)


if __name__ == "__main__":
    main(Path(sys.argv[1]))
