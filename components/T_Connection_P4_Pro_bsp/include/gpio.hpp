#pragma once

#include <esp_err.h>
#include <cstdint>

namespace bsp
{
/** Optocoupler output net names; these are inputs to the ESP32-P4.
 * out3..out8 map to GPIO40, 41, 42, 43, 33, 44 respectively.
 */
enum class GpioInput : std::uint8_t
{
    out3 = 3,
    out4,
    out5,
    out6,
    out7,
    out8,
};

/** Initialize only the six optocoupler inputs with internal pull-downs.
 * Idempotent after success; failures can be retried. Does not initialize other
 * board GPIOs or peripherals. Also called by gpio_init(). Serialize BSP calls
 * from task context and leave these pins under BSP control after setup.
 */
[[nodiscard]] esp_err_t gpio_inputs_init() noexcept;

/** Read an instantaneous level (0 = inactive, 1 = active), without debounce.
 * Requires successful gpio_inputs_init() or gpio_init(). Returns
 * ESP_ERR_INVALID_ARG for an invalid input, ESP_ERR_INVALID_STATE before
 * initialization. On error, level is unchanged. No hardware reconfiguration.
 */
[[nodiscard]] esp_err_t gpio_input_read(GpioInput input, int &level) noexcept;

/**
 * Initialize the GPIOs owned by the T-Connection P4 Pro board.
 *
 * Successful GPIO setup runs once; later calls preserve active devices and
 * application output levels. Serialize calls from task context. Call before
 * using the legacy peripheral init functions when mixing API styles.
 * Peripheral bus pins are left untouched because their drivers configure them when the bus is
 * created.  Outputs are driven to their inactive level before they are
 * exposed to the rest of the application. OUT3..OUT8 are optocoupler inputs
 * configured by gpio_inputs_init(), never driven as outputs.
 */
[[nodiscard]] esp_err_t gpio_init() noexcept;
} // namespace bsp
