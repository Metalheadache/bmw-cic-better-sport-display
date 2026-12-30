# Building Sport Display

Use Python 3.11+, a native C compiler and `sh4-linux-gnu-gcc`. The release build used GCC 14.2.0. The official isolated-app kit supplies the runtime headers and linker checks. No QNX SDK or BMW system image is needed.

1. Use the unchanged [0.12.0 SDK](https://github.com/josemalm32/cic-plugin-framework/releases/tag/v0.12.0) (`CFW-sdk.zip`) with the original [0.12.4 runtime](https://github.com/josemalm32/cic-plugin-framework/releases/tag/v0.12.4) (`CFW-0.12.4-usb.zip`). Check the hashes before extracting the SDK.
2. Set `SDK` to the folder containing `cfw.py`. Leave the installer ZIP intact.
3. From the project root run the checks and build.

| Upstream file | SHA-256 |
|---|---|
| `CFW-sdk.zip` | `eb3dc0c25f38d21693ad9905e62dee4e35e32ba93a1fa0def0519c7474960a04` |
| `CFW-0.12.4-usb.zip` | `566262d2c0383c64e41b773c3c4d91ecacb4df9d6e4c05180bd029b9c0c37c8b` |

```sh
export SDK=/path/to/extracted/SDK
export STOCK=/path/to/CFW-0.12.4-usb.zip
sh tests/test.sh
python3 tools/build.py --sdk "$SDK" --cfw-usb "$STOCK"
python3 tests/package.py "$STOCK"
(cd dist && shasum -a 256 -c SHA256SUMS)
```

Omit `--cfw-usb` for just the app. The build runs the SDK's check, build and package steps in an isolated staging folder, then verifies each file against the staged input or receipt. The combined ZIP appends the same app to the stock archive. The package test exercises the pinned CFW package manager inside a temporary folder. It never invokes the USB bootstrap. Append a previous app-only ZIP to test the package worker directly.

## USB upgrades

Keep the app ID stable. Use increasing numeric versions such as `0.2.3` and `0.2.4` in `app/plugin.ini`. A suffix containing letters prevents an automatic update in either direction. The [automatic installer](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.4/packaging/installer/copie_scr.plain.sh#L355-L414) checks both version strings. An installed RC2 or RC3 needs one update from the [CFW menu](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.4/docs/user/using-cfw.md). The combined stick already contains the menu package.

Before release, pass the stock CFW Git checkout containing v0.12.4 and the previous app-only ZIPs to the host test.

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
- `app/live/supplement.c` contains the optional voltage, fuel and exact-match MSS60 coolant readings. The displayed scale and lights remain visual presets, with no per-car shift-limit calibration.
- Fuel and voltage have independent retry timers during engine discovery. KWP prefers an exact match. Only a known variant with one unambiguous profile at the nearest lower index on the same ECU can use a compatible match. Wildcards and UDS stay exact.
- `app/live/bosch.c` provides alternate RPM, coolant and oil requests for positively identified N20 controllers. The normal profile runs first. Each alternate uses a separate worker job and a successful method stays selected for that channel. The app never selects a decoder by chassis code.
- `app/live/diagnostics.c` reports connection, identification and read outcomes through CFW logging. See [missing readings](diagnostics.md) for the log export procedure.

## Turbo view and display units

Run `sh tests/views.sh` with the SDK, Clang and zlib. Set `PREVIEWS` to an existing output directory to export 24 native 1280 × 480 PNGs. The test also covers all 384 combinations of theme, view and five independent unit choices. `app/src/views.inc` changes labels on a private copy of the selected scene. Needle positions, shift lights and temperature warnings use the original physical values. Settings are stored in `CFW_DATA/display.bin`.

`sh tests/test.sh` checks the provider with synthetic ECU data, including the E70 N55 [MEVD17KW profile](https://github.com/josemalm32/cic-live-monitor/blob/4a17b4ca6ef362873eacf34f42a8b29d29266153/profiles/ef/MEVD17KW.profile). Optional signals require an exact match. Boost in bar is measured manifold pressure minus measured ambient pressure, divided by 1,000 when both are in hPa. A stale or missing input blanks boost. Intake temperature can remain available independently.

On MEVD17KW, RPM and intake temperature share a reply. After three valid individual reads, the provider tries a combined manifold, ambient and oil request. A rejected or malformed group returns to separate reads for that session. The default Standard view sends no extra requests. Enabling boost can slow RPM sampling. Short peaks can fall between replies. A session peak survives a view change and clears on reset or session loss.

## Theme switches

The outgoing fade still runs for 1,600 ms and the incoming fade for 1,900 ms. During the incoming fade, a queued draw can be claimed by the app at the next tick if it has yet to start. The worker and app use `cfw_lock` only to claim ownership. After a takeover, the worker skips that draw and its completion retires the slot. The app draws inline until then. An in-progress worker draw always finishes on the worker.

If a replacement fails to open or reports a draw error during its fade, the app attempts to reopen the previous face once. The renderer releases any parent canvases left by an interrupted nested draw. Only one face owns the rendering buffers at a time.

## F11 N47 diagnostic behavior

The [F11 report](https://github.com/Metalheadache/bmw-cic-better-sport-display/issues/3) describes working RPM and temperatures with the other four readings missing. Simulated responses reproduced this combination. Actual vehicle data is still needed to confirm the cause.

- Voltage and fuel advance to the next existing measurement method on a [request-specific MOST error](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.4/include/cicfw/app.h#L101-L107). Losing the connection or service still triggers backoff.
- For an exact UDS N47 match at address `12`, model 231 can supply a tagged big-endian speed as in [José’s decoder](https://github.com/josemalm32/cic-xdrive/blob/0a4e4a3f1e2c4fdfbec4321d73d36ad33f19215f/src/module.c#L109-L117). The app holds a valid tagged value for up to 1.5 seconds, enough to span a 1 Hz update. The [F11 packet report](https://github.com/josemalm32/cic-xdrive/issues/5#issuecomment-8106908670) covers a stationary 530d. A moving N47 still needs verification.
- If that model is missing or expires, the N47 can request `22 F4 0D`. A new valid CIC speed takes precedence over a late reply. The N20-specific KWP requests remain restricted to MEVD174K.
- Model 236 also accepts an exact tag followed by a 16- or 32-bit unsigned distance up to 2,000 km. This format is inferred from the CIC model envelope and [Sport Data’s range reads](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/blob/a196d79e2231866cc4967f2f688041783137dd3f/src/plugin/sd_plugin_shim.c#L488-L535). The app requires a valid range message and never estimates range from fuel.

## E84 diagnostic behavior

The [E84 report](https://github.com/josemalm32/cic-xdrive/issues/1) shows a model ID followed by a four-byte speed word. `app/live/road.c` recognizes the tagged binary event before the imported text decoder. Parked zero can span 1.5 seconds. A nonzero tagged event clears that zero immediately. The [reported moving values](https://github.com/josemalm32/cic-xdrive/issues/1#issuecomment-8143597683) do not establish a reliable scale. Existing six-byte values and UTF-16 inputs keep their own paths.

For an identified Bosch MEVD174K, the worker requests a speed value independently. It tries [Sport Data’s 22 F4 0D](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/blob/e5e4247ce2204971ac0926ff6c3200cd5adf3dda/src/core/telemetry.c#L656), then [MEVD174K IVKMH 5AB1](https://github.com/emdzej/ediabasx-docs-sgbd/blob/b644de8fbfbb4b207f57794e3c7894dc1dc58627/docs/sgbd/mevd174k.md#L14781) directly and via a single-value KWP block. The latter measurement is an unsigned word in 1/128 km/h. Vehicle support for each method needs confirmation. Samples expire after 750 ms. A successful method is reused after 200 ms. Three failed reads trigger a 30-second pause. No extra requests run while receiving tagged zero.

If both protocols time out on both engine addresses, one bounded round of KWP and, if necessary, UDS group identification can prompt an immediate individual retry. A group reply alone never activates a decoder. [CFW 0.12.4](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.4/src/diag/moip.c#L419-L497) selects the route and may use a second session for other controllers. Sport Display logs an engine probe when one is available. A later individual identification determines the profile. See [diagnostic transport options](transport.md).

## Updating Live Monitor

Profiles ship inside this app. A stock CFW update changes the shared service independently of those profiles. The app does not download code or change profiles at runtime.

1. Review upstream changes and license notices. Check out the reviewed revision of [Live Monitor](https://github.com/josemalm32/cic-live-monitor) in a separate folder.
2. Update `PIN` in [the importer](../tools/import_monitor.py) if changing versions. Run `python3 tools/import_monitor.py /path/to/cic-live-monitor`. It reads tracked blobs at the exact revision and rebuilds the [profile table](profiles.md).
3. Review any changes in identity matching, profile syntax, signal numbering, diagnostic rules and counts. The importer and tests intentionally flag coverage changes. Preserve the notices and update the licensing inventory.
4. Run the tests and rebuild the USB packages with a new version in [plugin.ini](../app/plugin.ini).

The original runtime and Live Monitor both carry PolyForm Noncommercial 1.0.0. Review changes to the upstream license before accepting an import.

## Release checks

Run `python3 tests/docs.py` to check the two README files, local links, graphics inventory and performance figures. Set `SANITIZE=1` when running the native tests to enable AddressSanitizer. The decoder suite also enables UndefinedBehaviorSanitizer. The checks use synthetic ECU replies, including malformed replies and an unavailable car. The display test holds one diagnostic for four seconds, delays worker dispatch and completion separately, and exercises a rejected job and a failed theme load. Run `sh tests/load.sh` to check cleanup after interrupted canvas and font loads.

Run `sh tests/dispatch.sh /path/to/cic-plugin-framework` with the stock 0.12.4 checkout to test worker handoff on two threads. Set `TSAN=1` for ThreadSanitizer. The test uses the stock host queue and lock, with numbered draws to detect dropped, repeated or reordered work.

The optional `Sport-Display-0.2.4-traces.zip` contains numerical traces and reference counts in `standard` and `turbo`. Run `python3 tools/measure.py` with each directory as its argument to reproduce the [two tables](performance.md). To package the original lab traces use `python3 tools/traces.py /path/to/raw-traces`. These tools audit the recorded rendering runs. Generating new instruction traces requires the separate emulator lab.
