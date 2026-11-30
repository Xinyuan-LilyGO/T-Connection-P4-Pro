#pragma once

#include <cstdint>
#include <esp_err.h>

namespace bsp
{
/** Board input numbers, independent of the SoC ADC unit/channel numbers. */
enum class AdcInput : std::uint8_t
{
    input1 = 1,
    input2,
    input3,
    input4,
};

struct AdcReading
{
    int raw{0};                 ///< Rounded average of 12-bit ADC samples.
    int adc_voltage_mv{0};      ///< Rounded average of calibrated pad voltage, mV.
    float input_voltage_v{0};   ///< INPUT voltage: calibrated pad voltage * 147/47.
    bool saturated{false};     ///< At least one sample reached raw full scale.
};

/** Current inputs use 160 Ohm shunts, without the voltage input divider. */
enum class AdcCurrentInput : std::uint8_t
{
    input5 = 5,
    input6,
};

struct AdcCurrentReading
{
    int raw{0};                 ///< Rounded average of 12-bit ADC samples.
    int adc_voltage_mv{0};      ///< Rounded average of calibrated pad voltage, mV.
    float current_ma{0};        ///< Input current in mA: pad voltage in mV / 160 Ohm.
    bool saturated{false};     ///< At least one sample reached raw full scale.
};

/** Calibrated voltage measured directly on the LM331 FIN_VO net (GPIO21). */
struct AdcFrequencyVoltageReading
{
    int raw{0};                 ///< Rounded average of 12-bit ADC samples.
    int adc_voltage_mv{0};      ///< Rounded average of calibrated GPIO21 voltage, mV.
    float voltage_v{0};         ///< FIN_VO voltage at the GPIO21 pad, V.
    bool saturated{false};     ///< At least one sample reached raw full scale.
};

/** Initialize supported ADC_1_PIN..ADC_6_PIN inputs in oneshot mode, 12-bit,
 * 12 dB attenuation, with per-channel eFuse curve-fitting calibration.
 * Unsupported GPIOs are logged and skipped; reading them returns
 * ESP_ERR_NOT_SUPPORTED. In the current pin map GPIO13 (input4) is unsupported.
 * Calibration failure is returned, without an uncalibrated voltage fallback.
 * Repeated successful init is a no-op. BSP owns both ADC units it needs;
 * do not configure/read these units through another driver.
 * Call after gpio_init(), if used. Serialize all ADC calls (including board
 * init/deinit) from task context; no ISR calls or background sampling.
 */
[[nodiscard]] esp_err_t adc_init() noexcept;

/** Average 1..256 consecutive samples (default 16), calibrating each sample
 * before averaging. No inter-sample delay; this is not a timed waveform capture.
 * The four voltage inputs use a 100 kOhm / 47 kOhm divider and unity buffer.
 * Use adc_read_current() for the GPIO22/23 current inputs.
 * data is unchanged on any error. Before init returns ESP_ERR_INVALID_STATE;
 * invalid input/sample count returns ESP_ERR_INVALID_ARG.
 * A full-scale flag only detects ADC clipping: analog buffer saturation and
 * voltages outside the usable analog range cannot be recovered or guaranteed
 * detectable. Use the board/SoC analog limits when interpreting the result.
 */
[[nodiscard]] esp_err_t adc_read(AdcInput input, AdcReading &data,
                                std::uint16_t samples = 16) noexcept;

/** Read ADC_5_PIN (GPIO22) or ADC_6_PIN (GPIO23) through their 160 Ohm shunts.
 * current_ma = averaged calibrated pad voltage in mV / 160; 3200 mV = 20 mA.
 * No voltage-divider factor, 4 mA offset subtraction, or range clamping is used.
 * Raw/pad voltage fields, sample limits, calibration, saturation flag, error
 * handling and serialization requirements are the same as adc_read().
 * data is unchanged on error. The nominal 20 mA point does not guarantee ADC
 * accuracy at 3.2 V; actual usable range follows the ADC/front-end limits.
 */
[[nodiscard]] esp_err_t adc_read_current(AdcCurrentInput input, AdcCurrentReading &data,
                                        std::uint16_t samples = 16) noexcept;

/** Read the LM331 frequency-to-voltage output on FIN_VO (GPIO21).
 * The result is the voltage at the ESP32-P4 pad; no board divider factor is
 * applied. Average 1..256 calibrated samples and report ADC clipping in
 * saturated. data is unchanged on error.
 */
[[nodiscard]] esp_err_t adc_read_frequency_voltage(AdcFrequencyVoltageReading &data,
                                                   std::uint16_t samples = 16) noexcept;

/** Release all owned calibration handles and ADC units. Safe before init.
 * On a teardown error stop reads and retry deinit before initializing again.
 */
[[nodiscard]] esp_err_t adc_deinit() noexcept;
} // namespace bsp
