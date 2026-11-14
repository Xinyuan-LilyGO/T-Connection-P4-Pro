#include <esp32c6.hpp>

#include <gpio.hpp>
#include <pins.hpp>

#include <new>
#include <tuple>

namespace
{
auto sdio_fields(const connectivity::Esp32c6SdioConfig &c) noexcept
{
    return std::tie(c.clock_frequency_khz, c.transmit_queue_size, c.receive_queue_size,
                    c.slot, c.bus_width, c.clock_gpio, c.command_gpio, c.data0_gpio,
                    c.data1_gpio, c.data2_gpio, c.data3_gpio, c.enable_gpio);
}

auto config_fields(const bsp::Esp32c6Config &c) noexcept
{
    return std::tie(c.minimum_firmware.major, c.minimum_firmware.minor,
                    c.minimum_firmware.patch, c.validate_sdio_config,
                    c.require_exact_hosted_version, c.initialize_system_services,
                    c.enable_heartbeat, c.heartbeat_interval_seconds,
                    c.automatic_recovery, c.initial_connect_attempts, c.recovery_attempts,
                    c.retry_delay_ms, c.recovery_task_stack_size, c.recovery_task_priority,
                    c.recovery_hook, c.recovery_hook_context);
}
} // namespace

namespace bsp
{
Esp32c6Config::Esp32c6Config() noexcept
{
    expected_sdio.clock_gpio = ESP32C6_SD2_CLK;
    expected_sdio.command_gpio = ESP32C6_SD2_CMD;
    expected_sdio.data0_gpio = ESP32C6_SD2_D0;
    expected_sdio.data1_gpio = ESP32C6_SD2_D1;
    expected_sdio.data2_gpio = ESP32C6_SD2_D2;
    expected_sdio.data3_gpio = ESP32C6_SD2_D3;
    expected_sdio.enable_gpio = ESP32C6_EN_PIN;
}

esp_err_t Esp32c6Device::init(const Esp32c6Config &config) noexcept
{
    if (is_initialized())
        return config_fields(config_) == config_fields(config) &&
                       sdio_fields(config_.expected_sdio) == sdio_fields(config.expected_sdio)
                   ? ESP_OK : ESP_ERR_INVALID_STATE;

    const esp_err_t gpio_error = gpio_init();
    if (gpio_error != ESP_OK)
        return init_error_ = gpio_error;

    if (!radio_)
        radio_.reset(new (std::nothrow) connectivity::Esp32c6Connectivity{});
    if (!radio_)
        return init_error_ = ESP_ERR_NO_MEM;

    const esp_err_t error = radio_->initialize(config);
    init_error_ = error;
    if (error == ESP_OK)
        config_ = config;
    else
        radio_.reset();
    return error;
}

esp_err_t Esp32c6Device::deinit() noexcept
{
    if (!radio_)
    {
        init_error_ = ESP_OK;
        return ESP_OK;
    }
    const esp_err_t error = radio_->isInitialized() ? radio_->deinitialize() : ESP_OK;
    if (!radio_->isInitialized())
    {
        radio_.reset();
        init_error_ = ESP_OK;
    }
    return error;
}

bool Esp32c6Device::is_initialized() const noexcept
{ return radio_ && radio_->isInitialized(); }

Esp32c6Status Esp32c6Device::status() const noexcept
{
    if (radio_)
        return radio_->status();
    Esp32c6Status result{};
    if (init_error_ != ESP_OK)
    {
        result.state = Esp32c6State::failed;
        result.last_error = init_error_;
    }
    return result;
}

esp_err_t Esp32c6Device::recover() noexcept
{ return radio_ ? radio_->recover() : ESP_ERR_INVALID_STATE; }

esp_err_t Esp32c6Device::coprocessor_info(Esp32c6CoprocessorInfo &info) const noexcept
{ return radio_ ? radio_->coprocessorInfo(info) : ESP_ERR_INVALID_STATE; }

esp_err_t Esp32c6Device::active_sdio_config(Esp32c6SdioConfig &config) const noexcept
{ return radio_ ? radio_->activeSdioConfig(config) : ESP_ERR_INVALID_STATE; }

esp_err_t Esp32c6Device::make_wifi_station_config(
    const char *ssid, const char *password, Esp32c6WifiStationConfig &config) noexcept
{ return connectivity::Esp32c6Connectivity::makeWifiStationConfig(ssid, password, config); }

esp_err_t Esp32c6Device::start_wifi_station(const Esp32c6WifiStationConfig &config) noexcept
{ return radio_ ? radio_->startWifiStation(config) : ESP_ERR_INVALID_STATE; }

esp_err_t Esp32c6Device::reconfigure_wifi_station(const Esp32c6WifiStationConfig &config) noexcept
{ return radio_ ? radio_->reconfigureWifiStation(config) : ESP_ERR_INVALID_STATE; }

esp_err_t Esp32c6Device::stop_wifi() noexcept
{ return radio_ ? radio_->stopWifi() : ESP_ERR_INVALID_STATE; }

esp_err_t Esp32c6Device::connect_wifi_station() noexcept
{ return radio_ ? radio_->connectWifiStation() : ESP_ERR_INVALID_STATE; }

esp_err_t Esp32c6Device::disconnect_wifi_station() noexcept
{ return radio_ ? radio_->disconnectWifiStation() : ESP_ERR_INVALID_STATE; }

esp_err_t Esp32c6Device::wait_for_wifi_connection(std::uint32_t timeout_ms) const noexcept
{ return radio_ ? radio_->waitForWifiConnection(timeout_ms) : ESP_ERR_INVALID_STATE; }

esp_err_t Esp32c6Device::scan_access_points(wifi_ap_record_t *records,
                                          std::uint16_t &record_count) noexcept
{ return radio_ ? radio_->scanAccessPoints(records, record_count) : ESP_ERR_INVALID_STATE; }

esp_err_t Esp32c6Device::station_access_point(wifi_ap_record_t &record) const noexcept
{ return radio_ ? radio_->stationAccessPoint(record) : ESP_ERR_INVALID_STATE; }

esp_netif_t *Esp32c6Device::wifi_station_netif() const noexcept
{ return radio_ ? radio_->wifiStationNetif() : nullptr; }

esp_err_t Esp32c6Device::start_bluetooth_controller() noexcept
{ return radio_ ? radio_->startBluetoothController() : ESP_ERR_INVALID_STATE; }

esp_err_t Esp32c6Device::stop_bluetooth_controller(bool release_controller_memory) noexcept
{ return radio_ ? radio_->stopBluetoothController(release_controller_memory) : ESP_ERR_INVALID_STATE; }
} // namespace bsp
