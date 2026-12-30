"""Test official pkg.sh file operations in an empty temporary directory."""
from pathlib import Path
import argparse
import configparser
import json
import re
import subprocess
import tempfile
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from build import DIST, ID, PREFIX, SDK, STOCK, digest, files, APP, require, CFW_VERSION, check_version

WORKER = "309ed2e1f2e480078547e61fef1480d2c09be84103c71ec318918ff8cfd0da32"


def verified_version(app):
    proof = json.loads(app[PREFIX + "receipt.json"])
    require(proof["id"] == ID and proof["sdk_sha256"] == SDK, "Wrong SDK or ID")
    require(set(proof["files"]) == {"plugin.ini", "app.so"}, "Incomplete SDK receipt")
    for name, sha in proof["files"].items():
        require(sha == digest(app[PREFIX + name]), "Wrong SDK receipt")
    cfg = configparser.ConfigParser()
    cfg.read_string(app[PREFIX + "plugin.ini"].decode())
    ver = cfg["plugin"]["version"]
    require(cfg["plugin"]["id"] == ID and re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", ver),
            "Invalid app ID or version")
    return ver


def main(stock, previous=None):
    require(digest(stock.read_bytes()) == STOCK, "Incorrect CFW archive")
    cfg = configparser.ConfigParser()
    cfg.read(APP / "plugin.ini")
    ver = cfg["plugin"]["version"]
    check_version(ver)
    base = "Sport-Display-" + ver
    app = files(DIST / (base + "-app.zip"))
    bundle = files(DIST / (base + f"-with-CFW-{CFW_VERSION}.zip"))
    framework = files(stock)
    require(bundle == {**framework, **app}, "Installer or payload changed")
    require(digest(framework["CFW/pkg.sh"]) == WORKER, "Incorrect worker")
    require(app[PREFIX + "plugin.ini"] == (APP / "plugin.ini").read_bytes(), "Wrong manifest")
    require(verified_version(app) == ver, "Wrong version")
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        disk = root / "disk"
        disk.mkdir()
        worker = disk / "pkg.sh"
        worker.write_bytes(framework["CFW/pkg.sh"])

        def run(*args):
            subprocess.run(["/bin/sh", worker, *args], cwd=root, check=True)
            status = (disk / "pkg.status").read_text().strip()
            require(status.startswith("ok "), status)
            print(status)

        folder = disk / "apps" / ID

        def install(payload=app, version=ver):
            usb = root / "usb" / version / PREFIX
            usb.mkdir(parents=True, exist_ok=True)
            for entry, data in payload.items():
                require(entry.startswith(PREFIX) and entry == PREFIX + Path(entry).name, entry)
                (usb / Path(entry).name).write_bytes(data)
            run("install", usb, ID, version)
            require((folder / "active").read_text().strip() == version, "Wrong active version")
            copied = {PREFIX + f.name: f.read_bytes() for f in (folder / version).iterdir()}
            require(copied == payload, "Installed files differ")
            require(not (disk / "removed" / ID).exists(), "Still marked removed")

        if previous:
            prior = files(previous)
            old = verified_version(prior)
            require(old != ver, "Previous app must have a different version")
            install(prior, old)
        install()
        if previous:
            require(not (folder / old).exists(), "Upgrade left previous folder behind")
            print(f"Verified package worker update from {old} to {ver}")
        run("remove", ID)
        require(not folder.exists() and (disk / "removed" / ID).exists(), "Remove failed")
        install()
        (folder / ver).rename(folder / "0.1.0")
        (folder / "active").write_text("0.1.0\n")
        install()
        require(not (folder / "0.1.0").exists(), "Upgrade left previous folder behind")
        print(len(framework), "unchanged CFW files and", len(app), "app files verified")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stock", type=Path, help=f"Original CFW {CFW_VERSION} USB ZIP")
    parser.add_argument("previous", type=Path, nargs="?", help="Earlier app-only ZIP to upgrade")
    args = parser.parse_args()
    main(args.stock, args.previous)
