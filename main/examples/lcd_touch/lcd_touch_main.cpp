#include <device.hpp>
#include <pins.hpp>

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <array>

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <esp_check.h>
#include <esp_err.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_ops.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace
{
    constexpr char TAG[] = "lcd_touch";
    // Change to deg90/deg180/deg270 to verify BSP rotation on the module.
    constexpr auto kRotation = bsp::DisplayRotation::deg90;
    constexpr std::uint32_t kColors[]{
        0xFF0000, // Red.
        0x00FF00, // Green.
        0x0000FF, // Blue.
        0xFFFFFF, // White.
        0x000000, // Black.
    };
    constexpr int kColorCount = sizeof(kColors) / sizeof(kColors[0]);
    static_assert(bsp::DISPLAY_BITS_PER_PIXEL == 24, "Color bars require RGB888");

    esp_err_t scanTouchI2c() noexcept
    {
        constexpr auto sda = static_cast<gpio_num_t>(TOUCH_I2C_SDA_PIN);
        constexpr auto scl = static_cast<gpio_num_t>(TOUCH_I2C_SCL_PIN);
        constexpr auto reset = static_cast<gpio_num_t>(TOUCH_RST_PIN);
        constexpr auto interrupt = static_cast<gpio_num_t>(TOUCH_INT_PIN);
        constexpr auto touch_address = pdl::touch::HynChip::defaultI2cAddress(
            pdl::touch::HynChipSeries::cst226se);

        // Wake the controller before probing, without initializing its protocol.
        ESP_RETURN_ON_ERROR(gpio_set_level(reset, 0), TAG, "assert touch reset for scan");
        gpio_config_t reset_config{};
        reset_config.pin_bit_mask = std::uint64_t{1} << TOUCH_RST_PIN;
        reset_config.mode = GPIO_MODE_INPUT_OUTPUT;
        ESP_RETURN_ON_ERROR(gpio_config(&reset_config), TAG, "configure touch reset for scan");
        vTaskDelay(pdMS_TO_TICKS(50) + 1);
        ESP_RETURN_ON_ERROR(gpio_set_level(reset, 1), TAG, "release touch reset for scan");
        vTaskDelay(pdMS_TO_TICKS(100) + 1);

        // This temporary bus is released before touch.init() creates its bus.
        i2c_master_bus_config_t config{};
        config.i2c_port = I2C_NUM_0;
        config.sda_io_num = sda;
        config.scl_io_num = scl;
        config.clk_source = I2C_CLK_SRC_DEFAULT;
        config.glitch_ignore_cnt = 7;
        config.flags.enable_internal_pullup = true;
        i2c_master_bus_handle_t bus{};
        ESP_RETURN_ON_ERROR(i2c_new_master_bus(&config, &bus), TAG, "create scan I2C bus");

        ESP_LOGI(TAG, "I2C scan: I2C0 SDA=%d SCL=%d, 7-bit addresses 0x08-0x77 (100 kHz)",
                 TOUCH_I2C_SDA_PIN, TOUCH_I2C_SCL_PIN);
        ESP_LOGI(TAG, "I2C scan pin levels: SDA=%d SCL=%d RST=%d INT=%d",
                 gpio_get_level(sda), gpio_get_level(scl),
                 gpio_get_level(reset), gpio_get_level(interrupt));
        unsigned found{};
        bool touch_found{};
        esp_err_t scan_error = ESP_OK;
        for (std::uint16_t address = 0x08; address <= 0x77; ++address)
        {
            const esp_err_t error = i2c_master_probe(bus, address, 50);
            if (error == ESP_OK)
            {
                ++found;
                touch_found |= address == touch_address;
                ESP_LOGI(TAG, "I2C scan: ACK at 0x%02X%s", static_cast<unsigned>(address),
                         address == touch_address ? " (expected CST226SE address)" : "");
            }
            else if (error != ESP_ERR_NOT_FOUND)
            {
                ESP_LOGE(TAG, "I2C scan aborted at 0x%02X: %s; SDA=%d SCL=%d INT=%d; remaining addresses not tested",
                         static_cast<unsigned>(address), esp_err_to_name(error),
                         gpio_get_level(sda), gpio_get_level(scl), gpio_get_level(interrupt));
                scan_error = error;
                break;
            }
            // Let idle tasks run even if a device stretches the clock repeatedly.
            vTaskDelay(1);
        }
        if (scan_error == ESP_OK)
        {
            ESP_LOGI(TAG, "I2C scan complete: %u device(s) ACK; touch 0x%02X %s", found,
                     static_cast<unsigned>(touch_address), touch_found ? "ACK" : "NACK");
            if (!touch_found)
                scan_error = ESP_ERR_NOT_FOUND;
        }
        const esp_err_t cleanup_error = i2c_del_master_bus(bus);
        if (cleanup_error != ESP_OK)
        {
            ESP_LOGE(TAG, "Delete scan I2C bus failed: %s", esp_err_to_name(cleanup_error));
            return cleanup_error;
        }
        return scan_error;
    }
} // namespace

