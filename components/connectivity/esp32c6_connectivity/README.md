# ESP32-C6 connectivity

This component connects the ESP32-P4 host to an ESP32-C6 co-processor over a
four-bit SDIO bus. It intentionally builds on Espressif's supported protocol:

- `espressif/esp_hosted` owns SDIO transport, RPC and Hosted HCI framing.
- `espressif/esp_wifi_remote` maps the standard `esp_wifi_*` API to the C6.
- `Esp32c6Connectivity` owns application-facing lifecycle, validation, status,
  Wi-Fi station setup, Bluetooth Controller setup and recovery orchestration.
- The BSP owns physical pin declarations and board power/reset wiring.

For this board, prefer the BSP-owned device facade instead of constructing a
second instance: enable `CONFIG_T_CONNECTION_P4_BSP_ESP32C6`, depend on
`T_Connection_P4_Pro_bsp`, include `device.hpp`, and use
`bsp::get_esp32c6().init()` or `bsp::get_device().esp32c6()`. The BSP lazily owns
one instance and supplies expected wiring from `pins.hpp`. The standalone API
below remains available for applications that do not use the BSP facade; use
only one owner of the global Hosted/Wi-Fi resources. See the BSP README and
`main/examples/sdio_slave/` for the board integration.

The C6 must be flashed with the ESP-Hosted slave firmware from the same major
component generation. ESP-Hosted 2.12.13 is selected by this component's
manifest. At startup, the driver reads the remote target and firmware version,
rejects a target other than `esp32c6`, and can enforce a minimum or exact
ESP-Hosted version.

ESP-Hosted 2.12.9 and newer use an IDF 6.1-era parser macro in one unrelated
SPI-HD Kconfig condition. This component defines that parser macro for IDF 5.5;
no managed-component source is patched.

## Build configuration

The build target remains ESP32-P4; select ESP32-C6 as the ESP-Hosted
co-processor. Add `esp32c6_connectivity` to the application's component
dependencies. For this repository's examples, use:

```cmake
list(APPEND EXAMPLE_REQUIRES esp32c6_connectivity)
```

The component's `sdkconfig.defaults` selects C6, SDIO slot 1 and the board's
four-bit bus. ESP-IDF does not load component defaults automatically. Merge
these settings into the selected example's `sdkconfig.defaults`, or append
this file to the project's `SDKCONFIG_DEFAULTS` before including
`project.cmake`. Use a fresh build directory when applying defaults.

The defaults match `components/T_Connection_P4_Pro_bsp/include/pins.hpp`:

| Signal | ESP32-P4 GPIO |
| --- | ---: |
| SDIO CLK | 18 |
| SDIO CMD | 19 |
| SDIO D0..D3 | 14, 15, 16, 17 |
| ESP32-C6 EN/reset | 24 |

For Bluetooth, enable NimBLE or Bluedroid with ESP-Hosted VHCI separately.
ESP32-C6 supports BLE, not Classic Bluetooth.

## Lifecycle

```cpp
#include <esp32c6_connectivity/esp32c6_connectivity.hpp>

connectivity::Esp32c6Connectivity radio;
connectivity::Esp32c6ConnectivityConfig config{};
ESP_ERROR_CHECK(radio.initialize(config));

connectivity::Esp32c6WifiStationConfig station{};
ESP_ERROR_CHECK(connectivity::Esp32c6Connectivity::makeWifiStationConfig(
    "ssid", "password", station));
ESP_ERROR_CHECK(radio.startWifiStation(station));
ESP_ERROR_CHECK(radio.waitForWifiConnection(15000));

ESP_ERROR_CHECK(radio.stopWifi());
ESP_ERROR_CHECK(radio.deinitialize());
```

`initialize()` initializes NVS, `esp_netif`, and the default event loop when
requested, starts ESP-Hosted, connects to the C6, validates SDIO wiring and
reads the remote firmware information. It never erases NVS automatically.
Connection attempts require the Hosted transport-UP event before issuing
identity/firmware RPCs: the bundled Hosted implementation may return success
from `esp_hosted_connect_to_slave()` after logging an internal transport
failure. Each failed attempt logs whether transport readiness or remote
identity/firmware validation failed.

The ESP-Hosted component initializes its transport from Kconfig before
`app_main`, so SDIO pin assignment is compile-time configuration. The runtime
configuration supplied here is an expected wiring contract and is checked
against the active ESP-Hosted configuration.

## Bluetooth

`startBluetoothController()` initializes and enables the Controller on the C6.
The application then starts NimBLE or Bluedroid on the P4. The application must
stop its Bluetooth Host stack before calling `stopBluetoothController()`.

Automatic transport recovery cannot recreate application-owned GATT services
or Host-stack state. When Bluetooth is active, provide a recovery hook:

```cpp
esp_err_t bluetoothRecovery(
    connectivity::Esp32c6RecoveryPhase phase,
    void *context)
{
    if (phase == connectivity::Esp32c6RecoveryPhase::before_transport_restart)
        return stopApplicationNimbleHost(context);
    return startApplicationNimbleHost(context);
}
```

Without a hook, recovery is rejected while Bluetooth is active instead of
silently leaving the Host and remote Controller out of sync.

## Recovery behavior

ESP-Hosted transport failure/down events wake a dedicated recovery task. It
serializes recovery with public operations, tears down Wi-Fi and the remote
Bluetooth Controller, reconnects and revalidates the C6, then restores owned
services. Wi-Fi station disconnects use the lighter `esp_wifi_connect()` retry
path first. `status()` exposes the last error, transport state, Wi-Fi state,
heartbeat, recovery count and reconnect count.

The lifecycle snippet above shows how to connect the remote Wi-Fi station.
The application owns credentials and any services started after connection.
