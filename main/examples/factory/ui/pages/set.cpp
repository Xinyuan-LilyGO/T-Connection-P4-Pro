#include "common.h"

#include <pins.hpp>
#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_app_desc.h>
#include <esp_chip_info.h>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_system.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

static void factory_settings_open_wifi(lv_obj_t *parent);
static void factory_settings_open_info(lv_obj_t *parent);
static void factory_settings_close_details();
static void factory_settings_refresh_details();

/*
 * The factory display is 480x222 in its logical (rotated) orientation.  The
 * settings page uses the full canvas for the controls and keeps a clear
 * on/off state for every toggle.
 */
enum {
    SET_CARD = 0x202B32,
    SET_TRACK = 0x2A363D,
    SET_WIFI = 0x66D8FF,
    SET_BLE = 0xB9A7FF,
    SET_RELAY = 0xFFB86C,
};

struct toggle_binding_t {
    lv_obj_t *status;
    uint32_t accent;
    lv_obj_t *control;
};

static toggle_binding_t s_wifi_binding{};
static toggle_binding_t s_ble_binding{};
static toggle_binding_t s_relay_binding{};
static lv_obj_t *s_brightness_value;

namespace {
constexpr char TAG[] = "factory_settings";
constexpr gpio_num_t kRelayPin = static_cast<gpio_num_t>(RELAY_PIN);
constexpr unsigned kRelayOnLevel = 0;
constexpr unsigned kRelayOffLevel = 1;
constexpr ledc_mode_t kBacklightMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kBacklightTimer = LEDC_TIMER_0;
constexpr ledc_channel_t kBacklightChannel = LEDC_CHANNEL_0;
constexpr ledc_timer_bit_t kBacklightResolution = LEDC_TIMER_10_BIT;
constexpr uint32_t kBacklightMaxDuty = (1u << 10) - 1u;
constexpr uint32_t kBacklightFrequencyHz = 20000;

bool s_relay_ready;
bool s_backlight_ready;
uint8_t s_brightness = 72;

esp_err_t initialize_relay()
{
    if (s_relay_ready)
        return ESP_OK;

    // The relay input is active low. Preload OFF before switching the pin to
    // output so opening the settings page cannot energize the relay briefly.
    esp_err_t error = gpio_set_level(kRelayPin, kRelayOffLevel);
    if (error != ESP_OK)
        return error;

    gpio_config_t config{};
    config.pin_bit_mask = uint64_t{1} << static_cast<unsigned>(kRelayPin);
    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    error = gpio_config(&config);
    if (error == ESP_OK)
        s_relay_ready = true;
    return error;
}

esp_err_t set_relay(bool enabled)
{
    if (!s_relay_ready)
        return ESP_ERR_INVALID_STATE;
    return gpio_set_level(kRelayPin, enabled ? kRelayOnLevel : kRelayOffLevel);
}

esp_err_t initialize_backlight()
{
    if (s_backlight_ready)
        return ESP_OK;

    ledc_timer_config_t timer{};
    timer.speed_mode = kBacklightMode;
    timer.duty_resolution = kBacklightResolution;
    timer.timer_num = kBacklightTimer;
    timer.freq_hz = kBacklightFrequencyHz;
    timer.clk_cfg = LEDC_AUTO_CLK;
    esp_err_t error = ledc_timer_config(&timer);
    if (error != ESP_OK)
        return error;

    ledc_channel_config_t channel{};
    channel.gpio_num = LCD_BL_IO;
    channel.speed_mode = kBacklightMode;
    channel.channel = kBacklightChannel;
    channel.intr_type = LEDC_INTR_DISABLE;
    channel.timer_sel = kBacklightTimer;
    channel.duty = (static_cast<uint32_t>(s_brightness) * kBacklightMaxDuty) / 100u;
    channel.hpoint = 0;
    error = ledc_channel_config(&channel);
    if (error == ESP_OK)
        s_backlight_ready = true;
    return error;
}

esp_err_t set_backlight(uint8_t brightness)
{
    if (!s_backlight_ready)
        return ESP_ERR_INVALID_STATE;
    brightness = std::clamp<uint8_t>(brightness, 10, 100);
    // Full brightness is a steady ON level, with no narrow PWM OFF pulses.
    // ledc_update_duty() re-enables PWM when moving below 100% again.
    if (brightness == 100)
        return ledc_stop(kBacklightMode, kBacklightChannel, LCD_BL_ON_LEVEL);
    const uint32_t duty = (static_cast<uint32_t>(brightness) * kBacklightMaxDuty) / 100u;
    esp_err_t error = ledc_set_duty(kBacklightMode, kBacklightChannel, duty);
    if (error != ESP_OK)
        return error;
    return ledc_update_duty(kBacklightMode, kBacklightChannel);
}
} // namespace

static lv_obj_t *settings_card(lv_obj_t *root, int x, int y, int width,
                                int height)
{
    lv_obj_t *card = ui_surface(root, x, y, width, height, SET_CARD);
    lv_obj_set_style_radius(card, 10, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(UI_BORDER), 0);
    return card;
}

static lv_obj_t *settings_section_title(lv_obj_t *parent, const char *text,
                                         uint32_t color)
{
    lv_obj_t *title = ui_label(parent, text, &lv_font_montserrat_12, color);
    lv_obj_set_pos(title, 14, 8);
    lv_obj_set_style_text_letter_space(title, 1, 0);
    return title;
}

