Required Notice: Copyright (c) 2026 Sport Display contributors

The standalone Sport Display MTP Test uses PolyForm Noncommercial 1.0.0
for original work. Preserve this notice, LICENSE.md and Sport-Data.txt.

Copyright (c) 2026 BMW CIC Sport Data Contributors

The startup assembly in start.S comes from src/plat/qnx_crt1_sh4.S of
BMW CIC Sport Data at 38fd8459d28dad42efdf0e171bb5afa7a91427bd.
The protocol handling in session.c and native calls in qnx.c adapt
src/core/moip_ro.c, src/plugin/sd_core_main.c and src/plat/plat_qnx_sh4.c
from that revision. Their terms, including restrictions on redistribution
and commercial use, are in Sport-Data.txt.
https://github.com/wangshihao0726-lang/bmw-cic-sport-data

Thanks to José for CIC Plugin Framework. The test is a separate, manually
started executable. This package contains no CFW service or QNX libraries.

Runtime dependencies for the process timeout

The probe uses dlopen(NULL, RTLD_NOW) and dlsym to check for pthread_create
and _exit in the loaded process. The build checks these two functions
against the original CFW 0.12.7 cicfw-app imports separately from the ELF
import list. If either is missing or the thread cannot be created, the test
reports WATCHDOG_UNAVAILABLE without opening diagnostic channels.
The worker calls _exit(124) on timeout or a timer failure. The main thread
calls _exit(0) after closing its reports. A timeout can leave a report
missing or incomplete.
