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
from build import ROOT, DIST, ID, PREFIX, SDK, STOCK, digest, files, APP, require, CFW_VERSION, check_version

WORKER = "309ed2e1f2e480078547e61fef1480d2c09be84103c71ec318918ff8cfd0da32"
LINK = "sport-link"
SIBLING = f"plugins/{LINK}/"
LINK_NOTICES = ("NOTICE.md", "LICENSE.md", "CFW-NOTICE.txt", "Sport-Data.txt", "Live-Monitor-NOTICE.txt")


def plugin_files(payload, pid):
    prefix = f"plugins/{pid}/"
    result = {k: v for k, v in payload.items() if k.startswith(prefix)}
    require(result and all(k == prefix + Path(k).name and Path(k).name != ".." for k in result),
            "Unexpected layout for " + pid)
    return result


def verify_pair(app, version):
    display, link = plugin_files(app, ID), plugin_files(app, LINK)
    require(len(display) + len(link) == len(app), "Unexpected USB file")
    require(verified_version(app) == version, "Wrong version")
    require(display[PREFIX + "plugin.ini"] == (APP / "plugin.ini").read_bytes(), "Wrong display manifest")
    require(set(link) == {SIBLING + name for name in ("plugin.ini", "link.so", LINK, *LINK_NOTICES)}
            and all(link.values()), "Incomplete or unexpected companion payload")
    require(link[SIBLING + "plugin.ini"] == (ROOT / "companion/plugin.ini").read_bytes(),
            "Wrong companion manifest")
    cfg = configparser.ConfigParser()
    cfg.read_string(link[SIBLING + "plugin.ini"].decode())
    require(dict(cfg["plugin"]) == dict(id=LINK, name="Sport Link", version=version, menu="Settings",
            type="native", lib="link.so", autostart="1", min_framework="7"), "Wrong companion settings")
    for name in LINK_NOTICES:
        require(link[SIBLING + name] == display[PREFIX + name], "License mismatch " + name)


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
    require(not framework.keys() & app.keys() and bundle == {**framework, **app}, "Installer or payload changed")
    require(digest(framework["CFW/pkg.sh"]) == WORKER, "Incorrect worker")
    verify_pair(app, ver)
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

        def install(pid, payload=app, version=ver):
            folder = disk / "apps" / pid
            prefix = f"plugins/{pid}/"
            usb = root / "usb" / version / prefix
            usb.mkdir(parents=True, exist_ok=True)
            contents = plugin_files(payload, pid)
            for entry, data in contents.items():
                (usb / Path(entry).name).write_bytes(data)
            run("install", usb, pid, version)
            require((folder / "active").read_text().strip() == version, "Wrong active version")
            copied = {prefix + f.name: f.read_bytes() for f in (folder / version).iterdir()}
            require(copied == contents, "Installed files differ")
            require(not (disk / "removed" / pid).exists(), "Still marked removed")

        if previous:
            prior = files(previous)
            old = verified_version(prior)
            require(old != ver, "Previous app must have a different version")
            install(ID, prior, old)
        for pid in (ID, LINK):
            folder = disk / "apps" / pid
            install(pid)
            if previous and pid == ID:
                require(not (folder / old).exists(), "Upgrade left previous folder behind")
                print(f"Verified package worker update from {old} to {ver}")
            run("remove", pid)
            require(not folder.exists() and (disk / "removed" / pid).exists(), "Remove failed")
            install(pid)
            (folder / ver).rename(folder / "0.1.0")
            (folder / "active").write_text("0.1.0\n")
            install(pid)
            require(not (folder / "0.1.0").exists(), "Upgrade left previous folder behind")
        print(len(framework), "unchanged CFW files and", len(app), "app files verified")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stock", type=Path, help=f"Original CFW {CFW_VERSION} USB ZIP")
    parser.add_argument("previous", type=Path, nargs="?", help="Earlier app-only ZIP to upgrade")
    args = parser.parse_args()
    main(args.stock, args.previous)
