#include <device.hpp>
#include "dpi_dma_completion.h"
#include "rotated_framebuffer.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>

#include <esp_attr.h>
#include <esp_err.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_ops.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <lvgl.h>
#include <demos/lv_demos.h>

namespace
{
constexpr char TAG[] = "lvgl_fps_test";
static_assert(LV_COLOR_DEPTH == 24 && LV_DRAW_BUF_STRIDE_ALIGN == 1,
              "Native DPI framebuffers require tightly packed RGB888 pixels");
static_assert(CONFIG_T_CONNECTION_P4_LCD_FRAME_BUFFERS == 2,
              "DIRECT requires two LCD-owned framebuffers");
portMUX_TYPE refresh_lock = portMUX_INITIALIZER_UNLOCKED;
std::uint32_t refresh_count{};
std::uint32_t dma_count{};
std::uint32_t flip_count{};
std::int64_t flip_elapsed_us{};
const void *pending_framebuffer{};
esp_lcd_panel_handle_t benchmark_panel{};
std::uint32_t rendered_count{};
std::int64_t last_report_us{};
SemaphoreHandle_t flip_complete{};
std::uint8_t *scanout_buffer{};
std::uint8_t *render_buffer{};
int rotation_degrees{};
fps_test::Rect dirty_bounds{};

std::uint32_t tickMs()
{
    return static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
}

void logLvgl(lv_log_level_t, const char *message)
{
    std::fputs(message, stdout);
}

bool IRAM_ATTR refreshDone(esp_lcd_panel_handle_t,
                          esp_lcd_dpi_panel_event_data_t *, void *)
{
    portENTER_CRITICAL_ISR(&refresh_lock);
    ++refresh_count;
    portEXIT_CRITICAL_ISR(&refresh_lock);
    return false;
}

void presentBuffer(std::uint8_t *pixels)
{
    ESP_ERROR_CHECK(pixels == render_buffer && pixels != scanout_buffer
                        ? ESP_OK : ESP_ERR_INVALID_STATE);
    // Arm before publishing. A DMA interrupt during cache writeback still
    // selects the old buffer, and cannot acknowledge this request early.
    const auto submit_us = esp_timer_get_time();
    portENTER_CRITICAL(&refresh_lock);
    pending_framebuffer = pixels;
    portEXIT_CRITICAL(&refresh_lock);
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(bsp::get_display().get_panel(),
        0, 0, bsp::DISPLAY_WIDTH, bsp::DISPLAY_HEIGHT, pixels));
    // The driver reports the actual buffer selected at DMA completion. Only
    // that matching notification retires the old buffer; VSYNC is diagnostic.
    ESP_ERROR_CHECK(xSemaphoreTake(flip_complete, pdMS_TO_TICKS(250)) == pdTRUE
                        ? ESP_OK : ESP_ERR_TIMEOUT);
    flip_elapsed_us += esp_timer_get_time() - submit_us;
    render_buffer = scanout_buffer;
    scanout_buffer = pixels;
}

void flushDisplay(lv_display_t *display, const lv_area_t *area, std::uint8_t *pixels)
{
    if (rotation_degrees != 0)
    {
        const auto *active = lv_display_get_buf_active(display);
        fps_test::Rect native;
        ESP_ERROR_CHECK(fps_test::rotateRgb888(render_buffer,
            bsp::DISPLAY_WIDTH, bsp::DISPLAY_HEIGHT, rotation_degrees,
            {area->x1, area->y1, area->x2 + 1, area->y2 + 1}, pixels,
            active->header.stride, native) ? ESP_OK : ESP_ERR_INVALID_ARG);
        dirty_bounds.include(native);
    }
    // PARTIAL copies every tile into the idle native buffer. DIRECT already
    // renders into that buffer. Both paths publish once, on the last flush.
    if (lv_display_flush_is_last(display))
    {
        if (rotation_degrees == 0)
            ESP_ERROR_CHECK(pixels == render_buffer ? ESP_OK : ESP_ERR_INVALID_STATE);
        presentBuffer(render_buffer);
        if (rotation_degrees != 0)
        {
            fps_test::synchronizeRgb888(render_buffer, scanout_buffer,
                                        bsp::DISPLAY_WIDTH, dirty_bounds);
            dirty_bounds = {};
        }
    }
    lv_display_flush_ready(display);
}

void renderReady(lv_event_t *)
{
    ++rendered_count;
}

void reportFps(lv_timer_t *)
{
    const auto now = esp_timer_get_time();
    const double seconds = static_cast<double>(now - last_report_us) / 1000000.0;
    portENTER_CRITICAL(&refresh_lock);
    const auto refreshes = refresh_count;
    const auto dma_frames = dma_count;
    const auto flips = flip_count;
    refresh_count = 0;
    dma_count = 0;
    flip_count = 0;
    portEXIT_CRITICAL(&refresh_lock);
    ESP_LOGI(TAG, "rendered=%.1f FPS, panel=%.2f Hz, free_psram=%lu, DMA=%.2f Hz, flips=%.1f FPS, submit_wait=%.2f ms",
             rendered_count / seconds, refreshes / seconds,
             static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
             dma_frames / seconds, flips / seconds,
             flips ? static_cast<double>(flip_elapsed_us) / flips / 1000.0 : 0.0);
    rendered_count = 0;
    flip_elapsed_us = 0;
    last_report_us = now;
}
} // namespace

