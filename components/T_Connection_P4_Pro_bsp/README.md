# T-Connection P4 Pro BSP

## 设备对象 API

包含 `device.hpp`，获取 BSP 持有的设备对象。其他设备使用引用，LoRa 直接返回
RadioLib 的 `SX1276 *`；获取操作不会初始化硬件。对象引用在程序运行期间有效，
LoRa 指针只在成功初始化至开始释放期间有效；不要复制或删除 BSP 持有的设备。

```cpp
#include <device.hpp>
#include <esp_check.h>

auto &device = bsp::get_device();
ESP_ERROR_CHECK(device.init()); // 初始化板级 GPIO 和默认外设，C6 默认按需启动

auto &l76k = device.l76k();
SX1276 *lora_sx1276 = device.lora_sx1276();
auto panel = device.display().get_panel(); // 给 esp_lcd_panel_draw_bitmap() 使用
```

`device.init()` 按 GPIO → LCD → 触摸 → GPS → LoRa → RS485 → RS232 → 以太网 → ADC
的顺序初始化，返回 `esp_err_t`。遇到错误时立即返回并打印失败设备，此前成功的
设备保持初始化状态；修复原因后可以使用兼容配置重试，也可以调用 `device.deinit()`
清理。启用可选 C6 对象后，可通过配置在 ADC 之后初始化 C6 传输；默认不初始化
C6，也不自动启动 Wi-Fi/蓝牙服务。ADC 初始化可采样的电压输入，不支持的引脚会打印警告。

LCD 需要在启动时启用 PSRAM（参见 `main/examples/devices/sdkconfig.defaults`）。
LoRa 使用 SPI2；ESP-Hosted 需改用板上的 SDIO 接线，或关闭 Hosted，避免资源冲突。
GPIO 初始化只在首次成功时执行，后续调用不会拉低 GPS WUP、关闭背光或复位外设。
启用 ESP-Hosted 时，C6 EN/reset 由 Hosted 管理，通用 GPIO 初始化不再配置该引脚。

## 按需初始化单个设备

无需先调用 `device.init()`，各设备的初始化接口会先完成一次板级 GPIO 初始化。
LoRa 使用 `bsp::lora_init()` 初始化后获取原生指针；其他设备使用对象的 `init()`。

```cpp
#include <device.hpp>

auto &l76k = bsp::get_l76k();
ESP_ERROR_CHECK(l76k.init());
static bsp::GpsData data;
const esp_err_t error = l76k.read(data, 1000);
if (error == ESP_OK && data.rmc.valid) {
    // 使用 GPS 数据；ESP_OK 本身不代表已经定位。
}

ESP_ERROR_CHECK(bsp::lora_init());
SX1276 *lora_sx1276 = bsp::get_lora_sx1276();
const int16_t status = lora_sx1276->setFrequency(915.0f);
if (status != RADIOLIB_ERR_NONE || bsp::lora_get_hal_error() != ESP_OK) {
    // 处理 RadioLib 原生错误及 HAL 传输错误。
}
```

当前 LoRa 实现使用 RadioLib 的 **SX1276** 驱动，因此名称为 `lora_sx1276`，
不提供含义不符的 `lora_sx1267` 别名。

| 设备 | 整板对象获取 | 直接获取 | 主要方法 |
| --- | --- | --- | --- |
| L76K GPS | `device.l76k()` | `bsp::get_l76k()` | `init`、`read`、`get_diagnostics`、`set_baudrate`、`baudrate`、`deinit` |
| SX1276 LoRa | `device.lora_sx1276()` | `bsp::get_lora_sx1276()` | `SX1276 *`，直接调用 RadioLib 全部公开 API；BSP 管理 init/deinit |
| ST7796 LCD | `device.display()` | `bsp::get_display()` | `init`、`set_rotation`、`get_rotation`、`width`、`height`、`draw_bitmap`、`native_to_logical`、`get_panel`、`deinit` |
| CST226SE 触摸 | `device.touch()` | `bsp::get_touch()` | `init`、`read`、`deinit` |
| IP101 以太网 | `device.ethernet()` | `bsp::get_ethernet()` | `init`、`start`、`stop`、`get_handle`、`get_netif`、`deinit` |
| RS485 | `device.rs485()` | `bsp::get_rs485()` | `init`、`read`、`write`、`flush_input`、`deinit` |
| RS232 | `device.rs232()` | `bsp::get_rs232()` | `init`、`read`、`write`、`flush_input`、`deinit` |
| ADC 电压/电流输入 | `device.adc()` | `bsp::get_adc()` | `init`、`read`、`read_current`、`deinit` |
| ESP32-C6（可选） | `device.esp32c6()` | `bsp::get_esp32c6()` | `init`、`status`、`start_wifi_station`、`recover`、`deinit` |

