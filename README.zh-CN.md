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

## U 盘安装

适用于 **1280 × 480 的 CIC HIGH**。请确认已启用 `REMOTE_HMI=aktiv`，并准备一个 FAT32 格式的 U 盘。在 **Releases** 中按下方情况选择**一个**安装包，将压缩包内的文件直接解压到 U 盘根目录。

### 首次安装，或从旧版 CFW 升级

1. 下载 **`Sport-Display-0.2.2-rc.3-with-CFW-0.12.0.zip`**。解压后，U 盘根目录应能直接看到 `copie_scr.sh`、`CFW/` 和 `plugins/`。
2. 等 iDrive 启动后，将 U 盘插入手套箱内的 USB 接口。[CFW 安装程序](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.0/docs/user/install.md) 会一并安装框架和应用。等待安装完成、主机重启即可。

### 已安装 CFW 0.12.0

1. 下载 **`Sport-Display-0.2.2-rc.3-app.zip`**。解压后，确认 U 盘中存在 `plugins/sport-display/plugin.ini`。
2. 插入 U 盘，进入 **设置 → CFW → Install and manage apps → + Sport Display**。如需更新，选择 **Sport Display → Update to 0.2.2-rc.3**。

两种方式安装完成后，都可以直接从 **车辆信息 → Sport Display** 打开应用。[读数缺失怎么办？](docs/diagnostics.md#简体中文)

## 车型适配

CFW 的 Live Monitor 提供 **85 份配置**，涵盖 77 个主控和 8 个副控。

| 系列 | 数据库中有对应读数的底盘示例 |
|---|---|
| E 系列 | E46、E53、E60、E63、E65、E68、E70、E71、E72、E83、E84、E85、E87、E89、E90 |
| F 系列 | F01、F04、F10、F15、F20、F25、F30、F56、F80 |

[按发动机和 ECU 查询可用读数](docs/profiles.md)。请确认您的车辆已配备 CIC HIGH。

## 刷新表现

每款主题在原版 CFW 环境下模拟行驶一小时，只统计画面实际发生变化的帧。

| 主题 | 平均帧率（FPS） |
|---|---:|
| Sport | 42.8 |
| Race | 35.1 |
| Segment | ≈30.00 |
| Stuttgart | 38.9 |
| Amber | 39.1 |
| M Track | 40.0 |

[测试方法和 CPU 占用估算](docs/performance.md) · [从源码构建](docs/build.md)

## 致谢与许可

感谢 **José（[@josemalm32](https://github.com/josemalm32)）** 开发的 [CIC Plugin Framework](https://github.com/josemalm32/cic-plugin-framework) 和 [Live Monitor](https://github.com/josemalm32/cic-live-monitor)，为本项目提供运行框架、发动机配置和数据解码逻辑。部分补充读数参考了 [BMW CIC Sport Data](https://github.com/wangshihao0726-lang/bmw-cic-sport-data)。

**仅限非商业用途。** [PolyForm Noncommercial 1.0.0](LICENSE.md) · [第三方许可及声明](docs/LICENSING.md)
