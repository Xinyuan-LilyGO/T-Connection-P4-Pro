#include "ui.h"
#include "Arduino.h"
#include <RadioLib.h>
#include "TinyGPSPlus.h"
#include "ETH.h"
#include "config.h"
#include <time.h>

static lv_obj_t *create_info_box(lv_obj_t *parent, const char *title, const char *init_val);
static lv_obj_t *create_info_card(lv_obj_t *parent, const char *title, const char *value, lv_coord_t x, lv_coord_t y);
bool stringToTime(const char *timeString, struct tm *timeinfo);
extern ICACHE_RAM_ATTR void trans_setFlag(void);
extern ICACHE_RAM_ATTR void receiver_setFlag(void);
int Serial_handle_Receive(HardwareSerial &out, uint8_t *Buffer, int &buffer_index);

Page *current_page = nullptr;
Page *last_page = nullptr;
Page page_list[PAGE_SIZE] = {
    [PAGE_START] = {
        .name = "PAGE_START",
        .page_timer = start_timer_callback,
        .on_create = start_page_on_create,
        .on_destroy = page_on_destroy,
        .on_enter = page_on_enter,
        .on_leave = page_on_leave,
        .id = PAGE_START,
        .timer_interval = 300,
    },
    [PAGE_HOME] = {
        .name = "PAGE_HOME",
        .page_timer = home_timer_callback,
        .on_create = home_page_on_create,
        .on_destroy = page_on_destroy,
        .on_enter = page_on_enter,
        .on_leave = page_on_leave,
        .id = PAGE_HOME,
        .timer_interval = 1000,
    },
    [PAGE_LORA] = {
        .name = "PAGE_LORA",
        .page_timer = lora_timer_callback,
        .on_create = lora_page_on_create,
        .on_destroy = page_on_destroy,
        .on_enter = page_on_enter,
        .on_leave = page_on_leave,
        .id = PAGE_LORA,
        .timer_interval = 1000,
    },
    [PAGE_GPS] = {
        .name = "PAGE_GPS",
        .page_timer = gps_timer_callback,
        .on_create = gps_page_on_create,
        .on_destroy = page_on_destroy,
        .on_enter = page_on_enter,
        .on_leave = page_on_leave,
        .id = PAGE_GPS,
        .timer_interval = 1000,
    },
    [PAGE_ETH] = {
        .name = "PAGE_ETH",
        .page_timer = eth_timer_callback,
        .on_create = eth_page_on_create,
        .on_destroy = page_on_destroy,
        .on_enter = page_on_enter,
        .on_leave = page_on_leave,
        .id = PAGE_ETH,
        .timer_interval = 3000,
    },
    [PAGE_RS485_232] = {
        .name = "PAGE_RS485_232",
        .page_timer = rs485_232_timer_callback,
        .on_create = rs485_232_page_on_create,
        .on_destroy = page_on_destroy,
        .on_enter = page_on_enter,
        .on_leave = page_on_leave,
        .id = PAGE_RS485_232,
        .timer_interval = 500,
    },
    [PAGE_GPIO] = {
        .name = "PAGE_GPIO",
        .page_timer = gpio_timer_callback,
        .on_create = gpio_page_on_create,
        .on_destroy = page_on_destroy,
        .on_enter = page_on_enter,
        .on_leave = page_on_leave,
        .id = PAGE_GPIO,
        .timer_interval = 100,
    },
    [PAGE_SET] = {
        .name = "PAGE_SET",
        .page_timer = set_timer_callback,
        .on_create = set_page_on_create,
        .on_destroy = page_on_destroy,
        .on_enter = page_on_enter,
        .on_leave = page_on_leave,
        .id = PAGE_SET,
        .timer_interval = 3000,
    },
};

app_info_t app_info_list[APP_SIZE] = {
    [APP_LORA] = {
        .icon_dsc = &_rf_RGB565A8_100x100,
        .name = "LoRa",
        .id = APP_LORA,
    },
    [APP_GPS] = {
        .icon_dsc = &_gps_RGB565A8_100x100,
        .name = "GPS",
        .id = APP_GPS,
    },
    [APP_ETH] = {
        .icon_dsc = &_eth_RGB565A8_100x100,
        .name = "ETH",
        .id = APP_ETH,
    },
    [APP_RS485_232] = {
        .icon_dsc = &_rs485_RGB565A8_100x100,
        .name = "RS485/RS232",
        .id = APP_RS485_232,
    },
    [APP_GPIO] = {
        .icon_dsc = &_mcu_RGB565A8_100x100,
        .name = "GPIO",
        .id = APP_GPIO,
    },
    [APP_SET] = {
        .icon_dsc = &_set_RGB565A8_100x100,
        .name = "SET",
        .id = APP_SET,
    },
};

#include "esp32c6_at.h"
extern HardwareSerial ESP32C6Serial;
extern ESP32C6AT esp32c6_at;
extern volatile int32_t init_progress;
extern int32_t init_error;

typedef struct {
    lv_obj_t *label_icon[6];
    lv_obj_t *label_status[6];
    lv_obj_t *label_status_text;
} start_ui_t;
static start_ui_t start_ui;

lv_obj_t *scr;
static lv_style_t screen_style;
static int8_t last_app_index = 0;
static int8_t current_app_index = 0;
extern struct tm timeinfo;
const char *weekdays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

extern SX1276 radio;
extern volatile bool transmittedFlag;
extern volatile bool receivedFlag;
uint8_t lora_state = EVENT_NONE;

int transmissionState = RADIOLIB_ERR_NONE;

extern HardwareSerial GPS_SERIAL;
TinyGPSPlus gps;
uint8_t time_zone = NTP_ZONE; // 时区

extern bool eth_connected;

static int rs485_buffer_index = 0;
static int rs232_buffer_index = 0;
uint8_t rs485_rx_buf[MAX_LEN];
uint8_t rs232_rx_buf[MAX_LEN];
extern HardwareSerial RS232Serial;
extern HardwareSerial RS485Serial;
uint8_t is_rs485_232_tx = false;
bool is_rs485_mode = true;

uint8_t gpio_pin_list[8] = {
    GPIO_OUT1_PIN,
    GPIO_OUT2_PIN,
    GPIO_OUT3_PIN,
    GPIO_OUT4_PIN,
    GPIO_OUT5_PIN,
    GPIO_OUT6_PIN,
    GPIO_OUT7_PIN,
    GPIO_OUT8_PIN,
};

void enter_ui(void)
{
    lv_style_init(&screen_style);
    lv_style_set_size(&screen_style, 222, 480);
    lv_style_set_border_width(&screen_style, 0);
    lv_style_set_pad_all(&screen_style, 0);
    lv_style_set_opa(&screen_style, LV_OPA_COVER);
    lv_style_set_bg_color(&screen_style, COLOR_BG);
    lv_style_set_text_color(&screen_style, lv_color_white());
    lv_style_set_text_font(&screen_style, &lv_font_montserrat_18);

    for (uint8_t page_id = 0; page_id < PAGE_SIZE; page_id++)
    {
        Page *page = &page_list[page_id];
        if (page->on_create)
        {
            page->root = lv_obj_create(NULL);
            page->is_created = false;
            lv_obj_add_style(page->root, &screen_style, 0);
        }
    }
    lv_timer_t *timer = lv_timer_create(timer_manager_callback, 10, NULL);
    switch_to_page(&page_list[PAGE_START]);
}