配置沿用 `GpsConfig`、`LoraConfig` 和 `SerialConfig`。整板配置示例：

```cpp
bsp::DeviceConfig config;
config.l76k = {9600, 115200}; // 当前模块速率、目标速率
config.lora_sx1276.frequency_mhz = 915.0f;
config.rs485.baud_rate = 115200;
ESP_ERROR_CHECK(bsp::get_device().init(config));
```

GPS 重复初始化要求目标速率匹配，串口要求配置一致，修改时先 `deinit()`。
GPS 重新初始化时应填写模块当前的波特率。LoRa 的 `LoraConfig` 仅用于首次
初始化，后续 `lora_init()` 不重置 RadioLib 的原生配置或收发模式。

LoRa 的收发、配置、查询及回调都直接调用 `SX1276 *`。BSP 不维护收发模式或
配置缓存，也不再提供 `Sx1276Device` / `LoraPacket` 和收发包装函数。
原生方法按 RadioLib 返回类型和错误码处理，不能将 `int16_t` 错误码传入
`ESP_ERROR_CHECK()`。通过 `lora_get_hal_error()` 查询 GPIO/SPI 的 ESP-IDF
错误。初始化前或开始释放后获取接口返回 `nullptr`；`lora_deinit()` 或
`device.deinit()` 开始后，之前的指针不可再用，即使释放失败也必须停止访问。
重试释放并重新初始化后再获取指针。原生 `begin()` / `beginFSK()` 可以使用，
但 BSP 仍持有并释放驱动、Module、HAL 和 SPI 总线，应用不能删除这些资源。
当前 DIO0 为 GPIO3，DIO1 未连接；可用功能仍由实际接线决定。完整原生示例
参见 `main/examples/lora/`。

以太网对象的 `init()` 会初始化 `esp_netif` 并创建或复用默认事件循环，
不会自动 `start()`。应用注册事件回调后调用 `start()`，通过以太网/IP 事件确认
链路及 DHCP 结果。共享网络栈、默认事件循环由应用管理，BSP 不销毁它们。

所有调用需在任务上下文串行执行，包括整板初始化/释放与单设备操作；C6 底层组件
自带内部同步和自动恢复任务，其余对象层不添加锁或后台采集任务。

## 光耦数字输入

`gpio.hpp` 封装 OUT3～OUT8 六路输入检测，网络名 OUT 表示光耦输出，
对 ESP32-P4 来说均为输入。引脚映射由 BSP 的 `pins.hpp` 管理：

| BSP 输入 | GPIO |
| --- | --- |
| `bsp::GpioInput::out3` | 40 |
| `bsp::GpioInput::out4` | 41 |
| `bsp::GpioInput::out5` | 42 |
| `bsp::GpioInput::out6` | 43 |
| `bsp::GpioInput::out7` | 33 |
| `bsp::GpioInput::out8` | 44 |

```cpp
#include <gpio.hpp>
#include <esp_err.h>

void read_opto_input()
{
    ESP_ERROR_CHECK(bsp::gpio_inputs_init()); // 仅初始化六路光耦输入
    int level = 0;
    ESP_ERROR_CHECK(bsp::gpio_input_read(bsp::GpioInput::out3, level));
    // level == 1：输入有效；level == 0：输入无效。
}
```

