#include "ui/pages/register_page.h"
#include "lvgl_config.h"

#include <cstddef>
#include <cstdint>

#include <device.hpp>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <lvgl.h>

namespace
{
    constexpr char TAG[] = "factory";

    std::uint32_t tick_ms()
    {
        return static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
    }

    void read_touch(lv_indev_t *, lv_indev_data_t *input)
    {
        const auto read_start = esp_timer_get_time();
        static lv_point_t position{};
        static bool pressed{};
        static std::uint32_t last_home_event_ms{};
        static std::uint32_t last_error_ms{};
        bsp::TouchData report{};
        const esp_err_t error = bsp::get_touch().read(report);
        if (error == ESP_OK)
        {
            const auto now = tick_ms();
            bool home_key_pressed = false;
            for (std::size_t i = 0; i < report.key_count && i < report.keys.size(); ++i)
            {
                if (report.keys[i].pressed)
                {
                    home_key_pressed = true;
                    break;
                }
            }
            // CST226SE key reports are kept separate from touch reports by the
            // HYN parser.  Use the key pressed state instead of treating a
            // zero-contact frame as Home: a swipe release can also be empty.
            if (home_key_pressed && (now - last_home_event_ms >= 250))
            {
                Page *current = ui_page_get_current();
                if (current != nullptr && current->id != PAGE_HOME)
                    ui_page_switch_async(PAGE_HOME);
                last_home_event_ms = now;
            }

            pressed = false;
            if (report.has_touch)
            {
                for (std::size_t i = 0; i < report.point_count; ++i)
                {
                    const auto &point = report.points[i];
                    if (!point.pressed)
                        continue;
                    int x = point.x;
                    int y = point.y;
                    if (bsp::get_display().native_to_logical(x, y) == ESP_OK)
                    {
                        position = {x, y};
                        pressed = true;
                        break;
                    }
                }
            }
        }
        else if (error != ESP_OK && error != ESP_ERR_NOT_FINISHED)
        {
            pressed = false;
            const auto now = tick_ms();
            if (now - last_error_ms >= 1000)
            {
                ESP_LOGW(TAG, "Touch read: %s", esp_err_to_name(error));
                last_error_ms = now;
            }
        }
        input->point = position;
        input->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        factory_fps_record_touch(error == ESP_OK,
                                 static_cast<std::uint32_t>(esp_timer_get_time() - read_start));
    }
} // namespace

extern "C" void app_main(void)
{
    auto *lv_display = lvgl_init();
    const esp_err_t touch_error = bsp::get_touch().init();
    if (touch_error == ESP_OK)
    {
        auto *input = lv_indev_create();
        ESP_ERROR_CHECK(input ? ESP_OK : ESP_ERR_NO_MEM);
        lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
        lv_indev_set_display(input, lv_display);
        lv_indev_set_read_cb(input, read_touch);
        lv_indev_set_scroll_limit(input, 8);
        lv_timer_set_period(lv_indev_get_read_timer(input), 10);
    }
    else
    {
        ESP_LOGW(TAG, "Touch unavailable (%s); continuing with display UI", esp_err_to_name(touch_error));
    }

    ESP_ERROR_CHECK(factory_ui_register() == RT_EOK ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(ui_init() == RT_EOK ? ESP_OK : ESP_FAIL);
    ESP_LOGI(TAG, "Factory UI ready: %dx%d, rotation=90, DMA-confirmed page flips",
             bsp::get_display().width(), bsp::get_display().height());
}
