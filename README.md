<h1 align="center">T-Connection-P4-Pro</h1>

## 1️⃣ Product Overview

| Product | SoC | FLASH | PSRAM | Display | Size |
| :--- | :-: | :---: | :---: | :-----: | :--: |
| T-Connection-P4-Pro_V1.0 | ESP32-P4 | 16MB | 32MB | 2.25" IPS RGB 222×480 | 2.25 Inch |

T-Connection-P4-Pro is a highly integrated communication test & development board powered by **ESP32-P4**. It features an **ESP32-C6** coprocessor (WiFi/BLE), **LoRa SX1276**, **GPS L76K**, **RS485/RS232**, and **Ethernet IP101** interfaces, making it ideal for IoT gateways, communication testing, and data acquisition.

## 2️⃣ Examples

| Example | Description |
| :------ | :---------- |
| factory | **Factory test firmware** — MIPI DSI display + LVGL UI + Touch + LoRa + GPS + RS485/RS232 + GPIO + ADC + Ethernet + ESP32-C6 AT (WiFi/NTP), with full page navigation and status indicators |
| mipi_display | **MIPI DSI display init** — Configure ST7796 driver IC and turn on the 2.25" RGB panel |
| lvgl | **LVGL graphics library** — Initialize MIPI DSI display + touch, run basic LVGL demo |
| touch | **Touch panel test** — Read touch coordinates over I2C and print to serial |
| lora_sx1276 | **LoRa SX1276 communication** — Configure LoRa module over SPI for TX/RX, with LVGL UI |
| gps_l76k | **GPS L76K positioning** — Receive NMEA data over UART, parsed by TinyGPSPlus |
| eth | **Ethernet communication** — Initialize IP101 PHY over RMII for wired networking |
| rs485 | **RS485 communication** — UART to RS485 half-duplex (TD501D485H module, auto-direction) |
| rs232 | **RS232 communication** — UART to RS232 full-duplex (TD501D232H module) |
| gpio | **GPIO control** — Drive 8 GPIO outputs (OUT1-OUT8) and LED |
| esp32p4_host | **ESP32-P4 ↔ ESP32-C6 bridge** — Communicate with ESP32-C6 slave over SPI or UART for WiFi connectivity and NTP time sync |

## 3️⃣ PlatformIO Quick Start (Recommended)

1. Install [Visual Studio Code](https://code.visualstudio.com/) and [Python](https://www.python.org/)
2. Search for and install the `PlatformIO IDE` extension in VS Code
3. Restart VS Code, select **File → Open Folder** → choose the `T-Connection-P4-Pro` directory
4. Wait for third-party dependencies to install automatically
5. Open `platformio.ini`, uncomment the desired `default_envs` under `[platformio]` (ensure only one is active), e.g. `default_envs = factory`
6. Click (✔) to compile, (→) to upload, (plug) to open serial monitor

## 4️⃣ Pin Map

### Display (MIPI DSI)
| Display Pin | ESP32-P4 Pin |
| :---------: | :----------: |
| DSI_CLK_N | DSI_CLK_N |
| DSI_CLK_P | DSI_CLK_P |
| DSI_DATA0_P | DSI_DATA0_P |
| DSI_DATA0_N | DSI_DATA0_N |
| Backlight | IO32 |

### Touch (I2C)
| Touch Pin | ESP32-P4 Pin |
| :-------: | :----------: |
| SDA | IO13 |
| SCL | IO12 |
| RST | IO26 |
| INT | IO20 |

### Ethernet (RMII)
| Ethernet Pin | ESP32-P4 Pin |
| :----------: | :----------: |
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
| LoRa Pin | ESP32-P4 Pin |
| :------: | :----------: |
| BUSY | IO2 |
| INT/DIO2 | IO3 |
| MISO | IO4 |
| MOSI | IO5 |
| SCLK | IO6 |
| CS | IO7 |
| RST | IO8 |

### GPS L76K (UART)
| GPS Pin | ESP32-P4 Pin |
| :-----: | :----------: |
| WUP | IO9 |
| RXD (P4→GPS) | IO10 |
| TXD (GPS→P4) | IO11 |

### RS485/RS232
| Interface | Signal | ESP32-P4 Pin |
| :-------: | :----: | :----------: |
| RS485 | TXD | IO47 |
| RS485 | RXD | IO46 |
| RS232 | TXD | IO45 |
| RS232 | RXD | IO48 |

### ESP32-C6 Communication
| Signal | ESP32-P4 Pin | ESP32-C6 Pin |
| :----: | :----------: | :----------: |
| EN | IO24 | EN |
| SPI_CLK | IO18 | GPIO19 |
| SPI_MOSI | IO19 | GPIO18 |
| SPI_MISO | IO14 | GPIO20 |
| SPI_CS | IO15 | GPIO21 |
| UART_TX | IO17 | RX |
| UART_RX | IO16 | TX |
| WAKEUP | IO25 | GPIO |
>- Currently, the ESP32-HOST SDIO firmware needs to be developed in `ESP IDF` to be used and it is not yet compatible.
  
### GPIO & ADC
| Function | Pin |
| :------: | :-: |
| OUT1~OUT8 | IO27, IO39, IO40, IO41, IO42, IO43, IO33, IO44 |
| ADC1 (HP_ADC) | IO22 |
| ADC2 (HP_ADC) | IO23 |
| ADC3 (LP_ADC) | IO54 |
| ADC4 (LP_ADC) | IO53 |
| I_OUT | IO21 |
| Relay | IO36 |

## 5️⃣ Dependencies

- [lvgl](https://github.com/lvgl/lvgl) — Graphics library
- [RadioLib](https://github.com/jgromes/RadioLib) — LoRa SX1276 driver
- [TinyGPSPlus](https://github.com/mikalhart/TinyGPSPlus) — GPS NMEA parser
- [ESP32_Display_Panel](https://github.com/esp-arduino-libs/ESP32_Display_Panel) — Display panel driver
- [hyn_driver_for_esp32](https://github.com/Xinyuan-LilyGO/hyn_driver_for_esp32) — Touch driver
- [esp32c6_slave](lib/esp32c6_slave/) — ESP32-C6 SPI slave communication library
- [esp32c6_at](lib/esp32c6_at/) — ESP32-C6 AT command wrapper library

## 6️⃣ Version History

| Version | Date |
| :-----: | :--: |
| T-Connection-P4-Pro_V1.0 | 2025-02-27 |
