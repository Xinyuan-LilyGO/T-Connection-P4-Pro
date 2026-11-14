#pragma once

#include <sdkconfig.h>

#if CONFIG_T_CONNECTION_P4_BSP_ESP32C6

#include <esp32c6_connectivity/esp32c6_connectivity.hpp>

namespace bsp
{
class Device;

using Esp32c6WifiStationConfig = connectivity::Esp32c6WifiStationConfig;
using Esp32c6Status = connectivity::Esp32c6ConnectivityStatus;
using Esp32c6State = connectivity::Esp32c6ConnectivityState;
using Esp32c6CoprocessorInfo = connectivity::Esp32c6CoprocessorInfo;
using Esp32c6SdioConfig = connectivity::Esp32c6SdioConfig;

/** Connectivity settings with expected SDIO wiring taken from BSP pins.hpp.
 * Actual transport wiring is configured by ESP-Hosted Kconfig, not this object.
 */
struct Esp32c6Config : connectivity::Esp32c6ConnectivityConfig
{
    Esp32c6Config() noexcept;
};

/** BSP-owned C6 facade. Do not create another Esp32c6Connectivity instance or
 * independently manage esp_hosted/esp_wifi lifecycle alongside this object.
 * Serialize calls in application tasks, including board init/deinit; the
 * underlying component owns its recovery task and internal synchronization.
 * Acquiring the facade does not allocate memory or initialize hardware.
 */
class Esp32c6Device final
{
    friend class Device;
    Esp32c6Device() = default;

    std::unique_ptr<connectivity::Esp32c6Connectivity> radio_{};
    Esp32c6Config config_{};
    esp_err_t init_error_{ESP_OK};

public:
    Esp32c6Device(const Esp32c6Device &) = delete;
    Esp32c6Device &operator=(const Esp32c6Device &) = delete;
    /** Initialize board GPIOs, shared services (when configured), transport and
     * firmware validation. Does not start Wi-Fi or Bluetooth. Repeating the same
     * config succeeds; changing it requires deinit first. Can block on retries.
     */
    [[nodiscard]] esp_err_t init(const Esp32c6Config &config = {}) noexcept;
    /** Safe before init and after deinit. Stop application network activity and
     * Bluetooth Host, then stop the Controller before teardown. Shared NVS,
     * esp_netif and default event loop are retained. A Bluetooth precondition
     * failure retains the live instance so the application can stop and retry.
     */
    [[nodiscard]] esp_err_t deinit() noexcept;
    [[nodiscard]] esp_err_t recover() noexcept;
    bool is_initialized() const noexcept;
    Esp32c6Status status() const noexcept;
    [[nodiscard]] esp_err_t coprocessor_info(Esp32c6CoprocessorInfo &info) const noexcept;
    [[nodiscard]] esp_err_t active_sdio_config(Esp32c6SdioConfig &config) const noexcept;

    [[nodiscard]] static esp_err_t make_wifi_station_config(
        const char *ssid, const char *password, Esp32c6WifiStationConfig &config) noexcept;
    [[nodiscard]] esp_err_t start_wifi_station(const Esp32c6WifiStationConfig &config) noexcept;
    [[nodiscard]] esp_err_t reconfigure_wifi_station(const Esp32c6WifiStationConfig &config) noexcept;
    [[nodiscard]] esp_err_t stop_wifi() noexcept;
    [[nodiscard]] esp_err_t connect_wifi_station() noexcept;
    [[nodiscard]] esp_err_t disconnect_wifi_station() noexcept;
    /** Waits for association AND an IP address, as in the underlying component. */
    [[nodiscard]] esp_err_t wait_for_wifi_connection(std::uint32_t timeout_ms) const noexcept;
    [[nodiscard]] esp_err_t scan_access_points(wifi_ap_record_t *records,
                                              std::uint16_t &record_count) noexcept;
    [[nodiscard]] esp_err_t station_access_point(wifi_ap_record_t &record) const noexcept;
    /** Borrowed until stop_wifi/deinit/recovery; coordinate application use. */
    esp_netif_t *wifi_station_netif() const noexcept;

    /** Application owns the NimBLE/Bluedroid Host and its recovery hook. */
    [[nodiscard]] esp_err_t start_bluetooth_controller() noexcept;
    [[nodiscard]] esp_err_t stop_bluetooth_controller(bool release_controller_memory = false) noexcept;
};
} // namespace bsp

#endif // CONFIG_T_CONNECTION_P4_BSP_ESP32C6
