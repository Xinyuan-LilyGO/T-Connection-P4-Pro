#pragma once

#include <esp_err.h>
#include <esp_lcd_types.h>

namespace bsp
{
// Native DPI dimensions. Use display_width()/display_height() for drawing.
inline constexpr int DISPLAY_WIDTH = 222;
inline constexpr int DISPLAY_HEIGHT = 480;
inline constexpr int DISPLAY_BITS_PER_PIXEL = 24;

/** Clockwise rotation of the drawn image relative to the default module view. */
enum class DisplayRotation
{
    deg0 = 0,
    deg90 = 90,
    deg180 = 180,
    deg270 = 270,
};

/**
 * Initialize the ST7796 MIPI-DSI display. DCS ID reading is disabled by default:
 * IDF 5.5.3 can wait forever if the panel does not respond. The debug option
 * CONFIG_T_CONNECTION_P4_LCD_READ_ID enables the three-byte DCS 0x04 read.
 * Requires initialized PSRAM. On success, enables the backlight and returns
 * the BSP-owned native RGB888 panel. Use display_draw_bitmap() for rotation.
 * CONFIG_T_CONNECTION_P4_LCD_FRAME_BUFFERS defaults to 1. With 2 buffers,
 * borrow both via the native DPI API and manage pixel rotation, page flips,
 * cache synchronization/scanout completion in the caller. The BSP bitmap
 * drawing API is unavailable in this mode. Both buffers remain BSP-owned.
 * A new initialization starts at deg0. Repeated calls
 * return the same panel without resetting it. out_panel is unchanged on error.
 * Do not delete the returned panel directly; use display_deinit().
 * Call after gpio_init(), if used. Serialize all display API calls and stop
 * rendering before deinitializing; handles become invalid after deinit.
 */
[[nodiscard]] esp_err_t display_init(esp_lcd_panel_handle_t *out_panel) noexcept;

/** Borrow the initialized panel, or nullptr when the panel is not initialized.
 * Valid until display_deinit(); coordinate rendering with driver lifecycle.
 */
esp_lcd_panel_handle_t display_get_panel() noexcept;

/** Set software rotation; requires initialization. Redraw the entire logical
 * screen afterwards: existing pixels are not moved. Serialize with drawing,
 * touch coordinate conversion and teardown. Native DPI timing stays 222x480.
 * Do not combine with native panel mirror/swap_xy or another software rotation.
 * In multi-buffer mode this updates logical dimensions/touch metadata only;
 * native framebuffer clients must rotate pixels themselves. Set before creating
 * the rendering framework's display and buffers.
 */
[[nodiscard]] esp_err_t display_set_rotation(DisplayRotation rotation) noexcept;

/** Current rotation, or deg0 while uninitialized. */
DisplayRotation display_get_rotation() noexcept;

/** Logical dimensions: 222x480 at 0/180 degrees, 480x222 at 90/270 degrees.
 * Before initialization and after teardown these return the native dimensions.
 */
int display_width() noexcept;
int display_height() noexcept;

/** Draw a tightly packed RGB888 rectangle in logical coordinates. End
 * coordinates are exclusive. Rejects null data, empty/out-of-bounds rectangles
 * and any overlap between source and the native framebuffer. The source must
 * contain (x_end-x_start)*(y_end-y_start)*3 bytes, in IDF B,G,R byte order.
 * Copies synchronously into the single native framebuffer and flushes its
 * affected rows; the source can be reused on return. No extra frame allocation.
 * Single-buffer scanout can tear; return does not imply vertical blanking.
 * Native panel drawing/framebuffer APIs bypass BSP rotation. Returns
 * ESP_ERR_NOT_SUPPORTED if configured with multiple DPI frame buffers.
 */
[[nodiscard]] esp_err_t display_draw_bitmap(int x_start, int y_start,
                                           int x_end, int y_end,
                                           const void *color_data) noexcept;

/** Convert a native display pixel to logical coordinates (e.g. touch already
 * scaled/calibrated to 222x480). Requires initialization and in-range input.
 * Does not scale raw touch reports. Leaves x/y unchanged on error.
 */
[[nodiscard]] esp_err_t display_native_to_logical(int &x, int &y) noexcept;

/** Turn off the backlight and release panel, command IO, DSI bus and PHY LDO. */
[[nodiscard]] esp_err_t display_deinit() noexcept;
} // namespace bsp
