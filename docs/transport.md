# Diagnostic transport on stock CFW 0.12.7

Sport Display 0.3.2 starts on [CFW’s shared diagnostic service](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/src/diag/moip.c). Both USB packages include **Sport Link** for CIC units where the normal MOST-over-IP connection repeatedly fails before network status arrives. The CFW runtime and `cfwdiagd` stay unchanged.

## Using Sport Link

After installing both plugins, restart CIC. Open **Vehicle Information → Sport Display** as usual. Tilt up for Settings, then right for [Diagnostics](diagnostics.md). With the engine idling, allow about a minute. The header shows the route.

| Header | Meaning |
|---|---|
| MOIP | Sport Display is using or checking the stock service. |
| MTP03 TRY | Two stock attempts returned `OPEN FAILED 81` with `UNKNOWN`. Sport Display has requested a trial. The last stock error remains visible. |
| MTP03 | The native route supplied a valid engine speed, coolant or oil reading. Check each channel separately. |

If the trial fails, Sport Display returns to the stock service. Speed and range can keep arriving from CIC independently. Check **Settings → Sport Link** if the trial never connects. A stopped helper can be restarted from that menu. Removing Sport Link through CFW restores stock-only operation. Close other diagnostic apps before testing. The helper cannot coordinate requests from unrelated clients.

## How the routes work

The [stock app API](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/include/cicfw/app.h) has no native channel selector. A small CFW module starts a separate worker. Only that process uses [native QNX messaging](https://github.com/wangshihao0726-lang/bmw-cic-sport-data/tree/38fd8459d28dad42efdf0e171bb5afa7a91427bd). No CFW fork, marker file, USB connection or manual transport selection is needed during normal use.

- The dashboard retries after the stock service’s three-second backoff. A network-off indication, timeout code 83, unmatched profile or refused measurement does not initiate a trial. Missing and prematurely closed stock connections can both produce code 81.
- During the trial the dashboard pauses its stock queries. Sport Link requires two advancing heartbeats, a directed KWP or UDS engine identification and a valid engine sample. It uses the same profiles and decoding as the dashboard. One tester is active at a time. A car that requires another simultaneous tester for body readings may supply fewer values.
- The plugins exchange demand and decoded data through `link32.req` and `link32.dat` in the app data directory. These bounded temporary files contain no VIN, raw requests or raw replies. Interruptions can leave a file behind. Session checks, checksums and a 450 ms freshness limit reject old or incomplete responses. The heartbeat expires after 2.2 seconds. An unresponsive worker is supervised separately.
- After a failure the app allows pending native operations to finish before resuming stock queries. It waits at least 30 seconds within that visible session before another native trial. Missing or stale readings are never filled with simulated values.

An [E84 report](https://github.com/josemalm32/cic-plugin-framework/issues/36) describes success with a modified diagnostic service. Sport Link is a separate implementation. The [host and SH-4 tests](build.md#sport-link-tests) use simulated vehicle responses. A photo of `81 / UNKNOWN` cannot establish whether the particular CIC exposes a working native route. The optional [one-shot test](mtp03.md) and the [development service patch](hybrid.md) remain separate.

## 简体中文

安装 Sport Display 和 Sport Link 后重启 CIC。正常打开 **车辆信息 → Sport Display**，向上推旋钮进入设置，再向右推打开诊断页。停车怠速等候约一分钟。`MOIP` 表示正在使用原版 CFW 通道。若连续两次出现 `OPEN FAILED 81` 和 `UNKNOWN`，应用会自动尝试备用通道，标题栏显示 `MTP03 TRY`。收到有效转速、水温或油温后显示 `MTP03`。

试连失败时会自动返回原通道。车速和续航可以独立更新。如始终无法连接，请在 **设置 → Sport Link** 中查看运行状态，并退出其他诊断应用。此功能无需修改 CFW，实际可用读数取决于主机和车辆。
