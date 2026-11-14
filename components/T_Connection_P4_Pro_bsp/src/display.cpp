#include <display.hpp>
#include <pins.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <driver/gpio.h>
#include <esp_check.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_ldo_regulator.h>
#include <esp_log.h>
#include <esp_psram.h>
#include <sdkconfig.h>

#include <pdl/drivers/display/st7796/st7796.hpp>

namespace
{
    constexpr char TAG[] = "bsp_display";
    constexpr auto kBacklightPin = static_cast<gpio_num_t>(LCD_BL_IO);

    constexpr std::size_t kBytesPerPixel = bsp::DISPLAY_BITS_PER_PIXEL / 8;
    constexpr std::size_t kFramebufferBytes =
        bsp::DISPLAY_WIDTH * bsp::DISPLAY_HEIGHT * kBytesPerPixel;
    static_assert(bsp::DISPLAY_BITS_PER_PIXEL == 24, "Rotation requires RGB888");

    bool swapsAxes(bsp::DisplayRotation value) noexcept
    {
        return value == bsp::DisplayRotation::deg90 || value == bsp::DisplayRotation::deg270;
    }

    struct DisplayState
    {
        esp_ldo_channel_handle_t phy_ldo{};
        esp_lcd_dsi_bus_handle_t bus{};
        esp_lcd_panel_io_handle_t io{};
        esp_lcd_panel_handle_t panel{};
        bool backlight_configured{};
        bool initialized{};
        bsp::DisplayRotation rotation{bsp::DisplayRotation::deg0};
    };

    DisplayState display;

    esp_err_t initializeDisplay() noexcept
    {
        // The IDF DPI driver allocates its framebuffer in DMA-capable PSRAM.
        ESP_RETURN_ON_FALSE(esp_psram_is_initialized(), ESP_ERR_INVALID_STATE,
                            TAG, "PSRAM is required; enable CONFIG_SPIRAM and CONFIG_SPIRAM_BOOT_INIT");

        // Set the output latch before enabling the output to avoid a startup flash.
        ESP_RETURN_ON_ERROR(gpio_set_level(kBacklightPin, LCD_BL_OFF_LEVEL), TAG, "backlight off");
        gpio_config_t backlight{};
        backlight.pin_bit_mask = std::uint64_t{1} << LCD_BL_IO;
        backlight.mode = GPIO_MODE_OUTPUT;
        ESP_RETURN_ON_ERROR(gpio_config(&backlight), TAG, "configure backlight");
        display.backlight_configured = true;

        esp_ldo_channel_config_t ldo{};
        ldo.chan_id = 3;
        ldo.voltage_mv = 2500;
        ESP_RETURN_ON_ERROR(esp_ldo_acquire_channel(&ldo, &display.phy_ldo), TAG, "DSI PHY power");

        esp_lcd_dsi_bus_config_t bus{};
        bus.bus_id = 0;
        bus.num_data_lanes = 1;
        bus.phy_clk_src = MIPI_DSI_PHY_CLK_SRC_DEFAULT;
        bus.lane_bit_rate_mbps = 480;
        ESP_RETURN_ON_ERROR(esp_lcd_new_dsi_bus(&bus, &display.bus), TAG, "create DSI bus");

        esp_lcd_dbi_io_config_t io{};
        io.virtual_channel = 0;
        io.lcd_cmd_bits = 8;
        io.lcd_param_bits = 8;
        ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_dbi(display.bus, &io, &display.io), TAG, "create DBI IO");

