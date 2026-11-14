# LVGL FPS 测试

通过 `bsp::get_display().init()` 初始化 ST7796，运行 LVGL 9.2.0 官方
`lv_demo_benchmark()`。上电或复位后自动测试，约 70 秒后在屏幕和串口输出
16 个场景的结果及 `All scenes avg.` 汇总。

## 测试配置

- 当前设置 `panel.set_rotation(bsp::DisplayRotation::deg90)`，逻辑分辨率
  480×222，RGB888。创建 LVGL 前设置角度；0° 自动使用 DIRECT，
  90°/180°/270° 自动使用 PARTIAL。切换方向后需重新构建、烧录。
- `CONFIG_T_CONNECTION_P4_LCD_FRAME_BUFFERS=2`，LCD DPI 驱动在
  DMA 可访问的 PSRAM 中分配两块完整帧缓冲，每块 319,680 字节，
  合计 639,360 字节。原生 DIRECT 将它们直接作为 LVGL 绘图/扫描缓冲；
  旋转 PARTIAL 则将逻辑脏区域写入空闲屏幕缓冲。不分配第三块完整帧缓冲。
  启动时检查地址位于 PSRAM、互不相同且 128 字节对齐。
- PARTIAL 使用另外两块 24 行 PSRAM 绘图缓冲，90°/270° 时每块
  34,560 字节、合计 69,120 字节，180° 时每块 15,984 字节。
  flush 按原生行连续写入旋转后的像素，支持 LVGL 当前绘图缓冲的行步长。
  最后一次 flush 翻页并等待 DMA 确认后，把本帧脏区域的包围矩形从新扫描
  缓冲复制到已退役缓冲，保留下一次局部刷新所需的背景，不写正在扫描的缓冲。
- 单任务软件渲染，
  `LV_DEF_REFR_PERIOD=1` ms，FreeRTOS tick 为 1 ms，编译优化为 `-O2`。
- L2 缓存为 512 KiB，缓存行为 128 字节，LCD 帧缓冲为 128 字节对齐。
  LVGL 通用绘图缓冲保持 4 字节对齐，兼容上游内置图片资源；这些资源
  不直接交给 LCD DMA，无需强制所有图片地址按缓存行对齐。
  相比 128 KiB L2，这会占用额外 384 KiB 内部 SRAM。因此将普通 malloc
  优先使用内部 SRAM 的大小阈值降到 256 字节，大于该值优先分配 PSRAM，
  并保留 32 KiB 内部 DMA/任务栈专用池，避免默认分配策略耗尽内部内存。
  本例关闭未使用的远程 Wi-Fi/ESP-Hosted，避免后台传输服务在启动阶段
  占用内部 DMA 内存；这些设置仅用于本例。
- 自定义 `lv_malloc_core` / `lv_realloc_core` 将 LVGL 对象和临时图层分配到
  PSRAM，分配失败时返回空指针。静态资源仍位于固件 flash。
- DIRECT 下驱动启动时扫描 fb0，LVGL 首先绘制 fb1。中间脏区域只标记 flush ready；
  最后一个脏区域完成后，将完整帧缓冲基址交给原生 DPI API，驱动执行缓存
  回写并选择下一块 DMA 帧缓冲，不再整帧复制。LVGL 自行同步两块缓冲的脏区域。
- 最后一次 flush 在发布缓冲前登记待确认地址，然后等待 DMA 完成 ISR
  报告已选择并启动该地址，确认旧缓冲不再被 DMA 读取后再标记 flush ready。
  VSYNC 仅统计面板扫描频率，不再用于猜测缓冲退役时点。等待 250 ms
  超时会明确报错。flush 时间包含整帧缓存回写及 DMA 切换确认等待。
- IDF 5.5.3 未公开带缓冲身份的 DMA 完成回调；本例通过
  `dpi_dma_completion.cmake` 在构建目录生成 DPI 驱动扩展副本，在原有 DMA
  重启之后通知实际选择的帧缓冲。构建只替换本例的 `esp_lcd_panel_dpi.c`，
  安装的 IDF 源文件不变。扩展检查原文件标准化换行后的 SHA-256，
  SDK 源码不匹配时停止配置，升级 IDF 后需要重新审查回调插入点。
