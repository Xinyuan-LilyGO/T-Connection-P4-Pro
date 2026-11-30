#include "lvgl_config.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <device.hpp>
#include <esp_attr.h>
#include <esp_err.h>
#include <esp_heap_caps.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_ops.h>
#include <esp_log.h>
#include <esp_memory_utils.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <lvgl.h>
#include "lvgl_page_manager.h"

namespace
{
    constexpr char kFpsTag[] = "factory_fps";
    // A 132-row Home carousel fits in one tile. LVGL can draw that next tile
    // while the panel is still scanning the previously submitted frame.
    constexpr int kTileRows = 144;
    static_assert(LV_COLOR_DEPTH == 24 && LV_DRAW_BUF_STRIDE_ALIGN == 1,
                  "factory requires tightly packed RGB888 pixels");
    static_assert(LV_USE_STDLIB_MALLOC == LV_STDLIB_CUSTOM,
                  "factory requires the custom PSRAM LVGL allocator");
    static_assert(CONFIG_T_CONNECTION_P4_LCD_FRAME_BUFFERS == 2,
                  "factory page flips require two native framebuffers");

    struct Rect
    {
        int x1{}, y1{}, x2{}, y2{};
        bool empty() const { return x1 >= x2 || y1 >= y2; }
        void include(const Rect &other)
        {
            if (empty())
            {
                *this = other;
                return;
            }
            x1 = std::min(x1, other.x1);
            y1 = std::min(y1, other.y1);
            x2 = std::max(x2, other.x2);
            y2 = std::max(y2, other.y2);
        }
    };

    portMUX_TYPE refresh_lock = portMUX_INITIALIZER_UNLOCKED;
    const void *pending_framebuffer{};
    esp_lcd_panel_handle_t factory_panel{};
    SemaphoreHandle_t flip_complete{};
    std::uint8_t *scanout_buffer{};
    std::uint8_t *render_buffer{};
    int rotation_degrees{};
    Rect dirty_bounds{};
    bool flip_pending{};
    // IRQ counters share refresh_lock; timings are owned by the LVGL task.
    std::uint32_t dma_frames{}, presented_frames{};
    struct FrameStats
    {
        std::uint32_t submitted{}, rendered{}, waits{};
        std::int64_t frame_us{}, max_frame_us{}, wait_us{}, max_wait_us{};
        std::int64_t flush_us{}, rotate_us{}, sync_us{}, submit_us{};
        std::uint32_t touch_reads{}, touch_reports{};
        std::int64_t touch_us{}, max_touch_us{};
    } frame_stats;
    struct FpsReport
    {
        FrameStats stats;
        std::int64_t elapsed_us;
        std::uint32_t scans, presented, touch_interrupts;
        int page;
    };
    QueueHandle_t fps_reports{};
    std::int64_t frame_start_us{}, last_report_us{};
    std::uint32_t last_touch_interrupts{};

    void refresh_event(lv_event_t *event)
    {
        const auto now = esp_timer_get_time();
        if (lv_event_get_code(event) == LV_EVENT_REFR_START)
            frame_start_us = now;
        else if (lv_event_get_code(event) == LV_EVENT_RENDER_READY)
        {
            const auto elapsed = now - frame_start_us;
            ++frame_stats.rendered;
            frame_stats.frame_us += elapsed;
            frame_stats.max_frame_us = std::max(frame_stats.max_frame_us, elapsed);
        }
    }

    void print_fps(const FpsReport &report)
    {
        const auto &stats = report.stats;
        const double seconds = report.elapsed_us / 1000000.0;
        const double frame_divisor = stats.rendered ? 1000.0 * stats.rendered : 1.0;
        ESP_LOGI(kFpsTag,
                 "fps=%.1f submit=%.1f panel=%.1fHz frame_ms=%.2f max=%.2f wait_ms=%.2f max=%.2f "
                 "draw_ms=%.2f rotate_ms=%.2f sync_ms=%.2f submit_ms=%.2f "
                 "poll_hz=%.1f touch_hz=%.1f irq_hz=%.1f read_ms=%.2f max=%.2f page=%d",
                 report.presented / seconds, stats.submitted / seconds, report.scans / seconds,
                 stats.frame_us / frame_divisor, stats.max_frame_us / 1000.0,
                 stats.waits ? stats.wait_us / (1000.0 * stats.waits) : 0.0,
                 stats.max_wait_us / 1000.0,
                 std::max<std::int64_t>(0, stats.frame_us - stats.flush_us) / frame_divisor,
                 stats.rotate_us / frame_divisor, stats.sync_us / frame_divisor,
                 stats.submit_us / frame_divisor,
                 stats.touch_reads / seconds, stats.touch_reports / seconds,
                 report.touch_interrupts / seconds,
                 stats.touch_reads ? stats.touch_us / (1000.0 * stats.touch_reads) : 0.0,
                 stats.max_touch_us / 1000.0, report.page);
    }

