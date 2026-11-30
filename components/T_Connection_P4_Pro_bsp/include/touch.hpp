#pragma once

#include <cstdint>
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
 * Read and acknowledge a report after a latched falling INT edge or while the
 * active-low INT pin is asserted. Edges during I2C remain pending for the next
 * read; multiple edges coalesce to the controller's current report.
 * ESP_ERR_NOT_FINISHED means no new report; preserve the previous input state.
 * On ESP_OK, update pointer state only when data.has_touch is true. A
 * zero-contact touch report means release. Key-only reports have
 * data.key_count > 0 and data.keys[i].pressed even when has_touch is false;
 * applications must handle those separately. Iterate point_count (includes
 * release records), not finger_count. Coordinates are raw controller values,
 * without scaling.
 * data remains unchanged on error or when there is no new report.
 */
[[nodiscard]] esp_err_t touch_read(TouchData &data) noexcept;

/** Cumulative falling INT edges (wraps at 2^32); safe from task context.
 * Does not reset across deinit/init. Useful for measuring missed/coalesced reports.
 */
[[nodiscard]] std::uint32_t touch_interrupt_count() noexcept;

/** Release the controller transport and its I2C bus. Safe before init, too. */
[[nodiscard]] esp_err_t touch_deinit() noexcept;
} // namespace bsp