static lv_obj_t *settings_switch(lv_obj_t *parent, int x, int y,
                                  uint32_t accent)
{
    lv_obj_t *sw = lv_switch_create(parent);
    lv_obj_remove_style_all(sw);
    lv_obj_set_size(sw, 48, 22);
    lv_obj_set_pos(sw, x, y);
    lv_obj_set_style_radius(sw, 11, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, lv_color_hex(SET_TRACK), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(sw, 11, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sw, lv_color_hex(accent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(sw, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER,
                          static_cast<lv_style_selector_t>(LV_PART_INDICATOR) | LV_STATE_CHECKED);
    // LVGL derives the knob diameter from the switch height.  Remove the
    // extra knob padding so it does not grow beyond the track.
    lv_obj_set_style_pad_all(sw, 0, LV_PART_KNOB);
    lv_obj_set_style_radius(sw, 11, LV_PART_KNOB);
    lv_obj_set_style_bg_color(sw, lv_color_hex(UI_TEXT), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_KNOB);
    return sw;
}

static void update_toggle_status(const toggle_binding_t *binding,
                                 lv_obj_t *sw)
{
    const bool enabled = lv_obj_has_state(sw, LV_STATE_CHECKED);
    if (binding->status != nullptr) {
        lv_label_set_text(binding->status, enabled ? "ON" : "OFF");
        lv_obj_set_style_text_color(binding->status,
                                    lv_color_hex(enabled
                                                      ? binding->accent
                                                      : static_cast<uint32_t>(UI_MUTED)),
                                    0);
    }
}

static void refresh_connectivity()
{
    const auto state = factory_status::radio_status();
    const auto refresh = [](toggle_binding_t &binding, bool requested, bool active,
                            bool stopped, esp_err_t error) {
        if (binding.control == nullptr)
            return;
        if (requested)
            lv_obj_add_state(binding.control, LV_STATE_CHECKED);
        else
            lv_obj_remove_state(binding.control, LV_STATE_CHECKED);
        const char *text = !requested && stopped ? "OFF" : error != ESP_OK ? "ERR" :
                           active && requested ? "ON" : "WAIT";
        lv_label_set_text(binding.status, text);
        lv_obj_set_style_text_color(binding.status,
            lv_color_hex(active && requested ? binding.accent : static_cast<uint32_t>(UI_MUTED)), 0);
    };
    refresh(s_wifi_binding, state.wifi_requested, state.wifi_connected,
            !state.wifi_started, state.wifi_error);
    refresh(s_ble_binding, state.ble_requested, state.ble_enabled,
            !state.ble_enabled, state.ble_error);
}

static void toggle_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED)
        return;
    auto *binding = static_cast<toggle_binding_t *>(lv_event_get_user_data(event));
    if (binding == nullptr)
        return;

    lv_obj_t *sw = lv_event_get_target_obj(event);
    if (binding == &s_wifi_binding || binding == &s_ble_binding) {
        const bool enabled = lv_obj_has_state(sw, LV_STATE_CHECKED);
        if (binding == &s_wifi_binding)
            factory_status::set_wifi_enabled(enabled);
        else
            factory_status::set_ble_enabled(enabled);
        refresh_connectivity();
        return;
    }
    if (binding == &s_relay_binding) {
        const bool enabled = lv_obj_has_state(sw, LV_STATE_CHECKED);
        const esp_err_t error = set_relay(enabled);
        if (error != ESP_OK) {
            ESP_LOGW(TAG, "relay GPIO%d update failed: %s", static_cast<int>(kRelayPin),
                     esp_err_to_name(error));
            lv_label_set_text(binding->status, "ERR");
            lv_obj_set_style_text_color(binding->status, lv_color_hex(UI_MUTED), 0);
            return;
        }
    }
    update_toggle_status(binding, sw);
}

static void brightness_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED ||
        s_brightness_value == nullptr)
        return;
    lv_obj_t *slider = lv_event_get_target_obj(event);
    const int value = std::clamp<int>(lv_slider_get_value(slider), 10, 100);
    const esp_err_t error = set_backlight(static_cast<uint8_t>(value));
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "backlight update failed: %s", esp_err_to_name(error));
        lv_slider_set_value(slider, s_brightness, LV_ANIM_OFF);
        return;
    }
    s_brightness = static_cast<uint8_t>(value);
    lv_label_set_text_fmt(s_brightness_value, "%d%%", value);
}

static void connectivity_card(lv_obj_t *root)
{
    lv_obj_t *card = settings_card(root, 8, 10, 228, 90);
    settings_section_title(card, "CONNECTIVITY", UI_STATUS);

    lv_obj_t *wifi = ui_label(card, LV_SYMBOL_WIFI "  Wi-Fi",
                              &lv_font_montserrat_14, UI_TEXT);
    lv_obj_set_pos(wifi, 14, 31);
    lv_obj_t *wifi_status = ui_label(card, "OFF", &lv_font_montserrat_12, UI_MUTED);
    lv_obj_set_pos(wifi_status, 126, 34);
    lv_obj_t *wifi_switch = settings_switch(card, 166, 29, SET_WIFI);

    lv_obj_t *ble = ui_label(card, LV_SYMBOL_BLUETOOTH "  BLE",
                             &lv_font_montserrat_14, UI_TEXT);
    lv_obj_set_pos(ble, 14, 59);
    lv_obj_t *ble_status = ui_label(card, "OFF", &lv_font_montserrat_12, UI_MUTED);
    lv_obj_set_pos(ble_status, 126, 62);
    lv_obj_t *ble_switch = settings_switch(card, 166, 57, SET_BLE);

    s_wifi_binding = {wifi_status, SET_WIFI, wifi_switch};
    s_ble_binding = {ble_status, SET_BLE, ble_switch};
    refresh_connectivity();
    lv_obj_add_event_cb(wifi_switch, toggle_event, LV_EVENT_VALUE_CHANGED,
                        &s_wifi_binding);
    lv_obj_add_event_cb(ble_switch, toggle_event, LV_EVENT_VALUE_CHANGED,
                        &s_ble_binding);
}