    void fps_log_task(void *)
    {
        FpsReport report{};
        while (true)
            if (xQueueReceive(fps_reports, &report, portMAX_DELAY) == pdTRUE)
                print_fps(report);
    }

    void report_fps(lv_timer_t *)
    {
        const auto now = esp_timer_get_time();
        const auto elapsed = now - last_report_us;
        if (elapsed <= 0)
            return;
        portENTER_CRITICAL(&refresh_lock);
        const auto scans = dma_frames;
        const auto presented = presented_frames;
        dma_frames = presented_frames = 0;
        portEXIT_CRITICAL(&refresh_lock);
        const auto stats = frame_stats;
        frame_stats = {};
        last_report_us = now;
        // Never wait for serial output in the task driving touch and drawing.
        // One slot also bounds logging memory if the output is congested.
        const auto *page = ui_page_get_current();
        const auto interrupts = bsp::get_touch().interrupt_count();
        const auto touch_interrupts = interrupts - last_touch_interrupts;
        last_touch_interrupts = interrupts;
        const FpsReport report{stats, elapsed, scans, presented, touch_interrupts,
                               page ? static_cast<int>(page->id) : -1};
        xQueueOverwrite(fps_reports, &report);
    }

    std::uint32_t tick_ms()
    {
        return static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
    }

    bool rotate_rgb888(std::uint8_t *destination, int width, int height, int degrees,
                       Rect logical, const std::uint8_t *source, std::size_t stride,
                       Rect &native)
    {
        const bool swap = degrees == 90 || degrees == 270;
        if (!destination || !source || logical.empty() || logical.x1 < 0 || logical.y1 < 0 ||
            logical.x2 > (swap ? height : width) || logical.y2 > (swap ? width : height) ||
            stride < static_cast<std::size_t>(logical.x2 - logical.x1) * 3)
            return false;
        const auto pitch = static_cast<std::ptrdiff_t>(stride);
        const int tile_width = logical.x2 - logical.x1;
        const int tile_height = logical.y2 - logical.y1;
        std::ptrdiff_t start{}, step_x{}, step_y{};
        switch (degrees)
        {
        case 0:
            native = logical;
            step_x = 3;
            step_y = pitch;
            break;
        case 90:
            native = {width - logical.y2, logical.x1, width - logical.y1, logical.x2};
            start = (tile_height - 1) * pitch;
            step_x = -pitch;
            step_y = 3;
            break;
        case 180:
            native = {width - logical.x2, height - logical.y2,
                      width - logical.x1, height - logical.y1};
            start = (tile_height - 1) * pitch + (tile_width - 1) * 3;
            step_x = -3;
            step_y = -pitch;
            break;
        case 270:
            native = {logical.y1, height - logical.x2, logical.y2, height - logical.x1};
            start = (tile_width - 1) * 3;
            step_x = pitch;
            step_y = -3;
            break;
        default:
            return false;
        }
        for (int y = native.y1; y < native.y2; ++y)
        {
            auto *out = destination + (static_cast<std::size_t>(y) * width + native.x1) * 3;
            auto offset = start;
            for (int x = native.x1; x < native.x2; ++x)
            {
                std::memcpy(out, source + offset, 3);
                out += 3;
                offset += step_x;
            }
            start += step_y;
        }
        return true;
    }

