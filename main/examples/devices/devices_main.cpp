#include <device.hpp>

#include <esp_log.h>

extern "C" void app_main()
{
    auto &device = bsp::get_device();
    bsp::DeviceConfig config;
    // Customize individual settings here, for example:
    // config.lora_sx1276.frequency_mhz = 915.0f;
    // config.rs485.baud_rate = 115200;
    // With CONFIG_T_CONNECTION_P4_BSP_ESP32C6 and board SDIO defaults enabled:
    // config.initialize_esp32c6 = true; // Transport only; Wi-Fi/BT start separately.
    const esp_err_t error = device.init(config);
    if (error != ESP_OK)
    {
        ESP_LOGE("devices", "Board initialization failed: %s", esp_err_to_name(error));
        const esp_err_t cleanup = device.deinit();
        if (cleanup != ESP_OK)
            ESP_LOGE("devices", "Board cleanup failed: %s", esp_err_to_name(cleanup));
        return;
    }

    // Board accessors and direct getters return the same BSP-owned objects.
    auto &l76k = device.l76k(); // Equivalent to bsp::get_l76k().
    SX1276 *lora_sx1276 = device.lora_sx1276(); // Same as bsp::get_lora_sx1276().
    ESP_LOGI("devices", "All BSP devices initialized; GPS baud=%lu, panel=%p, SX1276=%p",
             static_cast<unsigned long>(l76k.baudrate()),
             static_cast<void *>(device.display().get_panel()), static_cast<void *>(lora_sx1276));

    // A repeated init with the same config preserves the running radio.
    ESP_ERROR_CHECK(bsp::lora_init(config.lora_sx1276));
    // lora_sx1276 exposes the full native RadioLib API, for example
    // lora_sx1276->setFrequency(915.0f) or lora_sx1276->startReceive().
    // Check native int16_t results against RADIOLIB_ERR_NONE, plus HAL status.
    // Continue with GPS polling, LoRa RX/TX, display rendering, and application
    // event registration followed by device.ethernet().start() as needed.
    // GPIO35 is owned by Ethernet TXD1 here; do not use it as the BOOT button.
}
