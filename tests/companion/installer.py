"""Exercise the 0.3.2 USB pair with stock 0.12.7 on a host. Never run the
bootstrap, flash operations, reboot, or any binaries from a USB package.
"""
import argparse
import os
from pathlib import Path
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
from xml.etree import ElementTree
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from package import LINK, SIBLING, WORKER, verified_version, verify_pair
from usb import REV, prepare
from build import APP, ID, PREFIX, ROOT, STOCK, digest, files, require

VER, PREV = "0.3.2", "0.3.1"
OLD_ZIP = "dfb30553080a7afc40de73b40795d656e6f20ff4d5c8ea87fff4c1b862977153"
MENU = {ID: ("VehicleInformation", "Sport Display"), LINK: ("Settings", "Sport Link")}


def validate(args):
    require(digest(args.stock.read_bytes()) == STOCK, "Wrong stock CFW ZIP")
    require(digest(args.previous.read_bytes()) == OLD_ZIP, "Expected published 0.3.1 app ZIP")
    base, old, app, bundle = map(files, (args.stock, args.previous, args.app, args.combined))
    require(digest(base["CFW/pkg.sh"]) == WORKER, "Unexpected pkg.sh")
    require(not base.keys() & app.keys() and bundle == {**base, **app}, "USB payload mismatch")
    for path in (args.app, args.combined):
        with zipfile.ZipFile(path) as archive:
            require(all(not stat.S_ISLNK(info.external_attr >> 16) for info in archive.infolist()),
                    "Symlink in package")
    with zipfile.ZipFile(args.stock) as original, zipfile.ZipFile(args.combined) as combined:
        for info in original.infolist():
            actual = combined.getinfo(info.filename)
            for attr in ("external_attr", "create_system", "compress_type", "date_time"):
                require(getattr(actual, attr) == getattr(info, attr), "Changed " + info.filename)
    require(verified_version(old) == PREV, "Wrong previous version")
    verify_pair(app, VER)
    notices = {f.name: f.read_bytes() for f in (ROOT / "licenses").iterdir() if f.suffix.lower() == ".txt"}
    notices.update({n: (ROOT / n).read_bytes() for n in ("LICENSE.md", "NOTICE.md")})
    assets = {f.name: f.read_bytes() for f in (APP / "assets").iterdir() if not f.name.startswith(".")}
    display = {**notices, **assets}
    names = {PREFIX + n for n in (*display, "plugin.ini", "app.so", "receipt.json")}
    require({k for k in app if k.startswith(PREFIX)} == names, "Unexpected display layout")
    for name, data in display.items():
        require(app[PREFIX + name] == data, "Stale app asset " + name)
    for name, kind in ((PREFIX + "app.so", 3), (SIBLING + "link.so", 3), (SIBLING + LINK, 2)):
        elf = app[name]
        require(elf[:7] == b"\x7fELF\x01\x01\x01" and struct.unpack_from("<HH", elf, 16) == (kind, 42)
                and struct.unpack_from("<I", elf, 36)[0] == 9, "Expected little-endian SH-4 " + name)
    require(f"/mnt/hbdebug/cicfw/apps/{LINK}/{VER}\0".encode() in app[SIBLING + "link.so"],
            "Launcher directory does not match installation")
    for name in (b"link32.req\0", b"link32.dat\0"):
        require(name in app[PREFIX + "app.so"] and
                b"/mnt/hbdebug/cicfw/data/sport-display/" + name in app[SIBLING + LINK],
                "Inconsistent app and companion data paths")
    return base, old, app


def host_tools(root, repo, base):
    prepare(root, repo)
    (root / "cfwtool.c").write_bytes(subprocess.check_output(
        ["git", "-C", repo, "show", REV + ":src/tools/cfwtool.c"]))
    subprocess.run([os.environ.get("CC", "cc"), "-std=gnu99", "cfwtool.c", "-o", "cfwtool"],
                   cwd=root, check=True)

    # Run only the HDD route and XML generation portion in the sandbox. Never
    # install slots.sh into disk/menu, which would activate the flash path.
    slots = base["CFW/slots.sh"].decode()
    local = slots[slots.index("sync_slots() {"):slots.index("\nslot_changes() {")]
    local = local.replace("ROWS=/tmp/cfw_row_", 'ROWS="$DIR/row_"')
    require("/tmp/" not in local and "mount " not in local, "Wrong route helper")
    (root / "slots.sh").write_text(
        'DIR="$PWD/disk"; PAY="$DIR/menu"; V="$PAY/cfwtool"; SLOTS="R00 R01 R02 R03"\n'
        + slots[slots.index("inst() {"):slots.index("\n}\n") + 3] + local + "\n}\nsync_slots\n")


