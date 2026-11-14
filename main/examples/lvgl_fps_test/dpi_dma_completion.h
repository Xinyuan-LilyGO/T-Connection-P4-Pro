#pragma once

#include <stdbool.h>
#include <esp_lcd_types.h>

#ifdef __cplusplus
extern "C" {
#endif

// Called in the DPI DMA completion ISR after the next framebuffer was selected
// and DMA restarted. The preceding framebuffer is no longer read by DMA.
// Return true if the ISR must yield to a task woken by this notification.
bool lvgl_fps_test_dma_buffer_started(esp_lcd_panel_handle_t panel,
                                     const void *framebuffer);

#ifdef __cplusplus
}
#endif