- 沿用 BSP 的 10 MHz DPI 时钟和原有 porch，理论扫描刷新率为
  `10,000,000 / (222+40+50+38) / (480+4+4+8) ≈ 57.60 Hz`。
- 本例使用独立分区表，将 2 MiB flash 中的应用分区设为 1,984 KiB，
  保留 NVS/PHY 地址，为 benchmark/widgets 固件预留空间。

串口每秒输出实际完成渲染的 `rendered=... FPS`、由 DPI VSYNC 回调计数的
`panel=... Hz`、剩余 PSRAM、DMA 完成频率、成功翻页 FPS，以及
`submit_wait`（缓存回写到 DMA 确认返回的平均耗时）。
官方汇总中的 FPS 是 LVGL 的刷新尝试频率，
按场景求平均；CPU 是 LVGL timer 的忙碌比例，并非整颗双核 CPU 使用率。
渲染 FPS 高于扫描刷新率时，面板不会显示同等数量的完整新画面。

## 构建和运行

在 ESP-IDF 5.5.3 环境的项目根目录运行：

```powershell
idf.py -B build/lvgl_fps_test -D T_CONNECTION_P4_EXAMPLE=lvgl_fps_test build
idf.py -B build/lvgl_fps_test -D T_CONNECTION_P4_EXAMPLE=lvgl_fps_test -p COM246 flash monitor
```

在 VS Code 中将 `tConnectionP4.example` 设为 `lvgl_fps_test`。如果复用本例旧配置，
需要通过 menuconfig 设置双 DPI 帧缓冲、512 KiB L2 / 128 字节缓存行、
`CONFIG_LV_DRAW_BUF_ALIGN=4` 和 `CONFIG_LV_USE_CUSTOM_MALLOC=y`，或移除本例
`build/lvgl_fps_test/sdkconfig` 后重新配置，以应用新的 defaults。
使用 512 KiB L2 时也需要应用 `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=256` 和
`CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=32768`。
本例也设置 `CONFIG_ESP_WIFI_REMOTE_ENABLED=n`、`CONFIG_ESP_HOSTED_ENABLED=n`。

LVGL 9.2.0 官方 benchmark 的版本号日志有 `%lu` 与 `int` 类型告警，
本例只对该上游源文件使用 `-Wno-error=format`，保留告警，不修改托管依赖。

## 横屏旋转与验证

原 BSP 在双帧缓冲时对非零旋转返回 `ESP_ERR_NOT_SUPPORTED`，
因此 `ESP_ERROR_CHECK(panel.set_rotation(...deg90))` 会触发 abort。
现在双帧缓冲允许设置逻辑方向/触摸坐标元数据，例程负责旋转像素和安全翻页；
BSP `draw_bitmap()` 仍仅用于单帧缓冲。DPI 时序保持原生 222×480，
不要再叠加 `lv_display_set_rotation()` 或原生 `swap_xy`。

启动的 flash 容量告警表示硬件为 16 MiB、固件配置为 2 MiB，与旋转中止无关。
当前分区表和固件均在配置的 2 MiB 范围内。

纯 C++ 主机测试可用 GCC/MinGW 运行：

```powershell
g++ -std=c++17 -Wall -Wextra -Werror main/examples/lvgl_fps_test/tests/rotation_test.cpp -o .cache/lvgl-rotation-test.exe
./.cache/lvgl-rotation-test.exe
```

测试覆盖四个方向、每个非空小矩形、带填充的源行步长、目标前后保护字节，
以及连续两帧更新/缓冲同步时保留未修改的像素。
下方历史 DIRECT 测试均为原生方向，不能直接作为本轮横屏 FPS。

## 2026-11-14 横屏 90° / PARTIAL 实测

通过 COM246 烧录并完成全部 16 个场景，ESP32-P4 v1.3、CPU 360 MHz、
PSRAM 32 MiB / 200 MHz、512 KiB L2 / 128 字节缓存行。启动日志确认：
逻辑 480×222、PARTIAL、rotation=90；屏幕 PSRAM 帧缓冲地址为
`0x48000c80` / `0x4804ee00`，每块 319,680 字节；PSRAM 绘图缓冲地址为
`0x4809e98c` / `0x480a7190`，每块 34,560 字节。

