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

## USB installation

You need **CIC HIGH at 1280 × 480**, `REMOTE_HMI=aktiv` and a FAT32 USB stick. Choose **one** ZIP from **Releases**. Extract its contents directly to the root of the stick.

### First install or upgrading from older CFW

1. Download **`Sport-Display-0.2.2-rc.3-with-CFW-0.12.0.zip`**. Check that `copie_scr.sh`, `CFW/` and `plugins/` are at the USB root.
2. Once iDrive has started, insert the stick into the glovebox USB port. The [CFW installer](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.0/docs/user/install.md) installs the framework and app together. Wait for it to finish and for the CIC to restart.

### Already running CFW 0.12.0

1. Download **`Sport-Display-0.2.2-rc.3-app.zip`**. The stick should contain `plugins/sport-display/plugin.ini`.
2. Insert the stick and open **Settings → CFW → Install and manage apps → + Sport Display**. For an update, select **Sport Display → Update to 0.2.2-rc.3**.

After either installation, open **Vehicle Information → Sport Display**. [Missing readings?](docs/diagnostics.md)

## Vehicle compatibility

CFW's Live Monitor provides **85 profiles** across 77 primary and 8 secondary controllers.

| Source inventory | Chassis examples with matching data |
|---|---|
| E series | E46, E53, E60, E63, E65, E68, E70, E71, E72, E83, E84, E85, E87, E89, E90 |
| F series | F01, F04, F10, F15, F20, F25, F30, F56, F80 |

[Find your engine and available readings](docs/profiles.md). Make sure CIC HIGH is fitted in your car.

## Refresh rate

Estimated from one simulated hour per theme on stock CFW, counting only visible image changes.

| Theme | Average FPS |
|---|---:|
| Sport | 42.8 |
| Race | 35.1 |
| Segment | ≈30.00 |
| Stuttgart | 38.9 |
| Amber | 39.1 |
| M Track | 40.0 |

[Benchmark notes and CPU estimates](docs/performance.md) · [Build from source](docs/build.md)

## Credits and license

Thanks to **José ([@josemalm32](https://github.com/josemalm32))** for [CIC Plugin Framework](https://github.com/josemalm32/cic-plugin-framework) and [Live Monitor](https://github.com/josemalm32/cic-live-monitor), which supply the runtime, ECU profiles and decoding. Additional readings draw on [BMW CIC Sport Data](https://github.com/wangshihao0726-lang/bmw-cic-sport-data).

**Noncommercial use only.** [PolyForm Noncommercial 1.0.0](LICENSE.md) · [Third-party terms and notices](docs/LICENSING.md)