`gpio_inputs_init()` 将六路设为输入、关闭上拉、启用内部下拉和关闭 GPIO 中断。
成功后重复调用不再配置硬件，初始化失败可重试。`gpio_init()` 也会调用此接口，
整板/单设备初始化会正确保留这六路为输入。只检测输入时无需初始化整板或其他 GPIO。

`gpio_input_read()` 返回未消抖的瞬时数字电平；未初始化返回 `ESP_ERR_INVALID_STATE`，
无效枚举返回 `ESP_ERR_INVALID_ARG`，失败时不修改输出参数。消抖、采样周期及日志由应用负责，
完整例程见 `main/examples/input_check/`。这些接口与其他 BSP 操作需在任务上下文串行调用。

内部下拉用于光耦截止时确定默认低电平；输出侧若有 1 kΩ 串联电阻配合 1 kΩ 外部下拉，
分压仍可能导致有效输入时高电平不足，需要核对硬件及 GPIO 实测电压。

## ADC 输入电压和电流

`adc.hpp` 提供 `adc_init()`、`adc_read()`、`adc_read_current()`、
`adc_read_frequency_voltage()`、`adc_deinit()`，也可以使用
`device.hpp` 中的 `bsp::get_adc()` 对象。两种接口共享硬件状态；单独使用函数接口时，
若还会调用板级 GPIO 初始化，应先调用 `bsp::gpio_init()`，以免之后重新配置 ADC 引脚。

LM331 频率转电压电路的 `FIN_VO` 接 GPIO21，可通过
`adc_read_frequency_voltage()` 或 `bsp::get_adc().read_frequency_voltage()` 读取。
该接口返回 GPIO21 引脚的校准电压，不套用电压输入的 147/47 分压比例，也不按
160 Ω 换算电流；GPIO21 由 BSP 配置为 ADC 输入，不应再作为普通输出使用。

四路电压输入按 100 kΩ 上臂、47 kΩ 下臂、运放电压跟随器和 1 kΩ / 100 nF
滤波电路处理，`INPUT电压 = ADC引脚电压 × 147 / 47`。GPIO22/23 的电流检测输入
使用独立的 `adc_read_current()` / `read_current()` 接口，按 160 Ω 采样电阻换算，
不使用电压分压比例。

| 输入枚举 | 当前 GPIO | ESP32-P4 ADC 映射 |
| --- | --- | --- |
| `bsp::AdcInput::input1` | 54 | ADC2 channel 5 |
| `bsp::AdcInput::input2` | 53 | ADC2 channel 4 |
| `bsp::AdcInput::input3` | 20 | ADC1 channel 4 |
| `bsp::AdcInput::input4` | 13 | **不支持 ADC，需核对硬件接线** |
| `bsp::AdcCurrentInput::input5` | 22 | ADC1 channel 6，160 Ω 电流检测 |
| `bsp::AdcCurrentInput::input6` | 23 | ADC1 channel 7，160 Ω 电流检测 |
| `read_frequency_voltage()` | 21 | ADC1 channel 5，LM331 `FIN_VO` 电压 |

驱动通过 ESP-IDF 根据 `pins.hpp` 查询映射，不把输入编号当成芯片 ADC 通道号。
GPIO13 无法用软件变成 ADC 引脚，保持现有定义时，初始化跳过第四路并记录警告，
成功初始化后读取第四路返回 `ESP_ERR_NOT_SUPPORTED`，其余三路可用。
确认实际接线并修正 `ADC_4_PIN` 为有效 ADC GPIO 后，驱动会自动使用新映射；
选择引脚时还应避免与板上其他外设冲突。