| 指标 | 横屏结果 |
| --- | ---: |
| 官方 All scenes avg. FPS | **41** |
| 每秒采样加权实绘/翻页 FPS（约值） | **34.4** |
| 轻量场景实绘/翻页 FPS | **约 57.6** |
| 面板扫描频率（加权） | **57.60 Hz** |
| 官方平均 render / flush | **11 / 12 ms** |
| 初始化后空闲内部 SRAM / 最大连续块 | 148,011 / 57,344 字节 |
| 采样最低剩余 PSRAM | 32,774,236 字节 |

| 场景 | 官方平均 FPS | 渲染时间 ms | flush 时间 ms |
| --- | ---: | ---: | ---: |
| Empty screen | 51 | 7 | 8 |
| Moving wallpaper | 28 | 16 | 15 |
| Single rectangle | 57 | 0 | 16 |
| Multiple rectangles | 57 | 5 | 10 |
| Multiple RGB images | 59 | 3 | 11 |
| Multiple ARGB images | 58 | 3 | 11 |
| Rotated ARGB images | 19 | 38 | 11 |
| Multiple labels | 57 | 0 | 16 |
| Screen sized text | 17 | 39 | 16 |
| Multiple arcs | 57 | 0 | 15 |
| Containers | 39 | 5 | 10 |
| Containers with overlay | 28 | 17 | 14 |
| Containers with opa | 39 | 6 | 10 |
| Containers with opa_layer | 39 | 9 | 9 |
| Containers with scrolling | 28 | 15 | 16 |
| Widgets demo | 26 | 15 | 11 |
| **All scenes avg.** | **41** | **11** | **12** |

共采集 68 组每秒计数，每组 rendered 与 flips 相同。排除首次采样后，
加权区间为 67.763 秒。官方 FPS 也计入没有新画面提交的刷新尝试，
因此部分场景高于 57.6 Hz。旋转和横屏布局均有开销，本轮与原生方向
DIRECT 的历史 50 FPS 涉及渲染方式及界面布局变化，不能只归因于像素旋转。
PARTIAL flush 时间包括旋转复制、最后一块的 DMA 等待及脏区域同步；
`submit_wait` 仅统计缓存回写到 DMA 切换确认的时间。

未出现崩溃、断言、翻页超时或 DMA underrun。日志仍有 16 MiB/2 MiB
flash 容量提示，以及横屏 Widgets 的 Montserrat 20 回退到默认字体的告警。
本轮验证了串口运行和软件旋转矩阵，未进行摄像机画面/撕裂检查。
原始日志见 [benchmark_partial_rotation90_2026-11-14.log](benchmark_partial_rotation90_2026-11-14.log)。
测试固件 SHA-256：
`11b200521ff6fd30f11b94f225f9eb00175e9bdf8dde77fcbdb5afe31f4b6213`。

## 2026-11-14 DMA 缓冲确认实测（原生方向 DIRECT）

已通过 COM246 烧录并跑完全部 16 个场景。与两次 VSYNC 基线相比，
本轮只改变缓冲退役确认方式并增加诊断计数；保持 512 KiB L2 / 128 字节
缓存行、PSRAM 双缓冲、RGB888、CPU 360 MHz、整帧缓存回写和字体配置。

| 指标 | 两次 VSYNC 基线 | DMA 缓冲确认 |
| --- | ---: | ---: |
| 官方 All scenes avg. FPS | 25 | **50** |
| 每秒采样加权实绘 FPS（约值） | 24.2 | **42.6** |
| 轻量场景实绘/成功翻页 FPS | 28.8 | **约 57.6** |
| 平均渲染时间 | 8 ms | **8 ms** |
| 平均 flush 时间 | 27 ms | **10 ms** |
| 平均 render + flush | 35 ms | **18 ms** |

官方平均翻倍；实绘采样加权平均约提升 76%。加权实绘是根据串口每秒
计数估算，排除首次采样，两轮区间分别为 67.484 秒与 67.588 秒。
官方 FPS 按场景等权平均，且统计无脏区域的刷新，所以部分场景会超过
面板频率；判断实际新画面提交速度应看 `rendered` 和 `flips`。

