"""Run the stock USB decision and app menu against the actual RC ZIPs on a host."""
import argparse
import configparser
import os
from pathlib import Path
import subprocess
import tempfile

from package import verified_version, WORKER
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
    for f in ("catalog.c", "catalog.h", "plugin_ini.c", "plugin_ini.h"):
        (root / "runtime" / f).write_bytes(source("src/runtime/" + f))
    subprocess.run([os.getenv("CC", "cc"), "-std=gnu99", "-I.", "runtime/catalog.c",
                    "runtime/plugin_ini.c", Path(__file__).resolve().with_name("usb_menu.c"),
                    "-o", "menu"], cwd=root, check=True)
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
    require(verified_version(app) == version, "Wrong candidate")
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

            def active():
                return (target / "active").read_text().strip()

            def verify():
                require(active() == version, "Wrong active version")
                actual = {PREFIX + f.name: f.read_bytes() for f in (target / version).iterdir()}
                require(actual == app, "Wrong installed files")
                require(run("../menu") == "same", "Menu still offers this version")

            expected = "APP_INSTALLED"
            if old_zip:
                prior = files(old_zip)
                old = verified_version(prior)
                require(old not in (".", "..", version), "Use an earlier app version")
                copy_app(work / "prior", prior)
                run("/bin/sh", "disk/pkg.sh", "install", "prior", ID, old)
                require(active() == old and run("../menu") == "update", "Menu did not offer update")
                expected = "APP_KEPT" if old in ("0.2.2-rc.2", "0.2.2-rc.3") else "APP_UPDATED"
            else:
                require(run("../menu") == "new", "Fresh app missing")
            result = run("/bin/sh", "../update.sh")
            require(result.startswith(expected + " " + ID + " "), result)
            print(result)
            if expected == "APP_KEPT":
                require(active() == old and run("../menu") == "update", "Migration unavailable")
                run("/bin/sh", "disk/pkg.sh", "install", usb / PREFIX, ID, version)
                print("One-time menu update from the same combined USB", old, "->", version)
            verify()
            require(run("/bin/sh", "../update.sh").startswith("APP_SAME "), "Not idempotent")
            if old_zip:
                require(not (target / old).exists(), "Old version still present")

        # Policy only. No fabricated future installer or app binary.
        subprocess.run(["/bin/sh", "-c", policy +
                        '\nnewer 0.2.3 0.2.2 && newer 0.2.3 0.2.2.4 && newer 0.2.4 0.2.3 && newer 0.2.5 0.2.4 && newer 0.3.0 0.2.5 && newer 0.3.0 0.2.4 && newer 0.3.1 0.3.0 && ! newer 0.3.0 0.3.1 && ! newer 0.2.5 0.3.0 && '
                        '! newer 0.2.2 0.2.3 && ! newer 0.2.3 0.2.3'], cwd=root, check=True)
        print("Numeric progression, same version and downgrade checks passed")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("repo", type=Path, help="Stock CFW Git checkout containing v0.12.7")
    p.add_argument("stock", type=Path)
    p.add_argument("previous", type=Path, nargs="*", help="Previous app-only ZIPs")
    args = p.parse_args()
    main(args.repo, args.stock, args.previous)
