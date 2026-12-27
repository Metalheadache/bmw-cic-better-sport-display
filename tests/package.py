"""Test official pkg.sh file operations in an empty temporary directory."""
from pathlib import Path
import configparser
import json
import subprocess
import tempfile
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from build import DIST, ID, PREFIX, STOCK, digest, files, APP, require

WORKER = "60275995adf344da8d60be5895858f1d72b9f4ae35b5a5da7f33835a5bb1a3eb"


def main(stock):
    require(digest(stock.read_bytes()) == STOCK, "Incorrect CFW archive")
    cfg = configparser.ConfigParser()
    cfg.read(APP / "plugin.ini")
    ver = cfg["plugin"]["version"]
    base = "Sport-Display-" + ver
    app = files(DIST / (base + "-app.zip"))
    bundle = files(DIST / (base + "-with-CFW-0.12.0.zip"))
    framework = files(stock)
    require(bundle == {**framework, **app}, "Installer or payload changed")
    require(digest(framework["CFW/pkg.sh"]) == WORKER, "Incorrect worker")
    proof = json.loads(app[PREFIX + "receipt.json"])
    for name, sha in proof["files"].items():
        require(sha == digest(app[PREFIX + name]), "Wrong SDK receipt")
    require(app[PREFIX + "plugin.ini"] == (APP / "plugin.ini").read_bytes(), "Wrong manifest")
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        disk = root / "disk"
        disk.mkdir()
        worker = disk / "pkg.sh"
        worker.write_bytes(framework["CFW/pkg.sh"])
        usb = root / "usb" / PREFIX
        usb.mkdir(parents=True)
        for entry, data in app.items():
            require(entry.startswith(PREFIX) and entry == PREFIX + Path(entry).name, entry)
            (usb / Path(entry).name).write_bytes(data)

        def run(*args):
            subprocess.run(["/bin/sh", worker, *args], cwd=root, check=True)
            status = (disk / "pkg.status").read_text().strip()
            require(status.startswith("ok "), status)
            print(status)

        folder = disk / "apps" / ID
        def install():
            run("install", usb, ID, ver)
            require((folder / "active").read_text().strip() == ver, "Wrong active version")
            copied = {PREFIX + f.name: f.read_bytes() for f in (folder / ver).iterdir()}
            require(copied == app, "Installed files differ")
            require(not (disk / "removed" / ID).exists(), "Still marked removed")

        install()
        run("remove", ID)
        require(not folder.exists() and (disk / "removed" / ID).exists(), "Remove failed")
        install()
        (folder / ver).rename(folder / "0.1.0")
        (folder / "active").write_text("0.1.0\n")
        install()
        require(not (folder / "0.1.0").exists(), "Upgrade left previous folder behind")
        print(len(framework), "unchanged CFW files and", len(app), "app files verified")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
