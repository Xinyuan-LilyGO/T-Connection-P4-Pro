#include <pins.hpp>

#include <driver/gpio.h>
#include <esp_err.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace
{
constexpr char TAG[] = "relay_5v";
constexpr gpio_num_t kRelayGpio = static_cast<gpio_num_t>(RELAY_PIN);
// The optocoupler input sinks current through ESP_LED: low = energized.
constexpr unsigned kRelayOnLevel = 0;
constexpr unsigned kRelayOffLevel = 1;
constexpr unsigned kToggleIntervalMs = 5000;
} // namespace

extern "C" void app_main()
{
    // Preload the inactive level before enabling output to avoid a low pulse.
    ESP_ERROR_CHECK(gpio_set_level(kRelayGpio, kRelayOffLevel));
    gpio_config_t config{};
    config.pin_bit_mask = 1ULL << static_cast<unsigned>(kRelayGpio);
    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&config));

    bool relay_on = false;
    ESP_LOGI(TAG, "GPIO%d: relay OFF (level=%u), toggle interval=%u ms",
             static_cast<int>(kRelayGpio), kRelayOffLevel, kToggleIntervalMs);

    TickType_t last_wake = xTaskGetTickCount();
    for (;;)
    {
        xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(kToggleIntervalMs));
        relay_on = !relay_on;
        const unsigned level = relay_on ? kRelayOnLevel : kRelayOffLevel;
        ESP_ERROR_CHECK(gpio_set_level(kRelayGpio, level));
        ESP_LOGI(TAG, "GPIO%d: relay %s (level=%u)",
                 static_cast<int>(kRelayGpio), relay_on ? "ON" : "OFF", level);
    }
}
