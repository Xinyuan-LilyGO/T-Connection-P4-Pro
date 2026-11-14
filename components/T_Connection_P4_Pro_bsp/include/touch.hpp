#pragma once

#include <esp_err.h>
#include <pdl/drivers/touch/hyn_chip/hyn_chip.hpp>

namespace bsp
{
using TouchData = pdl::touch::HynTouchData;

/**
 * Initialize CST226SE at I2C0 address 0x5A, including GPIO reset/startup delay.
 * Logs chip type, firmware, project ID and sensor resolution. Repeated calls
 * after success return ESP_OK without resetting the controller.
 * Call after gpio_init(), if used. BSP owns the I2C bus and device lifetime.
 * Serialize all touch API calls in task context; do not call them from an ISR.
 */
[[nodiscard]] esp_err_t touch_init() noexcept;

/**
 * Read and acknowledge a report when the active-low INT pin is asserted.
 * ESP_ERR_NOT_FINISHED means no new report; preserve the previous input state.
 * On ESP_OK, only update touch state if data.has_touch is true. A zero-contact
 * touch report means release. Iterate point_count (includes release records),
 * not finger_count. Coordinates are raw controller values, without scaling.
 * data remains unchanged on error or when there is no new report.
 */
[[nodiscard]] esp_err_t touch_read(TouchData &data) noexcept;

/** Release the controller transport and its I2C bus. Safe before init, too. */
[[nodiscard]] esp_err_t touch_deinit() noexcept;
} // namespace bsp