def exercise(root, base, old, app, automatic):
    work = root / ("combined" if automatic else "manual")
    disk, usb = work / "disk", work / "usb"
    (disk / "menu").mkdir(parents=True)
    shutil.copy(root / "cfwtool", disk / "menu/cfwtool")
    (disk / "menu/slot.xml").write_bytes(base["CFW/slot.xml"])
    pinned = {disk / n: base["CFW/" + n] for n in ("pkg.sh", "runtime.so", "cfwdiagd", "cicfw-app")}
    pinned[disk / "data/sport-display/settings"] = b"preserve user settings"
    for path, data in pinned.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    for name, data in ({**base, **app} if automatic else app).items():
        target = usb / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)

    def run(*args):
        return subprocess.check_output(args, cwd=work, text=True, timeout=30).strip()

    def check(display="", link=""):
        run("../menu", display, link)
        run("/bin/sh", "../slots.sh")
        routes = dict(line.split("=") for line in (disk / "routes.ini").read_text().splitlines())
        require(len(routes) == bool(display) + bool(link), "Unexpected number of routes")
        require({f.stem for f in (disk / "entries").glob("*.xml")} == routes.keys(), "Stale XML")
        for pid, version in ((ID, display), (LINK, link)):
            target = disk / "apps" / pid
            if not version:
                require(not target.exists() and pid not in routes.values(), "Unexpected " + pid)
                continue
            require({p.name for p in target.iterdir()} == {"active", version}, "Stale files " + pid)
            require((target / "active").read_text().strip() == version, "Incorrect active version")
            require(not (disk / "removed" / pid).exists(), "Stale removal marker " + pid)
            prefix = f"plugins/{pid}/"
            expected = old if version == PREV else app
            installed = {prefix + p.name: p.read_bytes() for p in (target / version).iterdir()}
            require(installed == {k: v for k, v in expected.items() if k.startswith(prefix)}, "Bad copy")
            if pid == LINK:
                require((target / version / LINK).stat().st_mode & stat.S_IXUSR, "Helper not executable")
            row = next(key for key, value in routes.items() if value == pid)
            entry = ElementTree.parse(disk / "entries" / (row + ".xml")).find("pluginApp")
            require((entry.get("applicationType"), entry.get("text")) == MENU[pid], "Bad XML route")
        for path, data in pinned.items():
            require(path.read_bytes() == data, "Touched " + str(path))
        return {pid: row for row, pid in routes.items()}

    def package(op, pid, source=usb, ver=VER):
        extra = [source / "plugins" / pid, pid, ver] if op == "install" else [pid]
        run("/bin/sh", "disk/pkg.sh", op, *extra)
        result = (disk / "pkg.status").read_text().strip()
        require(result == f"ok {op} {pid}" + (" " + ver if op == "install" else ""), result)
        if op == "remove":
            require((disk / "removed" / pid).is_file(), "Missing removal marker")

    def update(display, link):
        messages = run("/bin/sh", "../update.sh").splitlines()
        require(sorted(" ".join(line.split()[:2]) for line in messages) ==
                sorted([f"APP_{display} {ID}", f"APP_{link} {LINK}"]), str(messages))

    check()
    if automatic:
        update("INSTALLED", "INSTALLED")
        check(VER, VER)
        update("SAME", "SAME")
    else:
        package("install", ID)
        check(VER)
        package("install", LINK)
    check(VER, VER)
    package("remove", LINK)
    check(VER)
    if automatic:
        update("SAME", "REMOVED_BY_USER")
        check(VER)
    package("install", LINK)
    check(VER, VER)
    package("remove", ID)
    check("", VER)
    package("remove", LINK)
    if automatic:
        update("REMOVED_BY_USER", "REMOVED_BY_USER")
    check()

    # Independent upgrade from the real old app, which never shipped Sport Link.
    (disk / "removed").rename(work / "removal-markers")
    prior = work / "previous"
    (prior / PREFIX).mkdir(parents=True)
    for name, data in old.items():
        (prior / name).write_bytes(data)
    package("install", ID, prior, PREV)
    previous_row = check(PREV)[ID]
    if automatic:
        update("UPDATED", "INSTALLED")
    else:
        package("install", ID)
        check(VER)
        package("install", LINK)
    require(check(VER, VER)[ID] == previous_row, "Upgrade moved the display menu entry")
    if automatic:
        # Reinsert an old USB after the upgrade. The stock automatic policy
        # keeps the new app and leaves the companion alone.
        usb.rename(work / "current")
        prior.rename(usb)
        result = run("/bin/sh", "../update.sh")
        require(result == f"APP_KEPT {ID} {VER} (USB {PREV})", result)
        usb.rename(prior)
        (work / "current").rename(usb)
        check(VER, VER)
        print("Stock automatic policy refused a rollback to", PREV)
    print(work.name, "fresh install, optional companion, removal, reinstall, upgrade and XML routes passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cfw", "stock", "app", "combined", "previous"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    base, old, app = validate(args)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        host_tools(root, args.cfw, base)
        for automatic in (True, False):
            exercise(root, base, old, app, automatic)
    print(len(base), "unchanged stock files and", len(app), "plugin files verified")
