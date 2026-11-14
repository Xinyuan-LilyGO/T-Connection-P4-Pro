#include <gpio.hpp>

#include <esp_err.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <array>
#include <cstdint>

namespace
{
constexpr char TAG[] = "input_check";
constexpr unsigned kPollIntervalMs = 10;
constexpr unsigned kDebounceMs = 30;
constexpr unsigned kReportIntervalMs = 1000;
constexpr int kActiveLevel = 1;
constexpr TickType_t kPollTicks = pdMS_TO_TICKS(kPollIntervalMs) > 0
                                     ? pdMS_TO_TICKS(kPollIntervalMs)
                                     : 1;

struct InputChannel
{
    const char *name;
    bsp::GpioInput input;
    int stable_level = 0;
    int candidate_level = 0;
    int64_t candidate_since_us = 0;
};

void log_channel(const InputChannel &channel, const char *event)
{
    ESP_LOGI(TAG, "%s: %s level=%d %s", event, channel.name, channel.stable_level,
             channel.stable_level == kActiveLevel ? "ACTIVE" : "INACTIVE");
}
} // namespace

extern "C" void app_main()
{
    std::array<InputChannel, 6> channels{{
        {"OUT3", bsp::GpioInput::out3},
        {"OUT4", bsp::GpioInput::out4},
        {"OUT5", bsp::GpioInput::out5},
        {"OUT6", bsp::GpioInput::out6},
        {"OUT7", bsp::GpioInput::out7},
        {"OUT8", bsp::GpioInput::out8},
    }};

    // Initialize only the six inputs; GPIO mapping and pulls belong to BSP.
    ESP_ERROR_CHECK(bsp::gpio_inputs_init());

    ESP_LOGI(TAG, "6 inputs, active HIGH, internal pull-down enabled");
    ESP_LOGI(TAG, "Poll=%u ms (rounded to RTOS ticks), debounce=%u ms, report=%u ms",
             kPollIntervalMs, kDebounceMs, kReportIntervalMs);

    // Report the first sample immediately; subsequent changes are debounced.
    for (auto &channel : channels)
    {
        ESP_ERROR_CHECK(bsp::gpio_input_read(channel.input, channel.stable_level));
        channel.candidate_level = channel.stable_level;
        channel.candidate_since_us = esp_timer_get_time();
        log_channel(channel, "initial");
    }

    int64_t last_report_us = esp_timer_get_time();
    TickType_t last_wake = xTaskGetTickCount();
    for (;;)
    {
        xTaskDelayUntil(&last_wake, kPollTicks);
        for (auto &channel : channels)
        {
            int level = 0;
            ESP_ERROR_CHECK(bsp::gpio_input_read(channel.input, level));
            const int64_t now_us = esp_timer_get_time();
            if (level != channel.candidate_level)
            {
                channel.candidate_level = level;
                channel.candidate_since_us = now_us;
            }
            else if (level != channel.stable_level &&
                     now_us - channel.candidate_since_us >= int64_t{kDebounceMs} * 1000)
            {
                channel.stable_level = level;
                log_channel(channel, "changed");
            }
        }

        const int64_t now_us = esp_timer_get_time();
        if (now_us - last_report_us >= int64_t{kReportIntervalMs} * 1000)
        {
            last_report_us = now_us;
            ESP_LOGI(TAG, "state: OUT3=%d OUT4=%d OUT5=%d OUT6=%d OUT7=%d OUT8=%d",
                     channels[0].stable_level, channels[1].stable_level,
                     channels[2].stable_level, channels[3].stable_level,
                     channels[4].stable_level, channels[5].stable_level);
        }
    }
}
