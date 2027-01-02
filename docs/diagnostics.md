# Missing readings

[简体中文](#简体中文)

On Race and M Track, **NO DATA** means RPM, oil and coolant are all unavailable. **OIL --** means the app has RPM or coolant but no current oil temperature. A high coolant warning takes priority. Fuel and voltage can appear independently.

### Start with a photo

In Sport Display 0.3.2, **tilt up** to open Settings, then **tilt right** from any row to open Diagnostics. With the car parked and the engine idling, allow 60 seconds for identification and retries. Press the controller to hold the screen and photograph it. Press again to resume. **BACK** or a left tilt returns to the same setting with your edits intact.

The header shows the active route. **MOIP** uses stock CFW. **MTP03 TRY** means the app has requested the alternate route. The last stock error remains visible during this step. **MTP03** appears once an engine reading arrives. On a lost connection, look for **LOST** and the last known profile. If the error repeats, check that **Settings → Sport Link** shows **Sport Link running** and close other diagnostic clients before retrying.

The page works with logging off. It shows the app version, connection, engine identification and seven channel states. It displays no VIN or serial number. Holding the page leaves polling running. Please include the CFW version separately if known.

| What you see | What it means |
|---|---|
| `CHECKING` or `WAITING` | The first result is pending. A connection attempt can take several seconds. |
| `UNAVAILABLE` | The diagnostic service was unavailable or refused or cancelled a request. |
| `OPEN FAILED 81` | The connection failed to open. `UNKNOWN` means CFW could not establish the network state. This alone cannot identify the transport. |
| `OPEN FAILED 82` or `83` | The network reported off (82), or setup timed out (83). |
| `OPEN` and `NO REPLY` | CFW opened a connection. The requested controller did not answer. |
| `OPEN` and `MOST ERROR` | CFW reported an error on an individual request. The connection can remain open. |
| `UNMATCHED` | The ECU replied with an ID outside the available profiles. Include the ECU ID row in the photo. |
| `EXACT` or `COMPATIBLE` | The app selected a profile. Check whether the individual readings are live, rejected, invalid or unsupported. |
| `LIVE` or `STALE` | The display has a current sample, or a previous sample has expired. |

**Last profile** and **Last ECU ID** refer to the last successful identification during this session. They can remain visible during a retry. A code such as `SETUP 2C / 31` means the controller refused measurement setup. `READ 21 / 31` means it refused the read. A timeout provides no such detail. A live standard reading may appear even without a recognized profile.

**Last probe** shows the last reported tester and responder in hexadecimal. **ECU ID** shows the protocol, address and identification codes. A dash means no detail was reported. Speed and range can arrive directly from CIC even if all five diagnostic readings are missing. The small labels beside them describe the last CIC event. A parked zero alone cannot confirm moving speed.

If the problem persists, close Sport Display and check RPM in Live Monitor separately if installed. The [transport notes](transport.md) explain what the connection results can establish.

### Black screen on launch

If the screen stays black or part of the BMW menu remains visible, the diagnostics page may be unreachable. Use the log export below with logging enabled **before** opening Sport Display. While parked, record whether the first launch after boot and the next launch behave differently. Note whether CarPlay was active, whether any gauges appeared and when you pressed MENU. A short video helps.

Include the redacted portion of `CFWLOGS/sport-display/plugin.log` from opening the app to exiting it. Keep the `startup`, `font-read`, `overlay`, `cfw:`, `app:` and `cpu:` lines if present. From the same interval in `CFWLOGS/framework.log`, include only the relevant `enter`, `visibility`, `route focus`, `focus return` and camera events. Omit personal information. The startup markers first appear in the 0.3.0 build with launch recovery.

| Last event or message | What to check |
|---|---|
| `scene-ready` without `open` | The initial scene loaded before the fullscreen callback. Check CFW screen guard, overlay and visibility logs. |
| `first-paint-requested` without `tick-after-first-paint` | Look for an exit, timeout or loss of focus before the next visible tick. |
| `queued-draw-recovered` | The app picked up a pending draw. A following `content` line indicates a frame changed. |
| `draw-timeout` | A draw did not complete while the app was visibly waiting for eight seconds. The app requested a clean exit. |
| `full-refresh-requested` | The app requested the complete image at the end of startup. CFW cannot confirm what reached the physical screen. |

### Optional logs

1. Confirm the update in the [USB instructions](../README.md#usb-installation), then enable **Settings → CFW → Logging** before opening **Vehicle Information → Sport Display**.
2. With the car parked and the engine idling, leave Sport open for 60 seconds. Photograph the readings and press **BACK**.
3. Use the full CFW installer USB with `copie_scr.sh` at the root. Add an empty file named `logs_only` inside `CFW/`, with no extension. Confirm the exact path is `CFW/logs_only` before inserting the stick. The app-only ZIP lacks the export script. [CFW log export guide](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/docs/user/install.md#logs)
4. For missing readings, share the latest `Sport Display:` lines from `CFWLOGS/sport-display/plugin.log`, the photo, chassis and engine. Include the relevant lines from `CFWLOGS/cfwdiagd/plugin.log` and `CFWLOGS/sport-link/plugin.log` if present. For launch problems, include the excerpts listed [above](#black-screen-on-launch). Remove personal information, including the VIN and serial numbers. Restore your previous logging setting.

| Log entry | Meaning |
|---|---|
| `connection=open` | The diagnostic service opened a route. The responder may be another controller. |
| `open-failed` or `connection-lost` | CFW could not open the connection or lost it during a request. |
| `MOST-error` | One request failed. For fuel and voltage, check whether a later request succeeded. |
| `ID … result=timeout` | No reply to this identification request. Check the other protocol and address too. |
| `ID … result=unmatched` | An identity arrived without a matching profile. The index and variant help identify the gap. |
| `ID … result=exact` or `compatible` | A profile loaded. Check the following lines for each reading. |
| `negative-reply` or `invalid-reply` | The ECU declined the request or the reply failed validation. A later `result=ok` can indicate recovery. |
| `discovery … confirm-directly` | A controller replied to a group request. The next individual reply must confirm its identity. |
| `discovery … no-engine-reply` | This route produced no usable engine ID for that protocol. The app can retry on the same route. |
| `speed … result=ok` | A separate engine ECU request supplied vehicle speed in km/h. |

### F11 N47

Check the voltage and fuel lines for `result=ok` after any `MOST-error`. The first `speed event` and `range event` lines describe which messages arrived. A stationary car may report zero. Look at Race for all seven readings. If a switch fails, include the names of the two themes and any `theme load failed` line.

### E84 N20

CIC can send speed and range directly even when the engine controller cannot be reached. If a moving speed message expires, an identified Bosch MEVD174K can also supply speed through a separate request.

Check the whole sequence. A body response with repeated engine timeouts can indicate a route issue. An unmatched ID or rejected measurement can produce the same display. A successful engine probe may follow an earlier body reply on CFW 0.12.7. During a temporary outage, the app can retry the previously working primary engine ID while waiting for the next full scan. If the engine stays silent, an optional [standalone mtp03 test](mtp03.md) can help compare routes.

Repeated `connection=open-failed` with `reason=81 network=unknown` means the diagnostic connection failed before network status was known. It cannot establish the cause or whether the unit has an alternative transport. Check the CIC build and whether Live Monitor can read RPM separately. [Known connection issue](https://github.com/josemalm32/cic-plugin-framework/issues/23)

## 简体中文

Race 和 M Track 显示 **NO DATA** 时，转速、机油温度和冷却液温度均无有效读数。显示 **OIL --** 时，已收到转速或水温，但缺少油温。水温过高时优先显示警告。油量和电压可独立显示。

### 先拍一张诊断页面

尝试过 MTP03 的车辆可同时提供 `CFWLOGS/sport-link/plugin.log` 中的相关日志。

在 Sport Display 0.3.2 中，**向上推旋钮**打开设置，再从任意一行**向右推旋钮**打开 Diagnostics。停车怠速，等待 60 秒，让车机完成识别和重试。按下旋钮定格画面后拍照，再按一次恢复刷新。按 **BACK** 或向左推旋钮可返回之前的设置项，未保存的修改会保留。

标题栏会显示当前通道。**MOIP** 表示使用原版 CFW。**MTP03 TRY** 表示正在尝试备用通道，此时仍显示上一次的连接错误。收到发动机读数后会显示 **MTP03**。若连接中断，页面可显示 **LOST** 和上一次匹配的配置。若错误反复出现，请确认 **设置 → Sport Link** 中显示 **Sport Link running**，退出其他诊断应用后再试。

无需开启日志。页面显示应用版本、连接状态、发动机电脑识别结果和七项读数状态，不显示车架号或序列号。定格期间后台仍会读取数据。如知道 CFW 版本，请一并告知。

| 页面显示 | 含义 |
|---|---|
| `CHECKING` 或 `WAITING` | 正在等待首次结果，连接可能需要数秒。 |
| `UNAVAILABLE` | 诊断服务不可用，或请求被拒绝或取消。 |
| `OPEN FAILED 81` | 无法建立连接。`UNKNOWN` 表示尚未获知网络状态，仅凭此项无法确定可用的诊断通道。 |
| `OPEN FAILED 82` 或 `83` | 网络报告已关闭（82），或连接初始化超时（83）。 |
| `OPEN` 且显示 `NO REPLY` | 已建立连接，但目标控制器未响应。 |
| `OPEN` 且显示 `MOST ERROR` | CFW 报告单次请求出错，连接仍可能正常。 |
| `UNMATCHED` | 收到了控制器标识，但没有匹配的配置。请拍全 ECU ID 一行。 |
| `EXACT` 或 `COMPATIBLE` | 已匹配配置，可查看每项读数是否有效、被拒绝或不支持。 |
| `LIVE` 或 `STALE` | 当前有有效读数，或之前的读数已过期。 |

**Last profile** 和 **Last ECU ID** 表示本次运行中最近一次成功识别的控制器，重试期间仍可查看。`SETUP 2C / 31` 表示控制器拒绝建立测量项，`READ 21 / 31` 表示控制器拒绝读取。超时无法区分具体环节。即使没有匹配到专用配置，也可能通过标准请求获得部分实时数据。

**Last probe** 显示上次探测时的测试端和响应端地址，均为十六进制。**ECU ID** 显示协议、地址和识别码。横线表示未获取该信息。即使五项诊断读数全部缺失，车机仍可能直接提供车速和续航。旁边的小字表示最近一次车机消息的类型。静止时显示零，无法确认行驶中能否读到车速。

若问题持续，且车上已安装 Live Monitor，请先退出 Sport Display，再单独打开 Live Monitor，确认能否读取转速。

### 启动时黑屏

如果画面一直是黑的，或仍能看到一部分宝马原车界面，可能无法进入诊断页面。请按下方说明，**先开启日志，再打开 Sport Display**。停车后对比车机刚启动时首次打开和再次打开的表现。请说明当时 CarPlay 是否正在使用、是否出现过仪表画面，以及何时按下 MENU。也可以录一段短视频。

请提供 `CFWLOGS/sport-display/plugin.log` 中从打开到退出应用的相关片段，保留 `startup`、`font-read`、`overlay`、`cfw:`、`app:` 和 `cpu:` 等行。另请提供同一时段 `CFWLOGS/framework.log` 内与 `enter`、`visibility`、`route focus`、`focus return` 和倒车影像相关的记录。请先删除个人信息。启动阶段的日志从包含黑屏恢复功能的 0.3.0 版开始提供。

| 最后的事件或提示 | 排查方向 |
|---|---|
| 出现 `scene-ready` 后没有 `open` | 初始场景已加载。请检查 CFW 的屏幕保护进程、图层及可见性日志。 |
| 出现 `first-paint-requested` 后没有 `tick-after-first-paint` | 请检查下一次画面刷新前是否已退出、超时或失去焦点。 |
| `queued-draw-recovered` | 应用已接手尚未开始的绘制任务。随后出现 `content` 表示画面内容已更新。 |
| `draw-timeout` | 应用在前台连续等待绘制完成达 8 秒，已请求退出。 |
| `full-refresh-requested` | 启动动画结束时应用已请求刷新整个画面。CFW 无法确认实际屏幕显示结果。 |

### 可选的日志导出步骤

1. 按[安装说明](../README.zh-CN.md#u-盘安装)确认应用已更新，再打开 **设置 → CFW → Logging**，再进入 **车辆信息 → Sport Display**。
2. 停好车，保持发动机怠速，在 Sport 主题停留 60 秒。拍下仪表读数，按 **BACK** 退出。
3. 使用完整版 CFW 安装 U 盘，根目录应有 `copie_scr.sh`。在 `CFW` 文件夹中创建名为 `logs_only` 的空文件，不加扩展名。插入前确认完整路径为 `CFW/logs_only`。独立应用包不含日志导出脚本。[CFW 日志导出说明](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/docs/user/install.md#logs)
4. 若缺少读数，请分享 `CFWLOGS/sport-display/plugin.log` 中本次测试含有 `Sport Display:` 的行、仪表照片、底盘代号和发动机型号。使用 0.12.7 时，如有 `CFWLOGS/cfwdiagd/plugin.log`，可附上同一时段的相关行。若启动时黑屏，请按上方说明提供相关片段，注意隐去个人信息。无需提供车架号、序列号或完整日志。测试后可恢复原来的日志设置。

`timeout` 表示本次请求未收到回复，`unmatched` 表示收到了控制器标识但没有匹配的配置。看到 `exact` 或 `compatible` 后，请继续查看每项读数是否出现 `result=ok`。


### F11 N47

如果电压或油量出现 `MOST-error`，请继续查看后续请求是否出现 `result=ok`。`speed event` 和 `range event` 会记录首次收到的车速及续航消息格式。车辆静止时车速可能为零。Race 主题可同时查看七项读数。如果切换时黑屏，请提供切换前后的主题名称及含有 `theme load failed` 的日志行。

### E84 N20

即使发动机电脑无法连接，CIC 也可能直接提供车速和续航。行驶中的车速消息过期后，若已识别出博世 MEVD174K 控制器，应用还会尝试单独读取车速。

请查看本次测试的全部相关日志。车身控制器有响应而发动机电脑反复超时，可能是诊断通道问题。识别不到配置或读数请求被拒绝也会产生相似症状。CFW 0.12.7 收到车身控制器的回复后，仍可能继续找到发动机电脑。数据短暂中断时，应用可在等待下一轮完整扫描期间，提前重试之前成功的发动机识别请求。若发动机电脑始终无响应，可单独运行 [mtp03 测试工具](mtp03.md#简体中文)对比两个通道。

如果反复出现 `connection=open-failed` 和 `reason=81 network=unknown`，表示在获知网络状态之前，诊断连接就已失败。仅凭这两项无法判定原因或是否存在备用通道。请记录 CIC 软件版本，并单独打开 Live Monitor 查看能否读到转速。[已知连接问题](https://github.com/josemalm32/cic-plugin-framework/issues/23)
