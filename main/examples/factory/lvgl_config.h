#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <esp_lcd_types.h>
#include <lvgl.h>

#ifdef __cplusplus
extern "C"
{
#endif

    lv_display_t *lvgl_init(void);

    // Called only by the LVGL input callback; shares its task-owned FPS window.
    void factory_fps_record_touch(bool updated, uint32_t elapsed_us);

    // Called from the DMA ISR; returns whether a higher-priority task was woken.
    bool factory_dma_buffer_started(esp_lcd_panel_handle_t panel, const void *framebuffer);

    // LVGL custom PSRAM allocator hooks.
    void *lv_malloc_core(size_t bytes);
    void *lv_realloc_core(void *ptr, size_t bytes);
    void lv_free_core(void *ptr);
    void lv_mem_init(void);
    void lv_mem_deinit(void);
    lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes);
    void lv_mem_remove_pool(lv_mem_pool_t pool);
    void lv_mem_monitor_core(lv_mem_monitor_t *monitor);
    lv_result_t lv_mem_test_core(void);

#ifdef __cplusplus
}
#endif