```cpp
#include <device.hpp>
#include <esp_log.h>

void read_input_voltage()
{
    auto &adc = bsp::get_adc();
    ESP_ERROR_CHECK(adc.init()); // 不必初始化 LCD、GPS 等其他设备

    bsp::AdcReading reading;
    const esp_err_t error = adc.read(bsp::AdcInput::input1, reading);
    if (error == ESP_OK) {
        ESP_LOGI("input", "raw=%d, ADC=%d mV, INPUT1=%.3f V, clipped=%d",
                 reading.raw, reading.adc_voltage_mv,
                 static_cast<double>(reading.input_voltage_v),
                 static_cast<int>(reading.saturated));
    } else {
        ESP_LOGE("input", "ADC read failed: %s", esp_err_to_name(error));
    }
}
```

电流输入使用 `AdcCurrentInput` 和 `AdcCurrentReading`，返回 `raw`、`adc_voltage_mv`、
`current_ma` 和 `saturated`；与电压输入共享初始化、校准和释放流程，调用方无需再创建 ADC 单元：

```cpp
void read_input_current()
{
    auto &adc = bsp::get_adc();
    ESP_ERROR_CHECK(adc.init());

    bsp::AdcCurrentReading reading;
    const esp_err_t error = adc.read_current(bsp::AdcCurrentInput::input5, reading);
    if (error == ESP_OK) {
        ESP_LOGI("input", "ADC5=%d mV, current=%.3f mA",
                 reading.adc_voltage_mv, static_cast<double>(reading.current_ma));
    } else {
        ESP_LOGE("input", "Current read failed: %s", esp_err_to_name(error));
    }
    // 第二路使用 bsp::AdcCurrentInput::input6。
}
```

`电流(mA) = 校准后的平均ADC电压(mV) / 160`，例如 640 mV → 4 mA、1600 mV → 10 mA、
3200 mV → 20 mA。直接返回测得电流，不扣除 4 mA 零点，不裁剪到 4～20 mA；
若连接 4～20 mA 传感器，物理量换算及断线阈值由应用决定。20 mA / 3.2 V 是电阻换算点，
实际可测范围和精度仍受 ADC 量程、模拟前端和采样电阻误差限制。

默认每次读取连续采样 16 次，可通过第三个参数设置 1～256 次。使用 12 位、12 dB
衰减和每通道 eFuse 曲线校准，每个样本先校准再平均，返回平均原始值、平均 ADC
引脚电压（mV）和输入电压（V）或电流（mA）。校准不可用时初始化返回错误，不使用 `raw/4095×3.3`
代替校准。采样或校准失败时，输出结构体保持原值。初始化幂等，释放后可重新初始化；
释放失败需先重试释放，期间不可读取。

`saturated` 只表示本次至少一个样本到达 ADC 数字满量程，不能证明模拟前端未饱和。
实际有效量程仍由 ADC 的衰减量程、运放 3.3 V 供电和输出摆幅共同决定，不能将
理论 10.32 V 当成保证测量上限；超量程不能可靠还原。电阻误差和运放误差仍需整机校准。
电压接口提供电压读数；有无输入、欠压/过压阈值和回差由应用根据被测电源设置。
两组 ADC 单元由 BSP 持有，避免其他驱动同时占用同一单元。全部操作需在任务中串行调用。
GPS 需持续 `read()`，LoRa 需显式开启接收。
`device.deinit()` 按相反顺序尝试释放所有 BSP 设备，记录并返回首个错误。
释放前应停止业务读写并注销引用驱动句柄的应用回调；失败时可重试释放。
其他设备对象引用仍有效，LoRa 原生指针失效；`get_panel()` / `get_handle()` / `get_netif()` 返回的借用句柄
只在对应驱动有效期间可用，不能直接删除。

原有 `gps_init()`、`lora_init()` 等函数继续可用，并与对象 API 共用同一份驱动
状态。混用时需先调用 `gpio_init()`，再调用旧的外设初始化函数，以保证首次
GPIO 初始化发生在外设启动前。详细读写语义仍以各设备头文件说明为准。

完整整板例程：`main/examples/devices/`。

## LCD 旋转

