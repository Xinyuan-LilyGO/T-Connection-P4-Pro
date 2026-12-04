<h1 align="center">T-Connection-P4-Pro</h1>

<p align="center">An industrial connectivity development platform based on ESP32-P4 and ESP32-C6</p>

<p align="center">English | <a href="./readme_cn.md">简体中文</a></p>

# SDK

This project uses **ESP-IDF 5.5.3** with the build target set to `esp32p4`. Install the matching development environment before building:

- [ESP-IDF v5.5.3](https://github.com/espressif/esp-idf/tree/v5.5.3)
- [ESP32-P4 ESP-IDF Programming Guide](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32p4/index.html)

Dependencies are managed by the ESP-IDF Component Manager. Internet access is required to download dependencies during the initial configuration. Main dependencies include LVGL 9.2.0, RadioLib 7.7.1, ESP-Hosted 2.12.13, and esp_wifi_remote 1.6.4. Refer to the component manifests and `dependencies.lock` for the exact dependency set.

# Overview

T-Connection-P4-Pro combines an ESP32-P4 main controller with an ESP32-C6 wireless coprocessor for industrial device connectivity, data acquisition, remote monitoring, and touch interfaces. The board integrates an LCD with capacitive touch, Ethernet, LoRa, GPS, RS485, RS232, analog inputs, optocoupler digital inputs, and a relay.

ESP32-P4 handles the application, display, and peripherals. ESP32-C6 connects to the main controller over SDIO and provides Wi-Fi and BLE. This repository includes a board support package (BSP), individual peripheral examples, and an LVGL factory application.

## T-Connection-P4-Pro Feature Support

✅ indicates that a driver or example is available in this repository. ⚠️ indicates that wiring or software usage restrictions apply. Support depends on the implementation in this repository.

| Feature                         | Support | Chip / module   | Range    | Requirements and limitations                                                                                 |
| ------------------------------ | :-----: | --------------- | -------- | ------------------------------------------------------------------------------------------------------------ |
| LCD display                    |    ✅    | ST7796          |          | Native resolution 222×480; driven through the MIPI-DSI interface.                                           |
| Capacitive touch               |    ✅    | CST226SE        |          | Provides capacitive touch detection.                                                                        |
| Wi-Fi                          |    ✅    | ESP32-C6        |          | Wi-Fi connectivity is provided by the ESP32-C6.                                                             |
| BLE                            |    ✅    | ESP32-C6        |          | BLE connectivity is provided by the ESP32-C6.                                                              |
| Ethernet                       |    ✅    | IP101GRI        |          | Supports 10/100 Mbps Ethernet communication.                                                                |
| LoRa                           |    ✅    | SX1276          |          | Provides LoRa wireless communication.                                                                       |
| GPS                            |    ✅    | L76K            |          | Provides GNSS/GPS positioning.                                                                              |
| RS232                          |    ✅    | TD501D232H      |          | Provides an RS232-level serial communication interface.                                                     |
| RS485                          |    ✅    | TD501D485H-A    |          | Provides an RS485 differential serial communication interface.                                              |
| Power supply                  |    ✅    | —               | 12–24 V  | Supports a 12–24 V DC power input.                                                                          |
| Input voltage measurement     |    ✅    | GS8551          | 1–10 V   | Three input voltages are resistor-divided and then sampled by the ADC.                                      |
| Input current measurement     |    ✅    | GS8551          | 4–20 mA  | Two 4–20 mA input signals are converted to voltages through shunt resistors and then sampled by the ADC.    |
| Frequency-to-voltage reading  |    ✅    | LM331           |          | Samples the LM331 FIN_VO voltage output on GPIO21 and converts it to input frequency according to calibration. |
| Optocoupler digital inputs    |    ✅    | TLP292          |          | Six isolated optocoupler inputs; an active input outputs a 3.3 V high level to the ESP32-P4.                |
| 5 V relay                    |    ✅    | —               | 5 V      | GPIO36 low energizes the relay and high releases it; the relay output is a passive dry contact.             |
| USB-to-UART                   |    ✅    | CH343P          |          | The onboard USB Type-C interface connects through CH343P to the ESP32-P4 UART for flashing, serial logs, and debugging. |

# Important Notes

- **Flash P4 and C6 separately.** Running `idf.py flash` from this project flashes the P4 application. It does not update C6 firmware. Wireless features require compatible ESP-Hosted SDIO slave firmware on C6.
- **Select an example explicitly for the first build.** The build script defaults to `hello_world`, which is absent from the current example directory. Use an existing example such as `factory` or `lcd_touch` as shown below.
- **The LCD requires PSRAM.** Display examples provide the required defaults. Enable PSRAM and its boot initialization when reusing display code in another application.
- **Check LoRa and Hosted resource allocation.** LoRa uses SPI2 and GPIO4–8. When using wireless connectivity alongside LoRa, configure ESP-Hosted for the board's SDIO wiring to avoid an SPI conflict.
- **GPIO35 is shared by BOOT and Ethernet TXD1.** Initialize board GPIO before Ethernet, and do not reconfigure GPIO35 as a button input or press BOOT while Ethernet is operating. The schematic also connects CH343P DTR to this signal; check its electrical behavior if USB connection or serial control affects Ethernet transmission.
- **Verify the relay state during startup before connecting a load.** The relay is active low. See the [relay example](./main/examples/relay_5v/README.md) for wiring and control details.
- Voltage, current, and FIN_VO inputs must remain within the limits of the analog front end and ADC. Conversion formulas do not establish a guaranteed measurement range or accuracy. See the [BSP documentation](./components/T_Connection_P4_Pro_bsp/README.md).

# Hardware Features

Hardware references are available in the [combined schematic](./hardware/T_Connect_Pro_P4_Merged.pdf) and [PCB project files](./hardware/pcb_files/). The information below is based on the schematic, BSP pin definitions, and example configurations. Check the actual hardware revision when connecting peripherals.

## 1. MCU

| Item                   | Description                                                            |
| ---------------------- | ---------------------------------------------------------------------- |
| Main controller        | ESP32-P4                                                               |
| Processor architecture | RISC-V, dual-core high-performance processor and a low-power processor |
| Development framework  | ESP-IDF 5.5.3, C / C++                                                 |
| Display interface      | Single-data-lane MIPI-DSI in the current implementation                |
| Wired networking       | P4 EMAC with an external IP101GRI PHY                                  |
| Wireless coprocessor   | ESP32-C6-MINI-1-N4                                                     |
| Coprocessor connection | SDIO, configured as 4-bit at 40 MHz in the wireless examples           |
| Wireless software      | ESP-Hosted / esp_wifi_remote on P4, backed by C6 firmware              |

## 2. Peripheral Modules

| Module                         | Device or circuit                       | Description                                 |
| ------------------------------ | --------------------------------------- | ------------------------------------------- |
| Wireless                       | ESP32-C6-MINI-1-N4                      | Wi-Fi / BLE coprocessor                     |
| Ethernet                       | IP101GRI                                | RMII, 10/100 Mbps                           |
| LoRa                           | SX1276                                  | Driver used by the current BSP and examples |
| GPS                            | L76K                                    | UART, initial default baud rate 9600        |
| RS485                          | TD501D485H-A                            | Onboard RS485 transceiver module            |
| RS232                          | TD501D232H                              | Onboard RS232 transceiver module            |
| Voltage acquisition            | GS8551 with divider and filter circuits | 100 kΩ / 47 kΩ divider; three usable inputs |
| Current acquisition            | GS8551 with 160 Ω shunt resistors       | Two independent current inputs              |
| Frequency-to-voltage converter | LM331                                   | The BSP reads the FIN_VO output voltage     |
| Digital inputs                 | Optocoupler input circuits              | Six inputs, OUT3 through OUT8               |
| Relay                          | HRS4H-S-DC5V series                     | 5 V coil, controlled by GPIO36              |
| USB-to-UART                    | CH343P                                  | P4 flashing and logs                        |

## 3. Memory and Storage

| Device   | Configuration                                                                 |
| -------- | ----------------------------------------------------------------------------- |
| P4 Flash | GD25Q128ESIG, 128 Mbit (16 MB); the `factory` example is configured for 16 MB |
| P4 PSRAM | Display examples enable Hex PSRAM at a configured speed of 200 MHz            |
| C6 Flash | ESP32-C6-MINI-1-N4, 4 MB                                                      |

The shared root `sdkconfig.defaults` still specifies a 2 MB Flash configuration. The `factory` defaults override it to 16 MB. Check the actual Flash capacity when configuring other examples or custom partition tables.

## 4. Display

| Item               | Description                                                                                                      |
| ------------------ | ---------------------------------------------------------------------------------------------------------------- |
| Display controller | ST7796                                                                                                           |
| Native resolution  | 222×480                                                                                                          |
| Display interface  | Single-data-lane MIPI-DSI, configured for 480 Mbps in the BSP                                                    |
| Pixel format       | RGB888, 24-bit                                                                                                   |
| Touch controller   | CST226SE                                                                                                         |
| Touch interface    | I2C with separate reset and interrupt signals                                                                    |
| Display rotation   | Clockwise 0° / 90° / 180° / 270° relative to the default orientation; 90° / 270° use 480×222 logical coordinates |
| Backlight          | GPIO32, active high; brightness control is available in the factory application                                  |

## 5. Interfaces

| Interface          | Type                       | Description                                                                                                |
| ------------------ | -------------------------- | ---------------------------------------------------------------------------------------------------------- |
| Flashing and logs  | USB Type-C / CH343P        | P4 serial flashing and monitoring                                                                          |
| Ethernet           | RJ45                       | IP101GRI Ethernet                                                                                          |
| Industrial serial  | RS485 / RS232              | One of each; see the [serial interface documentation](./components/T_Connection_P4_Pro_bsp/RS485_RS232.md) |
| Analog inputs      | Voltage / current / FIN_VO | See the pin tables below for available channels                                                            |
| Digital inputs     | Optocoupler inputs         | Six digital inputs                                                                                         |
| Relay output       | COM / NC / NO              | Dry contacts; the terminals do not supply power to a load                                                  |
| C6 flashing        | Exposed UART0 signals      | Connect an external USB-to-UART adapter                                                                    |
| Display connection | FPC                        | LCD MIPI-DSI and touch signals                                                                             |

# T-Connection-P4-Pro Pin Definitions

Numbers below are **ESP32-P4 GPIO numbers**, not connector pin numbers. Software definitions are in [pins.hpp](./components/T_Connection_P4_Pro_bsp/include/pins.hpp). Refer to the schematic for connector locations and power connections.

## LCD and Touch Pins

| Pin or signal              | Function        | Description                          |
| -------------------------- | --------------- | ------------------------------------ |
| Dedicated MIPI-DSI signals | DSI CLK / DATA0 | Differential clock and one data lane |
| GPIO32                     | LCD_BL          | High enables the backlight           |
| GPIO27                     | TOUCH_SDA       | Touch I2C data                       |
| GPIO12                     | TOUCH_SCL       | Touch I2C clock                      |
| GPIO26                     | TOUCH_RST       | Touch reset                          |
| GPIO39                     | TOUCH_INT       | Touch interrupt                      |

## LoRa and GPS Pins

| Pin    | Function             | Description                                                                                                          |
| ------ | -------------------- | -------------------------------------------------------------------------------------------------------------------- |
| GPIO2  | Reserved LoRa signal | Retains the BUSY name; unused by the current SX1276 example                                                          |
| GPIO3  | LoRa DIO0            | Named `LORA_SX1276_DIO2_PIN` in the BSP; used as DIO0 / TxDone / RxDone by the current driver. Verify module wiring. |
| GPIO4  | LORA_MISO            | SPI2 data input                                                                                                      |
| GPIO5  | LORA_MOSI            | SPI2 data output                                                                                                     |
| GPIO6  | LORA_SCLK            | SPI2 clock                                                                                                           |
| GPIO7  | LORA_CS              | LoRa chip select                                                                                                     |
| GPIO8  | LORA_RST             | LoRa reset                                                                                                           |
| GPIO9  | GPS_WUP              | L76K wake-up control                                                                                                 |
| GPIO10 | GPS_RX               | P4 receive; connect to GPS TX                                                                                        |
| GPIO11 | GPS_TX               | P4 transmit; connect to GPS RX                                                                                       |

`pins.hpp` also retains SX1262 pin macros, but the current implementation uses SX1276. Changing macro names alone does not replace the chip driver. SX1276 DIO1 is currently unconnected; features that require it need additional wiring and configuration.

## RS485, RS232, and Relay Pins

| Pin    | Function | Description                                           |
| ------ | -------- | ----------------------------------------------------- |
| GPIO47 | RS485_RX | P4 receive                                            |
| GPIO46 | RS485_TX | P4 transmit                                           |
| GPIO45 | RS232_RX | P4 receive                                            |
| GPIO48 | RS232_TX | P4 transmit                                           |
| GPIO36 | RELAY    | Low energizes the relay; high releases it             |
| GPIO35 | BOOT     | Shared with Ethernet TXD1; check ownership before use |

## Analog Input Pins

| Pin    | Input  | ADC mapping    | Description                         |
| ------ | ------ | -------------- | ----------------------------------- |
| GPIO54 | INPUT1 | ADC2 channel 5 | Voltage input                       |
| GPIO53 | INPUT2 | ADC2 channel 4 | Voltage input                       |
| GPIO20 | INPUT3 | ADC1 channel 4 | Voltage input                       |
| GPIO22 | INPUT5 | ADC1 channel 6 | Current input, 160 Ω shunt resistor |
| GPIO23 | INPUT6 | ADC1 channel 7 | Current input, 160 Ω shunt resistor |
| GPIO21 | FIN_VO | ADC1 channel 5 | LM331 output voltage                |

Voltage inputs use `input voltage = ADC pin voltage × 147 / 47`. Current inputs use `current (mA) = ADC pin voltage (mV) / 160`. FIN_VO returns the pin voltage directly, without either conversion. ADC readings use calibration and averaging. See the [BSP documentation](./components/T_Connection_P4_Pro_bsp/README.md) for the APIs.

## Optocoupler Digital Input Pins

| Pin    | Function | Description |
| ------ | -------- | ----------- |
| GPIO40 | OUT3     | Active high |
| GPIO41 | OUT4     | Active high |
| GPIO42 | OUT5     | Active high |
| GPIO43 | OUT6     | Active high |
| GPIO33 | OUT7     | Active high |
| GPIO44 | OUT8     | Active high |

OUT names refer to the optocoupler output nets. They are all inputs to P4. The BSP enables internal pull-downs, and the `input_check` example provides 30 ms debouncing. Verify that an active external input produces a GPIO voltage above the required high-level threshold.

## IP101 Ethernet Pins

| Pin    | Function  | Description                       |
| ------ | --------- | --------------------------------- |
| GPIO31 | MDC       | PHY management clock              |
| GPIO52 | MDIO      | PHY management data               |
| GPIO51 | PHY_RSTN  | PHY reset                         |
| GPIO50 | RMII_CLK  | RMII reference clock              |
| GPIO49 | RMII_TXEN | Transmit enable                   |
| GPIO34 | RMII_TXD0 | Transmit data 0                   |
| GPIO35 | RMII_TXD1 | Transmit data 1; shared with BOOT |
| GPIO29 | RMII_RXD0 | Receive data 0                    |
| GPIO30 | RMII_RXD1 | Receive data 1                    |
| GPIO28 | RMII_RXDV | Receive data valid                |

The BSP configures the PHY address as `1`. Call board GPIO initialization before Ethernet initialization; do not reconfigure RMII pins while Ethernet owns them.

## ESP32-C6 Control and SDIO Pins

| P4 pin | Function  | Description                                                     |
| ------ | --------- | --------------------------------------------------------------- |
| GPIO24 | C6_EN     | C6 enable / reset; managed by Hosted when ESP-Hosted is enabled |
| GPIO25 | C6_WAKEUP | C6 wake-up signal                                               |
| GPIO18 | SDIO_CLK  | SDIO clock                                                      |
| GPIO19 | SDIO_CMD  | SDIO command                                                    |
| GPIO14 | SDIO_D0   | SDIO data 0                                                     |
| GPIO15 | SDIO_D1   | SDIO data 1                                                     |
| GPIO16 | SDIO_D2   | SDIO data 2                                                     |
| GPIO17 | SDIO_D3   | SDIO data 3                                                     |

# Power Consumption

This repository does not currently include a board power consumption report. Consumption depends on LCD brightness, P4 operating state, C6 wireless activity, Ethernet link state, and relay state. Measure it with a defined power supply and firmware configuration.

# Environment Setup

## Windows

1. Follow the [ESP-IDF Windows installation guide](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32p4/get-started/windows-setup.html) to install **ESP-IDF 5.5.3** and its toolchain.
2. For command-line builds, use a PowerShell session with the ESP-IDF environment exported. For VS Code, install and configure the Espressif IDF extension.
3. Store this project locally. ESP-IDF, Python, tool paths, and serial ports in `.vscode/settings.json` are specific to the development machine; update them for your installation and board.
4. Connect the board with a USB Type-C data cable and identify the CH343P serial port in Device Manager. Install the appropriate driver if the port is not detected.

## Linux and macOS

Follow the [ESP-IDF Linux and macOS installation guide](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32p4/get-started/linux-macos-setup.html) to install ESP-IDF 5.5.3, its prerequisites, and export the environment.

The `idf.py` commands below also work on these systems. Replace the serial port with your device, such as `/dev/ttyACM0` or `/dev/ttyUSB0` on Linux, or `/dev/cu.*` on macOS. Ensure your user has access to the serial port.

# Building and Flashing

## 1. Select an Example

Examples are located under [main/examples](./main/examples/README.md). Each example has its own build output and configuration.

| Example                                                                | Description                                                                                                         |
| ---------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------- |
| [factory](./main/examples/factory/README.md)                           | LVGL factory application with LoRa, GPS, serial, Ethernet, ADC, digital input, and settings pages                   |
| [devices](./main/examples/devices/README.md)                           | Board initialization and device object APIs                                                                         |
| [lcd_touch](./main/examples/lcd_touch/README.md)                       | LCD color bars, display rotation, and touch testing                                                                 |
| [lvgl_fps_test](./main/examples/lvgl_fps_test/README.md)               | Official LVGL benchmark with FPS output                                                                             |
| [gps](./main/examples/gps/README.md)                                   | L76K data reading and positioning diagnostics                                                                       |
| [lora](./main/examples/lora/README.md)                                 | SX1276 transmission and reception, default frequency 868 MHz                                                        |
| [rs485_rs232](./main/examples/rs485_rs232/README.md)                   | Periodic transmission and receive logging on both serial interfaces                                                 |
| [ethernet](./main/examples/ethernet/README.md)                         | IP101 Ethernet initialization and networking                                                                        |
| [sdio_slave](./main/examples/sdio_slave/README.md)                     | P4 networking through C6 over SDIO, followed by SNTP synchronization; this directory builds the P4 host application |
| [adc_vc_meter](./main/examples/adc_vc_meter/README.md)                 | Sampling of three usable voltage inputs and two current inputs                                                      |
| [frequency_to_voltage](./main/examples/frequency_to_voltage/README.md) | LM331 FIN_VO voltage reading                                                                                        |
| [input_check](./main/examples/input_check/README.md)                   | Six optocoupler digital inputs with debouncing                                                                      |
| [relay_5v](./main/examples/relay_5v/README.md)                         | Toggles the relay every 2 seconds                                                                                   |

For VS Code, select an existing example in `.vscode/settings.json`:

```json
"tConnectionP4.example": "factory"
```

Save the file, then use the ESP-IDF extension's Build, Flash, Monitor, or Menuconfig actions. The example name is relative to `main/examples/`; omit that prefix.

## 2. Build the P4 Application

Open a terminal with the ESP-IDF 5.5.3 environment exported and enter the project root. The following commands build the factory application; replace the project path with your local checkout:

```powershell
cd "path/to/T-Connection-P4-Pro"
idf.py --version
idf.py -B build/factory -D T_CONNECTION_P4_EXAMPLE=factory build
```

The project sets the target to `esp32p4`. Initial configuration loads the shared defaults and the selected example's `sdkconfig.defaults`, and downloads required dependencies.

To change configuration:

```powershell
idf.py -B build/factory -D T_CONNECTION_P4_EXAMPLE=factory menuconfig
```

Factory Wi-Fi defaults, the NTP server, and the time zone are configured under `Factory connectivity`. The default time zone is `CST-8`, which displays China Standard Time (UTC+08:00). Wi-Fi credentials saved through the factory SET page take precedence over menuconfig defaults.

Each build directory belongs to one example. To build the display test, use a separate directory:

```powershell
idf.py -B build/lcd_touch -D T_CONNECTION_P4_EXAMPLE=lcd_touch build
```

An existing build directory's `sdkconfig` takes precedence over defaults. After changing defaults, update the existing configuration through menuconfig or configure a new build directory.

## 3. Flash P4 and Monitor Logs

Replace `COM246` with the actual P4 serial port:

```powershell
idf.py -B build/factory -D T_CONNECTION_P4_EXAMPLE=factory -p COM246 flash monitor
```

Press `Ctrl+]` to exit the serial monitor. If automatic download entry fails, hold P4 BOOT, press and release RESET, then release BOOT and retry flashing. Reset the board after flashing to run the application.

## 4. Flash ESP32-C6 Slave Firmware

Perform this step when using Wi-Fi / BLE if C6 does not already have compatible firmware, or when updating the slave. The individual firmware files used below are in [firmware/c6_slave/bin](./firmware/c6_slave/bin/). The P4 application and C6 firmware must use compatible ESP-Hosted settings and the same transport.

1. Connect a USB-to-UART adapter with **3.3 V logic levels** to C6 UART0: adapter TX to `C6_U0RXD`, RX to `C6_U0TXD`, and GND to GND.
2. Use the C6 BOOT (IO9) and RESET (EN) controls to enter download mode. Identify the adapter's serial port. P4 and C6 have separate download controls and serial connections.
3. Flash the individual files at the addresses below. Replace the `COM_C6` placeholder with the actual adapter port.

| File                   | Flash address |
| ---------------------- | ------------- |
| `bootloader.bin`       | `0x0`         |
| `partition-table.bin`  | `0x8000`      |
| `ota_data_initial.bin` | `0xD000`      |
| `network_adapter.bin`  | `0x10000`     |

```powershell
python -m esptool --chip esp32c6 --port COM_C6 write_flash 0x0 firmware/c6_slave/bin/bootloader.bin 0x8000 firmware/c6_slave/bin/partition-table.bin 0xD000 firmware/c6_slave/bin/ota_data_initial.bin 0x10000 firmware/c6_slave/bin/network_adapter.bin
```

These addresses match the repository's current `partition-table.bin`. Use the new package's flashing instructions when replacing firmware files. Do not also write a merged image over these files in the same operation. Reset C6 after flashing, then run `sdio_slave` or `factory` on P4 and check the coprocessor connection and version logs.

![ESP32-C6 serial flashing connection reference](./image/esp32c6_flash_serial.png)

## 5. Use the Factory Application

- After startup, swipe left or right on Home to select `LORA / GPS / SERIAL / ETH / ADC / INPUT / SET`, then tap an entry to open it.
- Home background services handle Wi-Fi, SNTP synchronization, and GPS. SET provides wireless controls, network scanning and credential storage, relay control, backlight adjustment, and device information.
- Network time synchronization starts after Wi-Fi obtains an IP address. BLE is disabled by default; the factory application does not implement advertising or GATT services.
- Use the touch Home key at the bottom center of the screen to return to Home. See the [factory documentation](./main/examples/factory/README.md) for full details.

# 🎯 Official Documentation

- [ESP-IDF ESP32-P4 Programming Guide](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32p4/index.html)
- [ESP-IDF ESP32-C6 Programming Guide](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32c6/index.html)
- [ESP-Hosted](https://github.com/espressif/esp-hosted-mcu)
- [LVGL 9.2 Documentation](https://docs.lvgl.io/9.2/)
- [RadioLib](https://github.com/jgromes/RadioLib)
- [LILYGO GitHub](https://github.com/Xinyuan-LilyGO)

# FAQ

#### 1. Why does `idf.py build` report that `hello_world` cannot be found?

The build script defaults to `hello_world`, but that directory is absent from the current repository. Select `-D T_CONNECTION_P4_EXAMPLE=factory` with `-B build/factory`, or choose an existing example in VS Code.

#### 2. Why does switching examples produce a build directory mismatch?

Each build directory stores configuration for a single example. Change both `-B` and `T_CONNECTION_P4_EXAMPLE` when switching, such as `build/gps` with `gps`.

#### 3. Why is Wi-Fi unavailable after flashing P4 successfully?

Verify that C6 has compatible ESP-Hosted **SDIO** slave firmware. Check that the P4 configuration enables BSP ESP32-C6 support, ESP-Hosted, and Wi-Fi Remote, and that the SDIO pins match this document. Use a 2.4 GHz network and check the SSID, password, and connection logs. Credentials saved by `factory` override menuconfig defaults.

#### 4. Why do changes to `sdkconfig.defaults` have no effect?

Defaults generate the initial configuration; they do not overwrite an existing `build/<example>/sdkconfig`. Use menuconfig for that build directory or create a new build directory for the same example.

#### 5. Why does LCD initialization fail or hang?

Check that PSRAM initializes successfully and that the display example's configuration is loaded. Keep `CONFIG_T_CONNECTION_P4_LCD_READ_ID` disabled for normal use: the ESP-IDF 5.5.3 DSI ID read may wait indefinitely if the panel does not respond. Also check the FPC connection and power. See the [LCD example](./main/examples/lcd_touch/README.md).

#### 6. Why do current or frequency readings differ from the expected values?

Current is calculated using a 160 Ω shunt resistor, without subtracting a 4 mA offset. For example, 1600 mV corresponds to 10 mA. FIN_VO reports the LM331 output voltage rather than frequency. Calculate frequency using the actual circuit resistor/capacitor values and calibration results.

#### 7. Why does LoRa initialization or communication fail?

Check that the module matches the SX1276 driver, the antenna is connected, and GPIO3 connects to module DIO0. Match frequency, bandwidth, spreading factor, coding rate, sync word, and CRC settings on both peers. The example defaults to 868 MHz; select a frequency appropriate for the module. Also check whether Hosted occupies SPI2 or GPIO4–8. See the [LoRa example](./main/examples/lora/README.md).

#### 8. Why is the relay control polarity reversed?

The relay is active low: low energizes it and high releases it. The 5 V specification refers to coil power. The `relay_5v` example and factory SET page use this polarity. Verify the startup state in your application. P1 exposes COM / NC / NO dry contacts; see the [relay wiring documentation](./main/examples/relay_5v/README.md).

#### 9. Why does Ethernet have a link but no IP address?

A PHY link does not imply successful DHCP configuration. Check that the network provides DHCP and that the cable and network port work. Inspect status in the Ethernet example or factory ETH page. The ETH page pings the DHCP gateway by default and also accepts a local IPv4 target. A peer that blocks ICMP may not reply; this alone does not establish a PHY failure.

#### 10. Can the onboard Type-C port be used for USB Host devices?

ESP32-P4 supports USB Host at the chip level, but this board's Type-C D+/D− connect to CH343P for serial communication. An OTG adapter does not change that wiring. Native USB Host requires separate P4 USB OTG data connections and suitable 5 V VBUS supply, control, and protection circuitry, together with the appropriate USB Host software.

#### 11. Can BOOT and Ethernet TXD1 share GPIO35?

The pin can serve as a boot strapping input at reset and TXD1 after startup, provided the external circuitry allows it. While Ethernet is active, do not press BOOT or configure GPIO35 as a button input. Initialize board GPIO before Ethernet. The schematic also connects CH343P DTR to GPIO35; its behavior and any electrical contention require hardware verification if serial port operations disturb Ethernet.

#### 12. Why does `menuconfig` report an unsatisfied Python requirement such as `cryptography<45`?

The selected Python environment contains a package version outside the ESP-IDF requirement range. For example, `cryptography` 50.0.2 does not satisfy `cryptography>=2.1.4,<45`. This check occurs before project configuration.

Use the Python environment shown in the error message. Follow the suggested ESP-IDF installation script to repair its dependencies, or install a compatible package version using that environment's Python interpreter and the constraint file reported by ESP-IDF. Avoid upgrading packages beyond the SDK constraints. After repair, reopen or export the ESP-IDF environment and rerun menuconfig.
