#include "runtime/catalog.h"
#include <stdio.h>

int main(void) {
    CfEntry usb, installed;
    int n = cf_scan_installed("disk/apps", &installed, 1);
    if (n < 0 || cf_scan_usb("usb/plugins", &usb, 1) != 1) return 1;
    switch (cf_usb_state(&usb, &installed, n, 7)) {
        case CF_USB_NEW: puts("new"); break;
        case CF_USB_SAME: puts("same"); break;
        case CF_USB_UPDATE: puts("update"); break;
        default: return 1;
    }
    return 0;
}