默认 `CONFIG_T_CONNECTION_P4_LCD_FRAME_BUFFERS=1`。需要 LVGL DIRECT
翻页时可设为 2，通过 `get_panel()` 和 `esp_lcd_dpi_panel_get_frame_buffer()`
借用 LCD 驱动的两块 PSRAM 帧缓冲，并自行处理缓存回写和扫描完成同步。
双帧缓冲模式下，`set_rotation()` 更新逻辑尺寸和触摸转换元数据，像素旋转
由调用方负责；BSP `draw_bitmap()` 仍返回 `ESP_ERR_NOT_SUPPORTED`。
完整实现参见 `main/examples/lvgl_fps_test/`：原生方向使用 DIRECT，
旋转方向使用两块 PSRAM 小绘图缓冲的 PARTIAL，旋转写入空闲 LCD 缓冲，
DMA 确认切换后再同步已退役缓冲。应在创建 LVGL 显示/缓冲前设置角度。

ST7796 支持相对默认画面顺时针 0/90/180/270° 软件旋转，实现集中在
`src/display.cpp`。固定保留模块的 222×480 DPI 时序和默认 MADCTL，
单帧缓冲下由 BSP 将逻辑矩形映射到原生帧缓冲，支持局部刷新，
不额外分配整帧缓冲。以下 `draw_bitmap()` 示例使用默认单帧缓冲配置。

```cpp
auto &display = bsp::get_display();
ESP_ERROR_CHECK(display.init());
ESP_ERROR_CHECK(display.set_rotation(bsp::DisplayRotation::deg90));
const int width = display.width();   // 480
const int height = display.height(); // 222
// pixels 为 width*height*3 字节的紧密排列 RGB888，内存字节顺序为 B/G/R。
ESP_ERROR_CHECK(display.draw_bitmap(0, 0, width, height, pixels));
```

| 角度 | 枚举 | 逻辑宽×高 |
| --- | --- | --- |
| 0° | `bsp::DisplayRotation::deg0` | 222×480 |
| 90° | `bsp::DisplayRotation::deg90` | 480×222 |
| 180° | `bsp::DisplayRotation::deg180` | 222×480 |
| 270° | `bsp::DisplayRotation::deg270` | 480×222 |

函数形式为 `display_set_rotation()`、`display_get_rotation()`、
`display_width()`、`display_height()`、`display_draw_bitmap()` 和
`display_native_to_logical()`。设置角度和绘图要求已初始化；新初始化默认为
0°，重复 `init()` 保留当前角度。切换角度只改变后续绘图坐标，应用须重新绘制
整个逻辑画面。未初始化或释放期间查询角度/尺寸返回 0° 和 222×480。

`draw_bitmap()` 的右、下边界不包含在矩形中，源缓冲按矩形宽度连续排列，
不可与原生帧缓冲的任何部分重叠。调用完成后可立即复用源缓冲。
`DISPLAY_WIDTH/HEIGHT` 和 `get_panel()` 始终表示原生尺寸/面板；直接调用
ESP-IDF 绘图或操作原生帧缓冲会绕过 BSP 旋转。单帧缓冲使用旋转时通过 BSP
`draw_bitmap()` 提交像素；双帧缓冲由应用执行像素旋转。不要重复叠加原生
mirror/swap_xy 或渲染框架的软件旋转。
单帧缓冲更新可能出现撕裂，接口不提供垂直消隐同步。

`touch.read()` 继续输出控制器原始报点。将触点校准/缩放到原生 222×480
像素范围后，可用 `display.native_to_logical(x, y)` 转为当前旋转后的逻辑坐标。
此函数不会缩放原始报点，越界时返回 `ESP_ERR_INVALID_ARG` 且不修改坐标。
旋转、绘图、坐标转换与释放应在任务上下文串行执行。

触摸 INT 使用下降沿中断记录待处理状态，任务读取时即使引脚已经恢复高电平，
仍读取并确认报告；同时保留低电平检查以覆盖启动时已有效的 INT。
待处理状态在 I2C 之前取走，读取/ACK 期间到达的新中断会保留至下一次读取。
多个中断合并为一次读取控制器当前报告，不把它当作硬件 FIFO；ISR 不执行 I2C。
`touch.interrupt_count()` / `touch_interrupt_count()` 返回累计下降沿数，跨重新初始化保留，
32 位溢出后回绕，可用于诊断触摸报告频率。释放仅移除触摸自己的中断处理器，
保留供 LoRa 等外设共享的 GPIO ISR 服务。