extern "C" void app_main(void)
{
    auto &device = bsp::get_device();
    auto &display = device.display();
    auto &touch = device.touch();
    // Initialize only this example's devices; display.init() also prepares GPIOs.
    ESP_ERROR_CHECK(display.init());
    ESP_ERROR_CHECK(display.set_rotation(kRotation));
    const esp_lcd_panel_handle_t panel = display.get_panel();
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_set_pattern(panel, MIPI_DSI_PATTERN_NONE));

    // A small packed tile lets BSP rotate into its native DPI framebuffer.
    // Source data must not alias that framebuffer during rotation.
    constexpr int kTileRows = 16;
    static std::array<std::uint8_t, bsp::DISPLAY_HEIGHT * kTileRows * 3> pixels;
    const int width = display.width();
    const int height = display.height();
    for (int top = 0; top < height; top += kTileRows)
    {
        const int bottom = std::min(top + kTileRows, height);
        for (int y = top; y < bottom; ++y)
        {
            const auto color = kColors[y * kColorCount / height];
            for (int x = 0; x < width; ++x)
            {
                const std::size_t offset =
                    (static_cast<std::size_t>(y - top) * width + x) * 3;
                // ESP-IDF RGB888 stores 0xRRGGBB in little-endian B, G, R order.
                pixels[offset] = static_cast<std::uint8_t>(color);
                pixels[offset + 1] = static_cast<std::uint8_t>(color >> 8);
                pixels[offset + 2] = static_cast<std::uint8_t>(color >> 16);
            }
        }
        ESP_ERROR_CHECK(display.draw_bitmap(0, top, width, bottom, pixels.data()));
    }
    ESP_LOGI(TAG, "Color bars ready: %dx%d, rotation=%d clockwise, red/green/blue/white/black in logical +Y",
             width, height, static_cast<int>(display.get_rotation()));

    const esp_err_t scan_error = scanTouchI2c();
    if (scan_error != ESP_OK)
    {
        ESP_LOGE(TAG, "I2C scan did not confirm the touch device: %s; skipping touch initialization, color bars remain displayed",
                 esp_err_to_name(scan_error));
        return;
    }

    const esp_err_t touch_error = touch.init();
    if (touch_error != ESP_OK)
    {
        ESP_LOGE(TAG, "Touch initialization failed: %s; color bars remain displayed. Check I2C scan logs above.",
                 esp_err_to_name(touch_error));
        return;
    }
    ESP_LOGI(TAG, "Touch ready: logical coordinates %dx%d, rotation=%d clockwise; physical bottom-center Home button events",
             display.width(), display.height(), static_cast<int>(display.get_rotation()));

    constexpr TickType_t poll_ticks = pdMS_TO_TICKS(10) > 0 ? pdMS_TO_TICKS(10) : 1;
    TickType_t last_error_log{};
    bool error_logged{};
    bool screen_touch_active{};
    while (true)
    {
        bsp::TouchData data{};
        const esp_err_t error = touch.read(data);
        if (error == ESP_OK && data.has_touch)
        {
            // On this panel the bottom-center Home area reports an empty
            // frame. An empty frame following screen contacts is their release.
            // No coordinates or key press/release state are available here.
            const bool home_event = data.finger_count == 0 && data.point_count == 0 &&
                                    data.key_count == 0 && !screen_touch_active;
            if (home_event)
            {
                ESP_LOGI(TAG, "Home button (bottom center): triggered");
            }
            else
            {
                ESP_LOGI(TAG, "Touch: fingers=%u records=%u",
                         static_cast<unsigned>(data.finger_count),
                         static_cast<unsigned>(data.point_count));
                for (std::size_t i = 0; i < data.point_count; ++i)
                {
                    const auto &point = data.points[i];
                    // This module reports native 222x480 pixel coordinates.
                    // Keep raw reports intact and rotate only the logged copy.
                    int x = point.x;
                    int y = point.y;
                    const esp_err_t coordinate_error = display.native_to_logical(x, y);
                    if (coordinate_error != ESP_OK)
                    {
                        ESP_LOGW(TAG, "Touch id=%u %s raw_x=%u raw_y=%u: coordinate conversion failed: %s",
                                 static_cast<unsigned>(point.track_id), point.pressed ? "DOWN/MOVE" : "UP",
                                 static_cast<unsigned>(point.x), static_cast<unsigned>(point.y),
                                 esp_err_to_name(coordinate_error));
                        continue;
                    }
                    ESP_LOGI(TAG, "Touch id=%u %s x=%d y=%d strength=%u",
                             static_cast<unsigned>(point.track_id), point.pressed ? "DOWN/MOVE" : "UP",
                             x, y,
                             static_cast<unsigned>(point.strength));
                }
                if (data.finger_count == 0)
                    ESP_LOGI(TAG, "Touch released: no active contacts");
            }
            screen_touch_active = data.finger_count != 0;
        }
        else if (error != ESP_OK && error != ESP_ERR_NOT_FINISHED)
        {
            // Avoid flooding the serial port if INT stays low during a bus fault.
            const TickType_t now = xTaskGetTickCount();
            if (!error_logged || now - last_error_log >= pdMS_TO_TICKS(1000))
            {
                ESP_LOGW(TAG, "Touch read failed: %s", esp_err_to_name(error));
                last_error_log = now;
                error_logged = true;
            }
        }
        vTaskDelay(poll_ticks);
    }
}