        // Timing from the T-Connection-P4-Pro ST7796 222x480 module profile.
        esp_lcd_dpi_panel_config_t dpi{};
        dpi.virtual_channel = 0;
        dpi.dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT;
        dpi.dpi_clock_freq_mhz = 10;
        dpi.pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB888;
        dpi.num_fbs = CONFIG_T_CONNECTION_P4_LCD_FRAME_BUFFERS;
        dpi.video_timing.h_size = bsp::DISPLAY_WIDTH;
        dpi.video_timing.v_size = bsp::DISPLAY_HEIGHT;
        dpi.video_timing.hsync_pulse_width = 40;
        dpi.video_timing.hsync_back_porch = 50;
        dpi.video_timing.hsync_front_porch = 38;
        dpi.video_timing.vsync_pulse_width = 4;
        dpi.video_timing.vsync_back_porch = 4;
        dpi.video_timing.vsync_front_porch = 8;

        pdl::display::St7796Config panel{};
        panel.dsi_bus = display.bus;
        panel.dpi_config = &dpi;
        panel.init_sequence = pdl::display::st7796TConnection222x480InitSequence();
        panel.reset_gpio = static_cast<gpio_num_t>(LCD_RST_IO);
        panel.color_order = LCD_RGB_ELEMENT_ORDER_BGR;
        panel.bits_per_pixel = bsp::DISPLAY_BITS_PER_PIXEL;
        ESP_RETURN_ON_ERROR(pdl::display::newSt7796Panel(display.io, panel, &display.panel),
                            TAG, "create ST7796 panel");
        ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(display.panel), TAG, "reset ST7796");

#ifdef CONFIG_T_CONNECTION_P4_LCD_READ_ID
        // IDF 5.5.3 has unbounded DSI RX waits. Keep this diagnostic opt-in:
        // a panel without readback must not block normal display/touch startup.
        // Read in command mode, before init starts the continuous DPI video stream.
        // Log actual module bytes; do not assume that DCS ID is the part number.
        std::uint8_t id[3]{};
        ESP_LOGW(TAG, "Reading LCD ID (DCS 0x04); IDF DSI RX has no software timeout");
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_rx_param(display.io, 0x04, id, sizeof(id)),
                            TAG, "read LCD ID");
        ESP_LOGI(TAG, "LCD ID (0x04): %02X %02X %02X", id[0], id[1], id[2]);
        if ((id[0] == 0 && id[1] == 0 && id[2] == 0) ||
            (id[0] == 0xFF && id[1] == 0xFF && id[2] == 0xFF))
        {
            ESP_LOGW(TAG, "LCD ID is all 00/FF; check panel power and DSI readback");
        }
#else
        ESP_LOGI(TAG, "LCD ID read skipped: IDF DSI RX can block without a panel response");
#endif

        // The IDF DPI factory allocates and clears the framebuffer before startup.
        ESP_RETURN_ON_ERROR(esp_lcd_panel_init(display.panel), TAG, "initialize ST7796");
        ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(display.panel, true), TAG, "display on");
        ESP_RETURN_ON_ERROR(gpio_set_level(kBacklightPin, LCD_BL_ON_LEVEL), TAG, "backlight on");
        display.initialized = true;
        display.rotation = bsp::DisplayRotation::deg0;
        ESP_LOGI(TAG, "ST7796 ready: %dx%d, RGB888, 1 DSI lane at 480 Mbps, %d frame buffer(s)",
                 bsp::DISPLAY_WIDTH, bsp::DISPLAY_HEIGHT, CONFIG_T_CONNECTION_P4_LCD_FRAME_BUFFERS);
        return ESP_OK;
    }
} // namespace

namespace bsp
{
    esp_err_t display_init(esp_lcd_panel_handle_t *out_panel) noexcept
    {
        if (out_panel == nullptr)
            return ESP_ERR_INVALID_ARG;
        if (display.initialized)
        {
            *out_panel = display.panel;
            return ESP_OK;
        }
        // A previous failed cleanup must be completed before creating new resources.
        if (display.panel || display.io || display.bus || display.phy_ldo)
            return ESP_ERR_INVALID_STATE;

        const esp_err_t error = initializeDisplay();
        if (error != ESP_OK)
        {
            const esp_err_t cleanup_error = display_deinit();
            if (cleanup_error != ESP_OK)
                ESP_LOGE(TAG, "Display cleanup failed: %s", esp_err_to_name(cleanup_error));
            return error;
        }
        *out_panel = display.panel;
        return ESP_OK;
    }