    void synchronize_rgb888(std::uint8_t *destination, const std::uint8_t *source,
                            int width, Rect dirty)
    {
        for (int y = dirty.y1; y < dirty.y2; ++y)
        {
            const auto offset = (static_cast<std::size_t>(y) * width + dirty.x1) * 3;
            std::memcpy(destination + offset, source + offset, (dirty.x2 - dirty.x1) * 3);
        }
    }

    void present_buffer(std::uint8_t *pixels)
    {
        ESP_ERROR_CHECK(!flip_pending && pixels == render_buffer && pixels != scanout_buffer
                            ? ESP_OK
                            : ESP_ERR_INVALID_STATE);
        portENTER_CRITICAL(&refresh_lock);
        pending_framebuffer = pixels;
        portEXIT_CRITICAL(&refresh_lock);
        const auto submit_start = esp_timer_get_time();
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(factory_panel, 0, 0,
                                                  bsp::DISPLAY_WIDTH, bsp::DISPLAY_HEIGHT, pixels));
        frame_stats.submit_us += esp_timer_get_time() - submit_start;
        flip_pending = true;
        ++frame_stats.submitted;
    }

    void finish_pending_flip()
    {
        if (!flip_pending)
            return;
        // Delay this fence until the next flush, after LVGL has processed
        // input and drawn into its independent tile buffer. Never rotate into
        // or synchronize the old scanout buffer before DMA retires it.
        const auto wait_start = esp_timer_get_time();
        ESP_ERROR_CHECK(xSemaphoreTake(flip_complete, pdMS_TO_TICKS(250)) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT);
        const auto waited = esp_timer_get_time() - wait_start;
        ++frame_stats.waits;
        frame_stats.wait_us += waited;
        frame_stats.max_wait_us = std::max(frame_stats.max_wait_us, waited);
        std::swap(render_buffer, scanout_buffer);
        const auto sync_start = esp_timer_get_time();
        synchronize_rgb888(render_buffer, scanout_buffer, bsp::DISPLAY_WIDTH, dirty_bounds);
        frame_stats.sync_us += esp_timer_get_time() - sync_start;
        dirty_bounds = {};
        flip_pending = false;
    }

    void flush_display(lv_display_t *display, const lv_area_t *area, std::uint8_t *pixels)
    {
        const auto flush_start = esp_timer_get_time();
        finish_pending_flip();
        const auto *active = lv_display_get_buf_active(display);
        Rect native;
        const auto rotate_start = esp_timer_get_time();
        ESP_ERROR_CHECK(rotate_rgb888(render_buffer, bsp::DISPLAY_WIDTH, bsp::DISPLAY_HEIGHT,
                                      rotation_degrees, {area->x1, area->y1, area->x2 + 1, area->y2 + 1}, pixels,
                                      active->header.stride, native)
                            ? ESP_OK
                            : ESP_ERR_INVALID_ARG);
        frame_stats.rotate_us += esp_timer_get_time() - rotate_start;
        dirty_bounds.include(native);
        if (lv_display_flush_is_last(display))
        {
            present_buffer(render_buffer);
        }
        // pixels belongs to LVGL's tile, not the DMA framebuffer. Rotation is
        // complete, so it is safe to release the tile before the flip retires.
        lv_display_flush_ready(display);
        frame_stats.flush_us += esp_timer_get_time() - flush_start;
    }
} // namespace

extern "C" void factory_fps_record_touch(bool updated, std::uint32_t elapsed_us)
{
    ++frame_stats.touch_reads;
    if (updated)
        ++frame_stats.touch_reports;
    frame_stats.touch_us += elapsed_us;
    frame_stats.max_touch_us = std::max(frame_stats.max_touch_us, static_cast<std::int64_t>(elapsed_us));
}

extern "C" bool IRAM_ATTR factory_dma_buffer_started(
    esp_lcd_panel_handle_t panel, const void *framebuffer)
{
    bool retired = false;
    portENTER_CRITICAL_ISR(&refresh_lock);
    if (panel == factory_panel)
    {
        ++dma_frames;
        if (pending_framebuffer == framebuffer)
        {
            pending_framebuffer = nullptr;
            ++presented_frames;
            retired = true;
        }
    }
    portEXIT_CRITICAL_ISR(&refresh_lock);
    BaseType_t task_woken = pdFALSE;
    if (retired)
        xSemaphoreGiveFromISR(flip_complete, &task_woken);
    return task_woken == pdTRUE;
}

