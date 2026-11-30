#include "common.h"

#include <lora.hpp>

#include <RadioLib.h>
#include <pins.hpp>
#include <driver/gpio.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <initializer_list>

namespace
{
constexpr int LORA_FIELD_FREQUENCY = 0;
constexpr int LORA_FIELD_BANDWIDTH = 1;
constexpr int LORA_FIELD_SPREADING = 2;
constexpr int LORA_FIELD_CODING = 3;
constexpr int LORA_FIELD_POWER = 4;
constexpr int LORA_FIELD_SYNC = 5;
constexpr int LORA_FIELD_PREAMBLE = 6;
constexpr int LORA_FIELD_COUNT = 7;

static const char LORA_FREQUENCY_OPTIONS[] = "433.175\n470.300\n868.000\n915.000";
static const float LORA_FREQUENCY_VALUES[] = {433.175f, 470.300f, 868.000f, 915.000f};
static const char LORA_BANDWIDTH_OPTIONS[] = "7.8\n31.25\n62.5\n125\n250\n500";
static const float LORA_BANDWIDTH_VALUES[] = {7.8f, 31.25f, 62.5f, 125.0f, 250.0f, 500.0f};
static const char LORA_SPREADING_OPTIONS[] = "SF7\nSF8\nSF9\nSF10\nSF11\nSF12";
static const uint8_t LORA_SPREADING_VALUES[] = {7, 8, 9, 10, 11, 12};
static const char LORA_CODING_OPTIONS[] = "4/5\n4/6\n4/7\n4/8";
static const uint8_t LORA_CODING_VALUES[] = {5, 6, 7, 8};
static const char LORA_POWER_OPTIONS[] = "10 dBm\n14 dBm\n17 dBm\n20 dBm";
static const int8_t LORA_POWER_VALUES[] = {10, 14, 17, 20};
static const char LORA_SYNC_OPTIONS[] = "0x12\n0x34\n0x55\n0xA5";
static const uint8_t LORA_SYNC_VALUES[] = {0x12, 0x34, 0x55, 0xA5};
static const char LORA_PREAMBLE_OPTIONS[] = "6\n8\n12\n16\n32";
static const uint16_t LORA_PREAMBLE_VALUES[] = {6, 8, 12, 16, 32};

constexpr unsigned LORA_MESSAGE_LIMIT = 10;
constexpr uint32_t LORA_SEND_INTERVAL_MS = 1000;
enum class LoraMode { idle, transmit, receive };

struct LoraMessage
{
    char text[352]{};
    uint32_t color{};
};

struct LoraPageData
{
    lv_obj_t *monitor{};
    lv_obj_t *empty{};
    lv_obj_t *rows[LORA_MESSAGE_LIMIT]{};
    lv_obj_t *send{};
    lv_obj_t *receive{};
    lv_obj_t *popup{};
    lv_obj_t *header_summary{};
    lv_obj_t *summary{};
    lv_obj_t *error{};
    lv_obj_t *dropdown[LORA_FIELD_COUNT]{};
    LoraMessage messages[LORA_MESSAGE_LIMIT]{};
    unsigned first{};
    unsigned count{};
    unsigned sequence{};
    LoraMode mode{LoraMode::idle};
    bool ready{};
    bool tx_pending{};
    uint32_t last_send_ms{};
    uint32_t tx_timeout_ms{};
    char tx_payload[64]{};
};

static LoraPageData lora_storage;
static LoraPageData *lora_data;
static bsp::LoraConfig lora_config{};

template <typename T, std::size_t N>
static uint32_t selected_index(const T (&values)[N], T value)
{
    for (std::size_t i = 0; i < N; ++i)
        if (values[i] == value)
            return static_cast<uint32_t>(i);
    return 0;
}

static lv_obj_t *lora_dropdown(lv_obj_t *parent, const char *options, int x, int y,
                               int width)
{
    lv_obj_t *dropdown = lv_dropdown_create(parent);
    lv_dropdown_set_options_static(dropdown, options);
    lv_obj_set_pos(dropdown, x, y);
    lv_obj_set_size(dropdown, width, 23);
    lv_obj_set_style_bg_color(dropdown, lv_color_hex(UI_BG), 0);
    lv_obj_set_style_bg_opa(dropdown, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(dropdown, lv_color_hex(UI_TEXT), 0);
    lv_obj_set_style_text_font(dropdown, &lv_font_montserrat_12, 0);
    lv_obj_set_style_border_color(dropdown, lv_color_hex(UI_BORDER), 0);
    lv_obj_set_style_border_width(dropdown, 1, 0);
    lv_obj_set_style_radius(dropdown, 5, 0);
    lv_obj_set_style_pad_ver(dropdown, 3, 0);
    lv_obj_set_style_pad_hor(dropdown, 8, 0);

    lv_obj_t *list = lv_dropdown_get_list(dropdown);
    if (list != nullptr)
    {
        lv_obj_set_style_bg_color(list, lv_color_hex(UI_SURFACE), 0);
        lv_obj_set_style_bg_opa(list, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(list, lv_color_hex(UI_TEXT), 0);
        lv_obj_set_style_text_font(list, &lv_font_montserrat_12, 0);
        lv_obj_set_style_border_color(list, lv_color_hex(UI_BORDER), 0);
        lv_obj_set_style_border_width(list, 1, 0);
        lv_obj_set_style_bg_color(list, lv_color_hex(UI_PRESSED),
                                  static_cast<lv_style_selector_t>(LV_PART_SELECTED) | LV_STATE_CHECKED);
        lv_obj_set_style_text_color(list, lv_color_hex(UI_ACCENT),
                                    static_cast<lv_style_selector_t>(LV_PART_SELECTED) | LV_STATE_CHECKED);
    }
    return dropdown;
}

static lv_obj_t *lora_button(lv_obj_t *parent, const char *text, int x, int y,
                             int width)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_remove_style_all(button);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, width, 23);
    lv_obj_set_style_radius(button, 5, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(UI_SURFACE), 0);
    lv_obj_set_style_border_color(button, lv_color_hex(UI_BORDER), 0);
    lv_obj_set_style_border_width(button, 1, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(UI_PRESSED), LV_STATE_CHECKED);
    lv_obj_set_style_border_color(button, lv_color_hex(UI_ACCENT), LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(button, lv_color_hex(UI_PRESSED), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(button, lv_color_hex(UI_ACCENT), LV_STATE_PRESSED);
    lv_obj_t *label = ui_label(button, text, &lv_font_montserrat_12, UI_TEXT);
    lv_obj_center(label);
    return button;
}

static void lora_update_buttons(void)
{
    const bool tx = lora_data->mode == LoraMode::transmit;
    const bool rx = lora_data->mode == LoraMode::receive;
    lv_label_set_text(lv_obj_get_child(lora_data->send, 0), tx ? "STOP TX" : "TRANSMIT 1S");
    lv_label_set_text(lv_obj_get_child(lora_data->receive, 0), rx ? "STOP RX" : "RECEIVE");
    lv_obj_set_state(lora_data->send, LV_STATE_CHECKED, tx);
    lv_obj_set_state(lora_data->receive, LV_STATE_CHECKED, rx);
}

static void lora_append_message(const char *text, uint32_t color)
{
    char timestamp[16];
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    if (localtime_r(&now, &local) != nullptr && local.tm_year >= 124)
        std::strftime(timestamp, sizeof(timestamp), "%H:%M:%S", &local);
    else
    {
        // Before clock synchronization, '+' identifies elapsed time since boot.
        const unsigned seconds = lv_tick_get() / 1000;
        std::snprintf(timestamp, sizeof(timestamp), "+%02u:%02u:%02u",
                       seconds / 3600, seconds / 60 % 60, seconds % 60);
    }
    unsigned index = (lora_data->first + lora_data->count) % LORA_MESSAGE_LIMIT;
    if (lora_data->count == LORA_MESSAGE_LIMIT)
        lora_data->first = (lora_data->first + 1) % LORA_MESSAGE_LIMIT;
    else
        ++lora_data->count;
    auto &message = lora_data->messages[index];
    std::snprintf(message.text, sizeof(message.text), "[%s] %s", timestamp, text);
    message.color = color;
    lv_obj_add_flag(lora_data->empty, LV_OBJ_FLAG_HIDDEN);
    for (unsigned i = 0; i < lora_data->count; ++i)
    {
        const auto &entry = lora_data->messages[(lora_data->first + i) % LORA_MESSAGE_LIMIT];
        lv_label_set_text(lora_data->rows[i], entry.text);
        lv_obj_set_style_text_color(lora_data->rows[i], lv_color_hex(entry.color), 0);
        lv_obj_remove_flag(lora_data->rows[i], LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_update_layout(lora_data->monitor);
    lv_obj_scroll_to_view(lora_data->rows[lora_data->count - 1], LV_ANIM_OFF);
}

static bool lora_radio_ok(std::int16_t result)
{
    return result == RADIOLIB_ERR_NONE && bsp::lora_get_hal_error() == ESP_OK;
}

static void lora_failure(const char *operation, std::int16_t result)
{
    char text[128];
    const auto hal = bsp::lora_get_hal_error();
    if (hal != ESP_OK)
        std::snprintf(text, sizeof(text), "%s: %s", operation, esp_err_to_name(hal));
    else
        std::snprintf(text, sizeof(text), "%s: RadioLib %d", operation, static_cast<int>(result));
    if (auto *radio = bsp::get_lora_sx1276())
        radio->standby();
    lora_data->mode = LoraMode::idle;
    lora_data->tx_pending = false;
    lora_data->ready = false;
    lora_update_buttons();
    lv_label_set_text(lora_data->error, text);
    lora_append_message(text, UI_MUTED);
}

static bool lora_stop(void)
{
    auto *radio = bsp::get_lora_sx1276();
    const bool active = lora_data->mode != LoraMode::idle || lora_data->tx_pending;
    lora_data->mode = LoraMode::idle;
    lora_update_buttons();
    if (!active || radio == nullptr)
    {
        lora_data->tx_pending = false;
        return true;
    }
    const auto result = lora_data->tx_pending ? radio->finishTransmit() : radio->standby();
    lora_data->tx_pending = false;
    if (!lora_radio_ok(result))
    {
        lora_failure("Stop failed", result);
        return false;
    }
    return true;
}

static void lora_update_summary(void)
{
    char line[80];
    std::snprintf(line, sizeof(line), "%.3f MHz | %d dBm | BW %g kHz | SF%u | CR 4/%u",
                  lora_config.frequency_mhz, static_cast<int>(lora_config.power_dbm),
                  lora_config.bandwidth_khz,
                  static_cast<unsigned>(lora_config.spreading_factor),
                  static_cast<unsigned>(lora_config.coding_rate));
    lv_label_set_text(lora_data->header_summary, line);
    std::snprintf(line, sizeof(line), "%.3f MHz  /  BW %.2f kHz  /  SF%u  /  CR 4/%u",
                  lora_config.frequency_mhz, lora_config.bandwidth_khz,
                  static_cast<unsigned>(lora_config.spreading_factor),
                  static_cast<unsigned>(lora_config.coding_rate));
    lv_label_set_text(lora_data->summary, line);
}

static void lora_set_dropdowns(void)
{
    lv_dropdown_set_selected(lora_data->dropdown[LORA_FIELD_FREQUENCY],
                             selected_index(LORA_FREQUENCY_VALUES, lora_config.frequency_mhz));
    lv_dropdown_set_selected(lora_data->dropdown[LORA_FIELD_BANDWIDTH],
                             selected_index(LORA_BANDWIDTH_VALUES, lora_config.bandwidth_khz));
    lv_dropdown_set_selected(lora_data->dropdown[LORA_FIELD_SPREADING],
                             selected_index(LORA_SPREADING_VALUES, lora_config.spreading_factor));
    lv_dropdown_set_selected(lora_data->dropdown[LORA_FIELD_CODING],
                             selected_index(LORA_CODING_VALUES, lora_config.coding_rate));
    lv_dropdown_set_selected(lora_data->dropdown[LORA_FIELD_POWER],
                             selected_index(LORA_POWER_VALUES, lora_config.power_dbm));
    lv_dropdown_set_selected(lora_data->dropdown[LORA_FIELD_SYNC],
                             selected_index(LORA_SYNC_VALUES, lora_config.sync_word));
    lv_dropdown_set_selected(lora_data->dropdown[LORA_FIELD_PREAMBLE],
                             selected_index(LORA_PREAMBLE_VALUES, lora_config.preamble_length));
}

static bsp::LoraConfig lora_config_from_dropdowns(void)
{
    bsp::LoraConfig config = lora_config;
    config.frequency_mhz = LORA_FREQUENCY_VALUES[
        lv_dropdown_get_selected(lora_data->dropdown[LORA_FIELD_FREQUENCY])];
    config.bandwidth_khz = LORA_BANDWIDTH_VALUES[
        lv_dropdown_get_selected(lora_data->dropdown[LORA_FIELD_BANDWIDTH])];
    config.spreading_factor = LORA_SPREADING_VALUES[
        lv_dropdown_get_selected(lora_data->dropdown[LORA_FIELD_SPREADING])];
    config.coding_rate = LORA_CODING_VALUES[
        lv_dropdown_get_selected(lora_data->dropdown[LORA_FIELD_CODING])];
    config.power_dbm = LORA_POWER_VALUES[
        lv_dropdown_get_selected(lora_data->dropdown[LORA_FIELD_POWER])];
    config.sync_word = LORA_SYNC_VALUES[
        lv_dropdown_get_selected(lora_data->dropdown[LORA_FIELD_SYNC])];
    config.preamble_length = LORA_PREAMBLE_VALUES[
        lv_dropdown_get_selected(lora_data->dropdown[LORA_FIELD_PREAMBLE])];
    return config;
}

static bool lora_apply_radio(const bsp::LoraConfig &config, std::int16_t &failure)
{
    SX1276 *radio = bsp::get_lora_sx1276();
    if (radio == nullptr)
    {
        failure = RADIOLIB_ERR_CHIP_NOT_FOUND;
        return false;
    }

    const auto apply = [&](std::int16_t result) {
        failure = result;
        return lora_radio_ok(result);
    };
    if (!apply(radio->standby()) || !apply(radio->setFrequency(config.frequency_mhz)) ||
        !apply(radio->setBandwidth(config.bandwidth_khz)) ||
        !apply(radio->setSpreadingFactor(config.spreading_factor)) ||
        !apply(radio->setCodingRate(config.coding_rate)) ||
        !apply(radio->setOutputPower(config.power_dbm)) ||
        !apply(radio->setCurrentLimit(config.power_dbm == 20 ? 140 : 100)) ||
        !apply(radio->setSyncWord(config.sync_word)) ||
        !apply(radio->setPreambleLength(config.preamble_length)) ||
        !apply(radio->explicitHeader()) || !apply(radio->setCRC(true)))
        return false;
    return true;
}

// Native RadioLib and BSP calls run only on the page manager's UI task.
static bool lora_initialize(void)
{
    if (lora_data->ready && bsp::get_lora_sx1276() != nullptr &&
        bsp::lora_get_hal_error() == ESP_OK)
        return true;

    // HAL errors are sticky; recover the BSP-owned instance before retrying.
    const auto cleanup = bsp::lora_deinit();
    if (cleanup != ESP_OK && bsp::get_lora_sx1276() != nullptr)
    {
        lora_failure("Recovery failed", RADIOLIB_ERR_UNKNOWN);
        return false;
    }
    const auto error = bsp::lora_init(lora_config);
    if (error != ESP_OK || bsp::get_lora_sx1276() == nullptr)
    {
        char text[96];
        std::snprintf(text, sizeof(text), "LoRa init failed: %s", esp_err_to_name(error));
        lv_label_set_text(lora_data->error, text);
        lora_append_message(text, UI_MUTED);
        lora_data->ready = false;
        return false;
    }
    lora_data->ready = true;
    return true;
}

static void lora_start_transmit(void)
{
    auto *radio = bsp::get_lora_sx1276();
    if (radio == nullptr)
    {
        lora_failure("TX unavailable", RADIOLIB_ERR_CHIP_NOT_FOUND);
        return;
    }
    const int length = std::snprintf(lora_data->tx_payload, sizeof(lora_data->tx_payload),
                                     "T-Connection-P4-Pro LoRa #%u", ++lora_data->sequence);
    lora_data->tx_timeout_ms = static_cast<uint32_t>(radio->getTimeOnAir(length) / 1000) * 2 + 100;
    const auto result = radio->startTransmit(
        reinterpret_cast<const uint8_t *>(lora_data->tx_payload), length);
    if (!lora_radio_ok(result))
    {
        lora_failure("TX failed", result);
        return;
    }
    lora_data->last_send_ms = lv_tick_get();
    lora_data->tx_pending = true;
}

static void lora_mode_event(lv_event_t *event)
{
    const auto requested = static_cast<LoraMode>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    const bool stop = lora_data->mode == requested;
    if (!lora_stop() || stop || !lora_initialize())
        return;
    auto *radio = bsp::get_lora_sx1276();
    if (requested == LoraMode::receive)
    {
        const auto result = radio->startReceive();
        if (!lora_radio_ok(result))
        {
            lora_failure("RX failed", result);
            return;
        }
    }
    lora_data->mode = requested;
    lora_update_buttons();
    if (requested == LoraMode::transmit)
        lora_start_transmit();
}

static void lora_config_open_event(lv_event_t *)
{
    const bool stopped = lora_stop();
    lora_set_dropdowns();
    lora_update_summary();
    if (stopped)
        lv_label_set_text(lora_data->error, "");
    lv_obj_remove_flag(lora_data->popup, LV_OBJ_FLAG_HIDDEN);
}

static void lora_hide_config(void)
{
    // Dropdown lists live on the top layer, outside the popup's object tree.
    for (auto *dropdown : lora_data->dropdown)
        lv_dropdown_close(dropdown);
    lv_obj_add_flag(lora_data->popup, LV_OBJ_FLAG_HIDDEN);
}

static void lora_config_cancel_event(lv_event_t *)
{
    lora_hide_config();
}

static void lora_apply_event(lv_event_t *)
{
    if (!lora_initialize())
        return;
    const bsp::LoraConfig requested = lora_config_from_dropdowns();
    std::int16_t failure = RADIOLIB_ERR_NONE;
    if (!lora_apply_radio(requested, failure))
    {
        lora_failure("Apply failed", failure);
        // Restore the last complete profile after a partial native update.
        std::int16_t rollback = RADIOLIB_ERR_NONE;
        lora_data->ready = lora_apply_radio(lora_config, rollback);
        if (!lora_data->ready)
            lora_append_message("Profile restore failed; retry APPLY to reinitialize", UI_MUTED);
        return;
    }
    lora_config = requested;
    lora_data->ready = true;
    lora_update_summary();
    lora_hide_config();
}

static void lora_poll_receive(void)
{
    if (gpio_get_level(static_cast<gpio_num_t>(LORA_SX1276_DIO2_PIN)) == 0)
        return;
    auto *radio = bsp::get_lora_sx1276();
    auto result = radio->standby();
    if (!lora_radio_ok(result))
    {
        lora_failure("RX standby failed", result);
        return;
    }
    uint8_t bytes[255]{};
    const auto length = radio->getPacketLength();
    if (length > sizeof(bytes))
    {
        lora_failure("Invalid RX length", RADIOLIB_ERR_PACKET_TOO_LONG);
        return;
    }
    result = radio->readData(bytes, length);
    const float rssi = radio->getRSSI();
    const float snr = radio->getSNR();
    if (bsp::lora_get_hal_error() != ESP_OK)
    {
        lora_failure("RX read failed", result);
        return;
    }
    if (result == RADIOLIB_ERR_NONE)
    {
        char payload[256];
        for (std::size_t i = 0; i < length; ++i)
            payload[i] = bytes[i] >= 0x20 && bytes[i] <= 0x7e ? static_cast<char>(bytes[i]) : '.';
        payload[length] = '\0';
        char message[352];
        std::snprintf(message, sizeof(message), "RX  %u B  |  RSSI %.1f dBm  SNR %.1f dB\n%s",
                       static_cast<unsigned>(length), rssi, snr, payload);
        lora_append_message(message, UI_TEXT);
    }
    else if (result == RADIOLIB_ERR_CRC_MISMATCH || result == RADIOLIB_ERR_LORA_HEADER_DAMAGED)
        lora_append_message("RX discarded: CRC / header error", UI_MUTED);
    else
    {
        lora_failure("RX read failed", result);
        return;
    }
    result = radio->startReceive();
    if (!lora_radio_ok(result))
        lora_failure("RX restart failed", result);
}
} // namespace

extern "C" void factory_lora_page_create(Page *page)
{
    ui_style_page(page);
    lora_storage = LoraPageData{};
    lora_data = &lora_storage;
    page->user_data = lora_data;

    lora_data->monitor = ui_surface(page->root, 8, 36, 464, 122, UI_SURFACE);
    auto *monitor = lora_data->monitor;
    lv_obj_set_style_radius(monitor, 8, 0);
    lv_obj_set_style_border_color(monitor, lv_color_hex(UI_BORDER), 0);
    lv_obj_set_style_border_width(monitor, 1, 0);
    lv_obj_set_style_pad_all(monitor, 10, 0);
    lv_obj_set_style_pad_row(monitor, 10, 0);
    lv_obj_set_flex_flow(monitor, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_flag(monitor, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(monitor, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(monitor, LV_SCROLLBAR_MODE_AUTO);
    lora_data->empty = ui_label(monitor, "No messages yet.\nChoose TRANSMIT 1S or RECEIVE.",
                                 &lv_font_montserrat_14, UI_MUTED);
    for (auto &row : lora_data->rows)
    {
        row = ui_label(monitor, "", &lv_font_montserrat_12, UI_TEXT);
        lv_obj_set_width(row, LV_PCT(100));
        lv_label_set_long_mode(row, LV_LABEL_LONG_WRAP);
        lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
    }

    lora_data->send = lora_button(page->root, "TRANSMIT 1S", 8, 166, 172);
    lora_data->receive = lora_button(page->root, "RECEIVE", 188, 166, 172);
    auto *config = lora_button(page->root, LV_SYMBOL_SETTINGS " CONFIG", 368, 166, 104);
    for (auto *button : {lora_data->send, lora_data->receive, config})
        lv_obj_set_height(button, 48);
    lv_obj_add_event_cb(lora_data->send, lora_mode_event, LV_EVENT_CLICKED,
                        reinterpret_cast<void *>(static_cast<uintptr_t>(LoraMode::transmit)));
    lv_obj_add_event_cb(lora_data->receive, lora_mode_event, LV_EVENT_CLICKED,
                        reinterpret_cast<void *>(static_cast<uintptr_t>(LoraMode::receive)));
    lv_obj_add_event_cb(config, lora_config_open_event, LV_EVENT_CLICKED, nullptr);

    auto *header = ui_surface(page->root, 0, 0, 480, 28, UI_SURFACE);
    auto *heading = ui_label(header, "LoRa", &lv_font_montserrat_14, UI_ACCENT);
    lv_obj_align(heading, LV_ALIGN_LEFT_MID, 12, 0);
    lora_data->header_summary = ui_label(header, "", &lv_font_montserrat_12, UI_STATUS);
    lv_obj_align(lora_data->header_summary, LV_ALIGN_LEFT_MID, 64, 0);

    auto *popup = ui_surface(page->root, 0, 0, 480, 222, UI_BG);
    lora_data->popup = popup;
    lv_obj_set_style_bg_opa(popup, LV_OPA_90, 0);
    lv_obj_add_flag(popup, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(popup, LV_OBJ_FLAG_HIDDEN);
    auto *panel = ui_surface(popup, 8, 8, 464, 206, UI_SURFACE);
    lv_obj_set_style_radius(panel, 8, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(UI_BORDER), 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    auto *title = ui_label(panel, "LORA CONFIG", &lv_font_montserrat_16, UI_TEXT);
    lv_obj_set_pos(title, 13, 8);
    lora_data->summary = ui_label(panel, "", &lv_font_montserrat_12, UI_STATUS);
    lv_obj_set_pos(lora_data->summary, 13, 32);
    static const char *field_names[] = {"MHz", "BW kHz", "SF", "CR", "POWER", "SYNC", "PREAMBLE"};
    static const char *options[] = {LORA_FREQUENCY_OPTIONS, LORA_BANDWIDTH_OPTIONS,
                                    LORA_SPREADING_OPTIONS, LORA_CODING_OPTIONS,
                                    LORA_POWER_OPTIONS, LORA_SYNC_OPTIONS,
                                    LORA_PREAMBLE_OPTIONS};
    for (int field = 0; field < LORA_FIELD_COUNT; ++field)
    {
        const int x = field % 2 == 0 ? 13 : 234;
        const int y = 54 + (field / 2) * 28;
        auto *label = ui_label(panel, field_names[field], &lv_font_montserrat_12, UI_STATUS);
        lv_obj_set_pos(label, x, y + 4);
        lora_data->dropdown[field] = lora_dropdown(panel, options[field], x + 78, y, 132);
    }
    lora_data->error = ui_label(panel, "", &lv_font_montserrat_12, UI_MUTED);
    lv_obj_set_pos(lora_data->error, 13, 166);
    lv_obj_set_width(lora_data->error, 230);
    lv_label_set_long_mode(lora_data->error, LV_LABEL_LONG_WRAP);
    auto *cancel = lora_button(panel, "CANCEL", 266, 164, 88);
    auto *apply = lora_button(panel, "APPLY", 362, 164, 88);
    lv_obj_set_height(cancel, 32);
    lv_obj_set_height(apply, 32);
    lv_obj_add_event_cb(cancel, lora_config_cancel_event, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(apply, lora_apply_event, LV_EVENT_CLICKED, nullptr);
    lora_set_dropdowns();
    lora_update_summary();
}

extern "C" void factory_lora_page_enter(Page *page)
{
    if (lora_data == nullptr)
        return;
    lora_data->mode = LoraMode::idle;
    lora_data->tx_pending = false;
    lora_update_buttons();
    lora_hide_config();
    lora_initialize();
    lv_obj_set_style_opa(page->root, LV_OPA_COVER, 0);
}

extern "C" void factory_lora_page_timer(Page *)
{
    if (lora_data == nullptr || lora_data->mode == LoraMode::idle)
        return;
    auto *radio = bsp::get_lora_sx1276();
    if (radio == nullptr)
    {
        lora_failure("LoRa unavailable", RADIOLIB_ERR_CHIP_NOT_FOUND);
        return;
    }
    if (bsp::lora_get_hal_error() != ESP_OK)
    {
        lora_failure("LoRa I/O failed", RADIOLIB_ERR_UNKNOWN);
        return;
    }
    if (lora_data->mode == LoraMode::receive)
    {
        lora_poll_receive();
        return;
    }
    if (lora_data->tx_pending)
    {
        if (gpio_get_level(static_cast<gpio_num_t>(LORA_SX1276_DIO2_PIN)) != 0)
        {
            const auto result = radio->finishTransmit();
            lora_data->tx_pending = false;
            if (!lora_radio_ok(result))
            {
                lora_failure("TX finish failed", result);
                return;
            }
            char message[128];
            std::snprintf(message, sizeof(message), "TX  %u B  |  POWER %d dBm\n%s",
                           static_cast<unsigned>(std::strlen(lora_data->tx_payload)),
                           static_cast<int>(lora_config.power_dbm),
                           lora_data->tx_payload);
            lora_append_message(message, UI_ACCENT);
        }
        else if (lv_tick_elaps(lora_data->last_send_ms) >= lora_data->tx_timeout_ms)
        {
            const auto result = radio->finishTransmit();
            lora_failure("TX timeout", lora_radio_ok(result) ? RADIOLIB_ERR_TX_TIMEOUT : result);
            return;
        }
    }
    // Slow profiles may take longer than 1 s on air. Never overlap packets
    // or burst-send missed timer ticks.
    if (!lora_data->tx_pending && lv_tick_elaps(lora_data->last_send_ms) >= LORA_SEND_INTERVAL_MS)
        lora_start_transmit();
}

extern "C" void factory_lora_page_leave(Page *)
{
    if (lora_data != nullptr)
    {
        lora_stop();
        lora_hide_config();
    }
}

extern "C" void factory_lora_page_destroy(Page *page)
{
    factory_lora_page_leave(page);
    lora_data = nullptr;
    page->user_data = nullptr;
}
