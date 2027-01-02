"""Build the isolated app, native companion and both USB packages for stock CFW."""
import argparse
import configparser
import hashlib
import json
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / "dist"
APP = ROOT / "app"
ID = "sport-display"
PREFIX = "plugins/" + ID + "/"
CFW_VERSION = "0.12.7"
STOCK = "f47acebdc650696625840eb4415bd11babdd7d5913d4af4a567973598904fdfd"
SDK = "ad8f1209a5cfe3859593792a2f3c6886d61c51b247ee7cfbf63e4332d1c86364"


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def check_version(version):
    # CFW's automatic installer compares up to four integers. Its menu
    # accepts other strings, but one such string breaks the next USB update.
    fields = version.split(".")
    require(len(version) <= 15 and len(fields) in (3, 4) and
            all(re.fullmatch(r"0|[1-9][0-9]{0,8}", field) for field in fields),
            "Use three or four numeric fields in plugin.ini. Put RC labels on GitHub only.")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def files(path):
    with zipfile.ZipFile(path) as archive:
        require(not archive.testzip(), "ZIP CRC error")
        require(len(set(archive.namelist())) == len(archive.namelist()), "Duplicate entry")
        return {name: archive.read(name) for name in archive.namelist()}


def stage(project):
    shutil.copytree(APP, project, ignore=shutil.ignore_patterns(".DS_Store", "build", "dist", ".*"))
    assets = project / "assets"
    for name in ("LICENSE.md", "NOTICE.md"):
        shutil.copyfile(ROOT / name, assets / name)
    for notice in (ROOT / "licenses").glob("*.txt"):
        shutil.copyfile(notice, assets / notice.name)
    shutil.copyfile(ROOT / "licenses/FTL.TXT", assets / "FTL.TXT")
    for path in assets.iterdir():
        require(path.suffix.lower() in {".txt", ".md", ".ttf", ".bin"}, path.name)
        require(path.suffix != ".bin" or path.name == "rails.bin", path.name)


def verify(path, project):
    entries = files(path)
    proof = json.loads(entries[PREFIX + "receipt.json"])
    require(proof["id"] == ID and proof["sdk_sha256"] == SDK, "Wrong SDK or ID")
    expected = {"plugin.ini": project / "plugin.ini", "app.so": project / "build/sh4/app.so"}
    require(set(proof["files"]) == set(expected), "Incomplete SDK receipt")
    expected.update({p.name: p for p in (project / "assets").iterdir()})
    require(set(entries) == {PREFIX + name for name in [*expected, "receipt.json"]}, "USB layout")
    for name, file in expected.items():
        data = entries[PREFIX + name]
        require(data == file.read_bytes(), "Content mismatch " + name)
        if name in proof["files"]:
            require(digest(data) == proof["files"][name], "Receipt mismatch " + name)
    return entries


def assemble(stock, app, path):
    require(digest(stock.read_bytes()) == STOCK, f"Expected original CFW-{CFW_VERSION}-usb.zip")
    framework = files(stock)
    require(not framework.keys() & app.keys(), "Overlapping paths")
    # Preserve every original framework entry, including its file attributes.
    shutil.copyfile(stock, path)
    append(path, app)
    require(files(path) == {**framework, **app}, "Merged ZIP verification failed")


def append(path, app):
    with zipfile.ZipFile(path, "a") as combined:
        for name, data in app.items():
            info = zipfile.ZipInfo(name)
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            combined.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, required=True)
    parser.add_argument("--cfw-usb", type=Path, required=True)
    args = parser.parse_args()
    cfg = configparser.ConfigParser()
    cfg.read(APP / "plugin.ini")
    plugin = cfg["plugin"]
    require(plugin["id"] == ID and plugin["name"] == "Sport Display" and
            plugin["menu"] == "VehicleInformation", "Unexpected app metadata")
    version = plugin["version"]
    check_version(version)
    require(digest((args.sdk / "sdk.json").read_bytes()) == SDK, "Expected stock 0.12.0 SDK")
    DIST.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        project = Path(tmp) / ID
        stage(project)
        for action in ("check", "build", "package"):
            command = [sys.executable, args.sdk / "cfw.py", action, "--project", project]
            if action != "package":
                command += ["--target", "sh4"]
            subprocess.run(command, check=True)
        package = project / "dist" / (ID + ".zip")
        entries = verify(package, project)
        from build_link import build as build_link
        companion = build_link(Path(tmp), args.cfw_usb, args.sdk, version)
        append(package, companion)
        entries.update(companion)
        require(files(package) == entries, "Companion ZIP verification failed")
        base = f"Sport-Display-{version}"
        outputs = {base + "-app.zip": package}
        path = Path(tmp) / "first.zip"
        assemble(args.cfw_usb, entries, path)
        outputs[base + f"-with-CFW-{CFW_VERSION}.zip"] = path
        sums = ""
        for name, path in outputs.items():
            shutil.copyfile(path, DIST / name)
            sums += f"{digest((DIST / name).read_bytes())}  {name}\n"
        (DIST / "SHA256SUMS").write_text(sums)
        print(sums, end="")


if __name__ == "__main__":
    main()
