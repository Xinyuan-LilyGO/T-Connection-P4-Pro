#include <device.hpp>
#include <pins.hpp>

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace
{
    constexpr char TAG[] = "adc_vc_meter";
    constexpr std::uint16_t kSamples = 16;
    constexpr std::uint32_t kLogIntervalMs = 1000;

    struct VoltageInput
    {
        bsp::AdcInput input;
        int gpio;
    };

    struct CurrentInput
    {
        bsp::AdcCurrentInput input;
        int gpio;
    };

    // ADC4 is wired to GPIO13, which is not an ADC-capable pad on ESP32-P4.
    constexpr VoltageInput kVoltageInputs[]{
        {bsp::AdcInput::input1, ADC_1_PIN},
        {bsp::AdcInput::input2, ADC_2_PIN},
        {bsp::AdcInput::input3, ADC_3_PIN},
    };
    constexpr CurrentInput kCurrentInputs[]{
        {bsp::AdcCurrentInput::input5, ADC_5_PIN},
        {bsp::AdcCurrentInput::input6, ADC_6_PIN},
    };

    void log_voltage(bsp::AdcDevice &adc, const VoltageInput &input)
    {
        bsp::AdcReading reading{};
        const esp_err_t error = adc.read(input.input, reading, kSamples);
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "ADC%u GPIO%d: voltage read failed: %s",
                     static_cast<unsigned>(input.input), input.gpio, esp_err_to_name(error));
            return;
        }

        ESP_LOGI(TAG, "ADC%u GPIO%d: voltage=%.3f V (ADC=%d mV, raw=%d, clipped=%s)",
                 static_cast<unsigned>(input.input), input.gpio,
                 static_cast<double>(reading.input_voltage_v), reading.adc_voltage_mv,
                 reading.raw, reading.saturated ? "yes" : "no");
    }

    void log_current(bsp::AdcDevice &adc, const CurrentInput &input)
    {
        bsp::AdcCurrentReading reading{};
        const esp_err_t error = adc.read_current(input.input, reading, kSamples);
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "ADC%u GPIO%d: current read failed: %s",
                     static_cast<unsigned>(input.input), input.gpio, esp_err_to_name(error));
            return;
        }

        ESP_LOGI(TAG, "ADC%u GPIO%d: current=%.3f mA (ADC=%d mV, raw=%d, clipped=%s)",
                 static_cast<unsigned>(input.input), input.gpio,
                 static_cast<double>(reading.current_ma), reading.adc_voltage_mv,
                 reading.raw, reading.saturated ? "yes" : "no");
    }
} // namespace

extern "C" void app_main()
{
    auto &adc = bsp::get_adc();
    const esp_err_t error = adc.init();
    if (error != ESP_OK)
    {
        ESP_LOGE(TAG, "ADC initialization failed: %s", esp_err_to_name(error));
        const esp_err_t cleanup_error = adc.deinit();
        if (cleanup_error != ESP_OK)
            ESP_LOGE(TAG, "ADC cleanup failed: %s", esp_err_to_name(cleanup_error));
        return;
    }

    ESP_LOGI(TAG, "Measuring ADC1/2/3 voltage and ADC5/6 current: %u samples/input, interval=%lu ms",
             static_cast<unsigned>(kSamples), static_cast<unsigned long>(kLogIntervalMs));

    for (;;)
    {
        for (const auto &input : kVoltageInputs)
            log_voltage(adc, input);
        for (const auto &input : kCurrentInputs)
            log_current(adc, input);
        vTaskDelay(pdMS_TO_TICKS(kLogIntervalMs));
    }
}
