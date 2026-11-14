# 整板设备对象初始化

使用 `bsp::get_device()` 获取整板对象，调用 `device.init()` 初始化 BSP
支持的全部设备：GPIO、LCD、触摸、L76K、SX1276、RS485、RS232、IP101 以太网。
通过 `DeviceConfig` 可以设置 GPS 波特率、LoRa 参数和两路串口配置。
ESP32-C6 默认为按需初始化。若要纳入整板初始化，启用
`CONFIG_T_CONNECTION_P4_BSP_ESP32C6`，按 `sdio_slave/sdkconfig.defaults` 配置
C6 和 SDIO，再设置 `config.initialize_esp32c6 = true`；Wi-Fi/蓝牙服务仍需显式启动。

```cpp
#include <device.hpp>

auto &device = bsp::get_device();
ESP_ERROR_CHECK(device.init());

auto &l76k = device.l76k();
SX1276 *lora_sx1276 = bsp::get_lora_sx1276();
// 与 device.lora_sx1276() 返回同一个原生指针，可调用全部 RadioLib 公开 API。
```

初始化需要相应外设可用。遇到错误时 BSP 记录失败设备并停止后续初始化，
此前已成功的设备保持初始化状态；本例随后调用 `device.deinit()` 尝试清理。
初始化不会启动 GPS 采集循环、LoRa 接收或以太网链路检测；以太网需要应用
注册事件后显式调用 `device.ethernet().start()`。
GPIO35 与以太网 TXD1 共用，本例中不能再将其用作 BOOT 按键。

```powershell
idf.py -B build/devices -D T_CONNECTION_P4_EXAMPLE=devices build
idf.py -B build/devices -D T_CONNECTION_P4_EXAMPLE=devices -p COM246 flash monitor
```

默认配置启用 LCD 所需的 PSRAM 和以太网 RMII，并关闭与 LoRa SPI2 冲突的
ESP-Hosted。如仅使用部分外设，可使用 `bsp::get_l76k().init()` 等按需初始化
接口，或参考 `gps/`、`lora/`、`lcd_touch/`、`ethernet/` 示例。
完整 API 说明见 `components/T_Connection_P4_Pro_bsp/README.md`。

LoRa 指针仅在初始化成功后有效，释放开始后失效。收发和参数设置直接通过
`lora_sx1276->transmit()`、`->setFrequency()` 等 RadioLib API 完成，检查原生
返回码和 `bsp::lora_get_hal_error()`；`LoraConfig` 只影响首次初始化。
单独初始化 LoRa 时使用 `bsp::lora_init()`，释放使用 `bsp::lora_deinit()`。
