# Display performance · 刷新表现

Sport Display 0.2.4 ran for one simulated hour per theme in each view on stock CFW 0.12.4. All twelve runs used metric units and the same drive as [0.2.3](https://github.com/Metalheadache/bmw-cic-better-sport-display/blob/bcf1825202ed201e9542e765778d9f63b652807c/docs/performance.csv). The route covers startup, city traffic, cruising, acceleration, gear shifts, the rev limiter and shutdown. Average FPS counts only changes to the displayed image.

Sport Display 0.2.4 的六款主题均在原版 CFW 0.12.4 上使用公制单位测试。标准视图和 Turbo 视图各模拟行驶一小时，共十二小时。沿用 0.2.3 的测试路线，涵盖启动、市区、巡航、加速、换挡、高转速和关闭。平均帧率只统计画面实际发生变化的帧。

| Theme 主题 | Standard FPS | Turbo FPS | Standard CPU | Turbo CPU |
|---|---:|---:|---:|---:|
| Sport | 42.84 | 45.40 | 21.84% | 28.00% |
| Race | 35.15 | 36.12 | 25.35% | 21.40% |
| Segment | 29.99 | 37.44 | 13.39% | 16.50% |
| Stuttgart | 38.82 | 37.13 | 36.17% | 38.88% |
| Amber | 39.08 | 42.18 | 23.05% | 28.15% |
| M Track | 39.97 | 39.22 | 27.86% | 32.19% |

## Method

The lab ran the SH-4 renderer in QEMU with an SH7785 CPU model. The host ran LVGL and the stock CFW 0.12.4 graphics backend with two simulated display surfaces and the [stock frame scheduler](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.4/src/app/host.c#L968-L995). The worker prepares the next frame when free. While it handles a diagnostic request, the app thread draws the next frame. Only the app thread presents frames.

For a consistent workload, the simulated drive supplies the readings independently of query timing. The model assumes 50 ms per diagnostic job, 0.5 ms per worker draw dispatch, 594 MHz, 0.90 instructions per cycle, an 85% CPU allowance, a 1.35× conversion for host instructions, 45 MB/s framebuffer bandwidth and 1.5 ms overhead per transfer. CPU estimates cover rendering on one core and exclude diagnostics and other services.

模拟中每次诊断任务耗时 50 毫秒。工作线程空闲时绘制下一帧，忙于诊断时由应用主线程绘制。各主题使用同一组模拟读数。CPU 一栏仅估算渲染占用，实车表现和传感器更新频率可能不同。

Turbo adds modeled manifold and ambient pressure requests. Both views use the same seven base signals. The Turbo trace adds a 5 Hz pressure signal, its highest positive sample and intake air temperature. The readings and job timing are synthetic. Sensor update rates and physical CIC performance can differ.

Turbo 视图增加了模拟的进气歧管压力和大气压力请求。两种视图共用七项基础读数。Turbo 额外显示每秒采样五次的增压压力、采样到的最高正增压值和进气温度。

All 1,928,942 reference comparisons passed. See the [Standard](performance.csv) and [Turbo](performance-turbo.csv) figures. To audit the optional trace ZIP, run `python3 tools/measure.py /path/to/traces/standard` and `python3 tools/measure.py /path/to/traces/turbo`. These files are separate from the USB packages.
