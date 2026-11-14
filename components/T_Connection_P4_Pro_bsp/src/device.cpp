#include <device.hpp>

#include <esp_check.h>
#include <esp_event.h>
#include <esp_log.h>

namespace
{
constexpr char TAG[] = "bsp_device";
} // namespace

namespace bsp
{
Device &get_device() noexcept
{
    static Device device;
    return device;
}

esp_err_t L76kDevice::init(const GpsConfig &config) noexcept
{
    ESP_RETURN_ON_ERROR(gpio_init(), TAG, "initialize board GPIOs");
    return gps_init(config);
}

esp_err_t AdcDevice::init() noexcept
{
    ESP_RETURN_ON_ERROR(gpio_init(), TAG, "initialize board GPIOs");
    return adc_init();
}

esp_err_t DisplayDevice::init() noexcept
{
    ESP_RETURN_ON_ERROR(gpio_init(), TAG, "initialize board GPIOs");
    esp_lcd_panel_handle_t panel = nullptr;
    return display_init(&panel);
}

esp_err_t TouchDevice::init() noexcept
{
    ESP_RETURN_ON_ERROR(gpio_init(), TAG, "initialize board GPIOs");
    return touch_init();
}

esp_err_t EthernetDevice::init() noexcept
{
    ESP_RETURN_ON_ERROR(gpio_init(), TAG, "initialize board GPIOs");
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "initialize network stack");
    const esp_err_t error = esp_event_loop_create_default();
    if (error != ESP_OK && error != ESP_ERR_INVALID_STATE)
    {
        ESP_LOGE(TAG, "create default event loop: %s", esp_err_to_name(error));
        return error;
    }
    return eth_init();
}

esp_err_t SerialDevice::init(const SerialConfig &config) noexcept
{
    ESP_RETURN_ON_ERROR(gpio_init(), TAG, "initialize board GPIOs");
    return rs485_ ? rs485_init(config) : rs232_init(config);
}

esp_err_t Device::init(const DeviceConfig &config) noexcept
{
    ESP_RETURN_ON_ERROR(gpio_init(), TAG, "initialize board GPIOs");
    ESP_RETURN_ON_ERROR(display_.init(), TAG, "initialize display");
    ESP_RETURN_ON_ERROR(touch_.init(), TAG, "initialize touch");
    ESP_RETURN_ON_ERROR(l76k_.init(config.l76k), TAG, "initialize L76K");
    ESP_RETURN_ON_ERROR(lora_init(config.lora_sx1276), TAG, "initialize SX1276");
    ESP_RETURN_ON_ERROR(rs485_.init(config.rs485), TAG, "initialize RS485");
    ESP_RETURN_ON_ERROR(rs232_.init(config.rs232), TAG, "initialize RS232");
    ESP_RETURN_ON_ERROR(ethernet_.init(), TAG, "initialize Ethernet");
    ESP_RETURN_ON_ERROR(adc_.init(), TAG, "initialize ADC voltage/current inputs");
#if CONFIG_T_CONNECTION_P4_BSP_ESP32C6
    if (config.initialize_esp32c6)
        ESP_RETURN_ON_ERROR(esp32c6_.init(config.esp32c6), TAG, "initialize ESP32-C6");
#endif
    return ESP_OK;
}

esp_err_t Device::deinit() noexcept
{
    esp_err_t first_error = ESP_OK;
    const auto record = [&first_error](esp_err_t error, const char *name) {
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "deinitialize %s: %s", name, esp_err_to_name(error));
            if (first_error == ESP_OK)
                first_error = error;
        }
    };
#if CONFIG_T_CONNECTION_P4_BSP_ESP32C6
    record(esp32c6_.deinit(), "ESP32-C6");
#endif
    record(adc_.deinit(), "ADC");
    record(ethernet_.deinit(), "Ethernet");
    record(rs232_.deinit(), "RS232");
    record(rs485_.deinit(), "RS485");
    record(lora_deinit(), "SX1276");
    record(l76k_.deinit(), "L76K");
    record(touch_.deinit(), "touch");
    record(display_.deinit(), "display");
    return first_error;
}
} // namespace bsp
