# Missing readings

[简体中文](#简体中文)

On Race and M Track, **NO DATA** means RPM, oil and coolant are all unavailable. **OIL --** means the app has RPM or coolant but no current oil temperature. A high coolant warning takes priority. Fuel and voltage can appear independently.

1. With RC3 installed, enable **Settings → CFW → Logging** before opening **Vehicle Information → Sport Display**.
2. With the car parked and the engine idling, leave Sport open for 30–60 seconds. Photograph the readings and press **BACK**.
3. Use the full CFW installer USB with `copie_scr.sh` at the root. Add an empty file named `logs_only` inside `CFW/`, with no extension. Confirm the exact path is `CFW/logs_only` before inserting the stick. The app-only ZIP lacks the export script. [CFW log export guide](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.0/docs/user/install.md#logs)
4. In `CFWLOGS/sport-display/plugin.log`, find the latest lines containing `Sport Display:`. Share just those lines after reviewing them, the photo, chassis and engine. Leave out the VIN, serial numbers and other logs. Restore your previous logging setting.

| Log entry | Meaning |
|---|---|
| `connection=open` | The diagnostic service opened a route. The responder may be another controller. |
| `open-failed`, `connection-lost` or `MOST-error` | CFW reported a connection or transport problem. |
| `ID … result=timeout` | No reply to this identification request. Check the other protocol and address too. |
| `ID … result=unmatched` | An identity arrived without a matching profile. The index and variant help identify the gap. |
| `ID … result=exact` or `compatible` | A profile loaded. Check the following lines for each reading. |
| `negative-reply` or `invalid-reply` | The ECU declined the request or the reply failed validation. A later `result=ok` can indicate recovery. |
| `discovery … confirm-directly` | A controller replied to a group request. The next individual reply must confirm its identity. |
| `discovery … no-engine-reply` | This route produced no usable engine ID for that protocol. The app can retry on the same route. |
| `speed … result=ok` | A separate engine ECU request supplied vehicle speed in km/h. |

### E84 N20

A parked car can report zero about once a second. A nonzero eight-byte HMI event triggers a separate vehicle speed read on identified Bosch MEVD174K units. Speed stays blank if all supported methods fail. The app never treats an uncalibrated number as km/h.

If fuel and voltage appear but RPM and temperatures stay blank, check for `probe-tester=FA responder=40` followed by repeated `target=12` timeouts. A body controller answered, but CFW might have selected a connection that cannot reach the engine. [CFW route selection report](https://github.com/josemalm32/cic-plugin-framework/issues/26)

## 简体中文

Race 和 M Track 显示 **NO DATA** 时，转速、机油温度和冷却液温度均无有效读数。显示 **OIL --** 时，已收到转速或水温，但缺少油温。水温过高时优先显示警告。油量和电压可独立显示。

1. 安装 RC3 后，先打开 **设置 → CFW → Logging**，再进入 **车辆信息 → Sport Display**。
2. 停好车，保持发动机怠速，在 Sport 主题停留 30 至 60 秒。拍下仪表读数，按 **BACK** 退出。
3. 使用完整版 CFW 安装 U 盘，根目录应有 `copie_scr.sh`。在 `CFW` 文件夹中创建名为 `logs_only` 的空文件，不加扩展名。插入前确认完整路径为 `CFW/logs_only`。独立应用包不含日志导出脚本。[CFW 日志导出说明](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.0/docs/user/install.md#logs)
4. 打开 `CFWLOGS/sport-display/plugin.log`，找到本次测试中含有 `Sport Display:` 的行。检查并隐去个人信息后，只需分享这些行、仪表照片、底盘代号和发动机型号。无需提供车架号、序列号或完整日志。测试后可恢复原来的日志设置。

`timeout` 表示本次请求未收到回复，`unmatched` 表示收到了控制器标识但没有匹配的配置。看到 `exact` 或 `compatible` 后，请继续查看每项读数是否出现 `result=ok`。


### E84 N20

停车时，车机可能每秒发送一次零车速。对于已识别的博世 MEVD174K 发动机控制器，收到非零的八字节车速消息后，应用会单独读取以 km/h 为单位的车速。如果所有读取方式都失败，车速栏会显示横线。

如果只有油量和电压，请查看日志中是否出现 `probe-tester=FA responder=40`，随后多次出现 `target=12` 超时。这表示车身控制器有响应，但 CFW 选中的连接可能无法访问发动机控制器。应用会在当前连接上补充识别，并用单独的请求确认发动机控制器身份。
