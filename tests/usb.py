"""Run the stock USB decision and app menu against the release ZIPs on a host."""
import argparse
import configparser
import os
from pathlib import Path
import subprocess
import tempfile

from package import LINK, plugin_files, verified_version, verify_pair, WORKER
from build import APP, DIST, ID, PREFIX, CFW_VERSION, STOCK, check_version, digest, files, require

REV = "04f5e782d31370ae34793741cfe1baa986d2d863"


def prepare(root, repo):
    def source(path):
        return subprocess.check_output(["git", "-C", repo, "show", REV + ":" + path])

    # Only extract the two functions that decide app upgrades. Never run the
    # bootstrap, flash operations, backups or reboot on a host.
    src = source("packaging/installer/copie_scr.plain.sh").decode()
    policy = src[src.index("newer() {"):src.index("\nupdate_apps\n")]
    (root / "update.sh").write_text(
        'USB="$PWD/usb"; DIR="$PWD/disk"; ABI=7; CHANGED=0\nprog() { :; }\n'
        + policy + "\nupdate_apps\n")
    (root / "runtime").mkdir()
    for f in ("catalog.c", "catalog.h", "plugin_ini.c", "plugin_ini.h", "menu.c", "menu.h"):
        (root / "runtime" / f).write_bytes(source("src/runtime/" + f))
    menu = Path(__file__).resolve().parent / "companion/installer_menu.c"
    subprocess.run([os.getenv("CC", "cc"), "-std=gnu99", "-DCF_ROUTES", "-I.", "runtime/catalog.c",
                    "runtime/plugin_ini.c", "runtime/menu.c", menu, "-o", "menu"], cwd=root, check=True)
    return policy


def copy_app(dest, entries):
    dest.mkdir(parents=True, exist_ok=True)
    for name, data in entries.items():
        require(name == PREFIX + Path(name).name, "Unexpected app path")
        (dest / Path(name).name).write_bytes(data)


def main(repo, stock, previous):
    cfg = configparser.ConfigParser()
    cfg.read(APP / "plugin.ini")
    version = cfg["plugin"]["version"]
    check_version(version)
    for bad in ("0.2.2-rc.3", "0.2.2.4.1", "0.2.2.", "0.02.3", "0..3"):
        try:
            check_version(bad)
        except ValueError:
            continue
        raise AssertionError(bad)
    require(digest(stock.read_bytes()) == STOCK, "Unexpected CFW ZIP")
    base = "Sport-Display-" + version
    app = files(DIST / (base + "-app.zip"))
    bundle = files(DIST / (base + f"-with-CFW-{CFW_VERSION}.zip"))
    require(bundle == {**files(stock), **app}, "Changed bundle")
    verify_pair(app, version)
    worker = bundle["CFW/pkg.sh"]
    require(digest(worker) == WORKER, "Unexpected package worker")
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        policy = prepare(root, repo)
        for n, old_zip in enumerate([None, *previous]):
            work = root / str(n)
            disk = work / "disk"
            disk.mkdir(parents=True)
            (disk / "pkg.sh").write_bytes(worker)
            target = disk / "apps" / ID
            usb = work / "usb"
            for name, data in bundle.items():
                require(".." not in Path(name).parts and not Path(name).is_absolute(), name)
                (usb / name).parent.mkdir(parents=True, exist_ok=True)
                (usb / name).write_bytes(data)

            def run(*cmd):
                return subprocess.check_output(cmd, cwd=work, text=True).strip()

            def verify():
                run("../menu", version, version)
                for pid in (ID, LINK):
                    folder = disk / "apps" / pid
                    require((folder / "active").read_text().strip() == version, "Wrong active version")
                    actual = {f"plugins/{pid}/" + f.name: f.read_bytes() for f in (folder / version).iterdir()}
                    require(actual == plugin_files(app, pid), "Wrong installed files " + pid)

            def update(display, link):
                result = run("/bin/sh", "../update.sh")
                require(sorted(" ".join(line.split()[:2]) for line in result.splitlines()) ==
                        sorted([f"APP_{display} {ID}", f"APP_{link} {LINK}"]), result)
                return result

            expected, old = "INSTALLED", ""
            if old_zip:
                prior = files(old_zip)
                old = verified_version(prior)
                require(old not in (".", "..", version), "Use an earlier app version")
                copy_app(work / "prior", prior)
                run("/bin/sh", "disk/pkg.sh", "install", "prior", ID, old)
                expected = "KEPT" if old in ("0.2.2-rc.2", "0.2.2-rc.3") else "UPDATED"
            run("../menu", old, "")
            print(update(expected, "INSTALLED"))
            if expected == "KEPT":
                run("../menu", old, version)
                run("/bin/sh", "disk/pkg.sh", "install", usb / PREFIX, ID, version)
                print("One-time menu update from the same combined USB", old, "->", version)
            verify()
            update("SAME", "SAME")
            if old_zip:
                require(not (target / old).exists(), "Old version still present")

        # Policy only. No fabricated future installer or app binary.
        versions = ["0.2.2", "0.2.2.4", "0.2.3", "0.2.4", "0.2.5", "0.3.0", "0.3.1", "0.3.2"]
        comparisons = []
        for i, new in enumerate(versions):
            comparisons.append(f"! newer {new} {new}")
            for old in versions[:i]:
                comparisons += [f"newer {new} {old}", f"! newer {old} {new}"]
        subprocess.run(["/bin/sh", "-c", policy + "\n" + " && ".join(comparisons)],
                       cwd=root, check=True)
        print("Numeric progression, same version and downgrade checks passed")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("repo", type=Path, help="Stock CFW Git checkout containing v0.12.7")
    p.add_argument("stock", type=Path)
    p.add_argument("previous", type=Path, nargs="*", help="Previous app-only ZIPs")
    args = p.parse_args()
    main(args.repo, args.stock, args.previous)