主机回归检查可执行 `python components/T_Connection_P4_Pro_bsp/host_tests/touch_irq/run.py`，
使用 C++17 工具链，覆盖短脉冲、读取期间中断、低电平回退与初始化/释放失败后的恢复。

`main/examples/lcd_touch/lcd_touch_main.cpp` 中修改 `kRotation` 即可检查四个
角度，例程按逻辑宽高分块绘制五色条，不需要第二个整帧缓冲。

## ESP32-C6 设备对象

`esp32c6_connectivity` 保持为独立组件，BSP 通过 `Esp32c6Device` 持有唯一实例，
统一提供 `init()` / `deinit()` 和 snake_case 方法。获取整板或 C6 对象不会分配
堆内存；实际 connectivity 实例在首次 `init()` 时创建。

在应用 `sdkconfig.defaults` 中启用：

```ini
CONFIG_T_CONNECTION_P4_BSP_ESP32C6=y
```

同时配置 ESP-Hosted 的 C6、SDIO 和引脚设置，可复制
`main/examples/sdio_slave/sdkconfig.defaults` 中的配置。组件目录下的 defaults
不会被 ESP-IDF 自动加载。已有构建目录请通过 Menuconfig 修改配置，或使用新目录。

应用的 CMake 只需依赖 `T_Connection_P4_Pro_bsp`。BSP 的组件清单通过 Kconfig
条件引入本地 `esp32c6_connectivity`，并公开其头文件依赖；关闭开关时，BSP 不依赖
或编译 C6 设备对象和 connectivity 实现。此依赖解析需要启用 ESP-IDF Component Manager。
本仓库还扫描独立的 C5/C6 组件清单，因此组件管理器仍会解析它们的托管无线依赖；
是否启动 Hosted 由 `CONFIG_ESP_HOSTED_ENABLED` 等配置决定。

```cpp
#include <device.hpp>

auto &c6 = bsp::get_esp32c6(); // 等同于 bsp::get_device().esp32c6()
bsp::Esp32c6Config config{};   // 预期 SDIO 引脚取自 BSP pins.hpp
ESP_ERROR_CHECK(c6.init(config));

bsp::Esp32c6WifiStationConfig station{};
ESP_ERROR_CHECK(bsp::Esp32c6Device::make_wifi_station_config(
    "ssid", "password", station));
ESP_ERROR_CHECK(c6.start_wifi_station(station));
ESP_ERROR_CHECK(c6.wait_for_wifi_connection(15000)); // 等待获得 IP
auto status = c6.status();

// 先停止 SNTP/MQTT 等应用网络服务；如使用蓝牙，先停止 Host 和 Controller。
ESP_ERROR_CHECK(c6.deinit());
```

`init()` 连接并校验协处理器，不自动连接 AP，也不启动蓝牙 Controller。相同配置
重复初始化返回 `ESP_OK`，不同配置返回 `ESP_ERR_INVALID_STATE`，需先释放再初始化。
初始化失败会释放实例，可直接重试；`status()` 保留初始化错误直到重试或 `deinit()`。
`deinit()` 可在未初始化时重复调用，保留共享 NVS、网络栈和默认事件循环。

如需整板初始化时一起启动 C6 传输，在启用构建开关的前提下设置：

```cpp
bsp::DeviceConfig config{};
config.initialize_esp32c6 = true; // 默认 false；C6 失败会使整板 init 返回错误
config.esp32c6.initial_connect_attempts = 3;
ESP_ERROR_CHECK(bsp::get_device().init(config));
```

C6 在 ADC 之后初始化，在整板释放时最先释放；单独初始化的 C6 也由整板
`deinit()` 处理。使用 BSP 入口后，不要另外创建 `Esp32c6Connectivity` 实例，
也不要独立调用 Hosted/Wi-Fi 生命周期 API 管理同一套全局资源。

