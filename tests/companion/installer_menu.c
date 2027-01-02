/* Exercise the pinned stock menu decisions without opening either plugin. */
#include "runtime/menu.h"
#include <assert.h>
#include <string.h>

static void check(CfMenu m, int link, const char *active)
{
    const char *id = link ? "sport-link" : "sport-display";
    int u = cf_find(m.usb, m.nusb, id), i = cf_find(m.installed, m.ninstalled, id);
    assert(u >= 0 && !m.usb[u].err);
    const CfPlugin *p = &m.usb[u].p;
    assert(p->type == (link ? CF_TYPE_NATIVE : CF_TYPE_APP));
    assert(!strcmp(p->entry, link ? "link.so" : "app.so"));
    assert(p->autostart == link && p->min_framework == 7);
    int state = !*active ? CF_USB_NEW : strcmp(active,p->version) ? CF_USB_UPDATE : CF_USB_SAME;
    assert(cf_usb_state(&m.usb[u],m.installed,m.ninstalled,7) == state);
    m.target = id;
    CfCmd cmd = cf_menu_direct(&m);
    if (*active) {
        assert(i >= 0 && !strcmp(m.installed[i].p.version,active));
        assert(cmd.kind == CF_CMD_OPEN && cmd.index == i);
    } else assert(i < 0 && cmd.kind == CF_CMD_NONE);

    m.target = "@settings";
    cf_menu_select(&m,0);
    assert(m.page == CF_PAGE_MANAGE);
    char rows[CF_ROWS_MAX][CF_ROW_MAX];
    int n = cf_menu_rows(&m,rows,CF_ROWS_MAX), row = 0;
    while (row < n && !strstr(rows[row],p->name)) row++;
    assert(row < n);
    cmd = cf_menu_select(&m,row);
    if (state == CF_USB_NEW) {
        assert(cmd.kind == CF_CMD_INSTALL && cmd.index == u);
    } else {
        assert(m.page == CF_PAGE_OPTIONS && m.app == i);
        CfMenu options = m;
        if (state == CF_USB_UPDATE) {
            cmd = cf_menu_select(&options,1);
            assert(cmd.kind == CF_CMD_INSTALL && cmd.index == u);
        }
        cmd = cf_menu_select(&m,state == CF_USB_UPDATE ? 2 : 1);
        assert(cmd.kind == CF_CMD_REMOVE && cmd.index == i);
    }
}

int main(int argc, char **argv)
{
    CfEntry usb[3], disk[3];
    CfMenu m = {.installed=disk, .usb=usb, .framework_abi=7, .english=1};
    assert(argc == 3);
    m.ninstalled = cf_scan_installed("disk/apps",disk,3);
    m.nusb = cf_scan_usb("usb/plugins",usb,3);
    assert(m.nusb == 2 && m.ninstalled == !!*argv[1] + !!*argv[2]);
    check(m,0,argv[1]);
    check(m,1,argv[2]);
    return 0;
}
