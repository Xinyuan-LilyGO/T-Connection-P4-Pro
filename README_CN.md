<h1 align="center">T-Connection-P4-Pro</h1>

## 1️⃣ 产品简介

| 产品 | SoC | FLASH | PSRAM | 屏幕 | 尺寸 |
| :--- | :-: | :---: | :---: | :--: | :--: |
| T-Connection-P4-Pro_V1.0 | ESP32-P4 | 16MB | 32MB | 2.25" IPS RGB 222×480 | 2.25 Inch |

T-Connection-P4-Pro 是一款以 **ESP32-P4** 为主控的高集成度通信测试开发板，板载 **ESP32-C6** 协处理器（支持 WiFi/BLE），集成 **LoRa SX1262**、**GPS L76K**、**RS485/RS232**、**Ethernet IP101** 等多种通信接口，适用于物联网网关、通信测试、数据采集等场景。

## 2️⃣ 示例说明

| 示例 | 说明 |
| :--- | :--- |
| factory | **综合工厂测试固件** — MIPI DSI 显示 + LVGL 图形界面 + 触摸 + LoRa + GPS + RS485/RS232 + GPIO + ADC + 以太网 + ESP32-C6 AT (WiFi/NTP)，包含完整 UI 页面切换和状态指示 |
| mipi_display | **MIPI DSI 显示初始化** — 配置 ST7796 驱动 IC 并点亮 2.25 寸 RGB 屏幕 |
| lvgl | **LVGL 图形库适配** — 初始化 MIPI DSI 显示 + 触摸，运行 LVGL 基础示例 |
| touch | **触摸面板测试** — 通过 I2C 读取触摸坐标并打印到串口 |
| lora_sx1276 | **LoRa SX1276 通信** — 通过 SPI 配置 LoRa 模块实现收发，带 LVGL 显示界面 |
| gps_l76k | **GPS L76K 定位** — 通过 UART 接收 NMEA 数据，使用 TinyGPSPlus 库解析 |
| eth | **以太网通信** — 初始化 IP101 PHY，通过 RMII 接口实现有线网络连接 |
| rs485 | **RS485 通信** — UART 转 RS485 半双工通信（TD501D485H 模块，带自动换向） |
| rs232 | **RS232 通信** — UART 转 RS232 全双工通信（TD501D232H 模块）|
| gpio | **GPIO 控制** — 控制 8 路 GPIO 输出（OUT1-OUT8）和 LED |
| esp32p4_host | **ESP32-P4 与 ESP32-C6 通信** — 通过 SPI 或 UART 与 ESP32-C6 从机通信，实现 WiFi 连接和 NTP 时间获取 |

## 3️⃣ PlatformIO 快速开始（推荐）

1. 安装 [Visual Studio Code](https://code.visualstudio.com/) 和 [Python](https://www.python.org/)
2. 在 VS Code 扩展中搜索并安装 `PlatformIO IDE`
3. 重启 VS Code 后，选择 `文件` → `打开文件夹` → 选择 `T-Connection-P4-Pro` 目录
4. 等待第三方依赖库自动安装完成
5. 打开 `platformio.ini`，在 `[platformio]` 部分取消注释你需要运行的 `default_envs`（确保只有一行生效），例如 `default_envs = factory`
6. 点击左下角 (✔) 编译，点击 (→) 下载固件，点击 (插头符号) 打开串口监视器

## 4️⃣ 引脚映射

### 屏幕 (MIPI DSI)
| 屏幕引脚 | ESP32-P4 引脚 |
| :------: | :-----------: |
| DSI_CLK_N | DSI_CLK_N |
| DSI_CLK_P | DSI_CLK_P |
| DSI_DATA0_P | DSI_DATA0_P |
| DSI_DATA0_N | DSI_DATA0_N |
| 背光 | IO32 |

### 触摸 (I2C)
| 触摸引脚 | ESP32-P4 引脚 |
| :------: | :-----------: |
| SDA | IO13 |
| SCL | IO12 |
| RST | IO26 |
| INT | IO20 |

### 以太网 (RMII)
| 以太网引脚 | ESP32-P4 引脚 |
| :--------: | :-----------: |
| MDIO | IO52 |
| MDC | IO31 |
| PHY_RSTN | IO51 |
| RMII_CLK | IO50 |
| RMII_TXEN | IO49 |
| RMII_TXD1 | IO35 |
| RMII_TXD0 | IO34 |
| RMII_RXD1 | IO30 |
| RMII_RXD0 | IO29 |
| RMII_RXDV | IO28 |

### LoRa SX1276 (SPI)
| LoRa 引脚 | ESP32-P4 引脚 |
| :-------: | :-----------: |
| BUSY | IO2 |
| INT/DIO2 | IO3 |
| MISO | IO4 |
| MOSI | IO5 |
| SCLK | IO6 |
| CS | IO7 |
| RST | IO8 |

### GPS L76K (UART)
| GPS 引脚 | ESP32-P4 引脚 |
| :------: | :-----------: |
| WUP | IO9 |
| RXD (P4→GPS) | IO10 |
| TXD (GPS→P4) | IO11 |

### RS485/RS232
| 接口 | 引脚 | ESP32-P4 引脚 |
| :--: | :--: | :-----------: |
| RS485 | TXD | IO47 |
| RS485 | RXD | IO46 |
| RS232 | TXD | IO45 |
| RS232 | RXD | IO48 |

### ESP32-C6 通信
| 信号 | ESP32-P4 引脚 | ESP32-C6 引脚 |
| :--: | :-----------: | :-----------: |
| EN | IO24 | EN |
| SPI_CLK | IO18 | GPIO19 |
| SPI_MOSI | IO19 | GPIO18 |
| SPI_MISO | IO14 | GPIO20 |
| SPI_CS | IO15 | GPIO21 |
| UART_TX | IO17 | RX |
| UART_RX | IO16 | TX |
| WAKEUP | IO25 | GPIO |
>- 目前ESP32-HOST SDIO固件需要在`ESP IDF`中开发才能使用，暂未适配

### GPIO 与 ADC
| 功能 | 引脚 |
| :--: | :--: |
| OUT1~OUT8 | IO27, IO39, IO40, IO41, IO42, IO43, IO33, IO44 |
| ADC1 (HP_ADC) | IO22 |
| ADC2 (HP_ADC) | IO23 |
| ADC3 (LP_ADC) | IO54 |
| ADC4 (LP_ADC) | IO53 |
| I_OUT | IO21 |
| 继电器 | IO36 |

## 5️⃣ 依赖库

- [lvgl](https://github.com/lvgl/lvgl) — 图形用户界面库
- [RadioLib](https://github.com/jgromes/RadioLib) — LoRa SX1276 驱动
- [TinyGPSPlus](https://github.com/mikalhart/TinyGPSPlus) — GPS NMEA 解析
- [ESP32_Display_Panel](https://github.com/esp-arduino-libs/ESP32_Display_Panel) — 显示面板驱动
- [hyn_driver_for_esp32](https://github.com/Xinyuan-LilyGO/hyn_driver_for_esp32) — 触摸驱动
- [esp32c6_slave](lib/esp32c6_slave/) — ESP32-C6 SPI 从机通信库
- [esp32c6_at](lib/esp32c6_at/) — ESP32-C6 AT 指令封装库

## 6️⃣ 版本记录

| 版本 | 日期 |
| :--: | :--: |
| T-Connection-P4-Pro_V1.0 | 2025-02-27 |
