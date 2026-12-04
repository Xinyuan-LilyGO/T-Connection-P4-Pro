#include <adc.hpp>
#include <pins.hpp>

#include <array>
#include <cstddef>
#include <esp_adc/adc_oneshot.h>
#include <esp_log.h>

namespace
{
    constexpr char TAG[] = "bsp_adc";
    constexpr adc_atten_t kAttenuation = ADC_ATTEN_DB_12;
    constexpr adc_bitwidth_t kBitwidth = ADC_BITWIDTH_12;
    constexpr int kFullScale = (1 << 12) - 1;
    constexpr std::size_t kVoltageInputCount = 4;
    constexpr float kCurrentShuntOhms = 160.0f;
    constexpr std::size_t kBoardInputCount = 6;
    constexpr std::size_t kFrequencyVoltageIndex = kBoardInputCount;
    constexpr int kUnassignedAdcPin = -1;
    constexpr std::array<int, kBoardInputCount + 1> kPins{
        ADC_1_PIN, ADC_2_PIN, ADC_3_PIN, kUnassignedAdcPin,
        ADC_5_PIN, ADC_6_PIN, FIN_VO_PIN};

    struct Channel
    {
        adc_unit_t unit{};
        adc_channel_t channel{};
        adc_cali_handle_t calibration{nullptr};
        bool supported{false};
    };

    std::array<adc_oneshot_unit_handle_t, 2> units{};
    std::array<Channel, kPins.size()> channels{};
    bool initialized = false;

    bool has_resources() noexcept
    {
        for (const auto unit : units)
            if (unit)
                return true;
        for (const auto &channel : channels)
            if (channel.calibration)
                return true;
        return false;
    }

    esp_err_t initialize_channels() noexcept
    {
        bool any_supported = false;
        for (std::size_t i = 0; i < channels.size(); ++i)
        {
            auto &channel = channels[i];
            if (kPins[i] == kUnassignedAdcPin)
            {
                ESP_LOGW(TAG, "INPUT%u has no ADC pin configured; reads return ESP_ERR_NOT_SUPPORTED",
                         static_cast<unsigned>(i + 1));
                continue;
            }
            const esp_err_t mapping_error = adc_oneshot_io_to_channel(
                kPins[i], &channel.unit, &channel.channel);
            if (mapping_error == ESP_ERR_NOT_FOUND)
            {
                ESP_LOGW(TAG, "INPUT%u GPIO%d has no ADC; reads return ESP_ERR_NOT_SUPPORTED",
                         static_cast<unsigned>(i + 1), kPins[i]);
                continue;
            }
            if (mapping_error != ESP_OK)
                return mapping_error;

            channel.supported = true;
            any_supported = true;
            auto &unit = units[static_cast<std::size_t>(channel.unit)];
            if (!unit)
            {
                adc_oneshot_unit_init_cfg_t config{};
                config.unit_id = channel.unit;
                config.ulp_mode = ADC_ULP_MODE_DISABLE;
                const esp_err_t error = adc_oneshot_new_unit(&config, &unit);
                if (error != ESP_OK)
                    return error;
            }

            adc_oneshot_chan_cfg_t config{};
            config.atten = kAttenuation;
            config.bitwidth = kBitwidth;
            esp_err_t error = adc_oneshot_config_channel(unit, channel.channel, &config);
            if (error != ESP_OK)
                return error;

            adc_cali_curve_fitting_config_t calibration{};
            calibration.unit_id = channel.unit;
            calibration.chan = channel.channel;
            calibration.atten = kAttenuation;
            calibration.bitwidth = kBitwidth;
            error = adc_cali_create_scheme_curve_fitting(&calibration, &channel.calibration);
            if (error != ESP_OK)
                return error;

            ESP_LOGI(TAG, "INPUT%u GPIO%d: ADC%u channel %u, calibrated, %s",
                     static_cast<unsigned>(i + 1), kPins[i],
                     static_cast<unsigned>(channel.unit) + 1,
                     static_cast<unsigned>(channel.channel),
                     i < kVoltageInputCount ? "voltage divider 147/47"
                     : i < kBoardInputCount ? "current shunt 160 Ohm"
                                            : "FIN_VO voltage");
        }
        return any_supported ? ESP_OK : ESP_ERR_NOT_SUPPORTED;
    }

    struct SampleAverage
    {
        int raw;
        int voltage_mv;
        float precise_voltage_mv;
        bool saturated;
    };

