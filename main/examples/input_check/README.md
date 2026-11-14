# 六路光耦输入检测示例

检测外部信号经光耦送到 ESP32-P4 的六路数字电平。`OUT3`～`OUT8` 是光耦
电路的输出网络名，对 P4 来说是输入。示例通过 BSP 的 `gpio.hpp` 初始化和读取，
引脚映射及内部下拉配置由 `gpio.cpp` 管理，映射取自 `pins.hpp`：

| 信号 | ESP32-P4 GPIO |
| --- | --- |
| OUT3 | 40 |
| OUT4 | 41 |
| OUT5 | 42 |
| OUT6 | 43 |
| OUT7 | 33 |
| OUT8 | 44 |

按当前原理图，光耦导通时输出高电平，因此 `1 / ACTIVE` 表示输入有效，
`0 / INACTIVE` 表示输入无效。启用内部下拉，给光耦截止、外部下拉未安装
（标注 NC）的通道提供默认低电平。

## 运行行为

- 启动时打印每路名称及第一次采样的状态；首次采样不消抖。
- 每约 10 ms 采样一次，实际周期按 FreeRTOS tick 换算，至少为一个 tick。
- 每路独立消抖，采样值连续保持至少 30 ms 才更新状态并打印 `changed` 日志。
- 每约 1 秒打印一次六路已确认状态，`1` 为有效，`0` 为无效。

串口日志示例（省略时间戳）：

```text
input_check: initial: OUT3 level=0 INACTIVE
input_check: initial: OUT4 level=0 INACTIVE
input_check: initial: OUT5 level=0 INACTIVE
input_check: initial: OUT6 level=0 INACTIVE
input_check: initial: OUT7 level=0 INACTIVE
input_check: initial: OUT8 level=0 INACTIVE
input_check: changed: OUT3 level=1 ACTIVE
input_check: state: OUT3=1 OUT4=0 OUT5=0 OUT6=0 OUT7=0 OUT8=0
input_check: changed: OUT3 level=0 INACTIVE
```

修改 `input_check_main.cpp` 中的 `kPollIntervalMs`、`kDebounceMs`、
`kReportIntervalMs` 可调整采样、消抖和汇总周期。这是开关量检测示例，
短脉冲可能被采样或消抖过滤，不适合高速脉冲计数。

## 构建和运行

在已导出 ESP-IDF 5.5.3 环境的项目根目录运行：

```powershell
idf.py -B build/input_check -D T_CONNECTION_P4_EXAMPLE=input_check build
idf.py -B build/input_check -D T_CONNECTION_P4_EXAMPLE=input_check -p COM246 flash monitor
```

串口号按实际设备修改。使用 VS Code ESP-IDF 扩展时，将 `.vscode/settings.json`
中的 `tConnectionP4.example` 设置为 `input_check`，再构建、烧录和监视。

示例调用 `bsp::gpio_inputs_init()`，仅初始化这六路，不启动其他外设。
通过 `bsp::gpio_input_read(bsp::GpioInput::out3, level)` 读取瞬时电平；
消抖和定时打印保留在示例中。BSP 的 `bsp::gpio_init()` 也会完成同样的输入初始化，
因此可与整板/其他设备初始化配合使用，重复初始化不会重配已成功初始化的六路输入。
例程默认关闭 C6 和 Wi-Fi transport。

## 硬件核对

外部信号接光耦输入侧的 IN/COM，GPIO 侧使用 3.3 V 逻辑。
软件日志反映 GPIO 检测结果；外部输入电压范围取决于光耦、输入限流电阻及其功率。
如果 OUT3/OUT4 的输出串联电阻和外部下拉都为 1 kΩ，会形成分压，高电平可能不足。
内部下拉无法修复这个分压问题，需要按 P4 输入门限调整硬件并实测 GPIO 电压。