extern "C" bool IRAM_ATTR lvgl_fps_test_dma_buffer_started(
    esp_lcd_panel_handle_t panel, const void *framebuffer)
{
    bool retired = false;
    portENTER_CRITICAL_ISR(&refresh_lock);
    if (panel == benchmark_panel)
    {
        ++dma_count;
        if (pending_framebuffer == framebuffer)
        {
            pending_framebuffer = nullptr;
            ++flip_count;
            retired = true;
        }
    }
    portEXIT_CRITICAL_ISR(&refresh_lock);
    BaseType_t task_woken = pdFALSE;
    if (retired)
        xSemaphoreGiveFromISR(flip_complete, &task_woken);
    return task_woken == pdTRUE;
}

extern "C" void app_main(void)
{
    auto &panel = bsp::get_display();
    ESP_ERROR_CHECK(panel.init());
    ESP_ERROR_CHECK(panel.set_rotation(bsp::DisplayRotation::deg90));
    // Set rotation before creating LVGL; native DPI scanout stays 222x480.
    rotation_degrees = static_cast<int>(panel.get_rotation());
    flip_complete = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(flip_complete ? ESP_OK : ESP_ERR_NO_MEM);
    portENTER_CRITICAL(&refresh_lock);
    benchmark_panel = panel.get_panel();
    portEXIT_CRITICAL(&refresh_lock);

    // IDF starts scanning fb0. LVGL must first draw into fb1, then alternate.
    void *framebuffer0{};
    void *framebuffer1{};
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(
        panel.get_panel(), 2, &framebuffer0, &framebuffer1));
    ESP_ERROR_CHECK(framebuffer0 != framebuffer1 &&
        esp_ptr_external_ram(framebuffer0) && esp_ptr_external_ram(framebuffer1)
            ? ESP_OK : ESP_ERR_INVALID_STATE);
    scanout_buffer = static_cast<std::uint8_t *>(framebuffer0);
    render_buffer = static_cast<std::uint8_t *>(framebuffer1);

    esp_lcd_dpi_panel_event_callbacks_t callbacks{};
    callbacks.on_refresh_done = refreshDone;
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_register_event_callbacks(
        panel.get_panel(), &callbacks, nullptr));

    lv_init();
    lv_tick_set_cb(tickMs);
    lv_log_register_print_cb(logLvgl);
    auto *display = lv_display_create(panel.width(), panel.height());
    ESP_ERROR_CHECK(display ? ESP_OK : ESP_ERR_NO_MEM);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB888);
    lv_display_set_flush_cb(display, flushDisplay);

    const auto buffer_bytes = panel.width() * panel.height() * 3;
    ESP_ERROR_CHECK((reinterpret_cast<std::uintptr_t>(framebuffer0) % 128 == 0 &&
                     reinterpret_cast<std::uintptr_t>(framebuffer1) % 128 == 0)
                        ? ESP_OK : ESP_ERR_INVALID_STATE);
    if (rotation_degrees == 0)
    {
        // LVGL synchronizes dirty areas between the native DIRECT buffers.
        lv_display_set_buffers(display, framebuffer1, framebuffer0, buffer_bytes,
                               LV_DISPLAY_RENDER_MODE_DIRECT);
    }
    else
    {
        // Two small tiles in PSRAM; no additional full-screen framebuffer.
        constexpr int tile_rows = 24;
        const auto tile_bytes = panel.width() * tile_rows * 3;
        void *tile0 = heap_caps_aligned_alloc(4, tile_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        void *tile1 = heap_caps_aligned_alloc(4, tile_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        ESP_ERROR_CHECK(tile0 && tile1 ? ESP_OK : ESP_ERR_NO_MEM);
        lv_display_set_buffers(display, tile0, tile1, tile_bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
        ESP_LOGI(TAG, "PARTIAL PSRAM tiles: %p / %p, %d bytes each (%d rows)",
                 tile0, tile1, tile_bytes, tile_rows);
    }
    lv_display_add_event_cb(display, renderReady, LV_EVENT_RENDER_READY, nullptr);

    ESP_LOGI(TAG, "LVGL %d.%d.%d official benchmark: %dx%d RGB888, %s, rotation=%d, SW renderer",
             LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH,
             panel.width(), panel.height(), rotation_degrees ? "PARTIAL" : "DIRECT", rotation_degrees);
    ESP_LOGI(TAG, "LCD-owned PSRAM double buffers: %p / %p, %d bytes each; no third framebuffer",
             framebuffer0, framebuffer1, buffer_bytes);
    ESP_LOGI(TAG, "L2 cache: %d KiB, line=%d bytes; page-flip retirement=DMA buffer confirmation; LVGL heap in PSRAM",
             CONFIG_CACHE_L2_CACHE_SIZE / 1024, CONFIG_CACHE_L2_CACHE_LINE_SIZE);
    ESP_LOGI(TAG, "Internal SRAM: free=%lu, largest=%lu bytes",
             static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
             static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
    ESP_LOGI(TAG, "Refresh period=%d ms; rendered FPS is independent of panel scanout. Summary in about 70 s.",
             LV_DEF_REFR_PERIOD);
    last_report_us = esp_timer_get_time();
    portENTER_CRITICAL(&refresh_lock);
    refresh_count = 0;
    dma_count = 0;
    flip_count = 0;
    portEXIT_CRITICAL(&refresh_lock);
    lv_timer_create(reportFps, 1000, nullptr);
    lv_demo_benchmark();

    // All LVGL work stays in this task. Sleep at least one tick to let idle run.
    while (true)
    {
        const auto delay_ms = std::clamp(lv_timer_handler(), std::uint32_t{1}, std::uint32_t{10});
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
    }
}