    esp_err_t read_samples(std::size_t index, SampleAverage &data, std::uint16_t samples) noexcept
    {
        if (index >= channels.size() || samples < 1 || samples > 256)
            return ESP_ERR_INVALID_ARG;
        if (!initialized)
            return ESP_ERR_INVALID_STATE;

        const auto &channel = channels[index];
        if (!channel.supported)
            return ESP_ERR_NOT_SUPPORTED;

        int raw_sum = 0;
        int voltage_sum = 0;
        bool saturated = false;
        for (std::uint16_t i = 0; i < samples; ++i)
        {
            int raw = 0;
            esp_err_t error = adc_oneshot_read(
                units[static_cast<std::size_t>(channel.unit)], channel.channel, &raw);
            if (error != ESP_OK)
                return error;
            int voltage_mv = 0;
            error = adc_cali_raw_to_voltage(channel.calibration, raw, &voltage_mv);
            if (error != ESP_OK)
                return error;
            raw_sum += raw;
            voltage_sum += voltage_mv;
            saturated = saturated || raw >= kFullScale;
        }

        SampleAverage result{};
        result.raw = (raw_sum + samples / 2) / samples;
        result.voltage_mv = (voltage_sum + samples / 2) / samples;
        result.precise_voltage_mv = static_cast<float>(voltage_sum) / samples;
        result.saturated = saturated;
        data = result;
        return ESP_OK;
    }
} // namespace

namespace bsp
{
    esp_err_t adc_init() noexcept
    {
        if (initialized)
            return ESP_OK;
        if (has_resources())
            return ESP_ERR_INVALID_STATE;

        channels = {};
        const esp_err_t error = initialize_channels();
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "ADC initialization failed: %s", esp_err_to_name(error));
            const esp_err_t cleanup_error = adc_deinit();
            if (cleanup_error != ESP_OK)
                ESP_LOGE(TAG, "ADC cleanup failed: %s", esp_err_to_name(cleanup_error));
            return error;
        }
        initialized = true;
        return ESP_OK;
    }

    esp_err_t adc_read(AdcInput input, AdcReading &data, std::uint16_t samples) noexcept
    {
        const auto number = static_cast<unsigned>(input);
        if (number < 1 || number > kVoltageInputCount)
            return ESP_ERR_INVALID_ARG;
        SampleAverage average{};
        const esp_err_t error = read_samples(number - 1, average, samples);
        if (error != ESP_OK)
            return error;

        AdcReading result{};
        result.raw = average.raw;
        result.adc_voltage_mv = average.voltage_mv;
        result.input_voltage_v = average.precise_voltage_mv * (147.0f / 47.0f) / 1000.0f;
        result.saturated = average.saturated;
        data = result;
        return ESP_OK;
    }

    esp_err_t adc_read_current(AdcCurrentInput input, AdcCurrentReading &data,
                               std::uint16_t samples) noexcept
    {
        const auto number = static_cast<unsigned>(input);
        if (number <= kVoltageInputCount || number > kPins.size())
            return ESP_ERR_INVALID_ARG;
        SampleAverage average{};
        const esp_err_t error = read_samples(number - 1, average, samples);
        if (error != ESP_OK)
            return error;

        AdcCurrentReading result{};
        result.raw = average.raw;
        result.adc_voltage_mv = average.voltage_mv;
        result.current_ma = average.precise_voltage_mv / kCurrentShuntOhms;
        result.saturated = average.saturated;
        data = result;
        return ESP_OK;
    }

    esp_err_t adc_read_frequency_voltage(AdcFrequencyVoltageReading &data,
                                         std::uint16_t samples) noexcept
    {
        SampleAverage average{};
        const esp_err_t error = read_samples(kFrequencyVoltageIndex, average, samples);
        if (error != ESP_OK)
            return error;

        AdcFrequencyVoltageReading result{};
        result.raw = average.raw;
        result.adc_voltage_mv = average.voltage_mv;
        result.voltage_v = average.precise_voltage_mv / 1000.0f;
        result.saturated = average.saturated;
        data = result;
        return ESP_OK;
    }

    esp_err_t adc_deinit() noexcept
    {
        initialized = false;
        esp_err_t first_error = ESP_OK;
        for (auto &channel : channels)
        {
            if (!channel.calibration)
                continue;
            const esp_err_t error = adc_cali_delete_scheme_curve_fitting(channel.calibration);
            if (error == ESP_OK)
                channel.calibration = nullptr;
            else if (first_error == ESP_OK)
                first_error = error;
        }
        for (auto &unit : units)
        {
            if (!unit)
                continue;
            const esp_err_t error = adc_oneshot_del_unit(unit);
            if (error == ESP_OK)
                unit = nullptr;
            else if (first_error == ESP_OK)
                first_error = error;
        }
        return first_error;
    }
} // namespace bsp