| 场景 | 两次 VSYNC FPS | DMA 确认 FPS | 渲染时间 ms | flush 时间 ms |
| --- | ---: | ---: | ---: | ---: |
| Empty screen | 25 | 51 | 5 | 11 |
| Moving wallpaper | 27 | 57 | 14 | 2 |
| Single rectangle | 28 | 57 | 1 | 15 |
| Multiple rectangles | 28 | 57 | 4 | 11 |
| Multiple RGB images | 28 | 59 | 1 | 13 |
| Multiple ARGB images | 28 | 59 | 1 | 14 |
| Rotated ARGB images | 19 | 28 | 23 | 9 |
| Multiple labels | 28 | 57 | 2 | 14 |
| Screen sized text | 27 | 55 | 14 | 2 |
| Multiple arcs | 28 | 57 | 0 | 15 |
| Containers | 30 | 66 | 3 | 9 |
| Containers with overlay | 19 | 28 | 20 | 12 |
| Containers with opa | 30 | 64 | 5 | 8 |
| Containers with opa_layer | 25 | 61 | 7 | 7 |
| Containers with scrolling | 20 | 31 | 16 | 13 |
| Widgets demo | 18 | 28 | 14 | 12 |
| **All scenes avg.** | **25** | **50** | **8** | **10** |

本轮采集到 68 组每秒计数，每组 `rendered` 与 `flips` 相同，DMA 频率
与面板 VSYNC 频率相同。排除首次采样的加权平均为 **57.60 Hz**。
初始化后的内部 SRAM 剩余 148,043 字节，最大连续块 57,344 字节；
采样最低剩余 PSRAM 为 32,843,824 字节。LVGL timer 忙碌比例为 88%，
包含 flush 等待，不等于整颗 CPU 使用率。

日志未出现崩溃、断言、flush 超时、DMA underrun 或对齐告警，LVGL 仅有
与基线相同的 Widgets 字体 12/18 回退告警。本轮通过串口计数和完整
benchmark 验证，未进行摄像机画面撕裂检查。
原始日志见 [benchmark_dma_confirm_2026-11-14.log](benchmark_dma_confirm_2026-11-14.log)。
测试固件 SHA-256：
`ebba7d9659a168eaa2654d7cd578bb5ca1de5198b503e4fd22e00c0c96fc11dc`。

## 2026-11-14 DIRECT / 512 KiB L2 两次 VSYNC 基线

已通过 COM246 烧录并完成全部 16 个场景。ESP32-P4 v1.3，CPU 360 MHz，
PSRAM 32 MiB / 200 MHz；屏幕为原生 222×480 RGB888。

启动日志确认 LCD 驱动的帧缓冲地址为 `0x48000c80`、`0x4804ee00`，
每块 319,680 字节，两块均在 PSRAM 且 128 字节对齐，直接注册给 LVGL。
相比原来三块完整帧缓冲，节省 319,680 字节。屏幕和 LVGL 初始化后，
剩余内部 SRAM 为 148,555 字节，最大连续块为 57,344 字节；
本轮每秒采样记录的最低剩余 PSRAM 为 32,843,812 字节。

| 指标 | 原 FULL 基线 | DIRECT 两次 VSYNC |
| --- | ---: | ---: |
| 官方 All scenes avg. FPS | 8 | **25** |
| 平均渲染时间 | 160 ms | **8 ms** |
| 平均 flush 时间 | 6 ms | 27 ms（含 VSYNC 等待） |
| 平均 render + flush | 166 ms | **35 ms** |
| 完整帧缓冲数量 | 3 | **2** |

官方平均 FPS 约为基线的 **3.1 倍**。本轮同时改变了 DIRECT 刷新、
缓冲共享、L2 缓存及后台服务/内存配置，结果反映整体配置收益，
不能据此单独量化其中某一项的贡献。

以下为官方汇总，时间单位为 ms：

