#include <Arduino.h>
#include <esp_display_panel.hpp>
#include "hyn_core.h"
#include "config.h"
#include <lvgl.h>

#define EXAMPLE_LCD_ENABLE_DSI_PATTERN_TEST (0)

using namespace esp_panel::drivers;
BusDSI *bus = new BusDSI(
    LCD_DSI_LANE_NUM, LCD_DSI_LANE_RATE_MBPS,
    LCD_DPI_CLK_MHZ, LCD_COLOR_BITS, LCD_WIDTH, LCD_HEIGHT,
    LCD_DPI_TIMINGS_HPW, LCD_DPI_TIMINGS_HBP, LCD_DPI_TIMINGS_HFP,
    LCD_DPI_TIMINGS_VPW, LCD_DPI_TIMINGS_VBP, LCD_DPI_TIMINGS_VFP,
    LCD_DSI_PHY_LDO_ID);

LCD_ST7796 *lcd = new LCD_ST7796(bus, LCD_WIDTH, LCD_HEIGHT, LCD_COLOR_BITS, LCD_RST_IO);
void lvgl_init();
void lcd_init();
lv_obj_t *scr;

void setup()
{
    Serial.begin(115200);
    lcd_init();
    
#if EXAMPLE_LCD_ENABLE_DSI_PATTERN_TEST
    Serial.println("Show MIPI-DSI color bar patterns");
    lcd->DSI_ColorBarPatternTest(LCD::DSI_ColorBarPattern::BAR_HORIZONTAL);
    delay(1000);
    lcd->DSI_ColorBarPatternTest(LCD::DSI_ColorBarPattern::BAR_VERTICAL);
    delay(1000);
    lcd->DSI_ColorBarPatternTest(LCD::DSI_ColorBarPattern::BER_VERTICAL);
    delay(1000);
    lcd->DSI_ColorBarPatternTest(LCD::DSI_ColorBarPattern::NONE);
    delay(1000);
    lcd->colorBarTest();
    delay(1000);
#endif
    lvgl_init();

    scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x00FF00), 0);

    lv_obj_t *button = lv_button_create(scr);
    lv_obj_set_size(button, 100, 50);
    lv_obj_align(button, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, "button");
    lv_obj_center(label);

    lv_obj_t *button1 = lv_button_create(scr);
    lv_obj_set_size(button1, 100, 50);
    lv_obj_align(button1, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_t *label1 = lv_label_create(button1);
    lv_label_set_text(label1, "button1");
    lv_obj_center(label1);
}

void loop()
{
    lv_timer_handler(); /* let the GUI do its work */
    delay(5);
}

void lcd_init()
{
    // 初始化背光
    if (LCD_BL_IO >= 0)
    {
        Serial.println("Initializing backlight");
        BacklightPWM_LEDC *backlight = new BacklightPWM_LEDC(LCD_BL_IO, LCD_BL_ON_LEVEL);
        backlight->begin();
        backlight->on();
    }

#if LVGL_PORT_AVOID_TEARING_MODE != 0
    Serial.println("Configuring frame buffers for anti-tearing");
    lcd->configFrameBufferNumber(LVGL_PORT_DISP_BUFFER_NUM);
#endif

    assert(lcd->begin());
    lcd->setDisplayOnOff(true);

    touch_init(TOUCH_I2C_SDA_PIN, TOUCH_I2C_SCL_PIN, TOUCH_RST_PIN, TOUCH_INT_PIN);
}

/*use Arduinos millis() as tick source*/
static uint32_t my_tick(void)
{
    return millis();
}

void display_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    int offsetx1 = area->x1;
    int offsetx2 = area->x2 - area->x1;
    int offsety1 = area->y1;
    int offsety2 = area->y2 - area->y1;

    // pass the draw buffer to the driver
    // Serial.printf("flush %d %d %d %d\n", offsetx1, offsety1, offsetx2, offsety2);
    lcd->drawBitmap(offsetx1, offsety1, offsetx2 + 1, offsety2 + 1, px_map);
    lv_display_flush_ready(disp);
}

void touch_read_cb(lv_indev_t *indev_drv, lv_indev_data_t *data)
{
    struct hyn_ts_data touch_data;
    touch_get_data(&touch_data);

    if (touch_data.rp_buf.pos_info[0].event == 0)
    {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }
    else
    {
        data->point.x = touch_data.rp_buf.pos_info[0].pos_x;
        data->point.y = touch_data.rp_buf.pos_info[0].pos_y;
        data->state = LV_INDEV_STATE_PRESSED;
        Serial.printf("touch %d %d %d\n", data->point.x, data->point.y, data->state);
    }
}

void lvgl_init()
{
    lv_init();
    lv_tick_set_cb(my_tick);

    lv_disp_rotation_t rotation = LV_DISPLAY_ROTATION_0;
    lv_display_t *display = lv_display_create(LCD_WIDTH, LCD_HEIGHT);
    lv_display_set_rotation(display, rotation);

    lv_display_set_user_data(display, lcd);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB888);

    size_t draw_buffer_sz = LCD_WIDTH * LCD_HEIGHT * sizeof(lv_color_t);
    void *buf1 = heap_caps_malloc(draw_buffer_sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT | MALLOC_CAP_DMA);
    assert(buf1);
    void *buf2 = heap_caps_malloc(draw_buffer_sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT | MALLOC_CAP_DMA);
    assert(buf2);

    lv_display_set_buffers(display, buf1, buf2, draw_buffer_sz, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, display_flush_cb);

    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, touch_read_cb);
}
