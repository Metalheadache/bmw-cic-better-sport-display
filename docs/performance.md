# Display performance · 刷新表现

Each theme ran for one simulated hour, including startup, urban traffic, cruise, acceleration, shifts, limiter events and shutdown. The same deterministic inputs exercise each layout. For 0.2.2, Race, Segment and M Track were retested. The three unchanged themes retain the 0.2.1 results.

每款主题模拟运行一小时，涵盖启动、市区、巡航、加速、换挡、高转速和关闭。0.2.2 重新测试了 Race、Segment 和 M Track，其余三款主题沿用 0.2.1 的结果。

| Theme 主题 | Average FPS 平均帧率 | Rendering CPU 估算占用 |
|---|---:|---:|
| Sport | 42.8 | 21.8% |
| Race | 35.1 | 25.3% |
| Segment | 30.0 | 13.4% |
| Stuttgart | 38.9 | 36.1% |
| Amber | 39.1 | 23.0% |
| M Track | 40.0 | 27.9% |

## Method

The lab ran the SH-4 renderer in QEMU with an SH7785 CPU model. The host used LVGL and simulated the framebuffer with stock CFW 0.12.0 [frame pacing](https://github.com/josemalm32/cic-plugin-framework/blob/v0.12.0/src/app/host.c#L842-L869). The worker prepares the next frame when free. While it handles a diagnostic request, the app thread draws the next frame. Only the app thread presents frames.

For a consistent workload, the simulated drive supplies the readings independently of query timing. The model assumes 50 ms per diagnostic job, 0.5 ms per worker draw dispatch, 594 MHz, 0.90 instructions per cycle, an 85% CPU allowance, a 1.35× conversion for host instructions, 45 MB/s framebuffer bandwidth and 1.5 ms overhead per transfer. CPU estimates cover rendering on one core and exclude diagnostics and other services.

模拟中每次诊断任务耗时 50 毫秒。工作线程空闲时绘制下一帧，忙于诊断时由应用主线程绘制。各主题使用同一组模拟读数。CPU 一栏仅估算渲染占用，实车表现和传感器更新频率可能不同。

All 985,951 reference comparisons passed. See [full figures](performance.csv). To audit the calculations, extract the optional benchmark traces and run `python3 tools/measure.py /path/to/traces`. These files are separate from the USB packages.