其他接口包括 `coprocessor_info()`、`active_sdio_config()`、`reconfigure_wifi_station()`、
`connect_wifi_station()`、`disconnect_wifi_station()`、`stop_wifi()`、`scan_access_points()`、
`station_access_point()`、`wifi_station_netif()`、`start_bluetooth_controller()` 和
`stop_bluetooth_controller()`。`wifi_station_netif()` 是借用句柄，停止 Wi-Fi、释放
或恢复传输时可能失效；应用应协调使用和停止相关网络服务。

蓝牙 Host/GATT 和恢复钩子仍由应用管理，恢复钩子通过 `Esp32c6Config` 中继承的
`recovery_hook` / `recovery_hook_context` 设置。Host 停止后调用
`stop_bluetooth_controller()`，再释放设备；前置条件不满足时保留实例供停止后重试。
实际 SDIO 配置取自 ESP-Hosted Kconfig，`expected_sdio` 只做接线校验。

完整 Wi-Fi/SNTP 例程：`main/examples/sdio_slave/`。

## 主机测试

六路光耦输入的独立主机测试可使用 GCC/MinGW、CMake 和 Ninja 运行：

```powershell
cmake -S components/T_Connection_P4_Pro_bsp/host_tests_gpio -B build/bsp-gpio-host-tests -G Ninja
cmake --build build/bsp-gpio-host-tests
ctest --test-dir build/bsp-gpio-host-tests --output-on-failure
```

测试编译实际 `src/gpio.cpp`，覆盖六路硬件映射、输入及上下拉配置、读取高低电平、
未初始化/无效参数的错误返回及输出保持、单独与整板初始化的两种顺序、
重复初始化不重配、初始化失败后重试，并确认其他 GPIO 输入的上下拉策略保持原样。
GPIO 驱动使用模拟实现，实际光耦门限和外部输入仍需实板验证。

ADC 的独立主机测试可使用 GCC/MinGW、CMake 和 Ninja 运行：

```powershell
cmake -S components/T_Connection_P4_Pro_bsp/host_tests_adc -B build/bsp-adc-host-tests -G Ninja
cmake --build build/bsp-adc-host-tests
ctest --test-dir build/bsp-adc-host-tests --output-on-failure
```

编译实际 `src/adc.cpp`，覆盖三路电压和两路电流的单元/通道映射、逐样本校准后平均、
分压还原、160 Ω 电流换算（包括 0/4/10/20 mA 和不裁剪超出标称范围的结果）、
无效参数和 GPIO13、满量程标志、读数失败时输出保持、初始化失败回滚和释放失败重试。
校准和采样使用模拟驱动，实板电压精度仍需使用已知电压与万用表对照验证。

在带有 GCC/MinGW、CMake 和 Ninja 的环境下运行：

```powershell
cmake -S components/T_Connection_P4_Pro_bsp/host_tests -B build/bsp-device-host-tests -G Ninja
cmake --build build/bsp-device-host-tests
ctest --test-dir build/bsp-device-host-tests --output-on-failure
```

测试编译实际的 `device.cpp`、`gpio.cpp`、`esp32c6.cpp` 和 `lora.cpp`，通过模拟外设和 ESP-IDF 服务验证
初始化顺序、错误传递和重试、GPIO 保持、原生指针生命周期及原生配置保留、资源释放和重试。实际外设通信
仍需在开发板上验证。C6 分别覆盖开关关闭/开启、延迟创建、初始化失败重试、配置冲突、
蓝牙释放前置条件、整板初始化/释放顺序，以及 Hosted 接管后 EN/reset 引脚的保持。

项目配置/构建下载 `jgromes__radiolib` 后，还会编译实际的
`radiolib_esp_idf_hal.cpp` 和 RadioLib HAL 基类，验证 SPI 分段传输、ISR 移除失败时
禁用应用回调、保留注册及 SPI 设备释放重试；尚未下载依赖时跳过该项 HAL 测试。