extern "C" void *lv_malloc_core(size_t bytes)
{
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
extern "C" void *lv_realloc_core(void *ptr, size_t bytes)
{
    return heap_caps_realloc(ptr, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
extern "C" void lv_free_core(void *ptr) { heap_caps_free(ptr); }
extern "C" void lv_mem_init(void) {}
extern "C" void lv_mem_deinit(void) {}
extern "C" lv_mem_pool_t lv_mem_add_pool(void *, size_t) { return nullptr; }
extern "C" void lv_mem_remove_pool(lv_mem_pool_t) {}
extern "C" void lv_mem_monitor_core(lv_mem_monitor_t *monitor)
{
    multi_heap_info_t info{};
    heap_caps_get_info(&info, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    monitor->total_size = info.total_free_bytes + info.total_allocated_bytes;
    monitor->free_cnt = info.free_blocks;
    monitor->free_size = info.total_free_bytes;
    monitor->free_biggest_size = info.largest_free_block;
    monitor->used_cnt = info.allocated_blocks;
    if (monitor->total_size)
        monitor->used_pct = info.total_allocated_bytes * 100 / monitor->total_size;
    if (info.total_free_bytes)
        monitor->frag_pct = 100 - info.largest_free_block * 100 / info.total_free_bytes;
}

extern "C" lv_result_t lv_mem_test_core(void)
{
    return heap_caps_check_integrity(MALLOC_CAP_SPIRAM, true) ? LV_RESULT_OK : LV_RESULT_INVALID;
}

extern "C" lv_display_t *lvgl_init(void)
{
    auto &display = bsp::get_display();
    ESP_ERROR_CHECK(display.init());
    ESP_ERROR_CHECK(display.set_rotation(bsp::DisplayRotation::deg90));
    rotation_degrees = static_cast<int>(display.get_rotation());
    flip_complete = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(flip_complete ? ESP_OK : ESP_ERR_NO_MEM);
    factory_panel = display.get_panel();
    void *framebuffer0{};
    void *framebuffer1{};
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(factory_panel, 2, &framebuffer0, &framebuffer1));
    ESP_ERROR_CHECK(framebuffer0 != framebuffer1 && esp_ptr_external_ram(framebuffer0) &&
                            esp_ptr_external_ram(framebuffer1)
                        ? ESP_OK
                        : ESP_ERR_INVALID_STATE);
    scanout_buffer = static_cast<std::uint8_t *>(framebuffer0);
    render_buffer = static_cast<std::uint8_t *>(framebuffer1);
    lv_init();
    lv_tick_set_cb(tick_ms);
    auto *lv_display = lv_display_create(display.width(), display.height());
    ESP_ERROR_CHECK(lv_display ? ESP_OK : ESP_ERR_NO_MEM);
    lv_display_set_color_format(lv_display, LV_COLOR_FORMAT_RGB888);
    lv_display_set_flush_cb(lv_display, flush_display);
    const auto tile_bytes = display.width() * kTileRows * 3;
    void *tile0 = heap_caps_aligned_alloc(4, tile_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    void *tile1 = heap_caps_aligned_alloc(4, tile_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(tile0 && tile1 ? ESP_OK : ESP_ERR_NO_MEM);
    lv_display_set_buffers(lv_display, tile0, tile1, tile_bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_add_event_cb(lv_display, refresh_event, LV_EVENT_REFR_START, nullptr);
    lv_display_add_event_cb(lv_display, refresh_event, LV_EVENT_RENDER_READY, nullptr);
    fps_reports = xQueueCreate(1, sizeof(FpsReport));
    // ESP_ERROR_CHECK(fps_reports ? ESP_OK : ESP_ERR_NO_MEM);
    // ESP_ERROR_CHECK(xTaskCreate(fps_log_task, "factory_fps", 3072, nullptr, 1, nullptr) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    // last_report_us = esp_timer_get_time();
    // ESP_ERROR_CHECK(lv_timer_create(report_fps, 1000, nullptr) ? ESP_OK : ESP_ERR_NO_MEM);
    return lv_display;
}
