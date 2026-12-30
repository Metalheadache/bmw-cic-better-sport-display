# Display performance · 刷新表现

All six themes were retested for Sport Display 0.2.3 on stock CFW 0.12.4. Each simulated hour covers startup, city traffic, cruising, acceleration, gear shifts, the rev limiter and shutdown. Average FPS counts only changes to the displayed image.

Sport Display 0.2.3 的六款主题均在原版 CFW 0.12.4 环境下重新测试。每款主题模拟运行一小时，涵盖启动、市区、巡航、加速、换挡、高转速和关闭。平均帧率只统计画面实际发生变化的帧。

| Theme 主题 | Average FPS 平均帧率 | Rendering CPU 估算占用 |
|---|---:|---:|
| Sport | 42.8 | 21.9% |
| Race | 35.1 | 25.4% |
| Segment | 30.0 | 13.4% |
| Stuttgart | 38.9 | 36.1% |
| Amber | 39.1 | 23.0% |
| M Track | 40.0 | 27.9% |

## Method

The lab ran the SH-4 renderer in QEMU with an SH7785 CPU model. The host ran LVGL and the stock CFW 0.12.4 graphics backend with two simulated display surfaces and the [stock frame scheduler](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.4/src/app/host.c#L968-L995). The worker prepares the next frame when free. While it handles a diagnostic request, the app thread draws the next frame. Only the app thread presents frames.

For a consistent workload, the simulated drive supplies the readings independently of query timing. The model assumes 50 ms per diagnostic job, 0.5 ms per worker draw dispatch, 594 MHz, 0.90 instructions per cycle, an 85% CPU allowance, a 1.35× conversion for host instructions, 45 MB/s framebuffer bandwidth and 1.5 ms overhead per transfer. CPU estimates cover rendering on one core and exclude diagnostics and other services.

模拟中每次诊断任务耗时 50 毫秒。工作线程空闲时绘制下一帧，忙于诊断时由应用主线程绘制。各主题使用同一组模拟读数。CPU 一栏仅估算渲染占用，实车表现和传感器更新频率可能不同。

All 985,670 reference comparisons passed. See [full figures](performance.csv). To audit the calculations, extract the optional benchmark traces and run `python3 tools/measure.py /path/to/traces`. These files are separate from the USB packages.
