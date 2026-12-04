#include "common.h"

#include <rs485_232_serial.hpp>

#include <cstddef>
#include <stdint.h>

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <stdio.h>
#include <string.h>

static constexpr int SERIAL_BAUD_RATE = 115200;
static constexpr int SERIAL_CONFIG_ACTION_CANCEL = 0;
static constexpr int SERIAL_CONFIG_ACTION_APPLY = 1;

static const char SERIAL_BAUD_OPTIONS[] = "9600\n19200\n38400\n57600\n115200";
static const int SERIAL_BAUD_VALUES[] = {9600, 19200, 38400, 57600, 115200};
static const char SERIAL_DATA_BITS_OPTIONS[] = "5\n6\n7\n8";
static const uart_word_length_t SERIAL_DATA_BITS_VALUES[] = {
    UART_DATA_5_BITS, UART_DATA_6_BITS, UART_DATA_7_BITS, UART_DATA_8_BITS};
static const char SERIAL_PARITY_OPTIONS[] = "None\nEven\nOdd";
static const uart_parity_t SERIAL_PARITY_VALUES[] = {
    UART_PARITY_DISABLE, UART_PARITY_EVEN, UART_PARITY_ODD};
static const char SERIAL_STOP_BITS_OPTIONS[] = "1\n1.5\n2";
static const uart_stop_bits_t SERIAL_STOP_BITS_VALUES[] = {
    UART_STOP_BITS_1, UART_STOP_BITS_1_5, UART_STOP_BITS_2};

static bsp::SerialConfig serial_configs[2];

static int factory_serial_init(int port, const bsp::SerialConfig &config)
{
    return port == 0 ? bsp::rs485_init(config) : bsp::rs232_init(config);
}

static int factory_serial_deinit(int port)
{
    return port == 0 ? bsp::rs485_deinit(1000) : bsp::rs232_deinit(1000);
}

static int factory_serial_apply_config(int port, const bsp::SerialConfig &config,
                                       const bsp::SerialConfig &previous)
{
    int error = factory_serial_deinit(port);
    if (error != 0)
        return error;

    error = factory_serial_init(port, config);
    if (error != 0)
    {
        factory_serial_init(port, previous);
    }
    return error;
}

static int factory_serial_write(int port, const char *data, unsigned size)
{
    if (port == 0)
        return bsp::rs485_write(data, size, 1000);
    return bsp::rs232_write(data, size, 1000);
}

static int factory_serial_read(int port, unsigned char *data, unsigned capacity,
                               unsigned *received)
{
    if (received == nullptr)
        return 1;

    std::size_t count = 0;
    const esp_err_t error = port == 0
                                ? bsp::rs485_read(data, capacity, count, 0)
                                : bsp::rs232_read(data, capacity, count, 0);
    *received = static_cast<unsigned>(count);
    return error == ESP_ERR_TIMEOUT ? 1 : static_cast<int>(error);
}

enum {
    SERIAL_RS485 = 0,
    SERIAL_RS232 = 1,
    SERIAL_ACTION_SEND = 0,
    SERIAL_ACTION_CLEAR = 1,
};

static constexpr uint32_t SERIAL_SEND_INTERVAL_MS = 1000;
static constexpr int SERIAL_SWIPE_DISTANCE = 28;

enum serial_io_action_t { SERIAL_IO_INIT, SERIAL_IO_SEND, SERIAL_IO_CONFIG, SERIAL_IO_RX };
struct serial_io_command_t {
    serial_io_action_t action;
    int port;
    bsp::SerialConfig config;
    bsp::SerialConfig previous;
};
struct serial_io_result_t {
    serial_io_action_t action;
    int port;
    int error;
    bsp::SerialConfig config;
    unsigned size;
    unsigned char data[96];
};
static QueueHandle_t serial_commands;
static QueueHandle_t serial_results;

