// include the library
#include <RadioLib.h>
#include "config.h"
#include "SPI.h"
#include <esp_display_panel.hpp>
#include "hyn_core.h"
#include <lvgl.h>
#include "ui.h"

using namespace esp_panel::drivers;
BusDSI *bus = new BusDSI(
    LCD_DSI_LANE_NUM, LCD_DSI_LANE_RATE_MBPS,
    LCD_DPI_CLK_MHZ, LCD_COLOR_BITS, LCD_WIDTH, LCD_HEIGHT,
    LCD_DPI_TIMINGS_HPW, LCD_DPI_TIMINGS_HBP, LCD_DPI_TIMINGS_HFP,
    LCD_DPI_TIMINGS_VPW, LCD_DPI_TIMINGS_VBP, LCD_DPI_TIMINGS_VFP,
    LCD_DSI_PHY_LDO_ID);
LCD_ST7796 *lcd = new LCD_ST7796(bus, LCD_WIDTH, LCD_HEIGHT, LCD_COLOR_BITS, LCD_RST_IO);
SPIClass lora_spi;
SX1276 radio = new Module(LORA_SX1276_CS_PIN, LORA_SX1276_INT_PIN, LORA_SX1276_RST_PIN, LORA_SX1276_BUSY_PIN, lora_spi);

void lvgl_init();
int transmissionState = RADIOLIB_ERR_NONE;
volatile bool transmittedFlag = true;
volatile bool receivedFlag = true;

int count = 0;
lv_obj_t *lora_meg_label;
Page page;
uint8_t lora_state = EVENT_NONE;

void setup()
{
    Serial.begin(115200);
    lora_spi.begin(LORA_SX1276_SCLK_PIN, LORA_SX1276_MISO_PIN, LORA_SX1276_MOSI_PIN);

    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, HIGH);

    // 初始化背光
    if (LCD_BL_IO >= 0)
    {
        Serial.println("Initializing backlight");
        BacklightPWM_LEDC *backlight = new BacklightPWM_LEDC(LCD_BL_IO, LCD_BL_ON_LEVEL);
        backlight->begin();
        backlight->on();
    }

    assert(lcd->begin());
    lcd->setDisplayOnOff(true);

    touch_init(TOUCH_I2C_SDA_PIN, TOUCH_I2C_SCL_PIN, TOUCH_RST_PIN, TOUCH_INT_PIN);

    lvgl_init();

    Serial.print(F("[SX1276] Initializing ... "));
    int state = radio.begin();
    if (state == RADIOLIB_ERR_NONE)
    {
        Serial.println(F("success!"));
        radio.setFrequency(868.0);
        radio.setBandwidth(125.0);
        radio.setSpreadingFactor(7);
        radio.setCodingRate(5);
        radio.setOutputPower(20);
    }
    else
    {
        Serial.print(F("failed, code "));
        Serial.println(state);
        while (true)
        {
            delay(10);
        }
    }
    lora_page_on_create();

    Serial.print(F("[SX1276] Sending first packet ... "));
    radio.setPacketSentAction(trans_setFlag);
    transmissionState = radio.startTransmit("Hello World!");
}

void loop()
{
    static uint32_t last_time = 0;
    if (millis() - last_time > 1000)
    {
        last_time = millis();
        static uint8_t count = 0;
        if (lora_state == EVENT_LORA_TX)
        {
            if (transmittedFlag)
            {
                transmittedFlag = false;
                String str = "T-Connection-P4-Pro Lora SX1276 Sent #" + String(count++);
                transmissionState = radio.startTransmit(str);

                if (transmissionState == RADIOLIB_ERR_NONE)
                {
                    Serial.println(F("transmission finished!"));
                    lv_label_set_text(lora_meg_label, str.c_str());
                }
                else
                {
                    Serial.print(F("failed, code "));
                    Serial.println(transmissionState);
                    lv_label_set_text(lora_meg_label, "Sent failed!");
                }
                radio.finishTransmit();
            }
        }
        else if (lora_state == EVENT_LORA_RX)
        {
            if (receivedFlag)
            {
                receivedFlag = false;
                String str;
                int state = radio.readData(str);
                if (state == RADIOLIB_ERR_NONE)
                {
                    // packet was successfully received
                    Serial.println(F("[SX1278] Received packet!"));

                    Serial.print(F("[SX1278] RSSI:\t\t"));
                    float rssi = radio.getRSSI();
                    Serial.print(rssi);
                    Serial.println(F(" dBm"));

                    // print SNR (Signal-to-Noise Ratio)
                    Serial.print(F("[SX1278] SNR:\t\t"));
                    float snr = radio.getSNR();
                    Serial.print(snr);
                    Serial.println(F(" dB"));

                    // print data of the packet
                    Serial.print(F("[SX1278] Data:\t\t"));
                    Serial.println(str);

                    // print frequency error
                    Serial.print(F("[SX1278] Frequency error:\t"));
                    Serial.print(radio.getFrequencyError());
                    Serial.println(F(" Hz"));

                    lv_label_set_text_fmt(lora_meg_label, "rssi:%.1f snr:%.1f\n data:%s", rssi, snr, str.c_str());
                }
                else if (state == RADIOLIB_ERR_CRC_MISMATCH)
                {
                    // packet was received, but is malformed
                    Serial.println(F("[SX1278] CRC error!"));
                }
                else
                {
                    // some other error occurred
                    Serial.print(F("[SX1278] Failed, code "));
                    Serial.println(state);
                }
            }
        }
    }

    lv_timer_handler(); /* let the GUI do its work */
    delay(5);
}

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