    esp_lcd_panel_handle_t display_get_panel() noexcept
    {
        return display.initialized ? display.panel : nullptr;
    }

    esp_err_t display_set_rotation(DisplayRotation value) noexcept
    {
        switch (value)
        {
        case DisplayRotation::deg0:
        case DisplayRotation::deg90:
        case DisplayRotation::deg180:
        case DisplayRotation::deg270:
            break;
        default:
            return ESP_ERR_INVALID_ARG;
        }
        if (display_get_panel() == nullptr)
            return ESP_ERR_INVALID_STATE;
        // Native multi-buffer clients use this metadata for dimensions/touch,
        // and implement pixel rotation and safe presentation themselves.
        display.rotation = value;
        return ESP_OK;
    }

    DisplayRotation display_get_rotation() noexcept
    {
        return display_get_panel() ? display.rotation : DisplayRotation::deg0;
    }

    int display_width() noexcept
    {
        return swapsAxes(display_get_rotation()) ? DISPLAY_HEIGHT : DISPLAY_WIDTH;
    }

    int display_height() noexcept
    {
        return swapsAxes(display_get_rotation()) ? DISPLAY_WIDTH : DISPLAY_HEIGHT;
    }

    esp_err_t display_draw_bitmap(int x_start, int y_start, int x_end, int y_end,
                                  const void *color_data) noexcept
    {
        const auto panel = display_get_panel();
        if (panel == nullptr)
            return ESP_ERR_INVALID_STATE;
        // The bitmap/rotation API owns buffer 0 and assumes single-buffer
        // scanout. Native multi-buffer clients manage presentation themselves.
        if (CONFIG_T_CONNECTION_P4_LCD_FRAME_BUFFERS != 1)
            return ESP_ERR_NOT_SUPPORTED;
        if (color_data == nullptr || x_start < 0 || y_start < 0 ||
            x_end <= x_start || y_end <= y_start ||
            x_end > display_width() || y_end > display_height())
            return ESP_ERR_INVALID_ARG;

        void *framebuffer{};
        const esp_err_t error = esp_lcd_dpi_panel_get_frame_buffer(panel, 1, &framebuffer);
        if (error != ESP_OK)
            return error;
        // In-place rotation/copy would overwrite unread source pixels. Check the
        // complete source range, including buffers starting before the framebuffer.
        const auto source_address = reinterpret_cast<std::uintptr_t>(color_data);
        const auto framebuffer_address = reinterpret_cast<std::uintptr_t>(framebuffer);
        const std::size_t source_bytes =
            static_cast<std::size_t>(x_end - x_start) * (y_end - y_start) * kBytesPerPixel;
        const bool overlaps = source_address >= framebuffer_address
            ? source_address - framebuffer_address < kFramebufferBytes
            : framebuffer_address - source_address < source_bytes;
        if (overlaps)
            return ESP_ERR_INVALID_ARG;

        if (display.rotation == DisplayRotation::deg0)
            return esp_lcd_panel_draw_bitmap(panel, x_start, y_start, x_end, y_end, color_data);

        auto *pixels = static_cast<std::uint8_t *>(framebuffer);
        const auto *source = static_cast<const std::uint8_t *>(color_data);
        const int rect_width = x_end - x_start;
        // Logical +X and +Y steps expressed as native pixel offsets. This keeps
        // the angle switch out of the pixel loop and supports partial rectangles.
        int native_x{};
        int native_y{};
        std::ptrdiff_t step_x{};
        std::ptrdiff_t step_y{};
        int flush_y_start{};
        int flush_y_end{};
        switch (display.rotation)
        {
        case DisplayRotation::deg90:
            native_x = DISPLAY_WIDTH - 1 - y_start;
            native_y = x_start;
            step_x = DISPLAY_WIDTH;
            step_y = -1;
            flush_y_start = x_start;
            flush_y_end = x_end;
            break;
        case DisplayRotation::deg180:
            native_x = DISPLAY_WIDTH - 1 - x_start;
            native_y = DISPLAY_HEIGHT - 1 - y_start;
            step_x = -1;
            step_y = -DISPLAY_WIDTH;
            flush_y_start = DISPLAY_HEIGHT - y_end;
            flush_y_end = DISPLAY_HEIGHT - y_start;
            break;
        case DisplayRotation::deg270:
            native_x = y_start;
            native_y = DISPLAY_HEIGHT - 1 - x_start;
            step_x = -DISPLAY_WIDTH;
            step_y = 1;
            flush_y_start = DISPLAY_HEIGHT - x_end;
            flush_y_end = DISPLAY_HEIGHT - x_start;
            break;
        default:
            return ESP_ERR_INVALID_STATE;
        }

        std::ptrdiff_t row_offset = native_y * DISPLAY_WIDTH + native_x;
        for (int y = y_start; y < y_end; ++y)
        {
            std::ptrdiff_t offset = row_offset;
            for (int x = 0; x < rect_width; ++x)
            {
                std::memcpy(pixels + offset * kBytesPerPixel, source, kBytesPerPixel);
                source += kBytesPerPixel;
                offset += step_x;
            }
            row_offset += step_y;
        }
        // IDF recognizes its own framebuffer pointer and only writes back the
        // affected native rows to PSRAM. It does not copy or reinterpret the data.
        return esp_lcd_panel_draw_bitmap(panel, 0, flush_y_start, DISPLAY_WIDTH,
                                         flush_y_end, framebuffer);
    }

