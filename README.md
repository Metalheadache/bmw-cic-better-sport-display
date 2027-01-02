# Sport Display

**English** · [简体中文](README.zh-CN.md)

Six full-screen instrument clusters for the original **BMW CIC HIGH** widescreen. Open **Vehicle Information → Sport Display**, turn the iDrive controller to switch themes and press **BACK** to exit.

| Sport | Race |
|:---:|:---:|
| ![Sport with a lime tachometer](docs/images/sport.png) | ![Race with a wide blue rev scale](docs/images/race.png) |
| **Segment** | **Stuttgart** |
| ![Segment with LCD temperature digits](docs/images/segment.png) | ![Stuttgart with five overlapping dials](docs/images/stuttgart.png) |
| **Amber** | **M Track** |
| ![Amber dot-matrix cluster](docs/images/amber.png) | ![M Track with angled blue and red gauges](docs/images/m-track.png) |

## Views and units

- **Press** the controller to switch between Standard and Turbo on the same theme. Turbo shows boost relative to ambient pressure, peak boost and intake air temperature where the ECU provides them.
- **Tilt up** to open Settings. Select Metric or US, or choose speed, distance, temperature, fuel volume and pressure individually. Turn to select, press to change and choose **Apply settings** to save. **BACK** cancels.
- **Tilt down** in Turbo to reset the peak. It records the highest positive boost sampled in Turbo. Choose **Peak recording → All views** to keep sampling in Standard too.
- In Settings, **tilt right** to open [Diagnostics](docs/diagnostics.md). Press to hold the screen for a photo. Press again to resume, or use **BACK** to return to Settings.

## USB installation

Use a **1280 × 480 CIC HIGH** with `REMOTE_HMI=aktiv`. Extract **one** ZIP from Releases to the root of an empty FAT32 stick. Insert it into the glovebox USB port once iDrive has started.

| Your setup | ZIP |
|---|---|
| Fresh install or update with CFW included | `Sport-Display-0.3.2-with-CFW-0.12.7.zip` |
| App only on CFW 0.12.7 | `Sport-Display-0.3.2-app.zip` |

**Combined ZIP** · The [CFW installer](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/docs/user/install.md) starts automatically. Wait for it to finish and for any restart. The same stick automatically handles fresh installs and updates from `0.2.2` (RC1), `0.2.3`, `0.2.4`, `0.3.0` or `0.3.1`.

**Upgrading from RC2 or RC3** · CFW skips automatic app updates from `0.2.2-rc.2` and `0.2.2-rc.3`. Leave the same stick connected and use the menu below once. No uninstall is needed.

**App-only ZIP or one-time update** · Open **Settings → CFW → Install and manage apps**. Select **+ Sport Display** for a new install or **Sport Display → Update to 0.3.2** for an update. Select **+ Sport Link** as well if it is missing. Restart CIC after both installs.

Both ZIPs include **Sport Link**. It starts automatically with CIC and can recover engine readings on some units that repeatedly show `OPEN FAILED 81` and `UNKNOWN`. [How it works](docs/transport.md)

Check `CFWINSTALL.TXT` on the combined stick. If it says `APP_KEPT sport-display` with an older version, use the menu update above.

Open **Vehicle Information → Sport Display**. [Missing readings?](docs/diagnostics.md)

## Vehicle compatibility

CFW's Live Monitor provides **85 profiles** across 77 primary and 8 secondary controllers.

| Source inventory | Chassis examples with matching data |
|---|---|
| E series | E46, E53, E60, E63, E65, E68, E70, E71, E72, E83, E84, E85, E87, E89, E90 |
| F series | F01, F04, F10, F15, F20, F25, F30, F56, F80 |

[Find your engine and available readings](docs/profiles.md). Make sure CIC HIGH is fitted in your car. Available readings depend on the ECU and the diagnostic connection.

## Refresh rate

Sport Display 0.2.4 ran for one simulated hour per theme in each view on stock CFW 0.12.4. Average FPS counts only visible image changes.

| Theme | Standard FPS | Turbo FPS |
|---|---:|---:|
| Sport | 42.8 | 45.4 |
| Race | 35.1 | 36.1 |
| Segment | ≈30.00 | 37.4 |
| Stuttgart | 38.8 | 37.1 |
| Amber | 39.1 | 42.2 |
| M Track | 40.0 | 39.2 |

[Benchmark notes and CPU estimates](docs/performance.md) · [Build from source](docs/build.md)

## Credits and license

Thanks to **José ([@josemalm32](https://github.com/josemalm32))** for [CIC Plugin Framework](https://github.com/josemalm32/cic-plugin-framework) and [Live Monitor](https://github.com/josemalm32/cic-live-monitor), which supply the runtime, ECU profiles and decoding. Additional readings draw on [BMW CIC Sport Data](https://github.com/wangshihao0726-lang/bmw-cic-sport-data).

**Noncommercial use only.** [PolyForm Noncommercial 1.0.0](LICENSE.md) · [Third-party terms and notices](docs/LICENSING.md)
