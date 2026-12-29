# Building Sport Display

Use Python 3.11+, a native C compiler and `sh4-linux-gnu-gcc`. The release build used GCC 14.2.0. The official isolated-app kit supplies the runtime headers and linker checks. No QNX SDK or BMW system image is needed.

1. Download `CFW-sdk.zip` and, for the combined installer, `CFW-0.12.0-usb.zip` from [CFW 0.12.0](https://github.com/josemalm32/cic-plugin-framework/releases/tag/v0.12.0). Check the hashes before extracting the SDK.
2. Set `SDK` to the folder containing `cfw.py`. Leave the installer ZIP intact.
3. From the project root run the checks and build.

| Upstream file | SHA-256 |
|---|---|
| `CFW-sdk.zip` | `eb3dc0c25f38d21693ad9905e62dee4e35e32ba93a1fa0def0519c7474960a04` |
| `CFW-0.12.0-usb.zip` | `6bcaf973744809f390464592e7c1c28bc77f1f85a4e4a2c85e1cc2ed1e202243` |

```sh
export SDK=/path/to/extracted/SDK
export STOCK=/path/to/CFW-0.12.0-usb.zip
sh tests/test.sh
python3 tools/build.py --sdk "$SDK" --cfw-usb "$STOCK"
python3 tests/package.py "$STOCK"
(cd dist && shasum -a 256 -c SHA256SUMS)
```

Omit `--cfw-usb` for just the app. The build runs the SDK's check, build and package steps in an isolated staging folder, then verifies each file against the staged input or receipt. The combined ZIP appends the same app to the stock archive. The package test exercises the pinned CFW package manager inside a temporary folder. It never invokes the USB bootstrap. To check an actual upgrade, append the previous app-only ZIP path to the package test command.

For a native display test, set `LVGL_LIB` to a host build of CFW's LVGL 8 library and run `sh tests/ui.sh` with Clang. The test compares every presented image against the renderer, including controller events, an unresponsive ECU and a lost view. The test also compares 800 Race and Segment frames against a full repaint, including gear shifts, colour inversions and fades. The supplied test data is synthetic. The desktop LVGL library must match the machine running the test.

## Project layout

- `app/app.c` handles the menu entry, rotary input, visibility and transitions. The stable package ID is `sport-display`.
- `app/src` contains the renderer, compiled scenes, motion and dirty-region logic. Face numbers 4 and 7 are reserved. The six public faces use slots 0, 1, 2, 3, 5 and 6.
- `app/src/strip.inc` caches the Race scale. It reconstructs fractional edges in their original paint order and uses ordinary drawing when a gear crosses the scale. `app/src/numerals.inc` caches exact digit positions on the black background.
- Segment reuses fixed path coverage and keeps separate images for its normal and inverted colours. Its digit holds and all fade timing remain in `app/src/digital.inc`.
- `app/assets` holds fonts and the M Track scanline cache. Run `python3 tools/assets.py > docs/assets.csv` after changing these files.
- `app/live/provider.c` schedules one diagnostic job at a time. Only the worker queries CFW. Each visible tick snapshots time-limited readings. When the worker is free it draws the next image first, then runs a due diagnostic. While a query is pending the app thread prepares the next image. Only the app thread publishes to LVGL. A visibility change discards pending results from the previous view. The app never requests a VIN or writes a drive log.
- `app/live/supplement.c` contains the optional voltage, fuel and exact-match MSS60 coolant readings. The displayed scale and lights remain visual presets, with no per-car shift-limit calibration.
- Fuel and voltage have independent retry timers during engine discovery. KWP prefers an exact match. Only a known variant with one unambiguous profile at the nearest lower index on the same ECU can use a compatible match. Wildcards and UDS stay exact.
- `app/live/bosch.c` provides alternate RPM, coolant and oil requests for positively identified N20 controllers. The normal profile runs first. Each alternate uses a separate worker job and a successful method stays selected for that channel. The app never selects a decoder by chassis code.
- `app/live/diagnostics.c` reports connection, identification and read outcomes through CFW logging. See [missing readings](diagnostics.md) for the log export procedure.

## E84 diagnostic behavior in RC3

The [E84 report](https://github.com/josemalm32/cic-xdrive/issues/1) shows a model ID followed by a four-byte speed word. `app/live/road.c` recognizes the tagged binary event before the imported text decoder. Parked zero can span 1.5 seconds. A nonzero tagged event clears that zero immediately. The [reported moving values](https://github.com/josemalm32/cic-xdrive/issues/1#issuecomment-8143597683) do not establish a reliable scale. Existing six-byte values and UTF-16 inputs keep their own paths.

For an identified Bosch MEVD174K, the worker requests a speed value independently. It tries [Sport Data’s 22 F4 0D](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/blob/e5e4247ce2204971ac0926ff6c3200cd5adf3dda/src/core/telemetry.c#L656), then [MEVD174K IVKMH 5AB1](https://github.com/emdzej/ediabasx-docs-sgbd/blob/b644de8fbfbb4b207f57794e3c7894dc1dc58627/docs/sgbd/mevd174k.md#L14781) directly and via a single-value KWP block. The latter measurement is an unsigned word in 1/128 km/h. Vehicle support for each method needs confirmation. Samples expire after 750 ms. A successful method is reused after 200 ms. Three failed reads trigger a 30-second pause. No extra requests run while receiving tagged zero.

If both protocols time out on both engine addresses, one bounded round of KWP and, if necessary, UDS group identification can prompt an immediate individual retry. A group reply alone never activates a decoder. Stock [CFW 0.12.0](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.0/include/cicfw/app.h#L89-L122) keeps control of tester selection. The extra discovery cannot move a connection from FA to F7 or F2.

## Updating Live Monitor

Profiles ship inside this app. A stock CFW update changes the shared service independently of those profiles. The app does not download code or change profiles at runtime.

1. Review upstream changes and license notices. Check out the reviewed revision of [Live Monitor](https://github.com/josemalm32/cic-live-monitor) in a separate folder.
2. Update `PIN` in [the importer](../tools/import_monitor.py) if changing versions. Run `python3 tools/import_monitor.py /path/to/cic-live-monitor`. It reads tracked blobs at the exact revision and rebuilds the [profile table](profiles.md).
3. Review any changes in identity matching, profile syntax, signal numbering, diagnostic rules and counts. The importer and tests intentionally flag coverage changes. Preserve the notices and update the licensing inventory.
4. Run the tests and rebuild the USB packages with a new version in [plugin.ini](../app/plugin.ini).

The original runtime and Live Monitor both carry PolyForm Noncommercial 1.0.0. Review changes to the upstream license before accepting an import.

## Release checks

Run `python3 tests/docs.py` to check the two README files, local links, graphics inventory and performance figures. Set `SANITIZE=1` when running the native tests to enable AddressSanitizer. The decoder suite also enables UndefinedBehaviorSanitizer. The checks use synthetic ECU replies, including malformed replies and an unavailable car. The display test holds one diagnostic for four seconds, delays a render, and exercises a rejected job submission.

The optional `Sport-Display-0.2.2-traces.zip` contains the numeric lab traces and stripped comparison totals. Run `python3 tools/measure.py /path/to/traces` on the extracted directory to reproduce [the CSV](performance.csv). To package the original lab traces use `python3 tools/traces.py /path/to/raw-traces`. These tools audit the recorded rendering runs. Generating new instruction traces requires the separate emulator lab.