| 场景 | 平均 FPS | 渲染时间 | flush 时间 |
| --- | ---: | ---: | ---: |
| Empty screen | 25 | 5 | 28 |
| Moving wallpaper | 27 | 14 | 19 |
| Single rectangle | 28 | 1 | 32 |
| Multiple rectangles | 28 | 4 | 28 |
| Multiple RGB images | 28 | 3 | 29 |
| Multiple ARGB images | 28 | 2 | 30 |
| Rotated ARGB images | 19 | 23 | 26 |
| Multiple labels | 28 | 1 | 31 |
| Screen sized text | 27 | 14 | 19 |
| Multiple arcs | 28 | 1 | 31 |
| Containers | 30 | 5 | 26 |
| Containers with overlay | 19 | 20 | 29 |
| Containers with opa | 30 | 7 | 24 |
| Containers with opa_layer | 25 | 13 | 24 |
| Containers with scrolling | 20 | 16 | 30 |
| Widgets demo | 18 | 14 | 29 |
| **All scenes avg.** | **25** | **8** | **27** |

实际完成绘制的每秒计数最高为 **28.8 FPS**，受两次 VSYNC 等待限制。
官方 FPS 也统计无脏区域的刷新，因此个别场景可报 30 FPS，
不代表屏幕实际每秒显示了 30 个新画面。跳过首次采样，后续 67.484 秒
内的加权平均面板扫描频率为 **57.60 Hz**。LVGL timer 忙碌比例为 96%，
其中包含同步 flush 等待，不能用作双核 CPU 实际负载。

本轮未出现崩溃、断言、flush 超时、显示 DMA underrun 或图片对齐告警。
LVGL 仅有与基线相同的 Widgets 字体 12/18 回退告警。
原始串口日志见 [benchmark_direct_512k_2026-11-14.log](benchmark_direct_512k_2026-11-14.log)。
测试固件 SHA-256：
`d26a57d4545c5dadb69b8278416de8f029444f94686c30a645ad6df4ede4de29`。

## 2026-11-14 原 FULL 模式基线

已通过 COM246 烧录并完成全部 16 个场景，芯片为 ESP32-P4 v1.3，CPU
360 MHz，PSRAM 32 MiB / 200 MHz。基线使用 FULL 模式、128 KiB L2 /
64 字节缓存行，两块独立的 LVGL PSRAM 绘图缓冲，加一块 LCD 扫描缓冲，
同步整帧复制，无 VSYNC 等待；LVGL 动态分配也在 PSRAM。
以下数值直接来自官方 benchmark 汇总，时间单位为 ms。

| 场景 | 平均 FPS | 渲染时间 | flush 时间 |
| --- | ---: | ---: | ---: |
| Empty screen | 17 | 38 | 6 |
| Moving wallpaper | 13 | 58 | 6 |
| Single rectangle | 18 | 42 | 6 |
| Multiple rectangles | 13 | 56 | 6 |
| Multiple RGB images | 14 | 51 | 6 |
| Multiple ARGB images | 13 | 52 | 6 |
| Rotated ARGB images | 1 | 798 | 6 |
| Multiple labels | 12 | 58 | 7 |
| Screen sized text | 3 | 261 | 6 |
| Multiple arcs | 10 | 69 | 6 |
| Containers | 5 | 142 | 6 |
| Containers with overlay | 4 | 155 | 6 |
| Containers with opa | 4 | 150 | 6 |
| Containers with opa_layer | 2 | 241 | 6 |
| Containers with scrolling | 4 | 181 | 6 |
| Widgets demo | 1 | 211 | 6 |
| **All scenes avg.** | **8** | **160** | **6** |

DPI VSYNC 计数在约 69.63 秒采样区间内的平均刷新率约 **57.61 Hz**。
这是扫描同一帧缓冲的频率，应用的新画面生成速度取决于上表的渲染性能。
汇总 LVGL timer 忙碌比例为 97%；按场景平均的渲染时间 160 ms、flush
时间 6 ms，当前开销主要在软件绘制。

本次 Widgets 场景的 Montserrat 12/18 字体未启用，上游例程按设计回退到
默认 Montserrat 14，并打印两条告警；结果表中的 Widgets 数据对应此配置。
测试完整输出了汇总，未出现崩溃、断言或 LVGL Error。

原始串口日志见 [benchmark_2026-11-14.log](benchmark_2026-11-14.log)。
测试固件 SHA-256：
`2b7b49fda5354747e5bcd231f2d1accc7ebd43cd5dd95af289ef5cac899e79b2`。