static void relay_card(lv_obj_t *root)
{
    lv_obj_t *card = settings_card(root, 244, 10, 228, 90);
    settings_section_title(card, "OUTPUT", UI_STATUS);

    lv_obj_t *relay = ui_label(card, LV_SYMBOL_POWER "  Relay",
                               &lv_font_montserrat_14, UI_TEXT);
    lv_obj_set_pos(relay, 14, 31);
    lv_obj_t *relay_status = ui_label(card, "OFF", &lv_font_montserrat_12, UI_MUTED);
    lv_obj_set_pos(relay_status, 126, 34);
    s_relay_binding = {relay_status, SET_RELAY, nullptr};
    const bool relay_ready = initialize_relay() == ESP_OK;
    lv_obj_t *relay_switch = settings_switch(card, 166, 29, SET_RELAY);
    if (!relay_ready) {
        lv_obj_add_state(relay_switch, LV_STATE_DISABLED);
        lv_label_set_text(relay_status, "ERR");
    }
    lv_obj_add_event_cb(relay_switch, toggle_event, LV_EVENT_VALUE_CHANGED,
                        &s_relay_binding);

    lv_obj_t *detail = ui_label(card, "GPIO36  /  active low",
                                &lv_font_montserrat_12, UI_MUTED);
    lv_obj_set_pos(detail, 14, 62);
}

