#include "common.h"

#include <gpio.hpp>
#include <pins.hpp>

#include <esp_err.h>

#include <array>
#include <cstdint>

namespace
{
constexpr int kDebounceMs = 30;
constexpr int kChannelCount = 6;
constexpr uint32_t kActiveColor = 0xC8F36A;
constexpr uint32_t kInactiveColor = 0x71818C;
constexpr uint32_t kErrorColor = 0xFF8A80;
constexpr uint32_t kCardColor = 0x202B32;
constexpr char kInputHint[] = "ACTIVE HIGH  /  PULL-DOWN  /  30 ms DEBOUNCE";

struct InputChannel
{
    const char *name;
    int gpio;
    bsp::GpioInput input;
    lv_obj_t *state;
    lv_obj_t *level;
    lv_obj_t *indicator;
    int stable_level;
    int candidate_level;
    uint32_t candidate_since;
};

std::array<InputChannel, kChannelCount> channels{{
    {"OUT3", GPIO_OUT3_PIN, bsp::GpioInput::out3, nullptr, nullptr, nullptr, 0, 0, 0},
    {"OUT4", GPIO_OUT4_PIN, bsp::GpioInput::out4, nullptr, nullptr, nullptr, 0, 0, 0},
    {"OUT5", GPIO_OUT5_PIN, bsp::GpioInput::out5, nullptr, nullptr, nullptr, 0, 0, 0},
    {"OUT6", GPIO_OUT6_PIN, bsp::GpioInput::out6, nullptr, nullptr, nullptr, 0, 0, 0},
    {"OUT7", GPIO_OUT7_PIN, bsp::GpioInput::out7, nullptr, nullptr, nullptr, 0, 0, 0},
    {"OUT8", GPIO_OUT8_PIN, bsp::GpioInput::out8, nullptr, nullptr, nullptr, 0, 0, 0},
}};

lv_obj_t *page_status = nullptr;
lv_obj_t *active_summary = nullptr;
int displayed_active_count = -1;
bool inputs_ready = false;

void set_status(const char *text, uint32_t color)
{
    if (page_status == nullptr)
        return;
    lv_label_set_text(page_status, text);
    lv_obj_set_style_text_color(page_status, lv_color_hex(color), 0);
    if (!inputs_ready && active_summary != nullptr)
    {
        lv_label_set_text(active_summary, "--/6 ACTIVE");
        lv_obj_set_style_text_color(active_summary, lv_color_hex(color), 0);
        displayed_active_count = -1;
    }
}

void update_active_summary()
{
    int active_count = 0;
    for (const auto &channel : channels)
        active_count += channel.stable_level != 0;

    if (active_count == displayed_active_count)
        return;
    displayed_active_count = active_count;
    lv_label_set_text_fmt(active_summary, "%d/%d ACTIVE", active_count, kChannelCount);
    lv_obj_set_style_text_color(active_summary,
                                lv_color_hex(active_count > 0 ? kActiveColor :
                                             static_cast<uint32_t>(UI_STATUS)), 0);
}

void update_channel_ui(InputChannel &channel)
{
    const bool active = channel.stable_level != 0;
    lv_label_set_text(channel.state, active ? "ACTIVE" : "INACTIVE");
    lv_label_set_text(channel.level, active ? "HIGH" : "LOW");
    lv_obj_set_style_text_color(channel.state,
                                lv_color_hex(active ? kActiveColor : kInactiveColor), 0);
    lv_obj_set_style_text_color(channel.level, lv_color_hex(UI_TEXT), 0);
    lv_obj_set_style_bg_color(channel.indicator,
                              lv_color_hex(active ? kActiveColor : kInactiveColor), 0);
}

lv_obj_t *input_card(lv_obj_t *root, InputChannel &channel, int x, int y)
{
    lv_obj_t *card = ui_surface(root, x, y, 224, 46, kCardColor);
    lv_obj_set_style_radius(card, 8, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(UI_BORDER), 0);
    lv_obj_set_style_pad_all(card, 0, 0);

    lv_obj_t *name = ui_label(card, channel.name, &lv_font_montserrat_14, UI_TEXT);
    lv_obj_set_pos(name, 12, 6);
    lv_obj_t *pin = ui_label(card, "", &lv_font_montserrat_12, UI_MUTED);
    lv_label_set_text_fmt(pin, "GPIO %d", channel.gpio);
    lv_obj_align(pin, LV_ALIGN_TOP_RIGHT, -12, 7);

    channel.state = ui_label(card, "INACTIVE", &lv_font_montserrat_12, kInactiveColor);
    lv_obj_set_pos(channel.state, 12, 26);
    channel.level = ui_label(card, "LOW", &lv_font_montserrat_12, UI_TEXT);
    lv_obj_set_width(channel.level, 40);
    lv_obj_set_style_text_align(channel.level, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(channel.level, LV_ALIGN_TOP_RIGHT, -30, 26);
    channel.indicator = ui_surface(card, 0, 0, 8, 8, kInactiveColor);
    lv_obj_align(channel.indicator, LV_ALIGN_TOP_RIGHT, -12, 29);
    lv_obj_set_style_radius(channel.indicator, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(channel.indicator, LV_OPA_COVER, 0);
    return card;
}

void sample_inputs(uint32_t now)
{
    for (auto &channel : channels)
    {
        int level = 0;
        if (bsp::gpio_input_read(channel.input, level) != ESP_OK)
        {
            inputs_ready = false;
            set_status("READ ERROR", kErrorColor);
            return;
        }

        if (level != channel.candidate_level)
        {
            channel.candidate_level = level;
            channel.candidate_since = now;
        }
        else if (level != channel.stable_level &&
                 lv_tick_elaps(channel.candidate_since) >= kDebounceMs)
        {
            channel.stable_level = level;
            update_channel_ui(channel);
        }
    }
    update_active_summary();
}
} // namespace

extern "C" void factory_input_check_page_create(Page *page)
{
    ui_style_page(page);
    lv_obj_t *bar = ui_surface(page->root, 0, 0, 480, UI_STATUS_BAR_HEIGHT, UI_SURFACE);
    lv_obj_t *title = ui_label(bar, "INPUT CHECK", &lv_font_montserrat_16, UI_TEXT);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 12, 0);
    lv_obj_set_style_text_letter_space(title, 1, 0);
    active_summary = ui_label(bar, "--/6 ACTIVE", &lv_font_montserrat_12, UI_STATUS);
    lv_obj_set_width(active_summary, 112);
    lv_obj_set_style_text_align(active_summary, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(active_summary, LV_ALIGN_RIGHT_MID, -12, 0);
    displayed_active_count = -1;

    for (int i = 0; i < kChannelCount; ++i)
    {
        const int column = i / 3;
        const int row = i % 3;
        input_card(page->root, channels[i], 12 + column * 232, 40 + row * 50);
        update_channel_ui(channels[i]);
    }

    page_status = ui_label(page->root, kInputHint, &lv_font_montserrat_12, UI_MUTED);
    lv_obj_set_size(page_status, 456, 18);
    lv_obj_set_style_text_align(page_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(page_status, 12, 196);
}

extern "C" void factory_input_check_page_enter(Page *)
{
    const esp_err_t error = bsp::gpio_inputs_init();
    if (error != ESP_OK)
    {
        inputs_ready = false;
        set_status("INIT ERROR", kErrorColor);
        return;
    }

    const uint32_t now = lv_tick_get();
    for (auto &channel : channels)
    {
        int level = 0;
        if (bsp::gpio_input_read(channel.input, level) != ESP_OK)
        {
            inputs_ready = false;
            set_status("READ ERROR", kErrorColor);
            return;
        }
        channel.stable_level = level;
        channel.candidate_level = level;
        channel.candidate_since = now;
        update_channel_ui(channel);
    }
    inputs_ready = true;
    set_status(kInputHint, UI_MUTED);
    update_active_summary();
}

extern "C" void factory_input_check_page_timer(Page *)
{
    if (!inputs_ready)
    {
        // Keep the page recoverable if another BSP owner temporarily holds
        // the GPIO setup or a read fails during startup.
        factory_input_check_page_enter(nullptr);
        return;
    }
    sample_inputs(lv_tick_get());
}