ICACHE_RAM_ATTR void trans_setFlag(void)
{
    transmittedFlag = true;
}

ICACHE_RAM_ATTR void receiver_setFlag(void)
{
    receivedFlag = true;
}

static void lora_page_on_create(void)
{
    static lv_style_t screen_style;
    lv_style_init(&screen_style);
    lv_style_set_size(&screen_style, 222, 480);
    lv_style_set_border_width(&screen_style, 0);
    lv_style_set_pad_all(&screen_style, 0);
    lv_style_set_opa(&screen_style, LV_OPA_COVER);
    lv_style_set_bg_color(&screen_style, lv_color_black());
    lv_style_set_text_color(&screen_style, lv_color_white());
    lv_style_set_text_font(&screen_style, &lv_font_montserrat_18);

    page.root = lv_obj_create(lv_screen_active());
    lv_obj_add_style(page.root, &screen_style, 0);
    lv_obj_set_style_pad_all(page.root, 10, 0);
    lv_obj_set_style_bg_color(page.root, lv_color_hex(0x1a1a1a), 0);

    static const char *lora_config_info[5] =
        {
            [0] = "Freq : 433 Mhz\nFreq : 868 Mhz\nFreq : 915 Mhz",
            [1] = "BW : 125 Khz\nBW : 250 Khz\nBW : 500 Khz",
            [2] = "SF : 5\nSF : 6\nSF : 7\nSF : 8\nSF : 9\nSF : 10\nSF : 11\nSF : 12",
            [3] = "CR : 4\nCR : 5\nCR : 6\nCR : 65\nCR : 7\nCR : 8",
            [4] = "Power : +20 dBm\nPower : +15 dBm\nPower : +10 dBm\nPower : +5 dBm\nPower : 0 dBm\nPower : -5 dBm\nPower : -9 dBm\n",
        };

    Serial.println("lora_page_on_create\n");
    lv_obj_t *title_label = lv_label_create(page.root);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 5);
    lv_label_set_text(title_label, "LORA");
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(title_label, INDIGO_BLUE, 0);

    lv_obj_t *lora_info_cont = lv_obj_create(page.root);
    lv_obj_set_size(lora_info_cont, 200, 360);
    lv_obj_align(lora_info_cont, LV_ALIGN_TOP_MID, 0, 45);
    lv_obj_set_style_bg_color(lora_info_cont, WIHTE, 0);
    lv_obj_set_style_radius(lora_info_cont, 20, 0);
    lv_obj_set_style_bg_opa(lora_info_cont, LV_OPA_20, 0);
    lv_obj_set_style_border_width(lora_info_cont, 0, 0);
    lv_obj_set_style_pad_all(lora_info_cont, 0, 0);
    lv_obj_set_style_shadow_width(lora_info_cont, 0, 0);

    for (uint8_t i = 0; i < 5; i++)
    {
        lv_obj_t *lora_dropdown = lv_dropdown_create(lora_info_cont);
        lv_obj_set_size(lora_dropdown, 180, 30);
        lv_obj_align(lora_dropdown, LV_ALIGN_TOP_MID, 0, i * 50 + 20);
        lv_dropdown_set_options(lora_dropdown, lora_config_info[i]);
        lv_obj_set_style_text_font(lora_dropdown, &lv_font_montserrat_14, 0);
        lv_obj_add_event_cb(lora_dropdown, dropdown_event_cb, LV_EVENT_VALUE_CHANGED, (void *)EVENT_LORA_FREQ + i);
        if (i == 0)
        {
            lv_dropdown_set_selected(lora_dropdown, 1);
        }
        else if (i == 2)
        {
            lv_dropdown_set_selected(lora_dropdown, 2);
        }
        else if (i == 3)
        {
            lv_dropdown_set_selected(lora_dropdown, 1);
        }
    }

    lora_meg_label = lv_label_create(lora_info_cont);
    lv_obj_set_size(lora_meg_label, 180, 80);
    lv_obj_align(lora_meg_label, LV_ALIGN_BOTTOM_MID, 0, -20);
    lv_label_set_text(lora_meg_label, "Message");
    lv_obj_set_style_pad_all(lora_meg_label, 5, 0);
    lv_obj_set_style_text_font(lora_meg_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(lora_meg_label, lv_color_white(), 0);
    lv_obj_set_style_text_align(lora_meg_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_border_width(lora_meg_label, 2, 0);
    lv_obj_set_style_border_color(lora_meg_label, lv_color_hex(0x00FF0F), 0);
    lv_obj_set_style_radius(lora_meg_label, 20, 0);

    lv_obj_t *lora_tx_button = lv_button_create(page.root);
    lv_obj_set_size(lora_tx_button, 80, 40);
    lv_obj_align(lora_tx_button, LV_ALIGN_BOTTOM_LEFT, 20, -10);
    lv_obj_set_style_bg_color(lora_tx_button, SKY_BLUE, 0);
    lv_obj_set_style_bg_color(lora_tx_button, GREEN, LV_STATE_CHECKED);
    lv_obj_set_style_radius(lora_tx_button, 20, 0);
    lv_obj_set_style_pad_all(lora_tx_button, 0, 0);
    lv_obj_add_flag(lora_tx_button, LV_OBJ_FLAG_CHECKABLE); // 添加标记
    lv_obj_add_event_cb(lora_tx_button, button_event_cb, LV_EVENT_CLICKED, (void *)EVENT_LORA_TX);

    lv_obj_t *lora_tx_label = lv_label_create(lora_tx_button);
    lv_obj_align(lora_tx_label, LV_ALIGN_CENTER, 0, 0);
    lv_label_set_text(lora_tx_label, "TX");
    lv_label_set_long_mode(lora_tx_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(lora_tx_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(lora_tx_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(lora_tx_label, lv_color_white(), 0);

    lv_obj_t *lora_rx_button = lv_button_create(page.root);
    lv_obj_set_size(lora_rx_button, 80, 40);
    lv_obj_align(lora_rx_button, LV_ALIGN_BOTTOM_RIGHT, -20, -10);
    lv_obj_set_style_pad_all(lora_rx_button, 0, 0);
    lv_obj_set_style_bg_color(lora_rx_button, SKY_BLUE, 0);
    lv_obj_set_style_bg_color(lora_rx_button, GREEN, LV_STATE_CHECKED);
    lv_obj_set_style_radius(lora_rx_button, 20, 0);
    lv_obj_add_flag(lora_rx_button, LV_OBJ_FLAG_CHECKABLE); // 添加标记
    lv_obj_add_event_cb(lora_rx_button, button_event_cb, LV_EVENT_CLICKED, (void *)EVENT_LORA_RX);

    lv_obj_t *lora_rx_label = lv_label_create(lora_rx_button);
    lv_obj_align(lora_rx_label, LV_ALIGN_CENTER, 0, 0);
    lv_label_set_text(lora_rx_label, "RX");
    lv_label_set_long_mode(lora_rx_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(lora_rx_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(lora_rx_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(lora_rx_label, lv_color_white(), 0);
}

static void dropdown_event_cb(lv_event_t *e)
{
    lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
    lv_event_code_t code = lv_event_get_code(e);
    int type = (int)lv_event_get_user_data(e);
    uint16_t index = lv_dropdown_get_selected(obj);
    float freq, bw;
    uint8_t sf, cr, power;
    uint16_t state;
    if (code == LV_EVENT_VALUE_CHANGED)
    {
        switch (type)
        {
        case EVENT_LORA_FREQ:
            switch (index)
            {
            case 0:
                freq = 433.0;
                break;
            case 1:
                freq = 868.0;
                break;
            case 2:
                freq = 915.0;
                break;
            default:
                freq = 868.0;
                break;
            }
            state = radio.setFrequency(freq);
            if (state == RADIOLIB_ERR_NONE)
            {
                Serial.printf("Frequency set to %.1f MHz\n", freq);
                lv_label_set_text_fmt(lora_meg_label, "Freq: %.1f MHz", freq);
            }
            else
            {
                Serial.printf("Failed to set frequency, code: %d\n", state);
                lv_label_set_text(lora_meg_label, "Set freq failed!");
            }
            break;
        case EVENT_LORA_BW:
            switch (index)
            {
            case 0:
                bw = 125.0;
                break;
            case 1:
                bw = 250.0;
                break;
            case 2:
                bw = 500.0;
                break;
            default:
                bw = 125.0;
                break;
            }
            state = radio.setBandwidth(bw);
            if (state == RADIOLIB_ERR_NONE)
            {
                Serial.printf("Bandwidth set to %.1f kHz\n", bw);
                lv_label_set_text_fmt(lora_meg_label, "BW: %.1f kHz", bw);
            }
            else
            {
                Serial.printf("Failed to set bandwidth, code: %d\n", state);
                lv_label_set_text(lora_meg_label, "Set BW failed!");
            }
            break;
        case EVENT_LORA_SF:
            sf = index + 5;
            state = radio.setSpreadingFactor(sf);
            if (state == RADIOLIB_ERR_NONE)
            {
                Serial.printf("Spreading factor set to SF%d\n", sf);
                lv_label_set_text_fmt(lora_meg_label, "SF: SF%d", sf);
            }
            else
            {
                Serial.printf("Failed to set spreading factor, code: %d\n", state);
                lv_label_set_text(lora_meg_label, "Set SF failed!");
            }
            break;
        case EVENT_LORA_CR:
            cr = index + 4;
            state = radio.setCodingRate(cr);
            if (state == RADIOLIB_ERR_NONE)
            {
                Serial.printf("Coding rate set to %d\n", cr);
                lv_label_set_text_fmt(lora_meg_label, "CR: %d", cr);
            }
            else
            {
                Serial.printf("Failed to set coding rate, code: %d\n", state);
                lv_label_set_text(lora_meg_label, "Set CR failed!");
            }
            break;
        case EVENT_LORA_POWER:
            switch (index)
            {
            case 0:
                power = 20;
                break;
            case 1:
                power = 15;
                break;
            case 2:
                power = 10;
                break;
            case 3:
                power = 5;
                break;
            case 4:
                power = 0;
                break;
            case 5:
                power = -5;
                break;
            case 6:
                power = -9;
                break;
            default:
                power = 20;
                break;
            }
            state = radio.setOutputPower(power);
            if (state == RADIOLIB_ERR_NONE)
            {
                Serial.printf("Output power set to %d dBm\n", power);
                lv_label_set_text_fmt(lora_meg_label, "Power: %d dBm", power);
            }
            else
            {
                Serial.printf("Failed to set output power, code: %d\n", state);
                lv_label_set_text(lora_meg_label, "Set power failed!");
            }
            break;

        default:
            break;
        }
        Serial.printf("freq: %.1f MHz, BW: %.1f kHz, SF: SF%d, CR: %d, Power: %d dBm\n", freq, bw, sf, cr, power);
    }
}

void button_event_cb(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(event);
    int type = (int)lv_event_get_user_data(event);
    Serial.printf("button_event_cb: %d, %d\n", code, type);
    String result;
    lv_state_t state;
    bool checked;
    int index, gpio_pin;

    switch (code)
    {
    case LV_EVENT_CLICKED:
        switch (type)
        {
        case EVENT_LORA_TX:
            radio.setPacketSentAction(trans_setFlag);
            checked = lv_obj_has_state(obj, LV_STATE_CHECKED);
            lora_state = checked ? EVENT_LORA_TX : EVENT_NONE;
            break;

        case EVENT_LORA_RX:
            radio.setPacketReceivedAction(receiver_setFlag);
            checked = lv_obj_has_state(obj, LV_STATE_CHECKED);
            lora_state = checked ? EVENT_LORA_RX : EVENT_NONE;
            break;
        }
        break;

    default:
        break;
    }
}
