# Sport Display

[English](README.md) · **简体中文**

为宝马原厂 **CIC HIGH** 宽屏设计的六款全屏仪表。进入 **车辆信息 → Sport Display**，旋转 iDrive 旋钮切换主题，按 **BACK** 退出。

| Sport | Race |
|:---:|:---:|
| ![Sport 荧光黄绿色弧形转速表](docs/images/sport.png) | ![Race 横贯屏幕的蓝色转速尺](docs/images/race.png) |
| **Segment** | **Stuttgart** |
| ![Segment 单色液晶温度显示](docs/images/segment.png) | ![Stuttgart 五连仪表](docs/images/stuttgart.png) |
| **Amber** | **M Track** |
| ![Amber 琥珀色点阵仪表](docs/images/amber.png) | ![M Track 红蓝斜向刻度](docs/images/m-track.png) |

## 视图与单位

- **按下旋钮**，在当前主题的标准视图和 Turbo 视图之间切换。Turbo 可显示相对大气压的增压压力、峰值增压和进气温度，具体读数取决于发动机控制单元。
- **向上推旋钮**打开设置。可选公制或美制，也可分别设置车速、距离、温度、燃油量和压力的单位。旋转选择，按下更改，选择 **Apply settings** 保存，按 **BACK** 取消。
- 在 Turbo 视图中**向下推旋钮**可重置峰值。默认仅记录 Turbo 视图中采样到的最高正增压值。选择 **Peak recording → All views** 可在标准视图中继续采样。
- 在设置中**向右推旋钮**进入[诊断页面](docs/diagnostics.md#简体中文)。按下旋钮可定格画面以便拍照，再按一次恢复刷新。按 **BACK** 返回设置。

## U 盘安装

适用于 **1280 × 480 的 CIC HIGH**，请确认已启用 `REMOTE_HMI=aktiv`。从 Releases 中选**一个**安装包，解压到空白 FAT32 U 盘根目录。等 iDrive 启动后，将 U 盘插入手套箱内的 USB 接口。

| 当前情况 | 安装包 |
|---|---|
| 首次安装或更新应用及 CFW | `Sport-Display-0.3.2-with-CFW-0.12.7.zip` |
| 已安装 CFW 0.12.7，只需安装或更新应用 | `Sport-Display-0.3.2-app.zip` |

**整合包** · [CFW 安装程序](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.7/docs/user/install.md) 会自动启动。请等待安装结束，如主机重启，等重启完成。首次安装或从 RC1（`0.2.2`）、`0.2.3`、`0.2.4`、`0.3.0` 或 `0.3.1` 升级时，应用会自动安装或更新。

**从 RC2 或 RC3 升级** · CFW 会跳过版本号为 `0.2.2-rc.2` 或 `0.2.2-rc.3` 的应用。请保留同一只 U 盘，按下方步骤在菜单中手动更新一次，无需卸载旧版。

**独立应用包或一次性手动更新** · 进入 **设置 → CFW → Install and manage apps**。首次安装选择 **+ Sport Display**，升级选择 **Sport Display → Update to 0.3.2**。如果尚未安装 Sport Link，请同时选择 **+ Sport Link**。两项都安装完成后，重启 CIC。

两个安装包均包含 **Sport Link**，随车机自动启动。部分主机反复显示 `OPEN FAILED 81` 和 `UNKNOWN` 时，应用会尝试通过备用通道读取发动机数据。[工作原理](docs/transport.md)

使用整合包后，可查看 U 盘中的 `CFWINSTALL.TXT`。若 `APP_KEPT sport-display` 后显示的仍是旧版本，请按上方菜单步骤更新应用。

安装后从 **车辆信息 → Sport Display** 打开应用。[读数缺失怎么办？](docs/diagnostics.md#简体中文)

## 车型适配

CFW 的 Live Monitor 提供 **85 份配置**，涵盖 77 个主控和 8 个副控。

| 系列 | 数据库中有对应读数的底盘示例 |
|---|---|
| E 系列 | E46、E53、E60、E63、E65、E68、E70、E71、E72、E83、E84、E85、E87、E89、E90 |
| F 系列 | F01、F04、F10、F15、F20、F25、F30、F56、F80 |

[按发动机和 ECU 查询可用读数](docs/profiles.md)。请确认您的车辆已配备 CIC HIGH。具体可用读数取决于发动机控制单元和诊断连接。

## 刷新表现

以下是 Sport Display 0.2.4 在原版 CFW 0.12.4 上的模拟结果。每款主题在两种视图下各模拟行驶一小时，平均帧率只统计画面实际发生变化的帧。

| 主题 | 标准视图 FPS | Turbo 视图 FPS |
|---|---:|---:|
| Sport | 42.8 | 45.4 |
| Race | 35.1 | 36.1 |
| Segment | ≈30.00 | 37.4 |
| Stuttgart | 38.8 | 37.1 |
| Amber | 39.1 | 42.2 |
| M Track | 40.0 | 39.2 |

[测试方法和 CPU 占用估算](docs/performance.md) · [从源码构建](docs/build.md)

## 致谢与许可

感谢 **José（[@josemalm32](https://github.com/josemalm32)）** 开发的 [CIC Plugin Framework](https://github.com/josemalm32/cic-plugin-framework) 和 [Live Monitor](https://github.com/josemalm32/cic-live-monitor)，为本项目提供运行框架、发动机配置和数据解码逻辑。部分补充读数参考了 [BMW CIC Sport Data](https://github.com/wangshihao0726-lang/bmw-cic-sport-data)。

**仅限非商业用途。** [PolyForm Noncommercial 1.0.0](LICENSE.md) · [第三方许可及声明](docs/LICENSING.md)
