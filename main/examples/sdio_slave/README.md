# ESP32-C6 SDIO Wi-Fi 与网络时间例程

本例运行在 ESP32-P4 上，通过 BSP 的 `bsp::get_esp32c6()` 设备对象以 SDIO 连接
板载 ESP32-C6，连接 Wi-Fi，使用 SNTP 获取时间，之后每秒打印北京时间
（UTC+08:00）。SNTP 服务持续运行，后续按默认周期校时；Wi-Fi 断线由
组件自动重连。首次联网或校时超时会打印提示并继续等待，校时成功前
不会打印未同步的系统时间。

BSP 持有唯一 connectivity 实例，应用无需创建或维护对象生命周期：

```cpp
auto &c6 = bsp::get_esp32c6(); // 或 bsp::get_device().esp32c6()
ESP_ERROR_CHECK(c6.init());
bsp::Esp32c6WifiStationConfig station{};
ESP_ERROR_CHECK(bsp::Esp32c6Device::make_wifi_station_config(
    WIFI_SSID, WIFI_PASSWORD, station));
ESP_ERROR_CHECK(c6.start_wifi_station(station));
ESP_ERROR_CHECK(c6.wait_for_wifi_connection(30000));
```

虽然目录名为 `sdio_slave`，这里编译的是 P4 主机程序。C6 需要预先烧录
兼容的 ESP-Hosted SDIO 从机固件；主机使用 ESP-Hosted 2.12.13。

## Wi-Fi 配置

修改 `main.cpp` 顶部的宏定义，然后重新编译：

```cpp
#define WIFI_SSID "你的Wi-Fi名称"
#define WIFI_PASSWORD "你的Wi-Fi密码"
#define NTP_SERVER "pool.ntp.org"
```

使用 2.4 GHz Wi-Fi。默认要求 WPA2 或更高认证；连接开放网络时可将
`WIFI_PASSWORD` 设置为空字符串。路由器需要提供互联网、DNS 和 NTP
（UDP 123）访问；也可以把 `NTP_SERVER` 改为可访问的局域网时间服务器。

## 构建和运行

在已导出 ESP-IDF 5.5.3 环境的终端中，从项目根目录运行：

```powershell
idf.py -B build/sdio_slave -D T_CONNECTION_P4_EXAMPLE=sdio_slave build
idf.py -B build/sdio_slave -D T_CONNECTION_P4_EXAMPLE=sdio_slave -p COM246 flash monitor
```

也可以在 `.vscode/settings.json` 中将 `tConnectionP4.example` 设置为
`sdio_slave`，再使用 ESP-IDF 扩展构建、烧录和监视。构建目标为
`esp32p4`，无线协处理器为 `esp32c6`。

本目录的 `sdkconfig.defaults` 会由项目自动加载，启用
`CONFIG_T_CONNECTION_P4_BSP_ESP32C6`，并配置 SDIO slot 1、
4 位、40 MHz；P4 引脚为 CLK18、CMD19、D0～D3=14～17、C6 EN/reset=24。
已有构建目录中的配置优先于 defaults，更改 defaults 后需使用新的构建
目录，或通过 Menuconfig 修改已有配置。

串口依次输出 C6 固件版本、Wi-Fi 地址、校时结果，以及当前时间，例如：

```text
sdio_c6_time: SDIO connected to esp32c6, ESP-Hosted firmware ...
sdio_c6_time: Wi-Fi connected, IP: 192.168.1.100
sdio_c6_time: Time synchronized; printing China Standard Time (UTC+08:00)
sdio_c6_time: Current time: 2026-11-14 12:34:56 UTC+08:00
```
