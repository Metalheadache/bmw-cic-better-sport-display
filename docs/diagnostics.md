# Missing readings

[简体中文](#简体中文)

On Race and M Track, **NO DATA** means RPM, oil and coolant are all unavailable. **OIL --** means the app has RPM or coolant but no current oil temperature. A high coolant warning takes priority. Fuel and voltage can appear independently.

1. Confirm the update in the [USB instructions](../README.md#usb-installation), then enable **Settings → CFW → Logging** before opening **Vehicle Information → Sport Display**.
2. With the car parked and the engine idling, leave Sport open for 60 seconds. Photograph the readings and press **BACK**.
3. Use the full CFW installer USB with `copie_scr.sh` at the root. Add an empty file named `logs_only` inside `CFW/`, with no extension. Confirm the exact path is `CFW/logs_only` before inserting the stick. The app-only ZIP lacks the export script. [CFW log export guide](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.4/docs/user/install.md#logs)
4. In `CFWLOGS/sport-display/plugin.log`, find the latest lines containing `Sport Display:`. Share just those lines after reviewing them, the photo, chassis and engine. Leave out the VIN, serial numbers and other logs. Restore your previous logging setting.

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

A parked car can report zero about once a second. A nonzero eight-byte HMI event triggers a separate vehicle speed read on identified Bosch MEVD174K units. Speed stays blank if all supported methods fail. The app never treats an uncalibrated number as km/h.

Check the whole sequence. A body response with repeated engine timeouts can indicate a route issue. An unmatched ID or rejected measurement can produce the same display. A successful engine probe may follow an earlier body reply on CFW 0.12.4.

Repeated `connection=open-failed` with `reason=81 network=unknown` means the diagnostic connection failed before network status was known. It cannot establish the cause or whether the unit has an alternative transport. Check the CIC build and whether Live Monitor can read RPM separately. [Known connection issue](https://github.com/josemalm32/cic-plugin-framework/issues/23)

## 简体中文

Race 和 M Track 显示 **NO DATA** 时，转速、机油温度和冷却液温度均无有效读数。显示 **OIL --** 时，已收到转速或水温，但缺少油温。水温过高时优先显示警告。油量和电压可独立显示。

1. 按[安装说明](../README.zh-CN.md#u-盘安装)确认应用已更新，再打开 **设置 → CFW → Logging**，再进入 **车辆信息 → Sport Display**。
2. 停好车，保持发动机怠速，在 Sport 主题停留 60 秒。拍下仪表读数，按 **BACK** 退出。
3. 使用完整版 CFW 安装 U 盘，根目录应有 `copie_scr.sh`。在 `CFW` 文件夹中创建名为 `logs_only` 的空文件，不加扩展名。插入前确认完整路径为 `CFW/logs_only`。独立应用包不含日志导出脚本。[CFW 日志导出说明](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.4/docs/user/install.md#logs)
4. 打开 `CFWLOGS/sport-display/plugin.log`，找到本次测试中含有 `Sport Display:` 的行。检查并隐去个人信息后，只需分享这些行、仪表照片、底盘代号和发动机型号。无需提供车架号、序列号或完整日志。测试后可恢复原来的日志设置。

`timeout` 表示本次请求未收到回复，`unmatched` 表示收到了控制器标识但没有匹配的配置。看到 `exact` 或 `compatible` 后，请继续查看每项读数是否出现 `result=ok`。


### F11 N47

如果电压或油量出现 `MOST-error`，请继续查看后续请求是否出现 `result=ok`。`speed event` 和 `range event` 会记录首次收到的车速及续航消息格式。车辆静止时车速可能为零。Race 主题可同时查看七项读数。如果切换时黑屏，请提供切换前后的主题名称及含有 `theme load failed` 的日志行。

### E84 N20

停车时，车机可能每秒发送一次零车速。对于已识别的博世 MEVD174K 发动机控制器，收到非零的八字节车速消息后，应用会单独读取以 km/h 为单位的车速。如果所有读取方式都失败，车速栏会显示横线。

请查看本次测试的全部相关日志。车身控制器有响应而发动机电脑反复超时，可能是诊断通道问题。识别不到配置或读数请求被拒绝也会产生相似症状。CFW 0.12.4 收到车身控制器的回复后，仍可能继续找到发动机电脑。

如果反复出现 `connection=open-failed` 和 `reason=81 network=unknown`，表示在获知网络状态之前，诊断连接就已失败。仅凭这两项无法判定原因或是否存在备用通道。请记录 CIC 软件版本，并单独打开 Live Monitor 查看能否读到转速。[已知连接问题](https://github.com/josemalm32/cic-plugin-framework/issues/23)
