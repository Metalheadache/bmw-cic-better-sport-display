"""Exercise the stock menu and package worker in a temporary tree. Never run the probe."""
import argparse
import configparser
import os
from pathlib import Path
import subprocess
import tempfile

from package import plugin_files, verified_version, WORKER
from usb import REV, copy_app
from build import APP, DIST, ID, PREFIX, ROOT, STOCK, check_version, digest, files, require

PROBE = "sport-mtp-test"
FOLDER = f"plugins/{PROBE}/"
PAYLOAD = {"plugin.ini", "mtp-test", "LICENSE.md", "Sport-Data.txt", "NOTICE.md"}

# The same menu and parser as the runtime. Check commands without dispatching them.
MENU = r"""
#include "runtime/menu.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    CfEntry usb[2], disk[3];
    char rows[CF_ROWS_MAX][CF_ROW_MAX];
    CfMenu m = {.installed=disk, .usb=usb, .framework_abi=7, .english=1};
    assert(argc==3);
    int app=atoi(argv[1]), probe=atoi(argv[2]);
    m.ninstalled=cf_scan_installed("disk/apps",disk,3);
    m.nusb=cf_scan_usb("usb/plugins",usb,2);
    assert(m.ninstalled==app+probe && m.nusb==1 && !usb[0].err);
    assert(!strcmp(usb[0].p.id,"sport-mtp-test") && usb[0].p.type==CF_TYPE_EXEC);
    assert(!usb[0].p.autostart && !strcmp(usb[0].p.entry,"mtp-test"));
    assert(cf_usb_state(usb,disk,m.ninstalled,7)==(probe ? CF_USB_SAME : CF_USB_NEW));
    if (app) {
        m.target="sport-display";
        CfCmd c=cf_menu_direct(&m);
        assert(c.kind==CF_CMD_OPEN && c.index>=0 && c.index==cf_find(disk,m.ninstalled,m.target));
        assert(disk[c.index].p.type==CF_TYPE_APP);
    }
    m.target=usb[0].p.id;
    int i=cf_find(disk,m.ninstalled,m.target);
    assert((i>=0)==probe && cf_menu_direct(&m).kind==CF_CMD_NONE);
    if (probe) {
        assert(cf_menu_rows(&m,rows,CF_ROWS_MAX)==1);
        assert(!strcmp(rows[0],"Open Sport Display MTP Test"));
        CfCmd c=cf_menu_select(&m,0);
        assert(c.kind==CF_CMD_OPEN && c.index==i);
    }
    m.target="@settings";
    cf_menu_select(&m,0);
    assert(m.page==CF_PAGE_MANAGE);
    if (probe) {
        cf_menu_select(&m,i);
        assert(m.page==CF_PAGE_OPTIONS && m.app==i);
        CfCmd c=cf_menu_select(&m,1);
        assert(c.kind==CF_CMD_REMOVE && c.index==i);
    } else {
        CfCmd c=cf_menu_select(&m,0);
        assert(c.kind==CF_CMD_INSTALL && c.index==0);
    }
}
"""


def build_menu(root, repo):
    (root / "runtime").mkdir()
    for name in ("catalog", "plugin_ini", "menu"):
        for suffix in (".c", ".h"):
            path = "runtime/" + name + suffix
            (root / path).write_bytes(subprocess.check_output(
                ["git", "-C", repo, "show", REV + ":src/" + path]))
    (root / "check.c").write_text(MENU)
    subprocess.run([os.getenv("CC", "cc"), "-std=gnu99", "-DCF_ROUTES", "-I.",
                    "runtime/catalog.c", "runtime/plugin_ini.c", "runtime/menu.c",
                    "check.c", "-o", "menu"], cwd=root, check=True)


def main(repo, stock, archive):
    require(digest(stock.read_bytes()) == STOCK, "Unexpected CFW ZIP")
    worker = files(stock)["CFW/pkg.sh"]
    require(digest(worker) == WORKER, "Unexpected package worker")
    probe = files(archive)
    require(probe.get("MTP03.OK") == b"SPORT-MTP-TEST\n", "Missing or invalid USB marker")
    require(set(probe) - {"MTP03.OK"} == {FOLDER + name for name in PAYLOAD},
            "Expected only the probe and root marker")
    require(probe[FOLDER + "plugin.ini"] == (ROOT / "probe/plugin.ini").read_bytes(),
            "Incorrect probe manifest")
    require(all(probe[FOLDER + name] for name in PAYLOAD), "Empty probe file")
    manifest = configparser.ConfigParser()
    manifest.read_string(probe[FOLDER + "plugin.ini"].decode())
    version = manifest["plugin"]["version"]
    check_version(version)
    app = plugin_files(files(DIST / f"Sport-Display-{version}-app.zip"), ID)
    require(verified_version(app) == version, "Sport Display and probe versions differ")
    require(app[PREFIX + "plugin.ini"] == (APP / "plugin.ini").read_bytes(), "Stale display ZIP")

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        build_menu(root, repo)
        disk = root / "disk"
        disk.mkdir()
        (disk / "pkg.sh").write_bytes(worker)
        for path, data in probe.items():
            target = root / "usb" / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)

        def package(op, plugin, source=None):
            args = [source, plugin, version] if op == "install" else [plugin]
            subprocess.run(["/bin/sh", "disk/pkg.sh", op, *args], cwd=root, check=True)
            status = (disk / "pkg.status").read_text().strip()
            expected = f"ok install {plugin} {version}" if op == "install" else f"ok remove {plugin}"
            require(status == expected, status)

        def scan(installed):
            subprocess.run(["./menu", str(int(with_app)), str(int(installed))], cwd=root, check=True)
            if with_app:
                base = disk / "apps" / ID
                require((base / "active").read_text().strip() == version, "Display changed")
                copied = {PREFIX + f.name: f.read_bytes() for f in (base / version).iterdir()}
                require(copied == app, "Display payload changed")

        folder = disk / "apps" / PROBE
        removed = disk / "removed" / PROBE
        for with_app in (False, True):
            if with_app:
                copy_app(root / "prior", app)
                package("install", ID, "prior")
            scan(False)
            package("install", PROBE, "usb/" + FOLDER)
            scan(True)
            require(not removed.exists(), "Probe still marked removed")
            copied = {FOLDER + f.name: f.read_bytes() for f in (folder / version).iterdir()}
            require(copied == {k: v for k, v in probe.items() if k.startswith(FOLDER)},
                    "Probe payload changed")
            require(os.access(folder / version / "mtp-test", os.X_OK), "Missing execute bit")
            package("remove", PROBE)
            scan(False)
            require(removed.is_file() and not folder.exists(), "Probe removal failed")
            print("Verified manual install, explicit Open and removal",
                  "alongside Sport Display" if with_app else "on empty CFW")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("repo", "stock", "archive"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    main(args.repo, args.stock, args.archive)
