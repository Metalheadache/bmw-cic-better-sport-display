# Building Sport Display

Use Python 3.11+, a native C compiler and `sh4-linux-gnu-gcc`. The release build used GCC 14.2.0. The official isolated-app kit supplies the runtime headers and linker checks. No QNX SDK or BMW system image is needed.

1. Use the unchanged [0.12.0 SDK](https://github.com/josemalm32/cic-plugin-framework/releases/tag/v0.12.0) (`CFW-sdk.zip`) with the original [0.12.7 runtime](https://github.com/josemalm32/cic-plugin-framework/releases/tag/v0.12.7) (`CFW-0.12.7-usb.zip`). Check the hashes before extracting the SDK.
2. Set `SDK` to the folder containing `cfw.py`. Leave the installer ZIP intact.
3. Add GNU binutils 2.43.1 for `sh-unknown-nto` to `PATH`. The [bootstrap instructions](#standalone-mtp03-test) below also apply to Sport Link. From the project root run the checks and build.

| Upstream file | SHA-256 |
|---|---|
| `CFW-sdk.zip` | `eb3dc0c25f38d21693ad9905e62dee4e35e32ba93a1fa0def0519c7474960a04` |
| `CFW-0.12.7-usb.zip` | `f47acebdc650696625840eb4415bd11babdd7d5913d4af4a567973598904fdfd` |

```sh
export SDK=/path/to/extracted/SDK
export STOCK=/path/to/CFW-0.12.7-usb.zip
sh tests/test.sh
python3 tools/build.py --sdk "$SDK" --cfw-usb "$STOCK"
python3 tests/package.py "$STOCK"
(cd dist && shasum -a 256 -c SHA256SUMS)
```

Both outputs require `--cfw-usb` to verify the ABI and imports of the launcher and helper. The build runs the SDK's check, build and package steps in an isolated staging folder, then verifies each file against the staged input or receipt. The builder then adds the separate Sport Link plugin to both archives. The combined ZIP preserves every stock entry. The package test exercises the pinned CFW package manager inside a temporary folder. It never invokes the USB bootstrap. Append a previous app-only ZIP to test the package worker directly.

## Sport Link tests

Set `CFW` to a clean 0.12.7 checkout at `04f5e782d31370ae34793741cfe1baa986d2d863` and `PREVIOUS` to the published 0.3.1 app ZIP. The simulator argument to the two shell scripts is optional. Use an empty output directory.

```sh
export SANITIZE=1
sh tests/companion/client.sh
sh tests/companion/launcher.sh /path/to/sh-elf-run
sh tests/companion/transport.sh /path/to/sh-elf-run
python3 tests/companion/integration.py --cfw "$CFW" --sdk "$SDK" --out /tmp/sport-link-tests
python3 tests/companion/installer.py --cfw "$CFW" --stock "$STOCK" --previous "$PREVIOUS"     --app dist/Sport-Display-0.3.2-app.zip --combined dist/Sport-Display-0.3.2-with-CFW-0.12.7.zip
```

The integration test runs the stock client, worker, data-file APIs and service against a real helper process on the host. Loopback peers supply synthetic ECU replies and stand in for QNX messaging. Separate SH-4 tests exercise the launcher and transport with system calls mocked. None of these tests runs a physical CIC or the QNX loader.

## USB upgrades

Keep both plugin IDs stable and match versions in `companion/plugin.ini` and `app/plugin.ini`. Use increasing numeric versions such as `0.2.4` and `0.3.2` in `app/plugin.ini`. A suffix containing letters prevents an automatic update in either direction. The [automatic installer](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/packaging/installer/copie_scr.plain.sh#L355-L414) checks both version strings. An installed RC2 or RC3 needs one update from the [CFW menu](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/docs/user/using-cfw.md). The combined stick already contains the menu package.

Before release, pass the stock CFW Git checkout containing v0.12.7 and the previous app-only ZIPs to the host test.

```sh
python3 tests/usb.py /path/to/cic-plugin-framework "$STOCK" /path/to/earlier/*-app.zip
```

This runs the pinned upstream version check and app-update functions, compiles the stock menu scanner and verifies the resulting files in a temporary directory. It excludes flash and reboot operations. On a real combined install check `CFWINSTALL.TXT` for the app line before reusing the stick. `APP_KEPT` means the prior version remains active even when the framework changed.

For a native display test, set `LVGL_LIB` to a host build of CFW's LVGL 8 library and run `sh tests/ui.sh` with Clang. The test compares every presented image against the renderer, including controller events, an unresponsive ECU and a lost view. The test also compares 800 Race and Segment frames against a full repaint, including gear shifts, colour inversions and fades. The supplied test data is synthetic. The desktop LVGL library must match the machine running the test.

## Project layout

- `app/app.c` handles the menu entry, rotary input, visibility and transitions. The stable package ID is `sport-display`.
- `app/src` contains the renderer, compiled scenes, motion and dirty-region logic. Face numbers 4 and 7 are reserved. The six public faces use slots 0, 1, 2, 3, 5 and 6.
- `app/src/strip.inc` caches the Race scale. It reconstructs fractional edges in their original paint order and uses ordinary drawing when a gear crosses the scale. `app/src/numerals.inc` caches exact digit positions on the black background.
- Segment reuses fixed path coverage and keeps separate images for its normal and inverted colours. Its digit holds and all fade timing remain in `app/src/digital.inc`.
- In Turbo, `app/src/stuttgart.inc` reuses rolling glyphs when every point matches at the rasterizer’s precision. `app/src/track_values.inc` caches M Track rail labels and boost digits, then applies the current opacity. Each face limits this extra glyph data to 2 MiB plus lookup tables and row buffers. The original drawing path handles cache allocation failures. Run `sh tests/load.sh` to compare both paths in metric and US units and check cleanup.
- `app/assets` holds fonts and the M Track scanline cache. Run `python3 tools/assets.py > docs/assets.csv` after changing these files.
- `app/live/provider.c` schedules one diagnostic job at a time. Only the worker queries CFW. Each visible tick snapshots time-limited readings. When the worker is free it draws the next image first, then runs a due diagnostic. While a query is pending the app thread prepares the next image. Only the app thread publishes to LVGL. A visibility change discards pending results from the previous view. The app never requests a VIN or writes a drive log.
- `app/live/supplement.c` contains the supplemental profile registry, standard engine requests, voltage, fuel and MSS60 coolant checks. The displayed scale and lights remain visual presets, with no per-car shift-limit calibration.
- Fuel and voltage have independent retry timers during engine discovery. KWP prefers an exact match. Only a known variant with one unambiguous profile at the nearest lower index on the same ECU can use a compatible match. Wildcards and UDS stay exact.
- `app/live/bosch.c` provides alternate RPM, coolant and oil requests for positively identified N20 controllers. The normal profile runs first. Each alternate uses a separate worker job and a successful method stays selected for that channel. The app never selects a decoder by chassis code.
- `app/live/diagnostics.c` reports connection, identification and read outcomes through CFW logging. See [missing readings](diagnostics.md) for the log export procedure.

## Turbo view and display units

Run `sh tests/views.sh` with the SDK, Clang and zlib. Set `PREVIEWS` to an existing output directory to export 24 native 1280 × 480 PNGs. The test also covers all 384 combinations of theme, view and five independent unit choices. `app/src/views.inc` changes labels on a private copy of the selected scene. Needle positions, shift lights and temperature warnings use the original physical values. Settings are stored in `CFW_DATA/display.bin`.

`sh tests/test.sh` checks the provider with synthetic ECU data, including the E70 N55 [MEVD17KW profile](https://github.com/josemalm32/cic-live-monitor/blob/7dffd43ae2063d2e068143fa66140e3bbbebd8d2/profiles/ef/MEVD17KW.profile). Optional signals require an exact match. Boost in bar is measured intake or charge pressure minus measured ambient pressure, divided by 1,000 when both are in hPa. A stale or missing input blanks boost. Intake temperature can remain available independently.

On MEVD17KW, RPM and intake temperature share a reply. After three valid individual reads, the provider tries a combined manifold, ambient and oil request. A rejected or malformed group returns to separate reads for that session. The default Standard view sends no extra requests. Enabling boost can slow RPM sampling. Short peaks can fall between replies. A session peak survives a view change and clears on reset or session loss.

## Fullscreen startup

CFW runs `start` before requesting fullscreen. This is where Sport Display loads preferences and creates the initial scene. LVGL setup stays in `open`. Fonts load on demand into their existing buffers. CFW opens the asset for each read, so the app reads up to 256 KiB at once and retains the short-read loop.

[Startup markers](diagnostics.md#black-screen-on-launch) use elapsed milliseconds from process initialization. The first frame and first content logs separate queue wait, preparation (including lazy assets) and time from preparation to committing the frame to LVGL. A font read taking 20 ms or more has its own duration. The next visible tick after the first paint request shows that control returned to the app. There is no physical screen readback.

Launch and resume use the same single-owner draw handoff as theme switches. If the worker already owns a draw, the app waits. The app requests a clean exit after eight seconds of uninterrupted waiting while visible, including later theme changes. Hidden time does not count. After the first completed incoming fade, the app invalidates the full canvas once to resubmit any regions missed during handoff. This does not reset the animation or take back focus from iDrive.

With the SDK and native LVGL library, `sh tests/ui.sh` runs the startup fault cases in fresh processes before the controller suite. The cases simulate withheld jobs, late completion, a pending diagnostic, clock rollover, a missed early transfer and returning from a hidden screen. They cannot establish which fault a physical CIC experienced.

## Theme switches

The outgoing fade still runs for 1,600 ms and the incoming fade for 1,900 ms. During the incoming fade, a queued draw can be claimed by the app at the next tick if it has yet to start. The worker and app use `cfw_lock` only to claim ownership. After a takeover, the worker skips that draw and its completion retires the slot. The app draws inline until then. An in-progress worker draw always finishes on the worker.

If a replacement fails to open or reports a draw error during its fade, the app attempts to reopen the previous face once. The renderer releases any parent canvases left by an interrupted nested draw. Only one face owns the rendering buffers at a time.

## Engine readings and recovery

The app checks the primary controller and then the secondary controller through CFW. A manufacturer job requires a loaded profile at the correct address. Repeated failures back off independently. Loss of the diagnostic session drops the selected profile and its measurement permissions. The last confirmed identity can remain in Diagnostics for troubleshooting.

- After the eligible profile methods fail, Sport Display can try [standard single-value requests](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/blob/e5e4247ce2204971ac0926ff6c3200cd5adf3dda/src/core/telemetry.c#L622-L649) at the primary DME. These are `22 F4 0C` for RPM, `22 F4 05` for coolant and `22 F4 5C` for oil. The app checks the service, identifier, length, freshness and range. A working backup can supply just one channel.
- Two unsuccessful sweeps with an unrecognized primary ID allow standard requests while identification continues. If both ID services time out or explicitly report unsupported requests, a later bounded trial must obtain two valid standard RPM replies before showing RPM or requesting standard temperatures. [CFW can hold further requests after a timeout](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/src/diag/diagd.c#L395-L410). A silent controller may remain unreachable.
- An exact profile may supply voltage after all three usual sources fail. A successful alternative is kept. Cluster fuel and voltage have independent retry timers. No speed or range reading authorizes a diagnostic job.
- The profile parser restricts individual KWP F0 jobs to one measurement. Sport Display checks the exact returned width. A separate N55 path handles the explicitly grouped reply.

### Supplements

The table in `app/live/supplement.c` ties each extra rule to the controller name, address, KWP variant and index. Keep these rules separate from imported definitions. When adding one, document the measurement and add good, wrong-identity, refused, malformed and stale cases to the provider tests.

- **S65 V8** uses MSS60 variant `4A5A`. The E60 profiles named `MS_S65*` describe the S85 V10. Keep those independent. The original [MSS60 part match](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/blob/e5e4247ce2204971ac0926ff6c3200cd5adf3dda/src/core/telemetry.c#L424-L430) enables coolant immediately. Our additional rule for 31- or 60-byte replies with a populated supplier and BCD part field requires the exact `4A5A/0000` identity and successful individual RPM and oil jobs before using [MSS60 coolant 5802](https://github.com/emdzej/ediabasx-docs-sgbd/blob/b644de8fbfbb4b207f57794e3c7894dc1dc58627/docs/sgbd/MSS60.md#L10414-L10453). This expansion has synthetic coverage. A standard oil response cannot enable it.
- **N51/N52** with confirmed MSV80 and supplier byte `04` can use the packed oil field at offset 30 in a 47-byte `62 40 00` response if the normal oil job fails. The rule requires a complete response. Unavailable single-byte temperatures stay blank.
- **N20** with confirmed MEVD174K can try the individual pressure requests `22 42 01` and `22 42 05` when the KWP measurement block is refused or times out. The [E84 measurement report](https://github.com/zhangdawei939/BMW_E84_CIC_sportData/blob/0c1bb8aa2947271891cc1e98c18ad74ad8de789f/docs/E84_SIGNAL_MAPPING.md#L14-L42) and the imported profile agree on scaling. Both pressures must be measured. No estimate substitutes for missing ambient pressure.
- **DDE 6/7** profiles use the revised [cluster oil temperature definitions](https://github.com/josemalm32/cic-live-monitor/blob/v0.9.7/docs/CHANGELOG.md#L32-L36). If only the previous sensor responds, oil may be unavailable.

## CIC speed and range

Model 231 can supply speed even when the diagnostic connection is unavailable. The eight-byte tagged value uses tenths of a km/h, following [Live Monitor](https://github.com/josemalm32/cic-live-monitor/blob/v0.9.7/tests/test_place.c#L31-L38) and the E84 measurement report. The tag, packet size and range must match. Six-byte and UTF-16 messages retain their own formats. Tagged speed expires after 1.5 seconds. Confirmed UDS N47 units can request `22 F4 0D` on silence. A new valid CIC event takes precedence over an in-flight ECU response.

Model 236 accepts an exact tag followed by a 16- or 32-bit unsigned distance up to 2,000 km. This format is inferred from the CIC model envelope and [Sport Data’s range reads](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/blob/a196d79e2231866cc4967f2f688041783137dd3f/src/plugin/sd_plugin_shim.c#L488-L535). The app requires a valid range message and never estimates range from fuel.

When a moving tagged event expires, an identified Bosch MEVD174K can request speed independently. It tries [Sport Data’s 22 F4 0D](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/blob/e5e4247ce2204971ac0926ff6c3200cd5adf3dda/src/core/telemetry.c#L656), then [MEVD174K IVKMH 5AB1](https://github.com/emdzej/ediabasx-docs-sgbd/blob/b644de8fbfbb4b207f57794e3c7894dc1dc58627/docs/sgbd/mevd174k.md#L14781) directly and via a single-value KWP block. The latter measurement is an unsigned word in 1/128 km/h. Vehicle support for each method needs confirmation. Samples expire after 750 ms. A successful method is reused after 200 ms. Three failed reads trigger a 30-second pause. No extra requests run while receiving tagged zero.

If both protocols time out on both engine addresses, one bounded round of KWP and, if necessary, UDS group identification can prompt an immediate individual retry. A group reply alone never activates a decoder. [CFW 0.12.7](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/src/diag/moip.c#L419-L497) selects the route and may use a second session for other controllers. Sport Display logs an engine probe when one is available. A later individual identification determines the profile. See [diagnostic transport options](transport.md).

## Updating Live Monitor

Profiles ship inside this app. A stock CFW update changes the shared service independently of those profiles. The app does not download code or change profiles at runtime.

1. Review upstream changes and license notices. Check out the reviewed revision of [Live Monitor](https://github.com/josemalm32/cic-live-monitor) in a separate folder.
2. When changing versions, update `VERSION` and `PIN` in [the importer](../tools/import_monitor.py). Run `python3 tools/import_monitor.py /path/to/cic-live-monitor`. The importer stages the matching headers, definitions, parser, jobs and [profile table](profiles.md) from the pinned commit. It runs [host checks](../tests/profile_import.c) with `cc` or `HOST_CC` before replacing files. The legacy speed decoder stays separate.
3. Review any changes in identity matching, profile syntax, signal numbering, diagnostic rules and counts. Run `python3 tools/import_monitor.py --check /path/to/cic-live-monitor` to verify the generated files without replacing them. Preserve the notices and update the licensing inventory.
4. Run the tests and rebuild the USB packages with a new version in [plugin.ini](../app/plugin.ini).

The original runtime and Live Monitor both carry PolyForm Noncommercial 1.0.0. Review changes to the upstream license before accepting an import.

## Settings diagnostics

[`live_status()`](../app/live/status.h) reads an app-thread snapshot. Only current-session completions and existing CIC events supply the fields. [Diagnostics](diagnostics.md) compares the visible fields twice a second and invalidates changed cells. Holding the page freezes the displayed values while polling continues. The page sends no additional diagnostic requests. See [transport limits](transport.md).

## Release checks

Run `python3 tests/docs.py` to check the two README files, local links, graphics inventory and performance figures. Set `SANITIZE=1` when running the native tests to enable AddressSanitizer. The decoder suite also enables UndefinedBehaviorSanitizer. The checks use synthetic ECU replies, including malformed replies and an unavailable car. The display test holds one diagnostic for four seconds, delays worker dispatch and completion separately, and exercises a rejected job and a failed theme load. Run `sh tests/load.sh` to check cleanup after interrupted canvas and font loads.

Run `sh tests/dispatch.sh /path/to/cic-plugin-framework` with the stock 0.12.7 checkout to test worker handoff on two threads. Set `TSAN=1` for ThreadSanitizer. The test uses the stock host queue and lock, with numbered draws to detect dropped, repeated or reordered work.

The optional `Sport-Display-0.2.4-traces.zip` contains numerical traces and reference counts in `standard` and `turbo`. Run `python3 tools/measure.py` with each directory as its argument to reproduce the [two tables](performance.md). To package the original lab traces use `python3 tools/traces.py /path/to/raw-traces`. These tools audit the recorded rendering runs. Generating new instruction traces requires the separate emulator lab.

## Standalone mtp03 test

The [manual test](mtp03.md) builds independently of the dashboard. Use the same GCC 14.2.0 cross compiler as above, Python 3.11+, a host C compiler, GNU make and the verified [GNU binutils 2.43.1 archive](https://sourceware.org/pub/binutils/releases/binutils-2.43.1.tar.xz). Choose a new prefix without spaces. The bootstrap checks the archive SHA-256 before extracting it. Run the first command once.

```sh
sh tools/build_nto.sh /path/to/binutils-2.43.1.tar.xz "$HOME/.local/sport-nto-2.43.1"
export PATH="$HOME/.local/sport-nto-2.43.1/bin:$PATH"
SANITIZE=1 sh tests/mtp.sh
python3 tools/build_probe.py --cfw-usb "$STOCK"
python3 tests/probe_usb.py /path/to/cic-plugin-framework /path/to/CFW-0.12.7-usb.zip dist/Sport-Display-0.3.2-mtp03-test.zip
```

The USB test needs the dashboard app ZIP in `dist/` and a checkout of the matching CFW tag. To rerun the same cases using the actual SH-4 objects with mocked OS calls, use `python3 tests/mtp/sh4.py /path/to/sh-elf-run --cfw-usb "$STOCK"` with GNU sim from GDB 15.2 built for `sh-elf`. The simulator does not load the QNX executable.

GCC emits freestanding little-endian SH-4 assembly. GNU tools for `sh-unknown-nto` assemble and link it with the [startup code](../probe/NOTICE.md). Temporary symbol tables provide link-time imports only. The package builder checks the executable type, QNX interpreter, load segments, dynamic dependencies, relocations and exact import list. The target supplies `libc.so.2` and `libsocket.so.2`.

The probe starts a 30-second watchdog using [pthread_create](https://www.qnx.com/developers/docs/6.3.2/neutrino/lib_ref/p/pthread_create.html), the monotonic clock, short sleeps and [_exit](https://www.qnx.com/developers/docs/6.3.2/neutrino/lib_ref/e/_exit.html). The builder verifies both runtime lookups against the original `CFW/cicfw-app` in the pinned installer. The probe resolves those two names from the loaded process and stops before opening a channel if either is absent or thread creation fails. [CFW's app host](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/src/app/host.c) imports both functions. The watchdog covers a stalled open, messaging, cleanup or report write. It cannot recover from a failure before process startup.

To check the direct imports independently, extract `plugins/sport-mtp-test/mtp-test` from the test ZIP and use `python3 tools/verify_sh4_elf.py --exec /path/to/mtp-test` in [Sport Data at 38fd8459](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/blob/38fd8459d28dad42efdf0e171bb5afa7a91427bd/tools/verify_sh4_elf.py). This check does not inspect runtime lookups. The project builder separately checks those names and the pinned host binary.

See the [shared diagnostic service experiment](hybrid.md) for the independent host integration and its target-toolchain requirements.
