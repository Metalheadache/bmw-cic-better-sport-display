# Sport Display MTP Test · 0.3.2

[简体中文](#简体中文)

This optional test checks whether the CIC's native mtp03 channel can identify the engine and return two RPM readings. It runs once, separately from Sport Display. Neither dashboard ZIP installs it. It does not change how the gauges get data.

**Experimental build for stock [CFW 0.12.7](https://github.com/josemalm32/cic-plugin-framework/releases/tag/v0.12.7).** Upstream marks this CFW as a pre-release. The test has run in simulations only. Before repeating it, archive the previous `MTP03.TXT` on your computer and remove the old copy from the stick. The actual CIC loader, channel and vehicle response still need verification. See [build notes](build.md#standalone-mtp03-test).

### Compare the two routes

1. Park outside and leave the engine idling. Open Sport Display 0.3.2, tilt up for Settings and right for [Diagnostics](diagnostics.md). Wait 60 seconds and photograph the page. Record the installed CFW version.
2. Close Sport Display and all diagnostic clients, including any background logging or monitoring clients. If they need to stay active, skip this test.
3. Extract **only** `Sport-Display-0.3.2-mtp03-test.zip` to an empty FAT32 USB stick. Check that `MTP03.OK` and `plugins/` are at the root. Leave the marker unchanged. Insert the stick into the glovebox USB port.
4. Go to **Settings → CFW → Install and manage apps → + Sport Display MTP Test**. Restart if prompted. Keep the stick connected.
5. Wait at least **70 seconds** after the last diagnostic client closes. Choose **Vehicle Information → Sport Display MTP Test → Open** once. No gauge screen appears. Leave other diagnostic apps closed and wait **40 seconds**.
6. Read `MTP03.TXT` at the USB root. Share the last complete block from `BEGIN` through `END` with the photo. The test reports status, ECU identifiers and RPM. It saves no VIN or raw messages. Remove the test from **Install and manage apps** when finished.

The marker enables USB reporting. The menu command starts the test. A missing file or incomplete block is inconclusive. If CFW logging was enabled, check `CFWLOGS/sport-mtp-test/plugin.log` using the [log export guide](diagnostics.md#optional-logs). A loader failure can occur before the first line.

### Interpret the report

| Result | Meaning |
|---|---|
| `RPM_OK` | Two positive, plausible readings from the same request type. Compare them with idle RPM. Other gauges and sustained updates remain untested. |
| `ID_ONLY`, `ONE_SAMPLE`, `ZERO_RPM` | The engine replied. RPM was unconfirmed, sampled once or zero. Some ECUs such as MSS60 may need a different measurement method. |
| `NO_ID` | No usable engine identity on this attempt. Include both lines if a second tester ran. |
| `BUSY_OR_UNAVAILABLE` | The stock service may still be active or the idle check failed. Do not force it to stop. |
| `NO_RX`, `NO_TX` | A named QNX channel could not be opened. This alone cannot establish that the channel is absent. |
| `WATCHDOG_UNAVAILABLE`, `CLOCK_ERROR` | The process could not start its timeout guard or lost its clock. Check the CFW log before retrying. |
| Other results | Share the complete block to distinguish a network, timing or message error. |

Only the engine controller is queried. Requests are limited to identification and reading RPM. A temporary loopback socket checks for the stock service before registration and requests. The check cannot prevent another client from starting. The test never replaces the service, defines measurement blocks or switches the dashboard to mtp03.

## 简体中文

此工具用于检查 CIC 能否通过原生 mtp03 通道识别发动机电脑，并连续读取两次转速。它只在手动打开时运行一次。两个仪表安装包均不包含此工具，运行后仪表仍使用原来的数据通道。

**仅供原版 CFW 0.12.7 测试。** 上游将此版本标记为预发布版。工具已通过模拟测试，仍需在实车上确认能否加载、连接和读取数据。再次测试前，请将 U 盘上原有的 `MTP03.TXT` 备份到电脑，再删除 U 盘上的旧记录。

1. 在室外停车，保持发动机怠速。打开 Sport Display 0.3.2，向上推旋钮进入设置，再向右推进入 [Diagnostics](diagnostics.md#简体中文)。等 60 秒后拍照，记下 CFW 版本。
2. 退出 Sport Display 和其他诊断软件，包括后台记录或监控程序。如果必须保持运行，请跳过本次测试。
3. 将 `Sport-Display-0.3.2-mtp03-test.zip` 单独解压到空白 FAT32 U 盘根目录。确认根目录中有 `MTP03.OK` 和 `plugins/`，请勿修改标记文件。插入手套箱 USB 接口。
4. 打开 **设置 → CFW → Install and manage apps → + Sport Display MTP Test**。如有提示，请重启车机。保持 U 盘连接。
5. 距上一个诊断程序退出至少 **70 秒**后，选择 **车辆信息 → Sport Display MTP Test → Open**，只打开一次。此时不会显示仪表画面。等待 **40 秒**，期间不要打开其他诊断软件。
6. 在 U 盘根目录打开 `MTP03.TXT`，将最后一段从 `BEGIN` 到 `END` 的完整内容和之前的照片一起发给我们。报告只记录状态、电脑识别信息和转速，不保存车架号或原始报文。测试结束后可在安装管理菜单中卸载工具。

`RPM_OK` 表示获得了两次有效转速，仍需核对是否符合实际怠速。它不能证明其他读数或持续刷新正常。`ID_ONLY`、`ONE_SAMPLE` 或 `ZERO_RPM` 表示已收到发动机电脑的回复，但尚未确认两次有效转速。`NO_ID` 表示本次未能识别发动机电脑。`BUSY_OR_UNAVAILABLE` 表示通道可能被占用或无法确认空闲，请勿强行关闭系统服务。

若出现 `WATCHDOG_UNAVAILABLE` 或 `CLOCK_ERROR`，请检查 CFW 日志。若没有报告或内容不完整，暂时无法判断原因。若之前已开启 CFW 日志，可按[日志导出说明](diagnostics.md#简体中文)查看 `CFWLOGS/sport-mtp-test/plugin.log`。
