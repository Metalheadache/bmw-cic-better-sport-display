# Licensing inventory

Sport Display is **source-available for noncommercial use**. Its original code, layouts, motion, project artwork, tables, screenshots, documentation and tools use [PolyForm Noncommercial 1.0.0](../LICENSE.md) to the extent owned by the contributors. Preserve [NOTICE.md](../NOTICE.md). Commercial use of Sport Display requires separate permission from the relevant rights holders. Nothing in these terms restricts independent use of third-party materials under their own licenses.

| Component | Origin and modifications | Terms carried in both USB packages |
|---|---|---|
| Original project | Six instrument faces, controller, telemetry bridge, display optimizations, precomputed graphics including `rails.bin`, tests and documentation | [License](../LICENSE.md) and [notice](../NOTICE.md) |
| CIC Plugin Framework | José, [CFW 0.12.0](https://github.com/josemalm32/cic-plugin-framework/tree/86d55c2fa03b35d49d600dfe8455794a15b0340e). SDK is a build dependency. Only the first-install ZIP includes the stock framework. | PolyForm Noncommercial 1.0.0 and [CFW notice](../licenses/CFW-NOTICE.txt) |
| Live Monitor | José, [0.9.1](https://github.com/josemalm32/cic-live-monitor/tree/4a17b4ca6ef362873eacf34f42a8b29d29266153). Pinned headers, compiled profiles, parser and selected job, speed, definition and identity routines in `app/live`. KWP also accepts a newer index of an unambiguous known variant at the same address. UDS requires an exact match. The compatibility table derives from the same revision. | PolyForm Noncommercial 1.0.0 and [Live Monitor notice](../licenses/Live-Monitor-NOTICE.txt) |
| BMW CIC Sport Data | [Telemetry, MSS60 and Bosch N20 measurement rules](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/tree/e5e4247ce2204971ac0926ff6c3200cd5adf3dda/src), adapted in `app/live/supplement.c`, `app/live/bosch.c`, `app/live/road.c`, `app/live/provider.c` and associated tests | [LicenseRef-MITNC-NC-1.0](../licenses/Sport-Data.txt) includes a noncommercial restriction and a Claude/Anthropic exclusion. Preserve its complete text. Sections 2 and 3 follow covered derivatives, including the combined app binary. |
| PlutoVG | [PlutoVG](https://github.com/sammycage/plutovg) 1.3.3 in `app/vendor` and `app/plutovg.h`, adapted for the isolated runtime, drawing caches and rasterization | [MIT](../licenses/PlutoVG.txt) |
| FreeType-derived components | PlutoVG's `plutovg-ft-*` math, raster and stroker sources. Modified for the port and optimized drawing paths. Original headers retained. | [FreeType Project License](../licenses/FTL.TXT) and project notice |
| stb_truetype | Sean Barrett, v1.26, embedded in PlutoVG | [MIT option](../licenses/stb-truetype.txt) |
| LVGL | CFW-supplied LVGL 8 runtime and headers | [MIT](../licenses/LVGL.txt) |
| Typefaces | B612 Bold, Michroma Regular, Roboto Condensed Regular/Bold, three Saira italic instances, Sofia Sans Semi Condensed Medium/SemiBold | SIL OFL 1.1 for [B612](../licenses/B612-OFL.txt), [Michroma](../licenses/Michroma-OFL.txt), [Roboto](../licenses/RobotoCondensed-OFL.txt), [Saira](../licenses/Saira-OFL.txt), [Sofia Sans](../licenses/SofiaSansSemiCondensed-OFL.txt) |
| Drawn characters | Three Bracket Num fonts, Dial Script Regular and Segment LCD artwork from the supplied design package | Custom artwork, outside the OFL font set. The contributor must control the rights to distribute these glyphs, fonts and rendered previews. |
| BMW M badge | The M Track centre graphic uses the proportions and colours of the [BMW M mark](https://www.bmw-m.com/etc.clientlibs/settings/wcm/designs/bmwcom/base/resources/ci2020/img/logo-bmw-m.svg). | BMW AG trademark. No trademark rights are granted by the project license. This project is independent of BMW AG. |

## Before public distribution

The supplied design notes describe the custom type as drawn from scratch and flag distribution of the Bracket Num and Dial Script designs for review. Review the BMW M badge separately for public distribution. Confirm the artwork rights and permission to redistribute the four TTFs and their rendered forms before publishing. No additional license for these files was present in the design package. The repository includes no CarPlay implementation, MFi materials, BMW firmware images or private vehicle logs.

The app package carries the license and all attribution files in `plugins/sport-display/`. The combined package preserves the upstream framework files and adds that directory. Distribute those files together. The [file inventory](assets.csv) lists the shipped drawing data and typefaces.