static void start_page_on_create(Page *page)
{
    Serial.println("start_page_on_create\n");
    lv_obj_set_scrollbar_mode(page->root, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *logo_lable = lv_label_create(page->root);
    lv_obj_align(logo_lable, LV_ALIGN_TOP_MID, 0, -20);
    lv_label_set_text(logo_lable, "LILYGO");
    lv_obj_set_style_text_font(logo_lable, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_align(logo_lable, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(logo_lable, LITTER_GREY, 0);

    lv_anim_t logo_move;
    lv_anim_init(&logo_move);
    lv_anim_set_var(&logo_move, logo_lable);
    lv_anim_set_values(&logo_move, -20, 25);
    lv_anim_set_time(&logo_move, 500);
    lv_anim_set_exec_cb(&logo_move, (lv_anim_exec_xcb_t)lv_obj_set_y);
    lv_anim_set_path_cb(&logo_move, lv_anim_path_ease_in_out);
    lv_anim_set_delay(&logo_move, 500);
    lv_anim_start(&logo_move);

    // Device init status container
    lv_obj_t *cont = lv_obj_create(page->root);
    lv_obj_set_size(cont, 200, 320);
    lv_obj_align(cont, LV_ALIGN_TOP_MID, 0, 60);
    lv_obj_set_style_bg_color(cont, COLOR_CARD, 0);
    lv_obj_set_style_radius(cont, 15, 0);
    lv_obj_set_style_bg_opa(cont, LV_OPA_100, 0);
    lv_obj_set_style_border_width(cont, 0, 0);
    lv_obj_set_style_pad_all(cont, 10, 0);
    lv_obj_set_scrollbar_mode(cont, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *title = lv_label_create(cont);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 0);
    lv_label_set_text(title, "Device Init");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(title, lv_color_white(), 0);

    static const char *names[] = {"LCD", "Touch", "LoRa", "GPS", "Ethernet", "ESP32-C6"};
    for (int i = 0; i < 6; i++)
    {
        int row_y = 30 + i * 45;

        start_ui.label_icon[i] = lv_label_create(cont);
        lv_obj_set_pos(start_ui.label_icon[i], 5, row_y);
        lv_label_set_text(start_ui.label_icon[i], " ");
        lv_obj_set_style_text_font(start_ui.label_icon[i], &lv_font_montserrat_16, 0);

        lv_obj_t *name = lv_label_create(cont);
        lv_obj_set_pos(name, 30, row_y);
        lv_label_set_text(name, names[i]);
        lv_obj_set_style_text_font(name, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(name, lv_color_white(), 0);

        start_ui.label_status[i] = lv_label_create(cont);
        lv_obj_set_pos(start_ui.label_status[i], 140, row_y);
        lv_label_set_text(start_ui.label_status[i], "...");
        lv_obj_set_style_text_font(start_ui.label_status[i], &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(start_ui.label_status[i], LITTER_GREY, 0);
    }

    start_ui.label_status_text = lv_label_create(page->root);
    lv_obj_align(start_ui.label_status_text, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_label_set_text(start_ui.label_status_text, "Starting up...");
    lv_obj_set_style_text_font(start_ui.label_status_text, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(start_ui.label_status_text, LITTER_GREY, 0);
}

static void home_page_on_create(Page *page)
{
    Serial.println("home_page_on_create\n");
    lv_obj_set_scrollbar_mode(page->root, LV_SCROLLBAR_MODE_OFF);

    // Top status bar: WiFi / BT / GPS indicators
    lv_obj_t *status_bar = lv_obj_create(page->root);
    lv_obj_set_size(status_bar, 222, 20);
    lv_obj_align(status_bar, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_set_style_bg_opa(status_bar, LV_OPA_0, 0);
    lv_obj_set_style_border_width(status_bar, 0, 0);
    lv_obj_set_style_pad_all(status_bar, 0, 0);
    lv_obj_set_flex_flow(status_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(status_bar, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    home_ui.home_ble_icon = lv_label_create(status_bar);
    lv_label_set_text(home_ui.home_ble_icon, LV_SYMBOL_BLUETOOTH);
    lv_obj_set_style_text_font(home_ui.home_ble_icon, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(home_ui.home_ble_icon, LITTER_GREY, 0);

    home_ui.home_wifi_icon = lv_label_create(status_bar);
    lv_label_set_text(home_ui.home_wifi_icon, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_font(home_ui.home_wifi_icon, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(home_ui.home_wifi_icon, LITTER_GREY, 0);

    home_ui.home_gps_icon = lv_label_create(status_bar);
    lv_label_set_text(home_ui.home_gps_icon, LV_SYMBOL_GPS);
    lv_obj_set_style_text_font(home_ui.home_gps_icon, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(home_ui.home_gps_icon, LITTER_GREY, 0);

    home_ui.home_time_label = lv_label_create(page->root);
    lv_obj_align(home_ui.home_time_label, LV_ALIGN_TOP_MID, 0, 30);
    lv_obj_set_size(home_ui.home_time_label, 100, 32);
    lv_label_set_text(home_ui.home_time_label, "14:00");
    lv_label_set_long_mode(home_ui.home_time_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(home_ui.home_time_label, &lv_font_montserrat_30, 0);
    lv_obj_set_style_text_align(home_ui.home_time_label, LV_TEXT_ALIGN_CENTER, 0);

    home_ui.home_date_label = lv_label_create(page->root);
    lv_obj_align(home_ui.home_date_label, LV_ALIGN_TOP_MID, 0, 65);
    lv_obj_set_size(home_ui.home_date_label, 222, 22);
    lv_label_set_text(home_ui.home_date_label, "08/04  Monday");
    lv_obj_set_style_text_opa(home_ui.home_date_label, LV_OPA_70, 0);
    lv_obj_set_style_text_align(home_ui.home_date_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(home_ui.home_date_label, LV_LABEL_LONG_WRAP);

    lv_obj_t *app_scroll_cont = lv_obj_create(page->root);
    lv_obj_set_size(app_scroll_cont, 200, 300);
    lv_obj_align(app_scroll_cont, LV_ALIGN_CENTER, 0, 10);
    lv_obj_set_style_bg_color(app_scroll_cont, COLOR_CARD, 0);
    lv_obj_set_style_radius(app_scroll_cont, 20, 0);
    lv_obj_set_style_bg_opa(app_scroll_cont, LV_OPA_100, 0);
    lv_obj_set_style_border_width(app_scroll_cont, 0, 0);

    lv_obj_set_scroll_dir(app_scroll_cont, LV_DIR_HOR);
    lv_obj_set_scrollbar_mode(app_scroll_cont, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(app_scroll_cont, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_snap_x(app_scroll_cont, LV_SCROLL_SNAP_CENTER);
    lv_obj_add_event_cb(app_scroll_cont, scroll_event_cb, LV_EVENT_ALL, NULL);
    lv_obj_set_flex_flow(app_scroll_cont, LV_FLEX_FLOW_ROW);

    for (uint8_t i = 0; i < APP_SIZE; i++)
    {
        lv_obj_t *app_info_cont = lv_obj_create(app_scroll_cont);
        lv_obj_set_scrollbar_mode(app_info_cont, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_size(app_info_cont, 220, 240);
        lv_obj_align(app_info_cont, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_style_bg_opa(app_info_cont, LV_OPA_0, 0);
        lv_obj_set_style_bg_color(app_info_cont, lv_color_hex(0x000000), 0);
        lv_obj_set_style_border_width(app_info_cont, 0, 0);
        lv_obj_set_style_radius(app_info_cont, 0, 0);
        lv_obj_set_style_pad_all(app_info_cont, 0, 0);
        lv_obj_set_style_shadow_width(app_info_cont, 0, 0);
        lv_obj_add_flag(app_info_cont, LV_OBJ_FLAG_SCROLL_ON_FOCUS);

        lv_obj_t *icon_src = lv_image_create(app_info_cont);
        lv_image_set_src(icon_src, app_info_list[i].icon_dsc);
        lv_obj_align(icon_src, LV_ALIGN_CENTER, 0, -20);
        lv_obj_add_flag(icon_src, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_user_data(icon_src, (void *)app_info_list[i].id);
        lv_obj_add_event_cb(icon_src, app_icon_event_cb, LV_EVENT_CLICKED, (void *)NULL);

        lv_obj_t *app_name_label = lv_label_create(app_info_cont);
        lv_obj_align(app_name_label, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_label_set_text(app_name_label, app_info_list[i].name);
        lv_obj_set_style_text_font(app_name_label, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_align(app_name_label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(app_name_label, lv_color_white(), 0);
    }
    lv_obj_scroll_to_view(lv_obj_get_child(app_scroll_cont, 0), LV_ANIM_OFF);

    lv_obj_t *app_page_ball_cont = lv_obj_create(page->root);
    lv_obj_set_size(app_page_ball_cont, 110, 20);
    lv_obj_align_to(app_page_ball_cont, app_scroll_cont, LV_ALIGN_OUT_BOTTOM_MID, 0, 10);
    lv_obj_set_scrollbar_mode(app_page_ball_cont, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_pad_all(app_page_ball_cont, 0, 0);
    lv_obj_set_style_radius(app_page_ball_cont, 0, 0);
    lv_obj_set_style_bg_opa(app_page_ball_cont, LV_OPA_0, 0);
    lv_obj_set_style_border_width(app_page_ball_cont, 0, 0);

    for (int i = 0; i < APP_SIZE; i++)
    {
        lv_obj_t *app_page_ball_fixed = lv_obj_create(app_page_ball_cont);
        lv_obj_set_scrollbar_mode(app_page_ball_fixed, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_size(app_page_ball_fixed, 10, 10);
        lv_obj_set_style_radius(app_page_ball_fixed, 5, 0);
        lv_obj_set_style_border_width(app_page_ball_fixed, 0, 0);
        lv_obj_set_style_pad_all(app_page_ball_fixed, 0, 0);
        lv_obj_set_style_shadow_width(app_page_ball_fixed, 0, 0);
        lv_obj_set_style_bg_color(app_page_ball_fixed, WIHTE, 0);
        lv_obj_set_style_bg_opa(app_page_ball_fixed, LV_OPA_30, 0);
        lv_obj_align(app_page_ball_fixed, LV_ALIGN_LEFT_MID, i * 20, 0);
    }

    home_ui.app_page_ball_moved = lv_obj_create(app_page_ball_cont);
    lv_obj_set_scrollbar_mode(home_ui.app_page_ball_moved, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_size(home_ui.app_page_ball_moved, 10, 10);
    lv_obj_set_style_radius(home_ui.app_page_ball_moved, 5, 0);
    lv_obj_set_style_border_width(home_ui.app_page_ball_moved, 0, 0);
    lv_obj_set_style_pad_all(home_ui.app_page_ball_moved, 0, 0);
    lv_obj_set_style_shadow_width(home_ui.app_page_ball_moved, 0, 0);
    lv_obj_set_style_bg_color(home_ui.app_page_ball_moved, GREEN, 0);
    lv_obj_set_style_bg_opa(home_ui.app_page_ball_moved, LV_OPA_100, 0);
    lv_obj_align(home_ui.app_page_ball_moved, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *logo_lable = lv_label_create(page->root);
    lv_obj_align(logo_lable, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_label_set_text(logo_lable, "LILYGO");
    lv_obj_set_style_text_font(logo_lable, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_align(logo_lable, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(logo_lable, LITTER_GREY, 0);
}

static void lora_page_on_create(Page *page)
{
    lv_obj_set_style_pad_all(page->root, 10, 0);
    // lv_obj_set_style_bg_color(page->root, lv_color_hex(0x1a1a1a), 0);

    static const char *lora_config_info[5] =
        {
            [0] = "Freq : 433 Mhz\nFreq : 868 Mhz\nFreq : 915 Mhz",
            [1] = "BW : 125 Khz\nBW : 250 Khz\nBW : 500 Khz",
            [2] = "SF : 5\nSF : 6\nSF : 7\nSF : 8\nSF : 9\nSF : 10\nSF : 11\nSF : 12",
            [3] = "CR : 4\nCR : 5\nCR : 6\nCR : 65\nCR : 7\nCR : 8",
            [4] = "Power : +20 dBm\nPower : +15 dBm\nPower : +10 dBm\nPower : +5 dBm\nPower : 0 dBm\nPower : -5 dBm\nPower : -9 dBm\n",
        };

    Serial.println("lora_page_on_create\n");
    lv_obj_t *title_label = lv_label_create(page->root);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 5);
    lv_label_set_text(title_label, "LORA");
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(title_label, INDIGO_BLUE, 0);

    lv_obj_t *lora_info_cont = lv_obj_create(page->root);
    lv_obj_set_size(lora_info_cont, 200, 360);
    lv_obj_align(lora_info_cont, LV_ALIGN_TOP_MID, 0, 45);
    lv_obj_set_style_bg_color(lora_info_cont, COLOR_CARD, 0);
    lv_obj_set_style_radius(lora_info_cont, 20, 0);
    lv_obj_set_style_bg_opa(lora_info_cont, LV_OPA_100, 0);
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

    lora_ui.lora_meg_label = lv_label_create(lora_info_cont);
    lv_obj_set_size(lora_ui.lora_meg_label, 180, 80);
    lv_obj_align(lora_ui.lora_meg_label, LV_ALIGN_BOTTOM_MID, 0, -20);
    lv_label_set_text(lora_ui.lora_meg_label, "Message");
    lv_obj_set_style_pad_all(lora_ui.lora_meg_label, 5, 0);
    lv_obj_set_style_text_font(lora_ui.lora_meg_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(lora_ui.lora_meg_label, lv_color_white(), 0);
    lv_obj_set_style_text_align(lora_ui.lora_meg_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_border_width(lora_ui.lora_meg_label, 2, 0);
    lv_obj_set_style_border_color(lora_ui.lora_meg_label, lv_color_hex(0x00FF0F), 0);
    lv_obj_set_style_radius(lora_ui.lora_meg_label, 20, 0);

    lv_obj_t *lora_tx_button = lv_button_create(page->root);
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

    lv_obj_t *lora_rx_button = lv_button_create(page->root);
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

static void gps_page_on_create(Page *page)
{
    Serial.println("gps_page_on_create\n");

    static lv_style_t style_main;
    lv_style_init(&style_main);
    lv_style_set_bg_opa(&style_main, LV_OPA_COVER);
    lv_style_set_pad_all(&style_main, 10);
    lv_style_set_text_color(&style_main, lv_color_white());
    lv_style_set_border_width(&style_main, 0);
    lv_obj_add_style(page->root, &style_main, 0);

    lv_obj_t *title_label = lv_label_create(page->root);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 5);
    lv_label_set_text(title_label, "GPS");
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(title_label, INDIGO_BLUE, 0);

    static lv_coord_t col_dsc[] = {LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    static lv_coord_t row_dsc[] = {30, 50, 2, 80, 50, 2, 120, LV_GRID_TEMPLATE_LAST};

    lv_obj_t *cont = lv_obj_create(page->root);
    lv_obj_set_size(cont, LV_PCT(100), LV_PCT(90));
    lv_obj_align(cont, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_layout(cont, LV_LAYOUT_GRID);
    lv_obj_set_grid_dsc_array(cont, col_dsc, row_dsc);
    lv_obj_set_style_pad_all(cont, 5, 0);
    lv_obj_set_style_bg_color(cont, COLOR_CARD, 0);
    lv_obj_set_style_bg_opa(cont, LV_OPA_100, 0); // 容器背景透明
    lv_obj_set_style_border_width(cont, 0, 0);

    gps_ui.label_date = lv_label_create(cont);
    lv_obj_set_grid_cell(gps_ui.label_date, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_CENTER, 0, 1);
    lv_obj_set_style_text_font(gps_ui.label_date, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(gps_ui.label_date, LITTER_GREY, 0); // 灰色标签
    lv_label_set_text(gps_ui.label_date, "YYYY-MM-DD");
    lv_obj_set_style_text_align(gps_ui.label_date, LV_TEXT_ALIGN_CENTER, 0);

    gps_ui.label_time = lv_label_create(cont);
    lv_obj_set_grid_cell(gps_ui.label_time, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_CENTER, 1, 1);
    lv_obj_set_style_text_font(gps_ui.label_time, &lv_font_montserrat_32, 0);  // 大字体
    lv_obj_set_style_text_color(gps_ui.label_time, lv_color_hex(0x00E5FF), 0); // 亮青色
    lv_label_set_text(gps_ui.label_time, "00:00:00");
    lv_obj_set_style_text_align(gps_ui.label_time, LV_TEXT_ALIGN_CENTER, 0);

    // 分隔线
    lv_obj_t *line1 = lv_obj_create(cont);
    lv_obj_set_grid_cell(line1, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_STRETCH, 2, 1);
    lv_obj_set_height(line1, 2);
    lv_obj_set_style_bg_color(line1, lv_color_hex(0x333333), 0);
    lv_obj_set_style_bg_opa(line1, LV_OPA_50, 0);

    // --- 中部：经纬度 ---
    // 使用 Flex 布局在网格单元内排列经度和纬度
    lv_obj_t *pos_cont = lv_obj_create(cont);
    lv_obj_set_grid_cell(pos_cont, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_CENTER, 3, 1);
    lv_obj_set_layout(pos_cont, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(pos_cont, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pos_cont, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(pos_cont, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(pos_cont, 0, 0);
    lv_obj_set_style_pad_all(pos_cont, 0, 0);

    // 纬度
    lv_obj_t *lat_box = create_info_box(pos_cont, "LAT", "00.00000");
    gps_ui.label_lat = lv_obj_get_child(lat_box, 1); // 获取显示数值的标签

    // 经度
    lv_obj_t *lon_box = create_info_box(pos_cont, "LON", "000.0000");
    gps_ui.label_lon = lv_obj_get_child(lon_box, 1);

    // --- 中部：速度和航向 ---
    lv_obj_t *mov_cont = lv_obj_create(cont);
    lv_obj_set_grid_cell(mov_cont, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_CENTER, 4, 1);
    lv_obj_set_layout(mov_cont, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(mov_cont, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(mov_cont, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(mov_cont, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(mov_cont, 0, 0);
    lv_obj_set_style_pad_all(mov_cont, 0, 0);

    // 速度
    lv_obj_t *spd_box = create_info_box(mov_cont, "SPD", "0 km/h");
    gps_ui.label_speed = lv_obj_get_child(spd_box, 1);

    // 航向
    lv_obj_t *crs_box = create_info_box(mov_cont, "CRS", "0°");
    gps_ui.label_course = lv_obj_get_child(crs_box, 1);

    // 分隔线
    lv_obj_t *line2 = lv_obj_create(cont);
    lv_obj_set_grid_cell(line2, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_STRETCH, 5, 1);
    lv_obj_set_height(line2, 2);
    lv_obj_set_style_bg_color(line2, lv_color_hex(0x333333), 0);
    lv_obj_set_style_bg_opa(line2, LV_OPA_50, 0);

    // --- 底部：详细状态 ---
    lv_obj_t *status_cont = lv_obj_create(cont);
    lv_obj_set_grid_cell(status_cont, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_CENTER, 6, 1);
    lv_obj_set_layout(status_cont, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(status_cont, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(status_cont, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(status_cont, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(status_cont, 0, 0);
    lv_obj_set_style_pad_all(status_cont, 0, 0);

    // 海拔
    lv_obj_t *alt_box = create_info_box(status_cont, "ALT", "0 m");
    gps_ui.label_alt = lv_obj_get_child(alt_box, 1);

    // 卫星
    lv_obj_t *sat_box = create_info_box(status_cont, "SATS", "0");
    gps_ui.label_sats = lv_obj_get_child(sat_box, 1);

    // 精度
    lv_obj_t *dop_box = create_info_box(status_cont, "DOP", "0.0");
    gps_ui.label_dop = lv_obj_get_child(dop_box, 1);
}

static lv_obj_t *create_info_box(lv_obj_t *parent, const char *title, const char *init_val)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_set_size(box, 90, 60); // 固定大小
    lv_obj_set_style_bg_color(box, COLOR_DIM, 0);
    lv_obj_set_style_radius(box, 8, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_pad_all(box, 2, 0);
    lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);

    // 布局：垂直排列标题和数值
    lv_obj_set_layout(box, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_SPACE_EVENLY);

    // 标题
    lv_obj_t *label_title = lv_label_create(box);
    lv_label_set_text(label_title, title);
    lv_obj_set_style_text_color(label_title, LITTER_GREY, 0);
    lv_obj_set_style_text_font(label_title, &lv_font_montserrat_12, 0);

    // 数值
    lv_obj_t *label_val = lv_label_create(box);
    lv_label_set_text(label_val, init_val);
    lv_obj_set_style_text_color(label_val, lv_color_white(), 0);
    lv_obj_set_style_text_font(label_val, &lv_font_montserrat_16, 0);

    return box;
}

static void eth_page_on_create(Page *page)
{
    Serial.println("eth_page_on_create\n");

    // 设置页面整体样式
    lv_obj_set_style_pad_all(page->root, 10, 0);
    // lv_obj_set_style_bg_color(page->root, lv_color_hex(0x1a1a1a), 0);

    // 创建标题
    lv_obj_t *title_label = lv_label_create(page->root);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 5);
    lv_label_set_text(title_label, "Ethernet Info");
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(title_label, INDIGO_BLUE, 0);

    // 创建信息容器
    lv_obj_t *info_cont = lv_obj_create(page->root);
    lv_obj_set_size(info_cont, 200, 400);
    lv_obj_align(info_cont, LV_ALIGN_TOP_MID, 0, 45);
    lv_obj_set_style_bg_color(info_cont, COLOR_CARD, 0);
    lv_obj_set_style_radius(info_cont, 15, 0);
    lv_obj_set_style_bg_opa(info_cont, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(info_cont, 0, 0);
    lv_obj_set_style_pad_all(info_cont, 20, 0);
    lv_obj_set_scrollbar_mode(info_cont, LV_SCROLLBAR_MODE_OFF);

    // 创建IP地址卡片
    lv_obj_t *status_card = create_info_card(info_cont, "Status", "Disconnected", 0, 0);
    eth_ui.label_status = lv_obj_get_child(status_card, 1);

    // 创建IP地址卡片
    lv_obj_t *ip_card = create_info_card(info_cont, "IP Address", "Connecting...", 0, 70);
    eth_ui.label_ip = lv_obj_get_child(ip_card, 1);

    // 创建子网掩码卡片
    lv_obj_t *mask_card = create_info_card(info_cont, "Subnet Mask", "255.255.255.0", 0, 140);
    eth_ui.label_mask = lv_obj_get_child(mask_card, 1);

    // 创建网关卡片
    lv_obj_t *gateway_card = create_info_card(info_cont, "Gateway", "192.168.1.1", 0, 210);
    eth_ui.label_gateway = lv_obj_get_child(gateway_card, 1);

    // 创建DNS卡片
    lv_obj_t *dns_card = create_info_card(info_cont, "DNS Server", "8.8.8.8", 0, 280);
    eth_ui.label_dns = lv_obj_get_child(dns_card, 1);
}

static lv_obj_t *create_info_card(lv_obj_t *parent, const char *title, const char *value, lv_coord_t x, lv_coord_t y)
{
    // 创建卡片容器
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, 160, 60);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_style_bg_color(card, COLOR_DIM, 0);
    lv_obj_set_style_radius(card, 10, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 10, 0);
    lv_obj_set_scrollbar_mode(card, LV_SCROLLBAR_MODE_OFF);

    // 创建标题标签
    lv_obj_t *title_label = lv_label_create(card);
    lv_obj_align(title_label, LV_ALIGN_TOP_LEFT, 10, 0);
    lv_label_set_text(title_label, title);
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(title_label, LITTER_GREY, 0);

    // 创建值标签
    lv_obj_t *value_label = lv_label_create(card);
    lv_obj_align(value_label, LV_ALIGN_BOTTOM_MID, 0, -5);
    lv_label_set_text(value_label, value);
    lv_obj_set_style_text_font(value_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(value_label, WIHTE, 0);

    return card;
}

static void rs485_232_page_on_create(Page *page)
{
    Serial.println("rs485_232_page_on_create\n");

    // 设置页面整体样式
    lv_obj_set_style_pad_all(page->root, 10, 0);
    // lv_obj_set_style_bg_color(page->root, lv_color_hex(0x1a1a1a), 0);

    // 创建标题
    rs_ui.label_title = lv_label_create(page->root);
    lv_obj_align(rs_ui.label_title, LV_ALIGN_TOP_MID, 0, 5);
    lv_label_set_text(rs_ui.label_title, "RS485/RS232");
    lv_obj_set_style_text_font(rs_ui.label_title, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(rs_ui.label_title, INDIGO_BLUE, 0);

    rs_ui.btn_mode = lv_button_create(page->root);
    lv_obj_set_size(rs_ui.btn_mode, 200, 40);
    lv_obj_align(rs_ui.btn_mode, LV_ALIGN_TOP_MID, 0, 45);
    lv_obj_set_style_bg_color(rs_ui.btn_mode, COLOR_CARD, 0);
    lv_obj_set_style_radius(rs_ui.btn_mode, 10, 0);
    lv_obj_set_style_border_width(rs_ui.btn_mode, 0, 0);
    lv_obj_add_event_cb(rs_ui.btn_mode, button_event_cb, LV_EVENT_CLICKED, (void *)EVENT_RS485_232_MODE);

    // 模式标签
    rs_ui.label_mode = lv_label_create(rs_ui.btn_mode);
    lv_obj_center(rs_ui.label_mode);
    lv_label_set_text(rs_ui.label_mode, "Mode: RS485");
    lv_obj_set_style_text_font(rs_ui.label_mode, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(rs_ui.label_mode, lv_color_white(), 0);

    // 创建发送数据文本框
    rs_ui.ta_send = lv_textarea_create(page->root);
    lv_obj_set_size(rs_ui.ta_send, 200, 80);
    lv_obj_align(rs_ui.ta_send, LV_ALIGN_TOP_MID, 0, 100);
    lv_textarea_set_placeholder_text(rs_ui.ta_send, "Type to send...");
    lv_obj_set_style_bg_color(rs_ui.ta_send, COLOR_CARD, 0);
    lv_obj_set_style_radius(rs_ui.ta_send, 10, 0);
    lv_obj_set_style_border_width(rs_ui.ta_send, 0, 0);
    lv_obj_set_style_text_color(rs_ui.ta_send, lv_color_white(), 0);
    lv_textarea_set_one_line(rs_ui.ta_send, false);

    // 创建发送按钮
    rs_ui.btn_send = lv_button_create(page->root);
    lv_obj_set_size(rs_ui.btn_send, 90, 40);
    lv_obj_align(rs_ui.btn_send, LV_ALIGN_TOP_LEFT, 10, 190);
    lv_obj_set_style_bg_color(rs_ui.btn_send, INDIGO_BLUE, 0);
    lv_obj_set_style_bg_color(rs_ui.btn_send, GREEN, LV_STATE_CHECKED);
    lv_obj_set_style_radius(rs_ui.btn_send, 10, 0);
    lv_obj_set_style_border_width(rs_ui.btn_send, 0, 0);
    lv_obj_add_flag(rs_ui.btn_send, LV_OBJ_FLAG_CHECKABLE);
    lv_obj_add_event_cb(rs_ui.btn_send, button_event_cb, LV_EVENT_CLICKED, (void *)EVENT_RS485_232_TX);

    // 发送按钮标签
    lv_obj_t *send_label = lv_label_create(rs_ui.btn_send);
    lv_obj_center(send_label);
    lv_label_set_text(send_label, "Send");
    lv_obj_set_style_text_font(send_label, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(send_label, lv_color_hex(0x1a1a1a), 0);

    // 创建清除按钮
    rs_ui.btn_clear = lv_button_create(page->root);
    lv_obj_set_size(rs_ui.btn_clear, 90, 40);
    lv_obj_align(rs_ui.btn_clear, LV_ALIGN_TOP_RIGHT, -10, 190);
    lv_obj_set_style_bg_color(rs_ui.btn_clear, INDIGO_BLUE, 0);
    lv_obj_set_style_radius(rs_ui.btn_clear, 10, 0);
    lv_obj_set_style_border_width(rs_ui.btn_clear, 0, 0);
    lv_obj_add_event_cb(rs_ui.btn_clear, button_event_cb, LV_EVENT_CLICKED, (void *)EVENT_RS485_232_CLEAN);

    // 清除按钮标签
    lv_obj_t *clear_label = lv_label_create(rs_ui.btn_clear);
    lv_obj_center(clear_label);
    lv_label_set_text(clear_label, "Clear");
    lv_obj_set_style_text_font(clear_label, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(clear_label, lv_color_hex(0x1a1a1a), 0);

    // 创建接收数据显示区域
    rs_ui.ta_recv = lv_textarea_create(page->root);
    lv_obj_set_size(rs_ui.ta_recv, 200, 180);
    lv_obj_align(rs_ui.ta_recv, LV_ALIGN_TOP_MID, 0, 240);
    lv_textarea_set_placeholder_text(rs_ui.ta_recv, "Received data...");
    lv_obj_set_style_bg_color(rs_ui.ta_recv, COLOR_CARD, 0);
    lv_obj_set_style_radius(rs_ui.ta_recv, 10, 0);
    lv_obj_set_style_border_width(rs_ui.ta_recv, 0, 0);
    lv_obj_set_style_text_color(rs_ui.ta_recv, lv_color_hex(0x00ff00), 0);
    lv_textarea_set_one_line(rs_ui.ta_recv, false);
    lv_obj_set_scrollbar_mode(rs_ui.ta_recv, LV_SCROLLBAR_MODE_AUTO);

    // 创建状态标签
    rs_ui.label_status = lv_label_create(page->root);
    lv_obj_align(rs_ui.label_status, LV_ALIGN_BOTTOM_MID, 0, -5);
    lv_label_set_text(rs_ui.label_status, "Ready");
    lv_obj_set_style_text_font(rs_ui.label_status, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(rs_ui.label_status, lv_color_hex(0xaaaaaa), 0);
}

static void gpio_page_on_create(Page *page)
{
    Serial.println("gpio_page_on_create\n");

    // 设置页面整体样式
    lv_obj_set_style_pad_all(page->root, 10, 0);
    // lv_obj_set_style_bg_color(page->root, lv_color_hex(0x1a1a1a), 0);
    lv_obj_set_scrollbar_mode(page->root, LV_SCROLLBAR_MODE_OFF);

    // 创建标题
    gpio_ui.label_title = lv_label_create(page->root);
    lv_obj_align(gpio_ui.label_title, LV_ALIGN_TOP_MID, 0, 5);
    lv_label_set_text(gpio_ui.label_title, "GPIO Control");
    lv_obj_set_style_text_font(gpio_ui.label_title, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(gpio_ui.label_title, INDIGO_BLUE, 0);

    // 创建 GPIO 控制区域
    lv_obj_t *gpio_cont = lv_obj_create(page->root);
    lv_obj_set_size(gpio_cont, 200, 260);
    lv_obj_align(gpio_cont, LV_ALIGN_TOP_MID, 0, 45);
    lv_obj_set_style_bg_color(gpio_cont, COLOR_CARD, 0);
    lv_obj_set_style_radius(gpio_cont, 15, 0);
    lv_obj_set_style_bg_opa(gpio_cont, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(gpio_cont, 0, 0);
    lv_obj_set_style_pad_all(gpio_cont, 8, 0);
    lv_obj_set_scrollbar_mode(gpio_cont, LV_SCROLLBAR_MODE_OFF);

    for (uint8_t i = 0; i < 8; i++)
    {
        // 计算按钮位置
        int x = (i % 2) * 95;
        int y = (i / 2) * 65;

        // 创建按钮容器
        lv_obj_t *btn_cont = lv_obj_create(gpio_cont);
        lv_obj_set_size(btn_cont, 90, 60);
        lv_obj_set_pos(btn_cont, x, y + 5);
        lv_obj_set_style_bg_color(btn_cont, COLOR_DIM, 0);
        lv_obj_set_style_radius(btn_cont, 10, 0);
        lv_obj_set_style_border_width(btn_cont, 0, 0);
        lv_obj_set_style_pad_all(btn_cont, 5, 0);

        // 创建 GPIO 按钮
        gpio_ui.btn_gpio[i] = lv_button_create(btn_cont);
        lv_obj_set_size(gpio_ui.btn_gpio[i], 80, 30);
        lv_obj_align(gpio_ui.btn_gpio[i], LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_set_style_bg_color(gpio_ui.btn_gpio[i], INDIGO_BLUE, 0);
        lv_obj_set_style_radius(gpio_ui.btn_gpio[i], 8, 0);
        lv_obj_set_style_border_width(gpio_ui.btn_gpio[i], 0, 0);
        lv_obj_set_style_shadow_width(gpio_ui.btn_gpio[i], 0, 0);
        lv_obj_set_user_data(gpio_ui.btn_gpio[i], (void *)(uintptr_t)gpio_pin_list[i]);

        // 创建 GPIO 按钮标签
        char btn_text[16];
        snprintf(btn_text, sizeof(btn_text), "IN_%d", i + 1);
        gpio_ui.btn_gpio_label[i] = lv_label_create(gpio_ui.btn_gpio[i]);
        lv_obj_center(gpio_ui.btn_gpio_label[i]);
        lv_label_set_text(gpio_ui.btn_gpio_label[i], btn_text);
        lv_obj_set_style_text_font(gpio_ui.btn_gpio_label[i], &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(gpio_ui.btn_gpio_label[i], lv_color_hex(0x1a1a1a), 0);

        // 创建 GPIO 状态标签
        gpio_ui.label_gpio[i] = lv_label_create(btn_cont);
        lv_obj_align(gpio_ui.label_gpio[i], LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_label_set_text(gpio_ui.label_gpio[i], "LOW");
        lv_obj_set_style_text_font(gpio_ui.label_gpio[i], &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(gpio_ui.label_gpio[i], lv_color_hex(0xaaaaaa), 0);
    }

    // 创建 ADC 显示区域
    lv_obj_t *adc_cont = lv_obj_create(page->root);
    lv_obj_set_size(adc_cont, 200, 140);
    lv_obj_align(adc_cont, LV_ALIGN_TOP_MID, 0, 315);
    lv_obj_set_style_bg_color(adc_cont, COLOR_CARD, 0);
    lv_obj_set_style_radius(adc_cont, 15, 0);
    lv_obj_set_style_bg_opa(adc_cont, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(adc_cont, 0, 0);
    lv_obj_set_style_pad_all(adc_cont, 0, 0);
    lv_obj_set_scrollbar_mode(adc_cont, LV_SCROLLBAR_MODE_OFF);

    // 创建 ADC1 标签
    gpio_ui.label_adc1 = lv_label_create(adc_cont);
    lv_obj_set_pos(gpio_ui.label_adc1, 10, 10);
    lv_label_set_text(gpio_ui.label_adc1, "ADC1: 0.00V");
    lv_obj_set_style_text_font(gpio_ui.label_adc1, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(gpio_ui.label_adc1, lv_color_white(), 0);

    // 创建 ADC2 标签
    gpio_ui.label_adc2 = lv_label_create(adc_cont);
    lv_obj_align_to(gpio_ui.label_adc2, gpio_ui.label_adc1, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 10);
    lv_label_set_text(gpio_ui.label_adc2, "ADC2: 0.00V");
    lv_obj_set_style_text_font(gpio_ui.label_adc2, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(gpio_ui.label_adc2, lv_color_white(), 0);

    gpio_ui.label_adc3 = lv_label_create(adc_cont);
    lv_obj_align_to(gpio_ui.label_adc3, gpio_ui.label_adc2, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 10);
    lv_label_set_text(gpio_ui.label_adc3, "ADC3: 0.00mA");
    lv_obj_set_style_text_font(gpio_ui.label_adc3, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(gpio_ui.label_adc3, lv_color_white(), 0);

    gpio_ui.label_adc4 = lv_label_create(adc_cont);
    lv_obj_align_to(gpio_ui.label_adc4, gpio_ui.label_adc3, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 10);
    lv_label_set_text(gpio_ui.label_adc4, "ADC4: 0.00mA");
    lv_obj_set_style_text_font(gpio_ui.label_adc4, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(gpio_ui.label_adc4, lv_color_white(), 0);

    gpio_ui.label_fin_volt = lv_label_create(adc_cont);
    lv_obj_align_to(gpio_ui.label_fin_volt, gpio_ui.label_adc4, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 10);
    lv_label_set_text(gpio_ui.label_fin_volt, "FIN_V: 0.00V");
    lv_obj_set_style_text_font(gpio_ui.label_fin_volt, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(gpio_ui.label_fin_volt, lv_color_white(), 0);

    lv_obj_t *relay_switch_button = lv_button_create(adc_cont);
    lv_obj_set_pos(relay_switch_button, 110, 15);
    lv_obj_set_size(relay_switch_button, 90, 110);
    lv_obj_set_style_bg_color(relay_switch_button, INDIGO_BLUE, 0);
    lv_obj_set_style_bg_color(relay_switch_button, GREEN, LV_STATE_CHECKED);
    lv_obj_set_style_radius(relay_switch_button, 20, 0);
    lv_obj_set_style_border_width(relay_switch_button, 0, 0);
    lv_obj_set_style_pad_all(relay_switch_button, 5, 0);
    lv_obj_add_flag(relay_switch_button, LV_OBJ_FLAG_CHECKABLE);
    lv_obj_add_event_cb(relay_switch_button, button_event_cb, LV_EVENT_CLICKED, (void *)EVENT_RELAY_SWITCH);
    lv_obj_t *relay_switch_label = lv_label_create(relay_switch_button);
    lv_obj_center(relay_switch_label);
    lv_label_set_text(relay_switch_label, "Relay");
    lv_obj_set_style_text_font(relay_switch_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(relay_switch_label, WIHTE, 0);
}

static void set_page_on_create(Page *page)
{
    Serial.println("set_page_on_create\n");

    // 设置页面整体样式
    lv_obj_set_style_pad_all(page->root, 10, 0);
    // lv_obj_set_style_bg_color(page->root, lv_color_hex(0x1a1a1a), 0);
    lv_obj_set_scrollbar_mode(page->root, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *label_title = lv_label_create(page->root);
    lv_obj_align(label_title, LV_ALIGN_TOP_MID, 0, 5);
    lv_label_set_text(label_title, "Settings");
    lv_obj_set_style_text_font(label_title, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(label_title, INDIGO_BLUE, 0);

    lv_obj_t *device_cont = lv_obj_create(page->root);
    lv_obj_set_size(device_cont, 200, 300);
    lv_obj_align(device_cont, LV_ALIGN_TOP_MID, 0, 45);
    lv_obj_set_style_bg_color(device_cont, COLOR_CARD, 0);
    lv_obj_set_style_radius(device_cont, 15, 0);
    lv_obj_set_style_bg_opa(device_cont, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(device_cont, 0, 0);
    lv_obj_set_style_pad_all(device_cont, 20, 0);

    create_info_card(device_cont, "Device", "T-Connection-P4-Pro", 0, 0);

    String wifi_str = "WiFi: " + (String)WIFI_SSID;
    lv_obj_t *card = create_info_card(device_cont, wifi_str.c_str(), "Disconnected", 0, 70);
    set_ui.label_wifi_status = lv_obj_get_child(card, 1);

    card = create_info_card(device_cont, "WiFi IP", "Disconnected", 0, 140);
    set_ui.wifi_ip = lv_obj_get_child(card, 1);

    create_info_card(device_cont, "Host Hardware", "ESP32-P4", 0, 210);
    create_info_card(device_cont, "Slave Hardware", "ESP32-C6", 0, 280);
    create_info_card(device_cont, "Software", "V1.0.0", 0, 350);

    // 创建 WiFi 设置按钮
    set_ui.btn_wifi = lv_button_create(page->root);
    lv_obj_set_size(set_ui.btn_wifi, 180, 40);
    lv_obj_align_to(set_ui.btn_wifi, device_cont, LV_ALIGN_OUT_BOTTOM_MID, 0, 10);
    lv_obj_set_style_bg_color(set_ui.btn_wifi, INDIGO_BLUE, 0);
    lv_obj_set_style_bg_color(set_ui.btn_wifi, GREEN, LV_STATE_CHECKED);
    lv_obj_set_style_radius(set_ui.btn_wifi, 10, 0);
    lv_obj_set_style_border_width(set_ui.btn_wifi, 0, 0);
    lv_obj_add_flag(set_ui.btn_wifi, LV_OBJ_FLAG_CHECKABLE);
    lv_obj_add_event_cb(set_ui.btn_wifi, button_event_cb, LV_EVENT_CLICKED, (void *)EVENT_SET_WIFI);

    // WiFi 按钮标签
    lv_obj_t *wifi_label = lv_label_create(set_ui.btn_wifi);
    lv_obj_center(wifi_label);
    lv_label_set_text(wifi_label, "WiFi");
    lv_obj_set_style_text_font(wifi_label, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(wifi_label, lv_color_hex(0x1a1a1a), 0);

    lv_obj_t *btn_get_time = lv_button_create(page->root);
    lv_obj_set_size(btn_get_time, 180, 40);
    lv_obj_align_to(btn_get_time, set_ui.btn_wifi, LV_ALIGN_OUT_BOTTOM_MID, 0, 10);
    lv_obj_set_style_bg_color(btn_get_time, INDIGO_BLUE, 0);
    lv_obj_set_style_radius(btn_get_time, 10, 0);
    lv_obj_set_style_border_width(btn_get_time, 0, 0);
    lv_obj_add_event_cb(btn_get_time, button_event_cb, LV_EVENT_CLICKED, (void *)EVENT_GET_TIME);

    // WiFi 按钮标签
    lv_obj_t *gettime_label = lv_label_create(btn_get_time);
    lv_obj_center(gettime_label);
    lv_label_set_text(gettime_label, "Get Time");
    lv_obj_set_style_text_font(gettime_label, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(gettime_label, lv_color_hex(0x1a1a1a), 0);

    // 第一次进入页面时，默认选中 WiFi 设置按钮
    lv_obj_add_state(set_ui.btn_wifi, LV_STATE_CHECKED);
    lv_obj_send_event(set_ui.btn_wifi, LV_EVENT_CLICKED, (void *)EVENT_SET_WIFI);
}

/*********Timer Manger*********/
static void timer_manager_callback(lv_timer_t *timer)
{
    Page *page = current_page;
    if (page->page_timer && page->timer_interval > 0 && page->is_created)
    {
        page->timer_counter += 10;
        if (page->timer_counter >= page->timer_interval)
        {
            page->timer_counter = 0;
            page->page_timer(timer);
        }
    }
}

static void start_timer_callback(lv_timer_t *timer)
{
    for (int i = 0; i < 6; i++)
    {
        uint32_t bit = (1 << i);
        if (init_progress & bit)
        {
            if (init_error & bit)
            {
                lv_label_set_text(start_ui.label_icon[i], LV_SYMBOL_CLOSE);
                lv_obj_set_style_text_color(start_ui.label_icon[i], lv_color_hex(0xFF4500), 0);
                lv_label_set_text(start_ui.label_status[i], "FAIL");
                lv_obj_set_style_text_color(start_ui.label_status[i], lv_color_hex(0xFF4500), 0);
            }
            else
            {
                lv_label_set_text(start_ui.label_icon[i], LV_SYMBOL_OK);
                lv_obj_set_style_text_color(start_ui.label_icon[i], GREEN, 0);
                lv_label_set_text(start_ui.label_status[i], "OK");
                lv_obj_set_style_text_color(start_ui.label_status[i], GREEN, 0);
            }
        }
    }

    uint32_t all_bits = ERROR_LCD | ERROR_TOUCH | ERROR_LORA | ERROR_GPS | ERROR_ETH | ERROR_ESP32C6;
    if ((init_progress & all_bits) == all_bits)
    {
        lv_label_set_text(start_ui.label_status_text, "All devices initialized");
        lv_obj_set_style_text_color(start_ui.label_status_text, GREEN, 0);
        switch_to_page(&page_list[PAGE_HOME]);
    }
}

static void home_timer_callback(lv_timer_t *timer)
{
    lv_label_set_text_fmt(home_ui.home_time_label, "%02d:%02d", timeinfo.tm_hour, timeinfo.tm_min);
    lv_label_set_text_fmt(home_ui.home_date_label, "%02d/%02d  %s", timeinfo.tm_mon + 1, timeinfo.tm_mday, weekdays[timeinfo.tm_wday]);

    // GPS indicator
    if (home_ui.home_gps_icon)
        lv_obj_set_style_text_color(home_ui.home_gps_icon, gps.location.isValid() ? GREEN : LITTER_GREY, 0);

    // WiFi indicator & settings page update (every ~5s to reduce AT traffic)
    static uint8_t cnt = 0;
    if (++cnt >= 5)
    {
        cnt = 0;
        bool wifi_ok = false;

        String resp;
        wifi_ok = esp32c6_at.sendCmd("AT+CWJAP?", resp, 300) && resp.indexOf("+CWJAP:\"") >= 0;
        if (wifi_ok && set_ui.wifi_ip)
        {
            String ip;
            if (esp32c6_at.getIP(ip))
            {
                lv_label_set_text(set_ui.wifi_ip, ip.c_str());
                lv_obj_set_style_text_color(set_ui.wifi_ip, GREEN, 0);
            }
        }
        esp32c6_at.getNTPTime(&timeinfo);

        if (home_ui.home_wifi_icon)
            lv_obj_set_style_text_color(home_ui.home_wifi_icon, wifi_ok ? GREEN : LITTER_GREY, 0);
        if (set_ui.label_wifi_status)
        {
            lv_label_set_text(set_ui.label_wifi_status, wifi_ok ? "Connected" : "Disconnected");
            lv_obj_set_style_text_color(set_ui.label_wifi_status, wifi_ok ? GREEN : LITTER_GREY, 0);
        }
    }
}

static void lora_timer_callback(lv_timer_t *timer)
{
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
                lv_label_set_text(lora_ui.lora_meg_label, str.c_str());
            }
            else
            {
                Serial.print(F("failed, code "));
                Serial.println(transmissionState);
                lv_label_set_text(lora_ui.lora_meg_label, "Sent failed!");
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

                lv_label_set_text_fmt(lora_ui.lora_meg_label, "rssi:%.1f snr:%.1f\n data:%s", rssi, snr, str.c_str());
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

static void gps_timer_callback(lv_timer_t *timer)
{
    gps_data_t gps_data;
    while (GPS_SERIAL.available() > 0)
        gps.encode(GPS_SERIAL.read());

    if (gps.location.isValid())
    {
        gps_data.latitude = gps.location.lat();
        gps_data.longitude = gps.location.lng();
        lv_label_set_text_fmt(gps_ui.label_lat, "%f", gps_data.latitude);
        lv_label_set_text_fmt(gps_ui.label_lon, "%f", gps_data.longitude);
        Serial.printf("latitude: %f,longitude: %f\n", gps_data.latitude, gps_data.longitude);
    }
    if (gps.date.isValid())
    {
        gps_data.year = gps.date.year();
        gps_data.month = gps.date.month();
        gps_data.day = gps.date.day();
        Serial.printf("date: %04d-%02d-%02d\n", gps.date.year(), gps.date.month(), gps.date.day());
        lv_label_set_text_fmt(gps_ui.label_date, "%04d-%02d-%02d", gps_data.year, gps_data.month, gps_data.day);
    }
    if (gps.time.isValid())
    {
        gps_data.hour = gps.time.hour() + time_zone;
        gps_data.minute = gps.time.minute();
        gps_data.second = gps.time.second();
        Serial.printf("time: %02d:%02d:%02d\n", gps.time.hour(), gps.time.minute(), gps.time.second());
        lv_label_set_text_fmt(gps_ui.label_time, "%02d:%02d:%02d", gps_data.hour, gps_data.minute, gps_data.second);
    }
    if (gps.speed.isValid())
    {
        gps_data.speed = gps.speed.kmph();
        Serial.printf("speed: %f\n", gps.speed.kmph());
        lv_label_set_text_fmt(gps_ui.label_speed, "%.1f km/h", gps_data.speed);
    }
    if (gps.altitude.isValid())
    {
        gps_data.altitude = gps.altitude.meters();
        Serial.printf("altitude: %f\n", gps.altitude.meters());
        lv_label_set_text_fmt(gps_ui.label_alt, "%.1f m", gps_data.altitude);
    }
    if (gps.course.isValid())
    {
        gps_data.course = gps.course.deg();
        Serial.printf("course: %f\n", gps.course.deg());
        lv_label_set_text_fmt(gps_ui.label_course, "%.2f°", gps_data.course);
    }
    if (gps.satellites.isValid())
    {
        gps_data.sats = gps.satellites.value();
        Serial.printf("satellites: %d\n", gps.satellites.value());
        lv_label_set_text_fmt(gps_ui.label_sats, "%d", gps_data.sats);
    }
    if (gps.hdop.isValid())
    {
        gps_data.hdop = gps.hdop.hdop();
        Serial.printf("hdop: %.1f\n", gps.hdop.hdop());
        lv_label_set_text_fmt(gps_ui.label_dop, "%.1f", gps_data.hdop);
    }
}

static void eth_timer_callback(lv_timer_t *timer)
{
    if (!eth_connected)
    {
        return;
    }

    IPAddress ipaddr_addr;
    ipaddr_addr = ETH.localIP();
    String ipString = ipaddr_addr.toString();
    Serial.printf("IP: %s\n", ipString.c_str());
    lv_label_set_text(eth_ui.label_ip, ipString.c_str());

    lv_obj_set_style_text_color(eth_ui.label_status, lv_color_hex(0x00FF00), 0);
    lv_label_set_text(eth_ui.label_status, "Connected");
}

static void rs485_232_timer_callback(lv_timer_t *timer)
{
    static size_t last_time = 0;
    static int16_t rs_tx_count = 0;
    String send_text;
    int received_len = 0;
    if (is_rs485_232_tx == EVENT_RS485_232_TX)
    {
        if (millis() - last_time > 1000)
        {
            last_time = millis();
            rs_tx_count++;
            if (is_rs485_mode)
            {
                send_text = "RS485 Send: #" + String(rs_tx_count);
                RS485Serial.print(send_text);
                RS485Serial.flush();
                Serial.printf("RS485 Send: %s\n", send_text.c_str());
            }
            else
            {
                send_text = "RS232 Send: #" + String(rs_tx_count);
                RS232Serial.print(send_text);
                RS232Serial.flush();
                Serial.printf("RS232 Send: %s\n", send_text.c_str());
            }
            lv_textarea_set_placeholder_text(rs_ui.ta_send, send_text.c_str());
        }
    }

    if (is_rs485_mode)
    {
        received_len = Serial_handle_Receive(RS485Serial, rs485_rx_buf, rs485_buffer_index);
        if (received_len > 0)
        {
            Serial.printf("RS485 Receive: %s\n", String((char *)rs485_rx_buf).c_str());
            lv_textarea_add_text(rs_ui.ta_recv, String((char *)rs485_rx_buf).c_str());
            CLEAR_BUFFER(rs485_rx_buf); // 清空缓冲区
        }
    }
    else
    {
        received_len = Serial_handle_Receive(RS232Serial, rs232_rx_buf, rs232_buffer_index);
        if (received_len > 0)
        {
            Serial.printf("RS232 Receive: %s\n", String((char *)rs232_rx_buf).c_str());
            lv_textarea_add_text(rs_ui.ta_recv, String((char *)rs232_rx_buf).c_str());
            CLEAR_BUFFER(rs232_rx_buf); // 清空缓冲区
        }
    }

    lv_obj_scroll_to_view(rs_ui.ta_recv, LV_ANIM_ON);
}

static void gpio_timer_callback(lv_timer_t *timer)
{
    // ADC1/ADC2 (HP_ADC, GPIO22/23): calibration works correctly
    uint32_t adc1_mv = analogReadMilliVolts(ADC_1_PIN);
    float adc1_voltage = adc1_mv / 1000.0;
    float adc1_ma = adc1_mv / 160.0;

    uint32_t adc2_mv = analogReadMilliVolts(ADC_2_PIN);
    float adc2_voltage = adc2_mv / 1000.0;
    float adc2_ma = adc2_mv / 160.0;

    uint32_t fin_mv = analogReadMilliVolts(I_OUT_PIN);
    float fin_voltage = fin_mv / 1000.0;

// ADC3/ADC4 (ADC2/LP_ADC, GPIO54/53): two-point linear calibration
// 3.3V→raw≈1310, 5V→raw≈1613. Formula: V = 3.3 + (raw-1310) * 1.7 / 303
#define ADC2_SLOPE 0.00561f
#define ADC2_INTERCEPT -4.049f
    int adc3_raw = analogRead(ADC_3_PIN);
    int adc4_raw = analogRead(ADC_4_PIN);
    float adc3_voltage = adc3_raw * ADC2_SLOPE + ADC2_INTERCEPT;
    float adc4_voltage = adc4_raw * ADC2_SLOPE + ADC2_INTERCEPT;
    if (adc3_voltage < 0)
        adc3_voltage = 0;
    if (adc4_voltage < 0)
        adc4_voltage = 0;

    // Serial.printf("ADC1: %.2fmA, %.2fV\n", adc1_ma, adc1_voltage);
    // Serial.printf("ADC2: %.2fmA, %.2fV\n", adc2_ma, adc2_voltage);
    // Serial.printf("ADC3: raw=%d, %.2fV\n", adc3_raw, adc3_voltage);
    // Serial.printf("ADC4: raw=%d, %.2fV\n", adc4_raw, adc4_voltage);
    // Serial.printf("FIN_VO: %.2fV\n",fin_voltage);

    char adc1_text[32];
    snprintf(adc1_text, sizeof(adc1_text), "ADC1:%.2fmA", adc1_ma);
    lv_label_set_text(gpio_ui.label_adc1, adc1_text);

    char adc2_text[32];
    snprintf(adc2_text, sizeof(adc2_text), "ADC2:%.2fmA", adc2_ma);
    lv_label_set_text(gpio_ui.label_adc2, adc2_text);

    char adc3_text[32];
    snprintf(adc3_text, sizeof(adc3_text), "ADC3:%.2fV", adc3_voltage);
    lv_label_set_text(gpio_ui.label_adc3, adc3_text);

    char adc4_text[32];
    snprintf(adc4_text, sizeof(adc4_text), "ADC4:%.2fV", adc4_voltage);
    lv_label_set_text(gpio_ui.label_adc4, adc4_text);

    char fin_text[32];
    snprintf(fin_text, sizeof(fin_text), "Fin_V:%.2fV", fin_voltage);
    lv_label_set_text(gpio_ui.label_fin_volt, fin_text);

    for (int i = 0; i < sizeof(gpio_pin_list) / sizeof(gpio_pin_list[0]); i++)
    {
        pinMode(gpio_pin_list[i], INPUT);
        int gpio_value = digitalRead(gpio_pin_list[i]);
        lv_label_set_text(gpio_ui.label_gpio[i], gpio_value == HIGH ? "HIGH" : "LOW");
        if (gpio_value == HIGH)
        {
            lv_obj_set_style_bg_color(gpio_ui.btn_gpio[i], GREEN, 0);
        }
        else
        {
            lv_obj_set_style_bg_color(gpio_ui.btn_gpio[i], INDIGO_BLUE, 0);
        }
    }
}

static void set_timer_callback(lv_timer_t *timer)
{
    bool wifi_ok = false;
    String resp;
    wifi_ok = esp32c6_at.sendCmd("AT+CWJAP?", resp, 300) && resp.indexOf("+CWJAP:\"") >= 0;
    if (wifi_ok)
    {
        String ip;
        if (esp32c6_at.getIP(ip))
        {
            lv_label_set_text(set_ui.wifi_ip, ip.c_str());
            lv_obj_set_style_text_color(set_ui.wifi_ip, GREEN, 0);
        }
        lv_label_set_text(set_ui.label_wifi_status, "Connected");
        lv_obj_set_style_text_color(set_ui.label_wifi_status, GREEN, 0);
    }
    else
    {
        lv_label_set_text(set_ui.label_wifi_status, "Disconnected");
        lv_obj_set_style_text_color(set_ui.label_wifi_status, LITTER_GREY, 0);
        lv_label_set_text(set_ui.wifi_ip, ". . . .");
        lv_obj_set_style_text_color(set_ui.wifi_ip, LITTER_GREY, 0);
    }
}

/*********Pgae Manger*********/
void switch_to_page(Page *page)
{
    if (page == nullptr)
    {
        Serial.println("switch_to_page: page is nullptr");
        return;
    }

    if (page->id < 0 || page->id >= PAGE_SIZE)
    {
        Serial.println("switch_to_page: invalid page ID");
        return;
    }

    if (current_page != nullptr)
    {
        last_page = current_page;
    }
    current_page = page;
    Serial.printf("switch_to_page: %d->%d\n", last_page ? last_page->id : -1, current_page->id);

    if (last_page && last_page->on_leave)
    {
        last_page->on_leave(last_page);
    }

    if (current_page->on_enter)
    {
        current_page->on_enter(current_page);
    }
}

static void page_on_destroy(Page *page)
{
    Serial.printf("page_on_destroy: %d\n", page->id);
}

static void page_on_enter(Page *page)
{
    Serial.printf("page_on_enter: %d\n", page->id);
    if (!page)
        return;

    if (page->is_created == false)
    {
        page->is_created = true;
        page->on_create(page);
    }
    page->timer_counter = 0;

    lv_screen_load(page->root);
}

static void page_on_leave(Page *page)
{
    Serial.printf("page_on_leave: %d\n", page->id);
    if (!page)
        return;

    if (page->id == PAGE_HOME)
        return;
    else if (page->id == PAGE_SET)
        return;

    lv_obj_clean(page->root);
    page->is_created = false;
}

/*********Pgae Event*********/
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
    char btn_text[16];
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
        case EVENT_RS485_232_MODE:
            if (is_rs485_mode)
            {
                is_rs485_mode = false;
                lv_label_set_text(rs_ui.label_mode, "Mode: RS232");
            }
            else
            {
                is_rs485_mode = true;
                lv_label_set_text(rs_ui.label_mode, "Mode: RS485");
            }
            break;
        case EVENT_RS485_232_TX:
            checked = lv_obj_has_state(obj, LV_STATE_CHECKED);
            is_rs485_232_tx = checked ? EVENT_RS485_232_TX : EVENT_NONE;
            if (is_rs485_232_tx == EVENT_RS485_232_TX)
                lv_label_set_text(rs_ui.label_status, "Data sent");
            else
                lv_label_set_text(rs_ui.label_status, "Ready");
            break;
        case EVENT_RS485_232_CLEAN:
            lv_textarea_set_text(rs_ui.ta_recv, "");
            lv_label_set_text(rs_ui.label_status, "Receive area cleared");
            break;
        case EVENT_RELAY_SWITCH:
            checked = lv_obj_has_state(obj, LV_STATE_CHECKED);
            if (checked)
            {
                pinMode(RELAY_PIN, OUTPUT);
                digitalWrite(RELAY_PIN, LOW);
                Serial.printf("Relay PIN:%d\n", digitalRead(RELAY_PIN));
            }
            else
            {
                pinMode(RELAY_PIN, OUTPUT);
                digitalWrite(RELAY_PIN, HIGH);
                Serial.printf("Relay PIN:%d\n", digitalRead(RELAY_PIN));
            }
            break;
        case EVENT_SET_WIFI:
            checked = lv_obj_has_state(obj, LV_STATE_CHECKED);
            if (checked)
            {
                esp32c6_at.setWifiMode(ESP32C6_WIFI_MODE_STATION);
                if (esp32c6_at.connectWifi(WIFI_SSID, WIFI_PASSWORD))
                {
                    String ip;
                    esp32c6_at.getIP(ip);
                    lv_label_set_text_fmt(set_ui.wifi_ip, "%s", ip.c_str());
                    lv_obj_set_style_text_color(set_ui.wifi_ip, lv_color_hex(0x00FF00), 0);
                    lv_label_set_text(set_ui.label_wifi_status, "Connected");
                    lv_obj_set_style_text_color(set_ui.label_wifi_status, GREEN, 0);
                }
                else
                {
                    lv_label_set_text(set_ui.wifi_ip, "Connection failed");
                    lv_obj_set_style_text_color(set_ui.wifi_ip, lv_color_hex(0xFF0000), 0);
                    lv_label_set_text(set_ui.label_wifi_status, "Failed");
                    lv_obj_set_style_text_color(set_ui.label_wifi_status, lv_color_hex(0xFF0000), 0);
                }
            }
            else
            {

                esp32c6_at.disconnectWifi();
            }

            break;
        case EVENT_GET_TIME:

            if (esp32c6_at.getNTPTime(&timeinfo))
            {
                Serial.printf("Time: %02d:%02d:%02d\n", timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
                Serial.printf("Date: %d/%02d/%02d\n", timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday);
            }
            else
            {
                Serial.println("getNTPTime failed");
            }
            break;
        }
        break;

    default:
        break;
    }
}

static void scroll_event_cb(lv_event_t *e)
{
    static lv_point_t start_point;
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
    if (LV_EVENT_SCROLL == code)
    {
        int32_t scroll_x = lv_obj_get_scroll_x(obj);
        int32_t max_left = lv_obj_get_scroll_left(obj);
        int32_t max_right = lv_obj_get_scroll_right(obj);

        // Serial.printf("scroll_x: %d, max_left: %d, max_right: %d\n", scroll_x, max_left, max_right);

        float currernt_x_percentage = (float)scroll_x * 1.0 / (max_left + max_right) * 1.0;
        currernt_x_percentage > 1.0 ? currernt_x_percentage = 1.0 : currernt_x_percentage;
        currernt_x_percentage < 0.0 ? currernt_x_percentage = 0.0 : currernt_x_percentage;

        lv_area_t cont_a;
        lv_obj_get_coords(obj, &cont_a);
        int32_t cont_x_center = cont_a.x1 + lv_area_get_width(&cont_a) / 2;

        int32_t r = lv_obj_get_width(obj) / 2; // 圆形轨迹半径
        int32_t i;
        int32_t child_cnt = (int32_t)lv_obj_get_child_count(obj);
        for (int i = 0; i < child_cnt; i++)
        {
            lv_obj_t *child = lv_obj_get_child(obj, i);
            lv_area_t child_a;
            lv_obj_get_coords(child, &child_a);

            int32_t child_x_center = child_a.x1 + lv_area_get_height(&child_a) / 2;
            int32_t diff_x = child_x_center - cont_x_center;
            diff_x = LV_ABS(diff_x);

            int32_t y;
            if (diff_x >= r)
            {
                y = r;
            }
            else
            {
                /*Use Pythagoras theorem to get x from radius and y*/
                uint32_t x_sqr = r * r - diff_x * diff_x;
                lv_sqrt_res_t res;
                lv_sqrt(x_sqr, &res, 0x8000); /*Use lvgl's built in sqrt root function*/
                y = r - res.i;
            }

            lv_obj_set_style_translate_y(child, y, 0);
            lv_opa_t opa = (lv_opa_t)lv_map(y, 0, r, LV_OPA_TRANSP, LV_OPA_COVER);
            lv_obj_set_style_opa(child, LV_OPA_COVER - opa, 0);
        }
    }
    else if (LV_EVENT_SCROLL_END == code)
    {
        if (home_ui.app_page_ball_moved)
        {
            int32_t scroll_x = lv_obj_get_scroll_x(obj);
            int32_t max_left = lv_obj_get_scroll_left(obj);
            int32_t max_right = lv_obj_get_scroll_right(obj);

            int32_t total_scroll_range = max_left + max_right;
            float scroll_percentage = (float)scroll_x / (float)total_scroll_range;
            if (scroll_percentage < 0.0)
                scroll_percentage = 0.0;
            if (scroll_percentage > 1.0)
                scroll_percentage = 1.0;

            current_app_index = (int8_t)(scroll_percentage * (APP_SIZE - 1) + 0.5);

            if (current_app_index < 0)
                current_app_index = 0;
            if (current_app_index >= APP_SIZE)
                current_app_index = APP_SIZE - 1;

            Serial.printf("Current app index: %d\n", current_app_index);
            // Stop any existing animation, start fresh from current position
            lv_anim_del(home_ui.app_page_ball_moved, NULL);
            int32_t end_x = current_app_index * 20;
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, home_ui.app_page_ball_moved);
            lv_anim_set_values(&a, lv_obj_get_x(home_ui.app_page_ball_moved), end_x);
            lv_anim_set_time(&a, 200);
            lv_anim_set_exec_cb(&a, (lv_anim_exec_xcb_t)lv_obj_set_x);
            lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
            lv_anim_start(&a);
            last_app_index = current_app_index;
        }
    }
}

static void app_icon_event_cb(lv_event_t *e)
{
    lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
    lv_event_code_t code = lv_event_get_code(e);
    int id = (int)lv_obj_get_user_data(obj);

    log_d("app_icon_event_cb %d", code);
    log_d("id %d", id);

    if (code == LV_EVENT_CLICKED)
    {
        switch (id)
        {
        case APP_LORA:
            switch_to_page(&page_list[PAGE_LORA]);
            break;
        case APP_GPS:
            switch_to_page(&page_list[PAGE_GPS]);
            break;
        case APP_ETH:
            switch_to_page(&page_list[PAGE_ETH]);
            break;
        case APP_RS485_232:
            switch_to_page(&page_list[PAGE_RS485_232]);
            break;
        case APP_GPIO:
            switch_to_page(&page_list[PAGE_GPIO]);
            break;
        case APP_SET:
            switch_to_page(&page_list[PAGE_SET]);
            break;
            break;
        }
    }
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
                lv_label_set_text_fmt(lora_ui.lora_meg_label, "Freq: %.1f MHz", freq);
            }
            else
            {
                Serial.printf("Failed to set frequency, code: %d\n", state);
                lv_label_set_text(lora_ui.lora_meg_label, "Set freq failed!");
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
                lv_label_set_text_fmt(lora_ui.lora_meg_label, "BW: %.1f kHz", bw);
            }
            else
            {
                Serial.printf("Failed to set bandwidth, code: %d\n", state);
                lv_label_set_text(lora_ui.lora_meg_label, "Set BW failed!");
            }
            break;
        case EVENT_LORA_SF:
            sf = index + 5;
            state = radio.setSpreadingFactor(sf);
            if (state == RADIOLIB_ERR_NONE)
            {
                Serial.printf("Spreading factor set to SF%d\n", sf);
                lv_label_set_text_fmt(lora_ui.lora_meg_label, "SF: SF%d", sf);
            }
            else
            {
                Serial.printf("Failed to set spreading factor, code: %d\n", state);
                lv_label_set_text(lora_ui.lora_meg_label, "Set SF failed!");
            }
            break;
        case EVENT_LORA_CR:
            cr = index + 4;
            state = radio.setCodingRate(cr);
            if (state == RADIOLIB_ERR_NONE)
            {
                Serial.printf("Coding rate set to %d\n", cr);
                lv_label_set_text_fmt(lora_ui.lora_meg_label, "CR: %d", cr);
            }
            else
            {
                Serial.printf("Failed to set coding rate, code: %d\n", state);
                lv_label_set_text(lora_ui.lora_meg_label, "Set CR failed!");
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
                lv_label_set_text_fmt(lora_ui.lora_meg_label, "Power: %d dBm", power);
            }
            else
            {
                Serial.printf("Failed to set output power, code: %d\n", state);
                lv_label_set_text(lora_ui.lora_meg_label, "Set power failed!");
            }
            break;

        default:
            break;
        }
        Serial.printf("freq: %.1f MHz, BW: %.1f kHz, SF: SF%d, CR: %d, Power: %d dBm\n", freq, bw, sf, cr, power);
    }
}