typedef struct {
    lv_obj_t *status[2];
    lv_obj_t *send[2];
    lv_obj_t *mode[2];
    lv_obj_t *tx[2];
    lv_obj_t *rx[2];
    lv_obj_t *tx_monitor[2];
    lv_obj_t *monitor[2];
    lv_obj_t *config_popup;
    lv_obj_t *config_title;
    lv_obj_t *config_error;
    lv_obj_t *config_buttons[2];
    lv_obj_t *config_dropdown[4];
    int config_port;
    unsigned tx_bytes[2];
    unsigned rx_bytes[2];
    uint32_t last_send_ms[2];
    bool periodic_send[2];
    bool tx_pending[2];
    bool initialized[2];
    bool config_pending;
    bool active;
    int swipe_start_y;
    int swipe_start_page;
} serial_page_data_t;

static serial_page_data_t serial_data;

static const char *serial_port_name(int port)
{
    return port == SERIAL_RS485 ? "RS485" : "RS232";
}

static void serial_log_data(int port, const char *direction, const void *data,
                            std::size_t size)
{
    const auto *bytes = static_cast<const unsigned char *>(data);
    char text[97];
    const std::size_t shown = size < sizeof(text) - 1 ? size : sizeof(text) - 1;
    for (std::size_t i = 0; i < shown; ++i)
        text[i] = bytes[i] >= 0x20 && bytes[i] <= 0x7e ? (char)bytes[i] : '.';
    text[shown] = '\0';

    ESP_LOGI(serial_port_name(port), "%s (%u bytes, nonprintable='.'): %s%s",
             direction, static_cast<unsigned>(size), text, size > shown ? "..." : "");
    ESP_LOG_BUFFER_HEX_LEVEL(serial_port_name(port), bytes, size, ESP_LOG_INFO);
}

// BSP calls and monitor output can wait; run them outside the LVGL task.
// Only this worker accesses either UART, including init/config/read/write.
static void serial_io_poll(void)
{
    static uint32_t sequences[2]{};
    serial_io_command_t command{};
    if (xQueueReceive(serial_commands, &command, 0) == pdTRUE)
    {
        serial_io_result_t result{};
        result.action = command.action;
        result.port = command.port;
        result.config = command.config;
        if (command.action == SERIAL_IO_INIT)
            result.error = factory_serial_init(command.port, command.config);
        else if (command.action == SERIAL_IO_CONFIG)
            result.error = factory_serial_apply_config(command.port, command.config, command.previous);
        else
        {
            const int length = snprintf(reinterpret_cast<char *>(result.data), sizeof(result.data),
                "T-Connection-P4-Pro %s #%lu\r\n", serial_port_name(command.port),
                static_cast<unsigned long>(++sequences[command.port]));
            if (length < 0 || static_cast<std::size_t>(length) >= sizeof(result.data))
                result.error = ESP_ERR_INVALID_SIZE;
            else {
                result.size = static_cast<unsigned>(length);
                result.error = factory_serial_write(command.port,
                    reinterpret_cast<const char *>(result.data), result.size);
            }
            if (result.error == 0)
                serial_log_data(command.port, "TX", result.data, result.size);
            else
                ESP_LOGE(serial_port_name(command.port), "TX failed: %s", esp_err_to_name(result.error));
        }
        xQueueSend(serial_results, &result, portMAX_DELAY);
    }

    for (int port = SERIAL_RS485; port <= SERIAL_RS232; ++port)
    {
        serial_io_result_t result{};
        result.action = SERIAL_IO_RX;
        result.port = port;
        if (factory_serial_read(port, result.data, sizeof(result.data), &result.size) != 0 || result.size == 0)
            continue;
        serial_log_data(port, "RX", result.data, result.size);
        xQueueSend(serial_results, &result, portMAX_DELAY);
    }
}

