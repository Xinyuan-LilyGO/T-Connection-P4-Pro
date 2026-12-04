<h1 align="center">T-Connection-P4-Pro</h1>

<p align="center">基于 ESP32-P4 与 ESP32-C6 的工业连接开发平台</p>

# SDK

本项目使用 **ESP-IDF 5.5.3**，编译目标为 `esp32p4`。请先安装对应版本的开发环境：

- [ESP-IDF v5.5.3](https://github.com/espressif/esp-idf/tree/v5.5.3)
- [ESP32-P4 ESP-IDF 编程指南](https://docs.espressif.com/projects/esp-idf/zh_CN/v5.5.3/esp32p4/index.html)

项目通过 ESP-IDF Component Manager 管理依赖，首次配置时需要联网下载。主要依赖包括 LVGL 9.2.0、RadioLib 7.7.1、ESP-Hosted 2.12.13 和 esp_wifi_remote 1.6.4；具体以各组件清单及 `dependencies.lock` 为准。

# 概述

T-Connection-P4-Pro 是以 ESP32-P4 为主控制器、ESP32-C6 为无线协处理器的开发平台，面向工业设备连接、数据采集、远程监测和触摸交互应用。板卡集成 LCD 与电容触摸、以太网、LoRa、GPS、RS485、RS232、模拟量采集、光耦数字输入和继电器。

ESP32-P4 负责显示、应用和外设控制，ESP32-C6 通过 SDIO 与主控通信，为应用提供 Wi-Fi 和 BLE。仓库提供板级支持包（BSP）、独立外设示例和基于 LVGL 的出厂界面。

## T-Connection-P4-Pro 功能支持表

✅ 表示当前项目已有对应驱动或示例；⚠️ 表示存在接线或软件使用限制。表中的支持状态以本仓库实现为准。

| 功能             | 支持情况 |  芯片&模块   |  范围   | 使用要求和限制                                                                   |
| ---------------- | :------: | :----------: | :-----: | -------------------------------------------------------------------------------- |
| LCD 显示         |    ✅     |    ST7796    |         | 分辨率为 222×480，通过 MIPI-DSI 接口驱动                                         |
| 电容触摸         |    ✅     |   CST226SE   |         | 提供电容触摸检测功能                                                             |
| Wi-Fi            |    ✅     |   ESP32-C6   |         | 由 ESP32-C6 提供 Wi-Fi 无线连接功能                                              |
| BLE              |    ✅     |   ESP32-C6   |         | 由 ESP32-C6 提供 BLE 蓝牙低功耗通信功能                                          |
| 以太网           |    ✅     |   IP101GRI   |         | 支持 10/100 Mbps 以太网通信                                                      |
| LoRa             |    ✅     |    SX1276    |         | 提供 LoRa 无线通信功能                                                           |
| GPS              |    ✅     |     L76K     |         | 提供 GNSS/GPS 定位功能                                                           |
| RS232            |    ✅     |  TD501D232H  |         | 提供 RS232 电平串行通信接口                                                      |
| RS485            |    ✅     | TD501D485H-A |         | 提供 RS485 差分串行通信接口                                                      |
| 电源供电         |    ✅     |      —       | 12–24 V | 支持 12–24 V 直流电源输入                                                        |
| 输入电压测量     |    ✅     |    GS8551    | 1–10 V  | 3 路输入电压经电阻分压后送入 ADC 进行采集                                        |
| 输入电流测量     |    ✅     |    GS8551    | 4–20 mA | 2 路 4–20 mA 输入信号经采样电阻转换为电压后送入 ADC 采集                         |
| 频率转电压读取   |    ✅     |    LM331     |         | 采集 LM331 电压输出端 FIN_VO（GPIO21）的电压，并根据标定关系换算输入频率         |
| 光耦数字输入检测 |    ✅     |    TLP292    |         | 提供 6 路光耦隔离数字输入；输入有效时，向 ESP32-P4 输出 3.3 V 高电平             |
| 5 V 继电器       |    ✅     |      —       |   5 V   | GPIO36 为低电平时继电器吸合，高电平时释放；继电器输出为无源干接点                |
| USB 转串口       |    ✅     |    CH343P    |         | 板载 USB Type-C 接口通过 CH343P 连接 ESP32-P4 UART，用于固件下载、串口日志和调试 |

# 注意事项

- **P4 与 C6 需要分别烧录。** 在根目录执行 `idf.py flash` 下载的是 P4 应用，不会同时更新 C6 固件。无线功能需要配套的 ESP-Hosted SDIO 从机固件。
- **LCD 依赖 PSRAM。** 显示例程已提供对应默认配置；复用代码时需同时启用 PSRAM 和启动初始化。
- **LoRa 与 Hosted 应核对资源分配。** LoRa 使用 SPI2 和 GPIO4～8；同时使用无线时，ESP-Hosted 应配置为板载 SDIO 接线，避免使用与 LoRa 冲突的 SPI 配置。
- **GPIO35 存在复用。** 当前定义同时将其用于 BOOT 按键和以太网 RMII TXD1；运行以太网时不要将其独立配置为普通按键输入。
- **继电器注意初始化电平。** 接入负载前先确认启动行为。详细接线与控制说明见[继电器示例](./main/examples/relay_5v/README.md)。
- 电压、电流和 FIN_VO 输入应满足模拟前端及 ADC 的电气范围。电阻换算值不能作为保证量程或精度；具体见 [BSP 文档](./components/T_Connection_P4_Pro_bsp/README.md)。

# 硬件特性

硬件资料见[整机原理图](./hardware/T_Connect_Pro_P4_Merged.pdf)及 [PCB 工程文件](./hardware/pcb_files/)。下表结合原理图、BSP 引脚定义和例程配置整理；不同板卡修订版本请以实物为准。

## 1、MCU

| 项目               | 说明                                                    |
| ------------------ | ------------------------------------------------------- |
| 主控制器           | ESP32-P4                                                |
| 处理器架构         | RISC-V，双核高性能处理器与低功耗处理器                  |
| 开发框架           | ESP-IDF 5.5.3，C / C++                                  |
| 图形接口           | 当前显示使用单数据通道 MIPI-DSI                         |
| 有线网络           | P4 EMAC + 外部 IP101GRI PHY                             |
| 无线协处理器       | ESP32-C6-MINI-1-N4                                      |
| 主控与协处理器连接 | SDIO，示例配置为 4 位、40 MHz                           |
| 无线应用方式       | P4 通过 ESP-Hosted / esp_wifi_remote 使用 C6 的无线功能 |

## 2、外设模块

| 模块       | 型号或电路               | 说明                            |
| ---------- | ------------------------ | ------------------------------- |
| 无线       | ESP32-C6-MINI-1-N4       | Wi-Fi / BLE 协处理器            |
| 以太网     | IP101GRI                 | RMII，10/100 Mbps               |
| LoRa       | SX1276                   | 当前 BSP 和示例使用的驱动型号   |
| GPS        | L76K                     | UART，默认初始波特率 9600       |
| RS485      | TD501D485H-A             | 板载 RS485 收发模块             |
| RS232      | TD501D232H               | 板载 RS232 收发模块             |
| 电压采集   | GS8551 与分压、滤波电路  | 100 kΩ / 47 kΩ 分压，可读取三路 |
| 电流采集   | GS8551 与 160 Ω 采样电阻 | 两路独立电流输入                |
| 频率转电压 | LM331                    | BSP 读取 FIN_VO 输出电压        |
| 数字输入   | 光耦输入电路             | OUT3～OUT8 六路                 |
| 继电器     | HRS4H-S-DC5V 系列        | 5 V 线圈，GPIO36 控制           |
| USB 转串口 | CH343P                   | P4 下载与日志                   |

## 3、存储

| 模块     | 配置                                                     |
| -------- | -------------------------------------------------------- |
| P4 Flash | GD25Q128ESIG，128 Mbit（16 MB）；`factory` 按 16 MB 配置 |
| P4 PSRAM | 显示例程启用 Hex PSRAM，配置速率为 200 MHz               |
| C6 Flash | ESP32-C6-MINI-1-N4，4 MB                                 |

根目录公共 `sdkconfig.defaults` 仍使用 2 MB Flash 默认配置；`factory` 的默认配置会覆盖为 16 MB。自定义分区表和其他例程时，应同步核对实际 Flash 容量。

## 4、显示

| 项目       | 说明                                                                 |
| ---------- | -------------------------------------------------------------------- |
| 显示控制器 | ST7796                                                               |
| 原生分辨率 | 222×480                                                              |
| 显示接口   | 单数据通道 MIPI-DSI，当前 BSP 配置 480 Mbps                          |
| 像素格式   | RGB888，24 bit                                                       |
| 触摸控制器 | CST226SE                                                             |
| 触摸接口   | I2C，独立复位和中断信号                                              |
| 显示旋转   | 支持相对默认方向顺时针 0° / 90° / 180° / 270°；90° / 270° 为 480×222 |
| 背光       | GPIO32，高电平开启；出厂界面提供亮度调节                             |

## 5、接口

| 接口       | 类型                 | 描述                                                                          |
| ---------- | -------------------- | ----------------------------------------------------------------------------- |
| 下载与日志 | USB Type-C / CH343P  | P4 串口下载和监视                                                             |
| 有线网络   | RJ45                 | IP101GRI 以太网                                                               |
| 工业串口   | RS485 / RS232        | 各一路，接线见[串口说明](./components/T_Connection_P4_Pro_bsp/RS485_RS232.md) |
| 模拟输入   | 电压 / 电流 / FIN_VO | 具体可用通道及限制见下方引脚表                                                |
| 数字输入   | 光耦输入             | 六路输入检测                                                                  |
| 继电器输出 | COM / NC / NO        | 干接点，本身不向外部负载供电                                                  |
| C6 下载    | 引出的 UART0         | 使用外接 USB 转串口连接 C6 下载信号                                           |
| 显示连接   | FPC                  | LCD MIPI-DSI 和触摸信号                                                       |

# T-Connection-P4-Pro 引脚

以下数字均为 **ESP32-P4 GPIO 编号**，不是连接器针脚序号。软件定义见 [pins.hpp](./components/T_Connection_P4_Pro_bsp/include/pins.hpp)；连接器位置及供电网络请结合原理图确认。

## LCD 和触摸引脚

| 引脚或信号        | 功能            | 描述                     |
| ----------------- | --------------- | ------------------------ |
| MIPI-DSI 专用信号 | DSI CLK / DATA0 | LCD 时钟与单通道差分数据 |
| GPIO32            | LCD_BL          | 高电平开启背光           |
| GPIO27            | TOUCH_SDA       | 触摸 I2C 数据            |
| GPIO12            | TOUCH_SCL       | 触摸 I2C 时钟            |
| GPIO26            | TOUCH_RST       | 触摸复位                 |
| GPIO39            | TOUCH_INT       | 触摸中断                 |

## LoRa 和 GPS 引脚

| 引脚   | 功能          | 描述                                                                                  |
| ------ | ------------- | ------------------------------------------------------------------------------------- |
| GPIO2  | LoRa 预留信号 | 保留 BUSY 命名，当前 SX1276 示例不使用                                                |
| GPIO3  | LoRa DIO0     | 宏名为 `LORA_SX1276_DIO2_PIN`，当前驱动按 DIO0 / TxDone / RxDone 使用，需核对模块接线 |
| GPIO4  | LORA_MISO     | SPI2 数据输入                                                                         |
| GPIO5  | LORA_MOSI     | SPI2 数据输出                                                                         |
| GPIO6  | LORA_SCLK     | SPI2 时钟                                                                             |
| GPIO7  | LORA_CS       | LoRa 片选                                                                             |
| GPIO8  | LORA_RST      | LoRa 复位                                                                             |
| GPIO9  | GPS_WUP       | L76K 唤醒控制                                                                         |
| GPIO10 | GPS_RX        | P4 接收，连接 GPS TX                                                                  |
| GPIO11 | GPS_TX        | P4 发送，连接 GPS RX                                                                  |

`pins.hpp` 同时保留 SX1262 引脚宏，但当前 LoRa 实现为 SX1276，不能只修改宏名就直接替换芯片驱动。当前 SX1276 的 DIO1 未连接，依赖该信号的功能需补充硬件接线和配置。

## RS485、RS232 和继电器引脚

| 引脚   | 功能     | 描述                                   |
| ------ | -------- | -------------------------------------- |
| GPIO47 | RS485_RX | P4 接收                                |
| GPIO46 | RS485_TX | P4 发送                                |
| GPIO45 | RS232_RX | P4 接收                                |
| GPIO48 | RS232_TX | P4 发送                                |
| GPIO36 | RELAY    | 低电平吸合，高电平释放                 |
| GPIO35 | BOOT     | 与以太网 TXD1 复用，使用前确认当前功能 |

## 模拟量采集引脚

| 引脚   | 输入   | ADC 映射       | 说明                     |
| ------ | ------ | -------------- | ------------------------ |
| GPIO54 | INPUT1 | ADC2 channel 5 | 电压输入                 |
| GPIO53 | INPUT2 | ADC2 channel 4 | 电压输入                 |
| GPIO20 | INPUT3 | ADC1 channel 4 | 电压输入                 |
| GPIO22 | INPUT5 | ADC1 channel 6 | 电流输入，160 Ω 采样电阻 |
| GPIO23 | INPUT6 | ADC1 channel 7 | 电流输入，160 Ω 采样电阻 |
| GPIO21 | FIN_VO | ADC1 channel 5 | LM331 输出电压           |

电压输入按 `输入电压 = ADC 引脚电压 × 147 / 47` 还原；电流输入按 `电流（mA）= ADC 引脚电压（mV）/ 160` 换算。FIN_VO 直接返回引脚电压，不使用上述分压或电流换算。ADC 读数使用校准和平均采样，具体 API 见 [BSP 文档](./components/T_Connection_P4_Pro_bsp/README.md)。

## 光耦数字输入引脚

| 引脚   | 功能 | 描述       |
| ------ | ---- | ---------- |
| GPIO40 | OUT3 | 高电平有效 |
| GPIO41 | OUT4 | 高电平有效 |
| GPIO42 | OUT5 | 高电平有效 |
| GPIO43 | OUT6 | 高电平有效 |
| GPIO33 | OUT7 | 高电平有效 |
| GPIO44 | OUT8 | 高电平有效 |

OUT 是光耦输出侧的网络名称，对 P4 均为输入。BSP 启用内部下拉，`input_check` 示例提供 30 ms 消抖；外部输入有效时仍应确认 GPIO 电压满足高电平门限。

## IP101 以太网引脚

| 引脚   | 功能      | 描述                         |
| ------ | --------- | ---------------------------- |
| GPIO31 | MDC       | PHY 管理时钟                 |
| GPIO52 | MDIO      | PHY 管理数据                 |
| GPIO51 | PHY_RSTN  | PHY 复位                     |
| GPIO50 | RMII_CLK  | RMII 参考时钟                |
| GPIO49 | RMII_TXEN | 发送使能                     |
| GPIO34 | RMII_TXD0 | 发送数据 0                   |
| GPIO35 | RMII_TXD1 | 发送数据 1，与 BOOT 定义复用 |
| GPIO29 | RMII_RXD0 | 接收数据 0                   |
| GPIO30 | RMII_RXD1 | 接收数据 1                   |
| GPIO28 | RMII_RXDV | 接收数据有效                 |

当前 BSP 配置的 PHY 地址为 `1`。

## ESP32-C6 控制和 SDIO 引脚

| P4 引脚 | 功能      | 描述                                             |
| ------- | --------- | ------------------------------------------------ |
| GPIO24  | C6_EN     | C6 使能 / 复位；启用 ESP-Hosted 时由 Hosted 管理 |
| GPIO25  | C6_WAKEUP | C6 唤醒信号                                      |
| GPIO18  | SDIO_CLK  | SDIO 时钟                                        |
| GPIO19  | SDIO_CMD  | SDIO 命令                                        |
| GPIO14  | SDIO_D0   | SDIO 数据 0                                      |
| GPIO15  | SDIO_D1   | SDIO 数据 1                                      |
| GPIO16  | SDIO_D2   | SDIO 数据 2                                      |
| GPIO17  | SDIO_D3   | SDIO 数据 3                                      |

# T-Connection-P4-Pro 功耗

当前仓库未提供整板功耗测试报告。功耗与 LCD 背光、P4 工作状态、C6 无线连接、以太网链路及继电器状态有关，需在明确供电条件和固件配置后进行实测。

# 环境安装

## Windows

1. 按 [ESP-IDF Windows 安装指南](https://docs.espressif.com/projects/esp-idf/zh_CN/v5.5.3/esp32p4/get-started/windows-setup.html)安装 **ESP-IDF 5.5.3** 和配套工具链。
2. 命令行构建时，使用已导出 ESP-IDF 环境的 PowerShell；VS Code 用户安装并配置 Espressif IDF 扩展。
3. 将项目放在本地目录。仓库 `.vscode/settings.json` 中的 ESP-IDF 路径、Python 路径、工具路径及串口是开发者本机配置，请修改为自己的安装位置和设备端口。
4. 使用可传输数据的 USB Type-C 线连接开发板，在设备管理器中确认 CH343P 串口；无法识别时安装对应驱动。

## Linux 和 macOS

按 [ESP-IDF Linux 与 macOS 安装指南](https://docs.espressif.com/projects/esp-idf/zh_CN/v5.5.3/esp32p4/get-started/linux-macos-setup.html)安装对应依赖、ESP-IDF 5.5.3 并导出环境。

下面的 `idf.py` 命令同样适用，只需将串口替换为实际设备，例如 Linux 的 `/dev/ttyACM0`、`/dev/ttyUSB0` 或 macOS 的 `/dev/cu.*`，并确认当前用户具备串口访问权限。

# 编译和烧录

## 1、选择例程

所有例程位于 [main/examples](./main/examples/README.md)，每个例程独立保存构建输出和配置。

| 例程                                                                   | 功能说明                                                             |
| ---------------------------------------------------------------------- | -------------------------------------------------------------------- |
| [factory](./main/examples/factory/README.md)                           | LVGL 出厂界面，包含 LoRa、GPS、串口、以太网、ADC、输入检测和设置入口 |
| [devices](./main/examples/devices/README.md)                           | 整板设备初始化及设备对象 API                                         |
| [lcd_touch](./main/examples/lcd_touch/README.md)                       | LCD 五色条、显示旋转与触摸测试                                       |
| [lvgl_fps_test](./main/examples/lvgl_fps_test/README.md)               | LVGL 官方 benchmark 与 FPS 输出                                      |
| [gps](./main/examples/gps/README.md)                                   | L76K 数据读取与定位诊断                                              |
| [lora](./main/examples/lora/README.md)                                 | SX1276 收发，默认 868 MHz                                            |
| [rs485_rs232](./main/examples/rs485_rs232/README.md)                   | 两路串口周期发送与接收打印                                           |
| [ethernet](./main/examples/ethernet/README.md)                         | IP101 以太网初始化与联网                                             |
| [sdio_slave](./main/examples/sdio_slave/README.md)                     | P4 通过 C6 SDIO 联网并进行 SNTP 校时；此目录编译的是 P4 主机程序     |
| [adc_vc_meter](./main/examples/adc_vc_meter/README.md)                 | 三路可用电压输入与两路电流输入采样                                   |
| [frequency_to_voltage](./main/examples/frequency_to_voltage/README.md) | 读取 LM331 的 FIN_VO 电压                                            |
| [input_check](./main/examples/input_check/README.md)                   | 六路光耦数字输入检测与消抖                                           |
| [relay_5v](./main/examples/relay_5v/README.md)                         | 每 2 秒切换一次继电器状态                                            |

使用 VS Code 时，在 `.vscode/settings.json` 中选择已有例程：

```json
"tConnectionP4.example": "factory"
```

保存后使用 ESP-IDF 扩展的 Build、Flash、Monitor 或 Menuconfig。例程名称相对于 `main/examples/`，不包含此前缀。

## 2、编译 P4 应用

在已导出 ESP-IDF 5.5.3 环境的终端中进入项目根目录，以下以出厂界面为例：

```powershell
cd "你的项目路径/T-Connection-P4-Pro"
idf.py --version
idf.py -B build/factory -D T_CONNECTION_P4_EXAMPLE=factory build
```

项目已将目标设为 `esp32p4`。首次配置会自动加载公共默认配置及所选例程的 `sdkconfig.defaults`，并下载所需依赖。

如需调整配置：

```powershell
idf.py -B build/factory -D T_CONNECTION_P4_EXAMPLE=factory menuconfig
```

`factory` 的默认 Wi-Fi、NTP 服务器和时区位于 `Factory connectivity` 菜单；时区默认 `CST-8`，显示北京时间。出厂界面 SET 页保存的 Wi-Fi 凭据优先于 menuconfig 默认值。

每个构建目录只能对应一个例程。例如切换到显示测试时使用：

```powershell
idf.py -B build/lcd_touch -D T_CONNECTION_P4_EXAMPLE=lcd_touch build
```

已有构建目录的 `sdkconfig` 优先于 defaults。修改默认配置后，请通过 menuconfig 同步修改，或使用新的构建目录重新生成配置。

## 3、烧录 P4 并查看日志

将 `COM246` 替换为实际 P4 串口：

```powershell
idf.py -B build/factory -D T_CONNECTION_P4_EXAMPLE=factory -p COM246 flash monitor
```

串口监视器使用 `Ctrl+]` 退出。自动进入下载模式失败时，按住 P4 BOOT，按一下 RESET 后松开 BOOT，再重新下载；下载完成后复位运行。

## 4、ESP32-C6 从机固件烧录

仅在使用 Wi-Fi / BLE 且 C6 尚未运行兼容固件，或需要更新从机时执行。固件位于 [firmware/c6_slave](./firmware/c6_slave/)。P4 应用和 C6 从机必须使用匹配的 ESP-Hosted 传输方式与固件配置。

1. 使用 **3.3 V 逻辑电平**的 USB 转串口连接 C6 UART0：适配器 TX 接 `C6_U0RXD`，RX 接 `C6_U0TXD`，GND 共地。
2. 使用 C6 对应的 BOOT（IO9）与 RESET（EN）使其进入下载模式，确认外接适配器的串口号。不要将 P4 串口或 P4 BOOT 与 C6 混淆。
3. 按当前仓库分区表写入以下分立文件。`COM_C6` 是占位符，运行前需替换为实际端口。

| 文件                   | 烧录地址  |
| ---------------------- | --------- |
| `bootloader.bin`       | `0x0`     |
| `partition-table.bin`  | `0x8000`  |
| `ota_data_initial.bin` | `0xD000`  |
| `network_adapter.bin`  | `0x10000` |

```powershell
python -m esptool --chip esp32c6 --port COM_C6 write_flash 0x0 firmware/c6_slave/bootloader.bin 0x8000 firmware/c6_slave/partition-table.bin 0xD000 firmware/c6_slave/ota_data_initial.bin 0x10000 firmware/c6_slave/network_adapter.bin
```

以上地址对应仓库当前 `partition-table.bin`，更换固件包后应以新包的烧录说明为准。不要在同一次操作中叠加写入另一份整包镜像。下载后复位 C6，再运行 P4 的 `sdio_slave` 或 `factory`，检查串口中的协处理器连接和版本信息。

![ESP32-C6 串口烧录连接参考](./image/esp32c6_flash_serial.png)

## 5、出厂界面使用

- 启动后进入 Home，左右拖动选择 `LORA / GPS / SERIAL / ETH / ADC / INPUT / SET`，点击进入对应页面。
- Home 后台服务负责 Wi-Fi、SNTP 校时和 GPS。SET 页支持无线开关、网络扫描与凭据保存、继电器控制、背光亮度和设备信息查看。
- Wi-Fi 获得 IP 后进行校时；BLE 默认关闭，当前出厂程序未添加广播或 GATT 业务。
- 屏幕底部中心的触摸 Home 按键用于返回 Home。完整功能说明见 [factory 文档](./main/examples/factory/README.md)。

# 🎯 官网文档

- [ESP-IDF ESP32-P4 编程指南](https://docs.espressif.com/projects/esp-idf/zh_CN/v5.5.3/esp32p4/index.html)
- [ESP-IDF ESP32-C6 编程指南](https://docs.espressif.com/projects/esp-idf/zh_CN/v5.5.3/esp32c6/index.html)
- [ESP-Hosted](https://github.com/espressif/esp-hosted-mcu)
- [LVGL 9.2 文档](https://docs.lvgl.io/9.2/)
- [RadioLib](https://github.com/jgromes/RadioLib)
- [LILYGO GitHub](https://github.com/Xinyuan-LilyGO)

# FAQ

#### 1. 为什么直接执行 `idf.py build` 提示找不到 `hello_world`？

当前构建脚本默认例程为 `hello_world`，但仓库没有该目录。请显式传入 `-D T_CONNECTION_P4_EXAMPLE=factory`，并使用对应的 `-B build/factory`，或在 VS Code 中选择现有例程。

#### 2. 为什么切换例程后提示构建目录不匹配？

项目为每个例程保留独立配置，同一个目录不能切换到另一个例程。切换例程时同时修改 `-B` 与 `T_CONNECTION_P4_EXAMPLE`，例如 `build/gps` 配合 `gps`。

#### 3. 为什么 P4 烧录成功后 Wi-Fi 仍不可用？

先确认 C6 已烧录兼容的 ESP-Hosted **SDIO** 从机固件，再检查 P4 是否启用 BSP ESP32-C6、ESP-Hosted 和 Wi-Fi Remote，SDIO 引脚是否与本页一致。还应确认网络为 2.4 GHz，并检查 SSID、密码及串口连接日志。`factory` 已保存的凭据会覆盖 menuconfig 默认网络。

#### 4. 为什么修改 `sdkconfig.defaults` 后没有生效？

defaults 用于生成初始配置，不会直接覆盖已有 `build/<例程>/sdkconfig`。使用对应构建目录的 menuconfig 修改，或为同一例程指定新构建目录。

#### 5. 为什么 LCD 初始化失败或卡住？

先检查 PSRAM 是否成功初始化，以及是否选择了显示例程的配置。正常使用保持 `CONFIG_T_CONNECTION_P4_LCD_READ_ID` 关闭：当前 ESP-IDF 5.5.3 的 DSI ID 读取在面板不应答时可能无限等待。还需检查 FPC 连接与供电，具体见 [LCD 示例](./main/examples/lcd_touch/README.md)。

#### 7. 为什么电流读数或频率读数与预期不同？

电流按 160 Ω 采样电阻换算，不减去 4 mA 零点；例如 1600 mV 对应 10 mA。FIN_VO 接口输出的是 LM331 转换后的电压，没有自动计算频率，频率换算需结合实际比例电阻、电容和标定结果完成。

#### 8. 为什么 LoRa 初始化或通信失败？

确认实际模块与 SX1276 驱动匹配、天线连接正确、GPIO3 接模块 DIO0，并核对双方频率、带宽、扩频因子、编码率、同步字和 CRC。示例默认频率为 868 MHz，修改时需匹配模块频段。同时检查 Hosted 是否占用 LoRa 的 SPI2 或 GPIO4～8，详见 [LoRa 示例](./main/examples/lora/README.md)。

#### 9. 为什么继电器的开关电平与预期相反？

当前电路为低电平吸合、高电平释放，5 V 指线圈供电电压。`relay_5v` 示例和出厂 SET 页面按此逻辑控制；整板初始化时的初始电平需另行核对。P1 是 COM / NC / NO 干接点，详细说明见[继电器接线文档](./main/examples/relay_5v/README.md)。

#### 10. 为什么以太网有链路但没有 IP？

链路建立只代表 PHY 与对端连接，不代表 DHCP 已成功。检查局域网是否提供 DHCP、网线和路由器端口是否正常；通过以太网例程或出厂 ETH 页查看状态。ETH 页默认 Ping DHCP 网关，也可指定局域网 IPv4；对端禁用 ICMP 时没有 Ping 回复不能直接判定 PHY 故障。
