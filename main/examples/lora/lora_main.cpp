#include <pins.hpp>
#include <device.hpp>

#include <cinttypes>
#include <cstdio>
#include <array>

#include <driver/gpio.h>
#include <esp_check.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace
{
    constexpr char TAG[] = "lora";
    constexpr TickType_t SEND_PERIOD = pdMS_TO_TICKS(1000);
    constexpr TickType_t POLL_PERIOD = pdMS_TO_TICKS(10) > 0 ? pdMS_TO_TICKS(10) : 1;
    constexpr TickType_t BUTTON_DEBOUNCE = pdMS_TO_TICKS(30) > 0 ? pdMS_TO_TICKS(30) : 1;

    struct LoraCleanup
    {
        ~LoraCleanup()
        {
            const auto error = bsp::lora_deinit();
            if (error != ESP_OK)
                ESP_LOGW(TAG, "LoRa cleanup: %s", esp_err_to_name(error));
        }
    };

    bool radioOk(std::int16_t status, const char *operation)
    {
        const auto hal_error = bsp::lora_get_hal_error();
        if (status == RADIOLIB_ERR_NONE && hal_error == ESP_OK) return true;
        ESP_LOGE(TAG, "%s: RadioLib=%d, HAL=%s", operation, int(status), esp_err_to_name(hal_error));
        return false;
    }
}

extern "C" void app_main(void)
{
    // BSP init also configures board GPIOs, including the active-low BOOT input.
    // BSP owns SPI, HAL and SX1276. Defaults: 868 MHz, SF7, CR4/5, 20 dBm.
    ESP_ERROR_CHECK(bsp::lora_init());
    LoraCleanup cleanup;
    SX1276 *lora_sx1276 = bsp::get_lora_sx1276();
    if (!lora_sx1276)
    {
        ESP_LOGE(TAG, "BSP did not publish the initialized SX1276");
        return;
    }

    ESP_LOGI(TAG, "SX1276: 868 MHz, BW=125 kHz, SF7, CR=4/5, power=20 dBm, period=1000 ms");
    ESP_LOGI(TAG, "TX mode; press BOOT (GPIO%d) to enter RX mode", ESP32P4_BOOT_PIN);
    std::uint32_t sequence = 0;
    std::uint32_t received = 0;
    bool receive_mode = false;
    bool button_low = false;
    TickType_t last_wake = xTaskGetTickCount();
    TickType_t button_changed = last_wake;
    TickType_t last_send = last_wake - SEND_PERIOD; // First packet is due now.
    for (;;)
    {
        const auto now = xTaskGetTickCount();
        const bool pressed = gpio_get_level(static_cast<gpio_num_t>(ESP32P4_BOOT_PIN)) == 0;
        if (pressed != button_low)
        {
            button_low = pressed;
            button_changed = now;
        }
        if (!receive_mode && button_low &&
            static_cast<TickType_t>(now - button_changed) >= BUTTON_DEBOUNCE)
        {
            if (!radioOk(lora_sx1276->startReceive(), "Start RX")) return;
            receive_mode = true;
            ESP_LOGI(TAG, "BOOT pressed: RX mode, LoRa settings unchanged");
        }

        if (receive_mode)
        {
            // GPIO3 is SX1276 DIO0/RxDone. Poll without a blocking receive().
            if (gpio_get_level(static_cast<gpio_num_t>(LORA_SX1276_DIO2_PIN)) != 0)
            {
                // Freeze FIFO and metrics until the current packet has been read.
                if (!radioOk(lora_sx1276->standby(), "RX standby")) return;
                std::array<std::uint8_t, 255> data{};
                const auto size = lora_sx1276->getPacketLength();
                if (size > data.size())
                {
                    ESP_LOGE(TAG, "Invalid SX1276 packet length: %u", unsigned(size));
                    return;
                }
                const auto result = lora_sx1276->readData(data.data(), size);
                const float rssi = lora_sx1276->getRSSI();
                const float snr = lora_sx1276->getSNR();
                if (bsp::lora_get_hal_error() != ESP_OK)
                {
                    (void)radioOk(result, "Read RX HAL");
                    return;
                }
                // Native readData() clears IRQs; this example restarts continuous
                // RX explicitly, including after CRC/header errors.
                if (!radioOk(lora_sx1276->startReceive(), "Resume RX")) return;
                if (result == RADIOLIB_ERR_NONE)
                {
                    ESP_LOGI(TAG, "RX #%" PRIu32 " (%u bytes), RSSI=%.1f dBm, SNR=%.1f dB: %.*s",
                             ++received, unsigned(size), rssi, snr,
                             int(size), reinterpret_cast<const char *>(data.data()));
                    ESP_LOG_BUFFER_HEX_LEVEL(TAG, data.data(), size, ESP_LOG_INFO);
                }
                else if (result == RADIOLIB_ERR_CRC_MISMATCH || result == RADIOLIB_ERR_LORA_HEADER_DAMAGED)
                    ESP_LOGW(TAG, "RX discarded: RadioLib=%d", int(result));
                else
                {
                    (void)radioOk(result, "Read RX");
                    return;
                }
            }
        }
        else if (static_cast<TickType_t>(now - last_send) >= SEND_PERIOD)
        {
            // Advance the fixed send schedule; skip missed periods after an overrun.
            last_send += SEND_PERIOD;
            if (static_cast<TickType_t>(now - last_send) >= SEND_PERIOD)
                last_send = now;
            char payload[64];
            const auto length = std::snprintf(payload, sizeof(payload),
                                              "T-Connection-P4-Pro LoRa #%" PRIu32, ++sequence);
            if (length < 0 || static_cast<std::size_t>(length) >= sizeof(payload))
            {
                ESP_LOGE(TAG, "Payload formatting failed");
                return;
            }
            const auto result = lora_sx1276->transmit(
                reinterpret_cast<const std::uint8_t *>(payload), static_cast<std::size_t>(length));
            if (radioOk(result, "TX"))
                ESP_LOGI(TAG, "TX #%" PRIu32 " (%d bytes): %s", sequence, length, payload);
            else
            {
                // A timeout may follow an RF transmission; wait for the next
                // scheduled packet instead of retrying the same payload.
                if (result != RADIOLIB_ERR_TX_TIMEOUT || bsp::lora_get_hal_error() != ESP_OK) return;
            }
        }

        // Scan BOOT and RxDone every 10 ms between blocking transmissions.
        if (xTaskDelayUntil(&last_wake, POLL_PERIOD) == pdFALSE)
            last_wake = xTaskGetTickCount();
    }
}