static void serial_io_task(void *)
{
    for (;;)
    {
        serial_io_poll();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static bool serial_queue_command(serial_io_action_t action, int port,
                                  const bsp::SerialConfig &config)
{
    if (serial_commands == nullptr)
        return false;
    const serial_io_command_t command{action, port, config, serial_configs[port]};
    return xQueueSend(serial_commands, &command, 0) == pdTRUE;
}

static void serial_set_status(int port, const char *text, uint32_t color)
{
    lv_label_set_text(serial_data.status[port], text);
    lv_obj_set_style_text_color(serial_data.status[port], lv_color_hex(color), 0);
}

static void serial_set_send_button(int port, bool active)
{
    lv_obj_t *label = lv_obj_get_child(serial_data.send[port], 0);
    if (label != NULL)
        lv_label_set_text(label, active ? "TX STOP 1S" : "TX START 1S");
    lv_obj_set_state(serial_data.send[port], LV_STATE_CHECKED, active);
}

static void serial_update_mode(int port)
{
    char mode[32];
    const bsp::SerialConfig &config = serial_configs[port];
    const char *parity = config.parity == UART_PARITY_EVEN
                             ? "E"
                             : config.parity == UART_PARITY_ODD ? "O" : "N";
    const char *stop = config.stop_bits == UART_STOP_BITS_1_5
                           ? "1.5"
                           : config.stop_bits == UART_STOP_BITS_2 ? "2" : "1";
    snprintf(mode, sizeof(mode), "%d  %d%s%s", config.baud_rate,
             static_cast<int>(config.data_bits) + 5, parity, stop);
    lv_label_set_text(serial_data.mode[port], mode);
}

static void serial_process_results(lv_timer_t *)
{
    serial_io_result_t result{};
    // Bound the work per UI tick even during continuous serial traffic.
    for (int processed = 0; processed < 16 &&
         xQueueReceive(serial_results, &result, 0) == pdTRUE; ++processed)
    {
        const int port = result.port;
        if (result.action == SERIAL_IO_RX)
        {
            serial_data.rx_bytes[port] += result.size;
            lv_label_set_text_fmt(serial_data.rx[port], "RX  %u bytes", serial_data.rx_bytes[port]);
            char text[sizeof(result.data) + 1];
            for (unsigned i = 0; i < result.size; ++i)
                text[i] = result.data[i] >= 0x20 && result.data[i] <= 0x7e ? (char)result.data[i] : '.';
            text[result.size] = '\0';
            lv_label_set_text(serial_data.monitor[port], text);
            serial_set_status(port, "RX DATA", UI_ACCENT);
        }
        else if (result.action == SERIAL_IO_SEND)
        {
            serial_data.tx_pending[port] = false;
            if (result.error != 0)
            {
                serial_data.periodic_send[port] = false;
                serial_set_send_button(port, false);
                serial_set_status(port, "TX ERR", UI_MUTED);
                continue;
            }
            serial_data.tx_bytes[port] += result.size;
            lv_label_set_text_fmt(serial_data.tx[port], "TX  %u bytes", serial_data.tx_bytes[port]);
            lv_label_set_text_fmt(serial_data.tx_monitor[port], "%.*s\\r\\n",
                static_cast<int>(result.size - 2), reinterpret_cast<const char *>(result.data));
            serial_set_status(port, "TX OK", UI_ACCENT);
        }
        else
        {
            if (result.action == SERIAL_IO_CONFIG)
            {
                serial_data.config_pending = false;
                for (auto *button : serial_data.config_buttons)
                    lv_obj_remove_state(button, LV_STATE_DISABLED);
                for (auto *dropdown : serial_data.config_dropdown)
                    lv_obj_remove_state(dropdown, LV_STATE_DISABLED);
                if (result.error != 0)
                    lv_label_set_text(serial_data.config_error, esp_err_to_name(result.error));
                else
                {
                    serial_configs[port] = result.config;
                    serial_update_mode(port);
                    lv_obj_add_flag(serial_data.config_popup, LV_OBJ_FLAG_HIDDEN);
                }
            }
            serial_data.initialized[port] = result.error == 0;
            serial_set_status(port, result.error == 0 ? "READY" : "CFG ERR",
                              result.error == 0 ? UI_ACCENT : UI_MUTED);
        }
    }
}

static void serial_config_set_dropdowns(int port)
{
    const bsp::SerialConfig &config = serial_configs[port];
    uint32_t baud = 0;
    for (uint32_t i = 0; i < sizeof(SERIAL_BAUD_VALUES) / sizeof(SERIAL_BAUD_VALUES[0]); ++i)
    {
        if (SERIAL_BAUD_VALUES[i] == config.baud_rate)
        {
            baud = i;
            break;
        }
    }

    uint32_t data_bits = 0;
    for (uint32_t i = 0; i < sizeof(SERIAL_DATA_BITS_VALUES) / sizeof(SERIAL_DATA_BITS_VALUES[0]); ++i)
    {
        if (SERIAL_DATA_BITS_VALUES[i] == config.data_bits)
        {
            data_bits = i;
            break;
        }
    }

    uint32_t parity = 0;
    for (uint32_t i = 0; i < sizeof(SERIAL_PARITY_VALUES) / sizeof(SERIAL_PARITY_VALUES[0]); ++i)
    {
        if (SERIAL_PARITY_VALUES[i] == config.parity)
        {
            parity = i;
            break;
        }
    }

    uint32_t stop_bits = 0;
    for (uint32_t i = 0; i < sizeof(SERIAL_STOP_BITS_VALUES) / sizeof(SERIAL_STOP_BITS_VALUES[0]); ++i)
    {
        if (SERIAL_STOP_BITS_VALUES[i] == config.stop_bits)
        {
            stop_bits = i;
            break;
        }
    }

    lv_dropdown_set_selected(serial_data.config_dropdown[0], baud);
    lv_dropdown_set_selected(serial_data.config_dropdown[1], data_bits);
    lv_dropdown_set_selected(serial_data.config_dropdown[2], parity);
    lv_dropdown_set_selected(serial_data.config_dropdown[3], stop_bits);
}

static bsp::SerialConfig serial_config_from_dropdowns(int port)
{
    bsp::SerialConfig config = serial_configs[port];
    config.baud_rate = SERIAL_BAUD_VALUES[
        lv_dropdown_get_selected(serial_data.config_dropdown[0])];
    config.data_bits = SERIAL_DATA_BITS_VALUES[
        lv_dropdown_get_selected(serial_data.config_dropdown[1])];
    config.parity = SERIAL_PARITY_VALUES[
        lv_dropdown_get_selected(serial_data.config_dropdown[2])];
    config.stop_bits = SERIAL_STOP_BITS_VALUES[
        lv_dropdown_get_selected(serial_data.config_dropdown[3])];
    return config;
}

static lv_obj_t *serial_config_dropdown(lv_obj_t *parent, const char *options,
                                        int x, int y, int width)
{
    lv_obj_t *dropdown = lv_dropdown_create(parent);
    lv_dropdown_set_options_static(dropdown, options);
    lv_obj_set_pos(dropdown, x, y);
    lv_obj_set_size(dropdown, width, 32);
    lv_obj_set_style_pad_ver(dropdown, 7, 0);
    lv_obj_set_style_bg_color(dropdown, lv_color_hex(UI_SURFACE), 0);
    lv_obj_set_style_bg_opa(dropdown, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(dropdown, lv_color_hex(UI_TEXT), 0);
    lv_obj_set_style_text_font(dropdown, &lv_font_montserrat_12, 0);
    lv_obj_set_style_border_color(dropdown, lv_color_hex(UI_BORDER), 0);
    lv_obj_set_style_border_width(dropdown, 1, 0);
    lv_obj_set_style_radius(dropdown, 4, 0);

    lv_obj_t *list = lv_dropdown_get_list(dropdown);
    if (list != NULL)
    {
        lv_obj_set_style_bg_color(list, lv_color_hex(UI_SURFACE), 0);
        lv_obj_set_style_bg_opa(list, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(list, lv_color_hex(UI_TEXT), 0);
        lv_obj_set_style_text_font(list, &lv_font_montserrat_12, 0);
        lv_obj_set_style_border_color(list, lv_color_hex(UI_BORDER), 0);
        lv_obj_set_style_border_width(list, 1, 0);
    }
    return dropdown;
}

static void serial_config_open(int port)
{
    serial_data.config_port = port;
    lv_label_set_text_fmt(serial_data.config_title, "%s CONFIG", serial_port_name(port));
    serial_config_set_dropdowns(port);
    lv_label_set_text(serial_data.config_error, "");
    lv_obj_remove_flag(serial_data.config_popup, LV_OBJ_FLAG_HIDDEN);
}

static void serial_config_apply(void)
{
    if (serial_data.config_pending)
        return;
    const int port = serial_data.config_port;
    serial_data.periodic_send[port] = false;
    serial_set_send_button(port, false);
    const bsp::SerialConfig config = serial_config_from_dropdowns(port);
    if (!serial_queue_command(SERIAL_IO_CONFIG, port, config))
    {
        lv_label_set_text(serial_data.config_error, "Serial task busy");
        return;
    }
    serial_data.config_pending = true;
    lv_label_set_text(serial_data.config_error, "Applying...");
    for (auto *button : serial_data.config_buttons)
        lv_obj_add_state(button, LV_STATE_DISABLED);
    for (auto *dropdown : serial_data.config_dropdown)
        lv_obj_add_state(dropdown, LV_STATE_DISABLED);
}

static void serial_config_button_event(lv_event_t *event)
{
    if (lv_event_get_code(event) == LV_EVENT_CLICKED)
        serial_config_open((int)(uintptr_t)lv_event_get_user_data(event));
}

static void serial_config_dialog_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
        return;

    const int action = (int)(uintptr_t)lv_event_get_user_data(event);
    if (action == SERIAL_CONFIG_ACTION_APPLY)
        serial_config_apply();
    else
        lv_obj_add_flag(serial_data.config_popup, LV_OBJ_FLAG_HIDDEN);
}

static bool serial_send_test(int port)
{
    if (serial_data.tx_pending[port])
        return true;
    if (!serial_queue_command(SERIAL_IO_SEND, port, serial_configs[port]))
    {
        serial_set_status(port, "IO BUSY", UI_MUTED);
        return false;
    }
    serial_data.tx_pending[port] = true;
    return true;
}

static void serial_action_event(lv_event_t *event)
{
    if (lv_event_get_code(event) != LV_EVENT_CLICKED)
        return;

    const uintptr_t action = (uintptr_t)lv_event_get_user_data(event);
    const int port = (int)(action / 2);
    const int operation = (int)(action % 2);
    if (port < SERIAL_RS485 || port > SERIAL_RS232)
        return;

    if (operation == SERIAL_ACTION_CLEAR)
    {
        serial_data.rx_bytes[port] = 0;
        lv_label_set_text(serial_data.rx[port], "RX  0 bytes");
        lv_label_set_text(serial_data.monitor[port], "RX monitor cleared");
        return;
    }

    serial_data.periodic_send[port] = !serial_data.periodic_send[port];
    serial_set_send_button(port, serial_data.periodic_send[port]);
    if (!serial_data.periodic_send[port])
        return;

    if (!serial_send_test(port))
    {
        serial_data.periodic_send[port] = false;
        serial_set_send_button(port, false);
        return;
    }
    serial_data.last_send_ms[port] = lv_tick_get();
}

static lv_obj_t *serial_button(lv_obj_t *parent, const char *text, int x, int y,
                               int width, int height)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_remove_style_all(button);
    lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(button, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, width, height);
    lv_obj_set_style_radius(button, 6, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(UI_SURFACE), 0);
    lv_obj_set_style_border_color(button, lv_color_hex(UI_BORDER), 0);
    lv_obj_set_style_border_width(button, 1, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(UI_PRESSED), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(button, lv_color_hex(UI_ACCENT), LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(button, lv_color_hex(UI_PRESSED), LV_STATE_CHECKED);
    lv_obj_set_style_border_color(button, lv_color_hex(UI_ACCENT), LV_STATE_CHECKED);

    lv_obj_t *label = ui_label(button, text, &lv_font_montserrat_12, UI_TEXT);
    lv_obj_center(label);
    return button;
}

static void serial_scroll_event(lv_event_t *event)
{
    auto *scroller = (lv_obj_t *)lv_event_get_current_target(event);
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED)
    {
        lv_point_t point{};
        lv_indev_get_point(lv_indev_active(), &point);
        serial_data.swipe_start_y = point.y;
        serial_data.swipe_start_page = lv_obj_get_scroll_y(scroller) >= 111 ? 1 : 0;
        // A new drag takes over immediately, even during a previous snap animation.
        lv_obj_scroll_to_y(scroller, lv_obj_get_scroll_y(scroller), LV_ANIM_OFF);
    }
    else if (code == LV_EVENT_SCROLL_THROW_BEGIN)
    {
        auto *input = (lv_indev_t *)lv_event_get_param(event);
        lv_point_t point{};
        lv_indev_get_point(input, &point);
        const int distance = point.y - serial_data.swipe_start_y;
        int page = serial_data.swipe_start_page;
        if (distance <= -SERIAL_SWIPE_DISTANCE)
            page = 1;
        else if (distance >= SERIAL_SWIPE_DISTANCE)
            page = 0;
        // Replace velocity-dependent throwing with a deterministic two-page snap.
        lv_indev_reset(input, nullptr);
        lv_obj_scroll_to_y(scroller, page * 222, LV_ANIM_ON);
    }
    else if (code == LV_EVENT_SCROLL_BEGIN && lv_event_get_param(event) != nullptr)
    {
        lv_anim_set_duration((lv_anim_t *)lv_event_get_param(event), 160);
    }
}

// Each port fills one viewport. Only this container scrolls; the config dialog stays fixed.
static void serial_section(lv_obj_t *scroller, int port)
{
    lv_obj_t *section = ui_surface(scroller, 0, port * 222, 480, 222, UI_BG);
    lv_obj_add_flag(section, (lv_obj_flag_t)(LV_OBJ_FLAG_SNAPPABLE | LV_OBJ_FLAG_EVENT_BUBBLE));

    lv_obj_t *status_box = ui_surface(section, 0, 0, 480, UI_STATUS_BAR_HEIGHT, UI_SURFACE);
    lv_obj_t *title = ui_label(status_box, serial_port_name(port),
                                &lv_font_montserrat_14, UI_TEXT);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 12, 0);
    serial_data.mode[port] = ui_label(status_box, "", &lv_font_montserrat_14, UI_STATUS);
    lv_obj_align(serial_data.mode[port], LV_ALIGN_LEFT_MID, 108, 0);
    serial_data.status[port] = ui_label(status_box, "IDLE", &lv_font_montserrat_14, UI_ACCENT);
    lv_obj_align(serial_data.status[port], LV_ALIGN_RIGHT_MID, -12, 0);
    lv_obj_t *hint = ui_label(status_box,
                               port == SERIAL_RS485 ? "1/2 " LV_SYMBOL_UP : "2/2 " LV_SYMBOL_DOWN,
                               &lv_font_montserrat_14, UI_MUTED);
    lv_obj_align(hint, LV_ALIGN_LEFT_MID, 260, 0);
    serial_update_mode(port);

    for (int direction = 0; direction < 2; ++direction)
    {
        const int data_y = UI_STATUS_BAR_HEIGHT + 6;
        const int data_height = 166 - data_y;
        lv_obj_t *box = ui_surface(section, direction == 0 ? 8 : 244, data_y, 228, data_height, UI_SURFACE);
        lv_obj_set_style_radius(box, 6, 0);
        lv_obj_t *counter = ui_label(box, direction == 0 ? "TX  0 bytes" : "RX  0 bytes",
                                      &lv_font_montserrat_12, UI_ACCENT);
        lv_obj_set_pos(counter, 12, 9);
        lv_obj_t *text = ui_label(box, direction == 0 ? "No data sent" : "Waiting for data...",
                                   &lv_font_montserrat_12, UI_TEXT);
        lv_obj_set_pos(text, 12, 32);
        lv_obj_set_size(text, 204, data_height - 42);
        lv_label_set_long_mode(text, LV_LABEL_LONG_DOT);
        if (direction == 0)
        {
            serial_data.tx[port] = counter;
            serial_data.tx_monitor[port] = text;
        }
        else
        {
            serial_data.rx[port] = counter;
            serial_data.monitor[port] = text;
        }
    }

    serial_data.send[port] = serial_button(section, "TX START 1S", 8, 174, 149, 40);
    lv_obj_t *clear = serial_button(section, "RX CLEAR", 165, 174, 149, 40);
    lv_obj_t *config = serial_button(section, "CONFIG", 322, 174, 150, 40);
    lv_obj_add_event_cb(serial_data.send[port], serial_action_event, LV_EVENT_CLICKED,
                        (void *)(uintptr_t)(port * 2 + SERIAL_ACTION_SEND));
    lv_obj_add_event_cb(clear, serial_action_event, LV_EVENT_CLICKED,
                        (void *)(uintptr_t)(port * 2 + SERIAL_ACTION_CLEAR));
    lv_obj_add_event_cb(config, serial_config_button_event, LV_EVENT_CLICKED,
                        (void *)(uintptr_t)port);
}

extern "C" void factory_serial_page_create(Page *page)
{
    memset(&serial_data, 0, sizeof(serial_data));
    for (int port = SERIAL_RS485; port <= SERIAL_RS232; ++port)
    {
        serial_configs[port] = {};
        serial_configs[port].baud_rate = SERIAL_BAUD_RATE;
    }

    ui_style_page(page);
    lv_obj_t *scroller = ui_surface(page->root, 0, 0, 480, 222, UI_BG);
    lv_obj_add_flag(scroller, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_remove_flag(scroller, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLL_ELASTIC |
                                                LV_OBJ_FLAG_SCROLL_MOMENTUM |
                                                LV_OBJ_FLAG_SCROLL_ONE |
                                                LV_OBJ_FLAG_SCROLL_CHAIN_VER |
                                                LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_event_cb(scroller, serial_scroll_event, LV_EVENT_ALL, nullptr);
    lv_obj_set_scroll_dir(scroller, LV_DIR_VER);
    lv_obj_set_scroll_snap_y(scroller, LV_SCROLL_SNAP_START);
    lv_obj_set_scrollbar_mode(scroller, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(scroller, lv_color_hex(UI_ACCENT), LV_PART_SCROLLBAR);
    lv_obj_set_style_width(scroller, 3, LV_PART_SCROLLBAR);
    serial_section(scroller, SERIAL_RS485);
    serial_section(scroller, SERIAL_RS232);

    lv_obj_t *popup = lv_obj_create(page->root);
    lv_obj_remove_style_all(popup);
    lv_obj_set_pos(popup, 0, 0);
    lv_obj_set_size(popup, 480, 222);
    lv_obj_set_style_bg_color(popup, lv_color_hex(UI_BG), 0);
    lv_obj_set_style_bg_opa(popup, LV_OPA_90, 0);
    lv_obj_remove_flag(popup, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_add_flag(popup, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN));
    serial_data.config_popup = popup;

    lv_obj_t *panel = ui_surface(popup, 20, 8, 440, 206, UI_SURFACE);
    lv_obj_set_style_radius(panel, 8, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(UI_BORDER), 0);
    lv_obj_set_style_border_width(panel, 1, 0);

    serial_data.config_title = ui_label(panel, "RS485 CONFIG", &lv_font_montserrat_16, UI_TEXT);
    lv_obj_set_pos(serial_data.config_title, 16, 10);
    const char *field_names[4] = {"BAUD", "DATA", "PARITY", "STOP"};
    const char *options[4] = {SERIAL_BAUD_OPTIONS, SERIAL_DATA_BITS_OPTIONS,
                              SERIAL_PARITY_OPTIONS, SERIAL_STOP_BITS_OPTIONS};
    for (int field = 0; field < 4; ++field)
    {
        const int x = field % 2 == 0 ? 16 : 224;
        const int y = 43 + (field / 2) * 48;
        lv_obj_t *field_label = ui_label(panel, field_names[field],
                                         &lv_font_montserrat_12, UI_STATUS);
        lv_obj_set_pos(field_label, x, y + 9);
        serial_data.config_dropdown[field] =
            serial_config_dropdown(panel, options[field], x + 52, y, 140);
    }

    serial_data.config_error = ui_label(panel, "", &lv_font_montserrat_12, UI_MUTED);
    lv_obj_set_pos(serial_data.config_error, 16, 133);
    lv_obj_set_width(serial_data.config_error, 408);
    lv_label_set_long_mode(serial_data.config_error, LV_LABEL_LONG_DOT);

    lv_obj_t *cancel = serial_button(panel, "CANCEL", 224, 160, 96, 36);
    lv_obj_t *apply = serial_button(panel, "APPLY", 328, 160, 96, 36);
    serial_data.config_buttons[0] = cancel;
    serial_data.config_buttons[1] = apply;
    lv_obj_add_event_cb(cancel, serial_config_dialog_event, LV_EVENT_CLICKED,
                        (void *)(uintptr_t)SERIAL_CONFIG_ACTION_CANCEL);
    lv_obj_add_event_cb(apply, serial_config_dialog_event, LV_EVENT_CLICKED,
                        (void *)(uintptr_t)SERIAL_CONFIG_ACTION_APPLY);

    serial_commands = xQueueCreate(8, sizeof(serial_io_command_t));
    serial_results = xQueueCreate(16, sizeof(serial_io_result_t));
    if (serial_commands == nullptr || serial_results == nullptr ||
        xTaskCreate(serial_io_task, "serial_io", 4096, nullptr, 4, nullptr) != pdPASS)
    {
        if (serial_commands != nullptr) vQueueDelete(serial_commands);
        if (serial_results != nullptr) vQueueDelete(serial_results);
        serial_commands = nullptr;
        serial_results = nullptr;
        ESP_LOGE("serial_page", "Failed to create serial I/O task");
    }
    else
        lv_timer_create(serial_process_results, 20, nullptr);
}

extern "C" void factory_serial_page_enter(Page *page)
{
    serial_data.active = true;
    for (int port = SERIAL_RS485; port <= SERIAL_RS232; ++port)
    {
        serial_data.periodic_send[port] = false;
        serial_set_send_button(port, false);
        if (serial_data.config_pending && serial_data.config_port == port)
        {
            serial_set_status(port, "APPLY...", UI_STATUS);
            continue;
        }
        if (serial_data.initialized[port])
        {
            serial_set_status(port, "READY", UI_ACCENT);
            continue;
        }
        const bool queued = serial_queue_command(SERIAL_IO_INIT, port, serial_configs[port]);
        serial_set_status(port, queued ? "INIT..." : "IO ERR", queued ? UI_STATUS : UI_MUTED);
    }
    lv_obj_set_style_opa(page->root, LV_OPA_COVER, 0);
}

extern "C" void factory_serial_page_leave(Page *)
{
    serial_data.active = false;
    for (int port = SERIAL_RS485; port <= SERIAL_RS232; ++port)
    {
        serial_data.periodic_send[port] = false;
        serial_set_send_button(port, false);
    }
    lv_obj_add_flag(serial_data.config_popup, LV_OBJ_FLAG_HIDDEN);
}

extern "C" void factory_serial_page_timer(Page *page)
{
    (void)page;
    if (!serial_data.active)
        return;
    for (int port = SERIAL_RS485; port <= SERIAL_RS232; ++port)
    {
        if (serial_data.periodic_send[port] &&
            lv_tick_elaps(serial_data.last_send_ms[port]) >= SERIAL_SEND_INTERVAL_MS)
        {
            if (!serial_send_test(port))
            {
                serial_data.periodic_send[port] = false;
                serial_set_send_button(port, false);
            }
            else
            {
                serial_data.last_send_ms[port] = lv_tick_get();
            }
        }
    }
}
