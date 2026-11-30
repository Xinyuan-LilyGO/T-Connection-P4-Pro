#include <device.hpp>
#include <pins.hpp>

#include <esp_err.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace
{
constexpr char TAG[] = "frequency_to_voltage";
constexpr std::uint16_t kSamples = 16;
constexpr std::uint32_t kLogIntervalMs = 1000;
} // namespace

extern "C" void app_main()
{
    auto &adc = bsp::get_adc();
    const esp_err_t init_error = adc.init();
    if (init_error != ESP_OK)
    {
        ESP_LOGE(TAG, "ADC initialization failed: %s", esp_err_to_name(init_error));
        const esp_err_t cleanup_error = adc.deinit();
        if (cleanup_error != ESP_OK)
            ESP_LOGE(TAG, "ADC cleanup failed: %s", esp_err_to_name(cleanup_error));
        return;
    }

    ESP_LOGI(TAG, "Reading LM331 FIN_VO on GPIO%d: %u samples, interval=%lu ms",
             FIN_VO_PIN, static_cast<unsigned>(kSamples),
             static_cast<unsigned long>(kLogIntervalMs));

    for (;;)
    {
        bsp::AdcFrequencyVoltageReading reading{};
        const esp_err_t error = adc.read_frequency_voltage(reading, kSamples);
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "FIN_VO GPIO%d read failed: %s", FIN_VO_PIN,
                     esp_err_to_name(error));
        }
        else
        {
            ESP_LOGI(TAG, "FIN_VO GPIO%d: %.3f V (ADC=%d mV, raw=%d, clipped=%s)",
                     FIN_VO_PIN, static_cast<double>(reading.voltage_v),
                     reading.adc_voltage_mv, reading.raw,
                     reading.saturated ? "yes" : "no");
        }
        vTaskDelay(pdMS_TO_TICKS(kLogIntervalMs));
    }
}