    esp_err_t display_native_to_logical(int &x, int &y) noexcept
    {
        if (display_get_panel() == nullptr)
            return ESP_ERR_INVALID_STATE;
        if (x < 0 || y < 0 || x >= DISPLAY_WIDTH || y >= DISPLAY_HEIGHT)
            return ESP_ERR_INVALID_ARG;
        const int native_x = x;
        const int native_y = y;
        switch (display.rotation)
        {
        case DisplayRotation::deg90:
            x = native_y;
            y = DISPLAY_WIDTH - 1 - native_x;
            break;
        case DisplayRotation::deg180:
            x = DISPLAY_WIDTH - 1 - native_x;
            y = DISPLAY_HEIGHT - 1 - native_y;
            break;
        case DisplayRotation::deg270:
            x = DISPLAY_HEIGHT - 1 - native_y;
            y = native_x;
            break;
        default:
            break;
        }
        return ESP_OK;
    }

    esp_err_t display_deinit() noexcept
    {
        if (display.backlight_configured)
            ESP_RETURN_ON_ERROR(gpio_set_level(kBacklightPin, LCD_BL_OFF_LEVEL), TAG, "backlight off");
        display.initialized = false;
        // Preserve remaining handles if teardown fails so it can be retried.
        if (display.panel)
        {
            ESP_RETURN_ON_ERROR(esp_lcd_panel_del(display.panel), TAG, "delete panel");
            display.panel = nullptr;
        }
        if (display.io)
        {
            ESP_RETURN_ON_ERROR(esp_lcd_panel_io_del(display.io), TAG, "delete DBI IO");
            display.io = nullptr;
        }
        if (display.bus)
        {
            ESP_RETURN_ON_ERROR(esp_lcd_del_dsi_bus(display.bus), TAG, "delete DSI bus");
            display.bus = nullptr;
        }
        if (display.phy_ldo)
        {
            ESP_RETURN_ON_ERROR(esp_ldo_release_channel(display.phy_ldo), TAG, "release DSI PHY LDO");
            display.phy_ldo = nullptr;
        }
        return ESP_OK;
    }
} // namespace bsp