static void brightness_card(lv_obj_t *root)
{
    lv_obj_t *card = settings_card(root, 8, 108,
                                    lv_display_get_horizontal_resolution(NULL) - 16,
                                    42);
    lv_obj_t *title = ui_label(card, LV_SYMBOL_IMAGE "  Brightness",
                               &lv_font_montserrat_14, UI_TEXT);
    lv_obj_set_pos(title, 14, 12);

    lv_obj_t *slider = lv_slider_create(card);
    lv_obj_remove_style_all(slider);
    // Reserve a fixed 48px value column and clearance for the knob at both ends.
    lv_obj_set_size(slider, 244, 9);
    lv_obj_set_pos(slider, 140, 16);
    lv_slider_set_range(slider, 10, 100);
    lv_slider_set_value(slider, s_brightness, LV_ANIM_OFF);
    lv_obj_set_style_radius(slider, 5, LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, lv_color_hex(SET_TRACK), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(slider, 5, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, lv_color_hex(UI_ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(slider, 10, LV_PART_KNOB);
    lv_obj_set_style_pad_all(slider, 4, LV_PART_KNOB);
    lv_obj_set_style_bg_color(slider, lv_color_hex(UI_TEXT), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_ext_click_area(slider, 10);
    s_brightness_value = ui_label(card, "", &lv_font_montserrat_14, UI_ACCENT);
    lv_obj_set_width(s_brightness_value, 48);
    lv_obj_set_style_text_align(s_brightness_value, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text_fmt(s_brightness_value, "%u%%", s_brightness);
    lv_obj_align(s_brightness_value, LV_ALIGN_RIGHT_MID, -12, 0);
    lv_obj_add_event_cb(slider, brightness_event, LV_EVENT_VALUE_CHANGED, NULL);
}

// Wi-Fi selection, password keyboard and device-information views.
namespace
{
    constexpr uint32_t kBlue = 0x66D8FF;
    constexpr uint32_t kError = 0xFFB86C;

    struct Details
    {
        lv_obj_t *root{};
        lv_obj_t *wifi{};
        lv_obj_t *info{};
        lv_obj_t *editor{};
        lv_obj_t *network{};
        lv_obj_t *scan{};
        lv_obj_t *password_value{};
        lv_obj_t *message{};
        lv_obj_t *connection{};
        lv_obj_t *connect{};
        lv_obj_t *input{};
        lv_obj_t *keyboard{};
        lv_obj_t *editor_title{};
        lv_obj_t *visibility{};
        lv_obj_t *visibility_label{};
        bool password_overridden{};
        uint32_t scan_generation{};
        uint32_t connection_generation{};
        uint16_t network_count{};
        factory_status::WifiNetwork networks[factory_status::WIFI_SCAN_MAX_NETWORKS]{};
        char ssid[33]{};
        char network_text[33]{}; // LVGL dropdown custom text retains its pointer.
        char password[65]{};
    } s;

    // Ten columns give letter keys about 44px of width at the native resolution.
    // Reserve the USER modes for this editor; standard keyboard maps stay unchanged.
    const char *lower_map[] = {
        "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
        "a", "s", "d", "f", "g", "h", "j", "k", "l", LV_SYMBOL_BACKSPACE, "\n",
        "ABC", "z", "x", "c", "v", "b", "n", "m", "_", ".", "\n",
        "1#", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, ""};
    const char *upper_map[] = {
        "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
        "A", "S", "D", "F", "G", "H", "J", "K", "L", LV_SYMBOL_BACKSPACE, "\n",
        "abc", "Z", "X", "C", "V", "B", "N", "M", "_", ".", "\n",
        "1#", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, ""};
    const char *symbol_map[] = {
        "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
        "!", "@", "#", "$", "%", "&", "*", "-", "+", LV_SYMBOL_BACKSPACE, "\n",
        "abc", "(", ")", "[", "]", "/", ":", ";", "'", "\"", "\n",
        "2/2", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, ""};
    const char *extra_map[] = {
        "~", "`", "^", "=", "_", "|", "\\", "{", "}", "?", "\n",
        ",", "@", "#", "$", "%", "&", "*", "-", "+", LV_SYMBOL_BACKSPACE, "\n",
        "abc", "(", ")", "[", "]", "/", ":", ";", "<", ">", "\n",
        "1/2", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, ""};
    constexpr auto K1 = static_cast<lv_buttonmatrix_ctrl_t>(LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT | 1);
    constexpr auto K2 = static_cast<lv_buttonmatrix_ctrl_t>(LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT | 2);
    constexpr auto K4 = static_cast<lv_buttonmatrix_ctrl_t>(LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT | 4);
    const lv_buttonmatrix_ctrl_t key_controls[] = {
        K1, K1, K1, K1, K1, K1, K1, K1, K1, K1,
        K1, K1, K1, K1, K1, K1, K1, K1, K1, K1,
        K1, K1, K1, K1, K1, K1, K1, K1, K1, K1,
        K2, K1, K4, K1};

    lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y,
                    const lv_font_t *font = &lv_font_montserrat_14,
                    uint32_t color = UI_TEXT)
    {
        lv_obj_t *obj = ui_label(parent, text, font, color);
        lv_obj_set_pos(obj, x, y);
        return obj;
    }

    lv_obj_t *button(lv_obj_t *parent, const char *text, int x, int y,
                     int width, int height, lv_event_cb_t callback,
                     bool primary = false)
    {
        lv_obj_t *obj = lv_button_create(parent);
        lv_obj_remove_style_all(obj);
        lv_obj_set_pos(obj, x, y);
        lv_obj_set_size(obj, width, height);
        lv_obj_set_style_radius(obj, 8, 0);
        lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(obj, lv_color_hex(primary ? UI_ACCENT : UI_SURFACE), 0);
        lv_obj_set_style_bg_color(obj, lv_color_hex(UI_PRESSED), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(obj, 1, 0);
        lv_obj_set_style_border_color(obj, lv_color_hex(UI_BORDER), 0);
        lv_obj_set_style_border_color(obj, lv_color_hex(kBlue), LV_STATE_FOCUS_KEY);
        lv_obj_add_event_cb(obj, callback, LV_EVENT_CLICKED, nullptr);
        if (text[0])
        {
            lv_obj_t *caption = label(obj, text, 0, 0, &lv_font_montserrat_14,
                                      primary ? UI_BG : UI_TEXT);
            lv_obj_center(caption);
        }
        return obj;
    }

    void close_event(lv_event_t *) { factory_settings_close_details(); }

    void heading(lv_obj_t *parent, const char *title)
    {
        button(parent, LV_SYMBOL_LEFT " Settings", 8, 4, 110, 34, close_event);
        label(parent, title, 132, 12, &lv_font_montserrat_16);
    }

    void message(const char *text, uint32_t color = UI_MUTED)
    {
        lv_label_set_text(s.message, text);
        lv_obj_set_style_text_color(s.message, lv_color_hex(color), 0);
    }

    bool use_saved_password()
    {
        factory_status::WifiConnectionStatus status{};
        factory_status::wifi_connection_status(status);
        return !s.password_overridden && s.ssid[0] && !std::strcmp(s.ssid, status.saved_ssid);
    }

    void update_fields()
    {
        if (s.password[0])
            lv_label_set_text_fmt(s.password_value, "%u characters", static_cast<unsigned>(std::strlen(s.password)));
        else
            lv_label_set_text(s.password_value, use_saved_password() ? "Saved credentials" :
                              s.ssid[0] ? "Enter password" : "Select a network first");
    }

    void end_edit(bool commit)
    {
        if (commit)
        {
            const char *text = lv_textarea_get_text(s.input);
            const auto length = std::strlen(text);
            const auto limit = sizeof(s.password) - 1;
            if (length > limit)
            {
                lv_obj_set_style_border_color(s.input, lv_color_hex(kError), 0);
                lv_label_set_text(s.editor_title, "Password: max 64 bytes");
                return;
            }
            std::snprintf(s.password, sizeof(s.password), "%s", text);
            s.password_overridden = true;
            update_fields();
            message("", UI_MUTED);
        }
        lv_keyboard_set_textarea(s.keyboard, nullptr);
        lv_textarea_set_text(s.input, "");
        lv_obj_add_flag(s.editor, LV_OBJ_FLAG_HIDDEN);
    }

    void done_event(lv_event_t *) { end_edit(true); }
    void cancel_event(lv_event_t *) { end_edit(false); }

    void visibility_event(lv_event_t *)
    {
        const bool hidden = lv_textarea_get_password_mode(s.input);
        lv_textarea_set_password_mode(s.input, !hidden);
        lv_label_set_text(s.visibility_label, hidden ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN);
    }

    void key_event(lv_event_t *event)
    {
        const uint32_t index = lv_keyboard_get_selected_button(s.keyboard);
        if (index == LV_BUTTONMATRIX_BUTTON_NONE)
            return;
        const char *key = lv_keyboard_get_button_text(s.keyboard, index);
        if (!key)
            return;
        lv_keyboard_mode_t mode;
        if (std::strcmp(key, "ABC") == 0)
            mode = LV_KEYBOARD_MODE_USER_2;
        else if (std::strcmp(key, "abc") == 0)
            mode = LV_KEYBOARD_MODE_USER_1;
        else if (std::strcmp(key, "1#") == 0 || std::strcmp(key, "1/2") == 0)
            mode = LV_KEYBOARD_MODE_USER_3;
        else if (std::strcmp(key, "2/2") == 0)
            mode = LV_KEYBOARD_MODE_USER_4;
        else
        {
            lv_keyboard_def_event_cb(event);
            return;
        }
        lv_keyboard_set_mode(s.keyboard, mode);
    }

    void edit_password()
    {
        lv_label_set_text(s.editor_title, "Wi-Fi password");
        lv_obj_set_style_border_color(s.input, lv_color_hex(kBlue), 0);
        lv_textarea_set_password_mode(s.input, true);
        lv_textarea_set_password_show_time(s.input, 0);
        lv_textarea_set_max_length(s.input, 64);
        lv_textarea_set_placeholder_text(s.input, "8-63 characters, or 64 hex digits");
        lv_textarea_set_text(s.input, s.password);
        lv_textarea_set_cursor_pos(s.input, LV_TEXTAREA_CURSOR_LAST);
        lv_label_set_text(s.visibility_label, LV_SYMBOL_EYE_OPEN);
        lv_keyboard_set_mode(s.keyboard, LV_KEYBOARD_MODE_USER_1);
        lv_keyboard_set_textarea(s.keyboard, s.input);
        lv_obj_remove_flag(s.editor, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s.editor);
    }
    void password_event(lv_event_t *) { edit_password(); }

    void choose_network()
    {
        const auto selected = lv_dropdown_get_selected(s.network);
        const char *ssid = selected < s.network_count ? s.networks[selected].ssid : "";
        if (std::strcmp(s.ssid, ssid))
        {
            // A password draft must never follow a different network selection.
            std::memset(s.password, 0, sizeof(s.password));
            s.password_overridden = false;
            std::snprintf(s.ssid, sizeof(s.ssid), "%s", ssid);
        }
        update_fields();
    }

    void network_event(lv_event_t *)
    {
        choose_network();
        message("");
    }

    void scan_event(lv_event_t *)
    {
        lv_dropdown_close(s.network);
        const auto error = factory_status::request_wifi_scan();
        if (error == ESP_OK) message("Scanning nearby networks...");
        else message("Cannot scan now. Tap Scan to retry.", kError);
        factory_settings_refresh_details();
    }

    void apply_scan(const factory_status::WifiScanStatus &scan)
    {
        if (scan.error != ESP_OK)
        {
            char error[80];
            std::snprintf(error, sizeof(error), "Scan failed: %s", esp_err_to_name(scan.error));
            message(error, kError);
            return; // Keep the previous selection on a failed rescan.
        }
        lv_dropdown_close(s.network);
        factory_status::WifiConnectionStatus connection{};
        factory_status::wifi_connection_status(connection);
        // Keep a user's selection; the first scan prefers the actual connected network.
        const std::string previous(s.ssid[0] ? s.ssid : connection.connected_ssid);
        const auto count = std::min<unsigned>(scan.count, factory_status::WIFI_SCAN_MAX_NETWORKS);
        std::copy_n(scan.networks, count, s.networks);
        std::sort(s.networks, s.networks + count, [](const auto &a, const auto &b) {
            return a.rssi != b.rssi ? a.rssi > b.rssi : std::strcmp(a.ssid, b.ssid) < 0;
        });
        s.network_count = 0;
        std::string options;
        uint16_t selected = 0;
        for (unsigned i = 0; i < count; ++i)
        {
            const auto candidate = s.networks[i];
            if (!candidate.ssid[0]) continue; // Hidden networks cannot be selected by name.
            bool duplicate = false;
            for (unsigned j = 0; j < s.network_count; ++j)
                if (!std::strcmp(s.networks[j].ssid, candidate.ssid)) duplicate = true;
            if (duplicate) continue;
            if (previous == candidate.ssid) selected = s.network_count;
            s.networks[s.network_count++] = candidate;
            if (!options.empty()) options += '\n';
            char strength[16];
            std::snprintf(strength, sizeof(strength), "%d dBm  ", candidate.rssi);
            options += strength;
            // A literal newline in an SSID must not create a phantom dropdown item.
            for (const unsigned char *p = reinterpret_cast<const unsigned char *>(candidate.ssid); *p; ++p)
                options += *p < 32 || *p == 127 ? '?' : static_cast<char>(*p);
        }
        lv_dropdown_set_options(s.network, options.empty() ? "No networks found" : options.c_str());
        lv_dropdown_set_text(s.network, nullptr);
        lv_dropdown_set_selected(s.network, selected);
        choose_network();
        char summary[64];
        std::snprintf(summary, sizeof(summary), s.network_count ? "%u networks / strongest first" : "No networks found. Tap Scan to retry.", s.network_count);
        message(summary);
    }

    void connect_event(lv_event_t *)
    {
        if (!s.ssid[0])
        {
            message("Select a network first.", kError);
            return;
        }
        const size_t length = std::strlen(s.password);
        bool hex = length == 64;
        for (size_t i = 0; hex && i < length; ++i)
        {
            const char c = s.password[i];
            hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        }
        if (length && ((length < 8) || (length == 64 && !hex)))
        {
            message("Use 8-63 characters or 64 hex digits.", kError);
            return;
        }
        const auto error = factory_status::request_wifi_connection(s.ssid, use_saved_password() ? nullptr : s.password);
        if (error != ESP_OK)
        {
            char text[80];
            std::snprintf(text, sizeof(text), "Cannot connect: %s", esp_err_to_name(error));
            message(text, kError);
            return;
        }
        lv_dropdown_close(s.network);
        factory_settings_refresh_details();
    }

    lv_obj_t *field(lv_obj_t *parent, const char *name, int y, lv_event_cb_t callback)
    {
        lv_obj_t *obj = button(parent, "", 8, y, 464, 50, callback);
        label(obj, name, 12, 16, &lv_font_montserrat_14, UI_MUTED);
        lv_obj_t *value = label(obj, "", 132, 16);
        lv_obj_set_width(value, 290);
        lv_label_set_long_mode(value, LV_LABEL_LONG_DOT);
        label(obj, LV_SYMBOL_EDIT, 436, 16, &lv_font_montserrat_14, kBlue);
        return value;
    }

    void create_editor()
    {
        s.editor = ui_surface(s.root, 0, 0, 480, 222, UI_BG);
        lv_obj_add_flag(s.editor, LV_OBJ_FLAG_CLICKABLE);
        button(s.editor, "Cancel", 8, 3, 76, 32, cancel_event);
        s.editor_title = label(s.editor, "", 100, 11, &lv_font_montserrat_14);
        button(s.editor, "Done", 396, 3, 76, 32, done_event, true);
        s.input = lv_textarea_create(s.editor);
        lv_obj_remove_style_all(s.input);
        lv_obj_set_pos(s.input, 8, 36);
        lv_obj_set_size(s.input, 404, 32);
        lv_textarea_set_one_line(s.input, true);
        lv_obj_set_style_bg_color(s.input, lv_color_hex(UI_SURFACE), 0);
        lv_obj_set_style_bg_opa(s.input, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(s.input, lv_color_hex(UI_TEXT), 0);
        lv_obj_set_style_text_font(s.input, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(s.input, lv_color_hex(UI_MUTED), LV_PART_TEXTAREA_PLACEHOLDER);
        lv_obj_set_style_border_color(s.input, lv_color_hex(kBlue), 0);
        lv_obj_set_style_border_width(s.input, 1, 0);
        lv_obj_set_style_radius(s.input, 7, 0);
        lv_obj_set_style_pad_all(s.input, 7, 0);
        lv_obj_set_style_border_color(s.input, lv_color_hex(kBlue), LV_PART_CURSOR);
        lv_obj_set_style_border_width(s.input, 1, LV_PART_CURSOR);
        lv_obj_add_event_cb(s.input, done_event, LV_EVENT_READY, nullptr);
        s.visibility = button(s.editor, LV_SYMBOL_EYE_OPEN, 420, 36, 52, 32, visibility_event);
        s.visibility_label = lv_obj_get_child(s.visibility, 0);

        s.keyboard = lv_keyboard_create(s.editor);
        lv_obj_remove_style_all(s.keyboard);
        lv_obj_remove_event_cb(s.keyboard, lv_keyboard_def_event_cb);
        lv_obj_set_pos(s.keyboard, 4, 72);
        lv_obj_set_size(s.keyboard, 472, 146);
        lv_obj_set_style_pad_all(s.keyboard, 2, 0);
        lv_obj_set_style_pad_row(s.keyboard, 4, 0);
        lv_obj_set_style_pad_column(s.keyboard, 4, 0);
        lv_obj_set_style_radius(s.keyboard, 5, LV_PART_ITEMS);
        lv_obj_set_style_bg_color(s.keyboard, lv_color_hex(UI_SURFACE), LV_PART_ITEMS);
        lv_obj_set_style_bg_opa(s.keyboard, LV_OPA_COVER, LV_PART_ITEMS);
        lv_obj_set_style_bg_color(s.keyboard, lv_color_hex(UI_PRESSED),
                                  static_cast<lv_style_selector_t>(LV_PART_ITEMS) | LV_STATE_PRESSED);
        lv_obj_set_style_text_color(s.keyboard, lv_color_hex(UI_TEXT), LV_PART_ITEMS);
        lv_obj_set_style_text_font(s.keyboard, &lv_font_montserrat_14, LV_PART_ITEMS);
        lv_keyboard_set_map(s.keyboard, LV_KEYBOARD_MODE_USER_1, lower_map, key_controls);
        lv_keyboard_set_map(s.keyboard, LV_KEYBOARD_MODE_USER_2, upper_map, key_controls);
        lv_keyboard_set_map(s.keyboard, LV_KEYBOARD_MODE_USER_3, symbol_map, key_controls);
        lv_keyboard_set_map(s.keyboard, LV_KEYBOARD_MODE_USER_4, extra_map, key_controls);
        lv_keyboard_set_mode(s.keyboard, LV_KEYBOARD_MODE_USER_1);
        lv_obj_add_event_cb(s.keyboard, key_event, LV_EVENT_VALUE_CHANGED, nullptr);
        lv_obj_add_flag(s.editor, LV_OBJ_FLAG_HIDDEN);
    }

    void deleted(lv_event_t *) { s = {}; }

    void ensure_created(lv_obj_t *parent)
    {
        if (s.root)
            return;
        s.root = ui_surface(parent, 0, 0, 480, 222, UI_BG);
        lv_obj_add_flag(s.root, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(s.root, deleted, LV_EVENT_DELETE, nullptr);
        s.wifi = ui_surface(s.root, 0, 0, 480, 222, UI_BG);
        heading(s.wifi, "Wi-Fi connection");
        label(s.wifi, "Network", 12, 46, &lv_font_montserrat_12, UI_MUTED);
        s.network = lv_dropdown_create(s.wifi);
        lv_obj_remove_style_all(s.network);
        lv_obj_set_pos(s.network, 8, 64);
        lv_obj_set_size(s.network, 350, 38);
        lv_obj_set_style_bg_color(s.network, lv_color_hex(UI_SURFACE), 0);
        lv_obj_set_style_bg_opa(s.network, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(s.network, 8, 0);
        lv_obj_set_style_border_width(s.network, 1, 0);
        lv_obj_set_style_border_color(s.network, lv_color_hex(UI_BORDER), 0);
        lv_obj_set_style_text_color(s.network, lv_color_hex(UI_TEXT), 0);
        lv_obj_set_style_text_font(s.network, &lv_font_montserrat_14, 0);
        lv_obj_set_style_pad_all(s.network, 10, 0);
        lv_dropdown_set_options(s.network, "Scan networks");
        lv_obj_add_event_cb(s.network, network_event, LV_EVENT_VALUE_CHANGED, nullptr);
        auto *list = lv_dropdown_get_list(s.network);
        lv_obj_set_style_bg_color(list, lv_color_hex(UI_SURFACE), 0);
        lv_obj_set_style_bg_opa(list, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(list, lv_color_hex(UI_TEXT), 0);
        lv_obj_set_style_text_font(list, &lv_font_montserrat_14, 0);
        lv_obj_set_style_border_color(list, lv_color_hex(kBlue), 0);
        lv_obj_set_style_border_width(list, 1, 0);
        lv_obj_set_style_radius(list, 8, 0);
        lv_obj_set_style_pad_hor(list, 10, 0);
        lv_obj_set_style_pad_ver(list, 8, 0);
        lv_obj_set_style_text_line_space(list, 16, 0);
        lv_obj_set_style_min_width(list, 464, 0);
        lv_obj_set_style_max_width(list, 464, 0);
        lv_obj_set_style_max_height(list, 112, 0);
        lv_obj_set_style_bg_color(list, lv_color_hex(UI_PRESSED), LV_PART_SELECTED);
        lv_obj_set_style_text_color(list, lv_color_hex(UI_ACCENT), LV_PART_SELECTED);
        for (const auto state : {LV_STATE_CHECKED, LV_STATE_PRESSED})
        {
            const auto selector = static_cast<lv_style_selector_t>(LV_PART_SELECTED) | state;
            lv_obj_set_style_bg_color(list, lv_color_hex(UI_PRESSED), selector);
            lv_obj_set_style_text_color(list, lv_color_hex(UI_ACCENT), selector);
        }
        lv_obj_set_scroll_dir(list, LV_DIR_VER);
        s.scan = button(s.wifi, "Scan", 366, 64, 106, 38, scan_event);
        lv_obj_set_style_text_color(lv_obj_get_child(s.scan, 0), lv_color_hex(kBlue), 0);
        s.password_value = field(s.wifi, "Password", 104, password_event);
        s.connection = label(s.wifi, "Not connected", 12, 161, &lv_font_montserrat_12, kBlue);
        lv_obj_set_width(s.connection, 328);
        lv_label_set_long_mode(s.connection, LV_LABEL_LONG_DOT);
        s.message = label(s.wifi, "", 12, 185, &lv_font_montserrat_12);
        lv_obj_set_width(s.message, 328);
        s.connect = button(s.wifi, "Connect", 354, 170, 118, 44, connect_event, true);
        lv_obj_set_style_bg_color(s.connect, lv_color_hex(UI_SURFACE), LV_STATE_DISABLED);
        update_fields();
        create_editor();
    }

    void info_row(lv_obj_t *parent, int y, const char *name, const char *value)
    {
        label(parent, name, 12, y, &lv_font_montserrat_12, UI_MUTED);
        lv_obj_t *text = label(parent, value, 12, y + 17, &lv_font_montserrat_14);
        lv_obj_set_width(text, 204);
        lv_label_set_long_mode(text, LV_LABEL_LONG_SCROLL_CIRCULAR);
    }

    void create_info()
    {
        if (s.info)
            lv_obj_delete(s.info);
        s.info = ui_surface(s.root, 0, 0, 480, 222, UI_BG);
        heading(s.info, "Device information");
        label(s.info, "LILYGO", 12, 49, &lv_font_montserrat_12, UI_ACCENT);
        label(s.info, "T-Connection P4 Pro", 12, 68, &lv_font_montserrat_20);
        const auto *app = esp_app_get_description();
        char build[48];
        std::snprintf(build, sizeof(build), "%s %s", app->date, app->time);
        info_row(s.info, 103, "Firmware", app->version);
        info_row(s.info, 142, "Built", build);
        info_row(s.info, 181, "ESP-IDF", app->idf_ver);
        lv_obj_t *right = ui_surface(s.info, 244, 46, 228, 168, UI_SURFACE);
        lv_obj_set_style_radius(right, 10, 0);
        esp_chip_info_t chip{};
        esp_chip_info(&chip);
        char value[64];
        std::snprintf(value, sizeof(value), "ESP32-P4 / rev %u.%u",
                      static_cast<unsigned>(chip.revision / 100),
                      static_cast<unsigned>(chip.revision % 100));
        info_row(right, 10, "Processor", value);
        uint8_t mac[6]{};
        if (esp_efuse_mac_get_default(mac) == ESP_OK)
            std::snprintf(value, sizeof(value), "%02X:%02X:%02X:%02X:%02X:%02X",
                          mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        else
            std::snprintf(value, sizeof(value), "Unavailable");
        info_row(right, 62, "Base MAC", value);
        std::snprintf(value, sizeof(value), "%lu KiB", static_cast<unsigned long>(esp_get_free_heap_size() / 1024));
        info_row(right, 114, "Free heap", value);
    }
} // namespace

static void factory_settings_open_wifi(lv_obj_t *parent)
{
    ensure_created(parent);
    end_edit(false);
    lv_obj_remove_flag(s.root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s.wifi, LV_OBJ_FLAG_HIDDEN);
    if (s.info)
        lv_obj_add_flag(s.info, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s.root);
    factory_settings_refresh_details();
}

static void factory_settings_open_info(lv_obj_t *parent)
{
    ensure_created(parent);
    end_edit(false);
    lv_dropdown_close(s.network);
    lv_obj_remove_flag(s.root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s.wifi, LV_OBJ_FLAG_HIDDEN);
    create_info();
    lv_obj_move_foreground(s.root);
}

static void factory_settings_close_details()
{
    if (!s.root)
        return;
    end_edit(false);
    lv_dropdown_close(s.network);
    // Clear the UI draft; an accepted background connection continues independently.
    std::memset(s.password, 0, sizeof(s.password));
    s.password_overridden = false;
    update_fields();
    message("");
    lv_obj_add_flag(s.root, LV_OBJ_FLAG_HIDDEN);
}

static void factory_settings_refresh_details()
{
    if (!s.root || lv_obj_has_flag(s.root, LV_OBJ_FLAG_HIDDEN) ||
        lv_obj_has_flag(s.wifi, LV_OBJ_FLAG_HIDDEN))
        return;
    const auto state = factory_status::radio_status();
    factory_status::WifiConnectionStatus connection{};
    factory_status::wifi_connection_status(connection);
    const bool connecting = connection.state == factory_status::WifiConnectionState::connecting;
    if (!connecting && state.wifi_requested && state.wifi_connected && connection.connected_ssid[0])
    {
        std::string name(connection.connected_ssid);
        for (auto &c : name)
            if (static_cast<unsigned char>(c) < 32 || c == 127) c = '?';
        lv_label_set_text_fmt(s.connection, "Connected: %s", name.c_str());
        if (!s.network_count)
        {
            if (std::strcmp(s.network_text, name.c_str()))
            {
                std::snprintf(s.network_text, sizeof(s.network_text), "%s", name.c_str());
                lv_obj_invalidate(s.network);
            }
            lv_dropdown_set_text(s.network, s.network_text);
        }
    }
    else
    {
        lv_label_set_text(s.connection,
            connecting ? "Connecting / Waiting for IP..." :
            state.wifi_connected ? "Wi-Fi connected" :
            !state.wifi_requested ? "Wi-Fi off / Enable in Settings" :
            state.wifi_error != ESP_OK ? "Wi-Fi unavailable" :
            !state.wifi_started ? "Wi-Fi starting..." : "Wi-Fi enabled / Not connected");
        if (!s.network_count) lv_dropdown_set_text(s.network, "Tap Scan to find networks");
    }
    const bool available = !connecting && state.wifi_requested && state.wifi_started && state.wifi_error == ESP_OK;
    factory_status::WifiScanStatus scan{};
    factory_status::wifi_scan_status(scan);
    if (!scan.busy && scan.generation != s.scan_generation)
    {
        s.scan_generation = scan.generation;
        apply_scan(scan);
    }
    if (connection.generation != s.connection_generation)
    {
        s.connection_generation = connection.generation;
        if (connecting) message("Connecting to selected network...");
        else if (connection.state == factory_status::WifiConnectionState::connected)
        {
            if (connection.save_error == ESP_OK)
            {
                message("Connected. Credentials saved.", UI_ACCENT);
                if (!std::strcmp(s.ssid, connection.ssid))
                {
                    std::memset(s.password, 0, sizeof(s.password));
                    s.password_overridden = false;
                }
            }
            else
            {
                char error[96];
                std::snprintf(error, sizeof(error), "Connected. Save failed: %s", esp_err_to_name(connection.save_error));
                message(error, kError);
            }
        }
        else if (connection.state == factory_status::WifiConnectionState::failed)
        {
            if (connection.error == ESP_ERR_TIMEOUT)
                message("Connection timed out. Check password.", kError);
            else if (!state.wifi_requested) message("Connection cancelled. Wi-Fi off.", kError);
            else
            {
                char error[80];
                std::snprintf(error, sizeof(error), "Connection failed: %s", esp_err_to_name(connection.error));
                message(error, kError);
            }
        }
        update_fields();
    }
    const bool selectable = available && !scan.busy && s.network_count;
    if (selectable)
        lv_obj_remove_state(s.connect, LV_STATE_DISABLED);
    else
        lv_obj_add_state(s.connect, LV_STATE_DISABLED);
    lv_obj_set_style_text_color(lv_obj_get_child(s.connect, 0),
                                lv_color_hex(selectable ? UI_BG : UI_MUTED), 0);
    lv_label_set_text(lv_obj_get_child(s.connect, 0), connecting ? "Connecting" : "Connect");
    const auto enable = [](lv_obj_t *obj, bool enabled) {
        if (enabled) lv_obj_remove_state(obj, LV_STATE_DISABLED);
        else lv_obj_add_state(obj, LV_STATE_DISABLED);
    };
    enable(s.network, selectable);
    enable(lv_obj_get_parent(s.password_value), selectable);
    enable(s.scan, available && !scan.busy);
    lv_label_set_text(lv_obj_get_child(s.scan, 0), scan.busy ? "Scanning" : "Scan");
    lv_obj_set_style_text_color(lv_obj_get_child(s.scan, 0),
                               lv_color_hex(available && !scan.busy ? kBlue : static_cast<uint32_t>(UI_MUTED)), 0);
}
static void wifi_details_event(lv_event_t *event)
{
    factory_settings_open_wifi(static_cast<lv_obj_t *>(lv_event_get_user_data(event)));
}

static void device_info_event(lv_event_t *event)
{
    factory_settings_open_info(static_cast<lv_obj_t *>(lv_event_get_user_data(event)));
}

static void details_entry(lv_obj_t *root, int x, const char *text,
                           lv_event_cb_t callback)
{
    lv_obj_t *button = lv_button_create(root);
    lv_obj_remove_style_all(button);
    lv_obj_set_pos(button, x, 164);
    lv_obj_set_size(button, 228, 50);
    lv_obj_set_style_radius(button, 10, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(SET_CARD), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(UI_PRESSED), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(button, 1, 0);
    lv_obj_set_style_border_color(button, lv_color_hex(UI_BORDER), 0);
    lv_obj_t *caption = ui_label(button, text, &lv_font_montserrat_14, UI_TEXT);
    lv_obj_align(caption, LV_ALIGN_LEFT_MID, 14, 0);
    lv_obj_t *arrow = ui_label(button, LV_SYMBOL_RIGHT, &lv_font_montserrat_14, UI_MUTED);
    lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, -14, 0);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, root);
}

extern "C" void factory_set_page_create(Page *page)
{
    ui_style_page(page);
    const esp_err_t backlight_error = initialize_backlight();
    if (backlight_error != ESP_OK)
        ESP_LOGW(TAG, "backlight PWM unavailable: %s", esp_err_to_name(backlight_error));
    connectivity_card(page->root);
    relay_card(page->root);
    brightness_card(page->root);
    details_entry(page->root, 8, LV_SYMBOL_WIFI "  Wi-Fi setup", wifi_details_event);
    details_entry(page->root, 244, LV_SYMBOL_LIST "  Device info", device_info_event);
}

extern "C" void factory_set_page_enter(Page *page)
{
    factory_settings_close_details();
    lv_obj_set_style_opa(page->root, LV_OPA_COVER, 0);
    refresh_connectivity();
}

extern "C" void factory_set_page_leave(Page *)
{
    factory_settings_close_details();
}

extern "C" void factory_set_page_timer(Page *)
{
    refresh_connectivity();
    factory_settings_refresh_details();
}
