#include "common.h"

#include <device.hpp>
#include <esp_event.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <ping/ping_sock.h>

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <utility>

namespace {
constexpr char TAG[] = "factory_eth";
constexpr uint32_t DHCP_TIMEOUT_MS = 30000;
constexpr uint32_t PING_COUNT = 5;
constexpr uint32_t UI_WARNING = 0xF0B85B;
enum class Action { Start, Stop, Ping, Clear };

// State shared by the Ethernet event loop, ping task and UI. No LVGL in callbacks.
struct EthSnapshot {
    char status[64] = "Not started";
    char speed[8] = "--";
    char duplex[8] = "--";
    char mac[20] = "--";
    char ip[16] = "--";
    char mask[16] = "--";
    char gateway[16] = "--";
    char ping_status[40] = "Ready: 5 packets";
    char ping_target[16] = "--";
    bool started = false;
    bool link = false;
    bool ipv4 = false;
    bool busy = false;
    bool fault = false;
    bool seen_link = false;
    bool ping_running = false;
    bool ping_valid = false;
    uint32_t generation = 0;
    uint32_t disconnects = 0;
    uint32_t reconnects = 0;
    uint32_t tx = 0;
    uint32_t rx = 0;
    uint32_t rtt_total = 0;
    int64_t link_since = 0;
    int64_t dhcp_since = 0;
};
struct Command { Action action; char target[16]{}; };
struct EthPageData {
    lv_obj_t *status;
    lv_obj_t *network;
    lv_obj_t *stats;
    lv_obj_t *ping_status;
    lv_obj_t *target;
    lv_obj_t *result;
    lv_obj_t *start;
    lv_obj_t *stop;
    lv_obj_t *ping;
    lv_obj_t *clear;
    lv_obj_t *editor = nullptr;
    lv_obj_t *input = nullptr;
    char custom_target[16]{};
};
std::mutex state_mutex;
EthSnapshot state;
EthPageData widgets{};
QueueHandle_t commands = nullptr;
esp_event_handler_instance_t eth_handler = nullptr;
esp_event_handler_instance_t ip_handler = nullptr;
// Only the worker accesses the handle; callbacks publish completion under the mutex.
esp_ping_handle_t ping_session = nullptr;
uint32_t ping_generation = 0;
bool ping_finished = false;
bool ping_stopping = false;

int64_t now_ms() { return esp_timer_get_time() / 1000; }

void clear_network_locked()
{
    state.ipv4 = false;
    state.dhcp_since = now_ms();
    std::snprintf(state.ip, sizeof(state.ip), "--");
    std::snprintf(state.mask, sizeof(state.mask), "--");
    std::snprintf(state.gateway, sizeof(state.gateway), "--");
    ++state.generation;
    if (state.ping_running || state.ping_valid) {
        std::snprintf(state.ping_status, sizeof(state.ping_status), "Network changed; retry");
        state.ping_valid = false;
    }
}

void clear_link_locked()
{
    state.link = false;
    state.link_since = 0;
    std::snprintf(state.speed, sizeof(state.speed), "--");
    std::snprintf(state.duplex, sizeof(state.duplex), "--");
    clear_network_locked();
}

void report_error(const char *operation, esp_err_t error)
{
    ESP_LOGE(TAG, "%s: %s", operation, esp_err_to_name(error));
    std::lock_guard<std::mutex> guard(state_mutex);
    state.fault = true;
    std::snprintf(state.status, sizeof(state.status), "%s: %s", operation, esp_err_to_name(error));
}

void on_ethernet_event(void *argument, esp_event_base_t, int32_t event_id, void *data)
{
    const auto driver = static_cast<esp_eth_handle_t>(argument);
    if (!data || *static_cast<esp_eth_handle_t *>(data) != driver)
        return;
    std::lock_guard<std::mutex> guard(state_mutex);
    switch (event_id) {
    case ETHERNET_EVENT_START:
        state.started = true;
        std::snprintf(state.status, sizeof(state.status), "Waiting for cable / link");
        break;
    case ETHERNET_EVENT_CONNECTED: {
        if (state.link) break;
        if (state.seen_link) ++state.reconnects;
        state.seen_link = true;
        state.link = true;
        state.link_since = now_ms();
        clear_network_locked();
        uint8_t mac[6]{};
        eth_speed_t speed{};
        eth_duplex_t duplex{};
        const auto mac_error = esp_eth_ioctl(driver, ETH_CMD_G_MAC_ADDR, mac);
        const auto speed_error = esp_eth_ioctl(driver, ETH_CMD_G_SPEED, &speed);
        const auto duplex_error = esp_eth_ioctl(driver, ETH_CMD_G_DUPLEX_MODE, &duplex);
        if (mac_error == ESP_OK)
            std::snprintf(state.mac, sizeof(state.mac), "%02X:%02X:%02X:%02X:%02X:%02X",
                          mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        else
            std::snprintf(state.mac, sizeof(state.mac), "--");
        std::snprintf(state.speed, sizeof(state.speed), "%s", speed_error == ESP_OK ?
                      (speed == ETH_SPEED_100M ? "100M" : "10M") : "--");
        std::snprintf(state.duplex, sizeof(state.duplex), "%s", duplex_error == ESP_OK ?
                      (duplex == ETH_DUPLEX_FULL ? "FULL" : "HALF") : "--");
        state.fault = mac_error != ESP_OK || speed_error != ESP_OK || duplex_error != ESP_OK;
        std::snprintf(state.status, sizeof(state.status), "%s", state.fault ?
                      "Link up; PHY query failed" : "Waiting DHCP: 0s");
        break;
    }
    case ETHERNET_EVENT_DISCONNECTED:
        if (state.link) ++state.disconnects;
        clear_link_locked();
        std::snprintf(state.status, sizeof(state.status), "Cable disconnected");
        break;
    case ETHERNET_EVENT_STOP:
        state.started = false;
        clear_link_locked();
        std::snprintf(state.status, sizeof(state.status), "Stopped");
        break;
    default:
        break;
    }
}

void on_ip_event(void *argument, esp_event_base_t, int32_t event_id, void *data)
{
    if (event_id != IP_EVENT_ETH_GOT_IP && event_id != IP_EVENT_ETH_LOST_IP) return;
    const auto event = static_cast<ip_event_got_ip_t *>(data);
    if (!event || event->esp_netif != argument) return;
    std::lock_guard<std::mutex> guard(state_mutex);
    if (!state.started || !state.link) return;
    if (event_id == IP_EVENT_ETH_LOST_IP) {
        clear_network_locked();
        std::snprintf(state.status, sizeof(state.status), "IPv4 lost; waiting DHCP");
        return;
    }
    if (!event->ip_info.ip.addr) return;
    if (state.ipv4 && event->ip_changed) clear_network_locked();
    state.ipv4 = true;
    std::snprintf(state.ip, sizeof(state.ip), IPSTR, IP2STR(&event->ip_info.ip));
    std::snprintf(state.mask, sizeof(state.mask), IPSTR, IP2STR(&event->ip_info.netmask));
    std::snprintf(state.gateway, sizeof(state.gateway), IPSTR, IP2STR(&event->ip_info.gw));
    std::snprintf(state.status, sizeof(state.status), "%s", state.fault ?
                  "IPv4 ready; PHY query failed" : "IPv4 ready");
}

// Ping callbacks use a network generation so late replies cannot revive stale results.
void on_ping_reply(esp_ping_handle_t session, void *)
{
    uint32_t tx = 0, rx = 0, rtt = 0;
    esp_ping_get_profile(session, ESP_PING_PROF_REQUEST, &tx, sizeof(tx));
    esp_ping_get_profile(session, ESP_PING_PROF_REPLY, &rx, sizeof(rx));
    esp_ping_get_profile(session, ESP_PING_PROF_TIMEGAP, &rtt, sizeof(rtt));
    std::lock_guard<std::mutex> guard(state_mutex);
    if (state.generation != ping_generation) return;
    state.tx = tx;
    state.rx = rx;
    state.rtt_total += rtt;
}

void on_ping_timeout(esp_ping_handle_t session, void *)
{
    uint32_t tx = 0;
    esp_ping_get_profile(session, ESP_PING_PROF_REQUEST, &tx, sizeof(tx));
    std::lock_guard<std::mutex> guard(state_mutex);
    if (state.generation == ping_generation) state.tx = tx;
}

void on_ping_end(esp_ping_handle_t session, void *)
{
    uint32_t tx = 0, rx = 0;
    esp_ping_get_profile(session, ESP_PING_PROF_REQUEST, &tx, sizeof(tx));
    esp_ping_get_profile(session, ESP_PING_PROF_REPLY, &rx, sizeof(rx));
    std::lock_guard<std::mutex> guard(state_mutex);
    if (state.generation == ping_generation) {
        state.tx = tx;
        state.rx = rx;
        state.ping_valid = true;
        std::snprintf(state.ping_status, sizeof(state.ping_status), "%s",
                      rx == 0 ? "No reply / check ICMP" : rx == tx ? "Ping complete" : "Packet loss detected");
    }
    state.ping_running = false;
    ping_finished = true;
}

void service_ping()
{
    std::lock_guard<std::mutex> guard(state_mutex);
    if (!ping_session) return;
    if (ping_finished) {
        // IDF defers freeing until its ping task exits, after on_ping_end returns.
        esp_ping_delete_session(ping_session);
        ping_session = nullptr;
        ping_finished = false;
        ping_stopping = false;
    } else if (state.generation != ping_generation && !ping_stopping) {
        esp_ping_stop(ping_session);
        ping_stopping = true;
    }
}

void start_ping(const char *target)
{
    std::lock_guard<std::mutex> guard(state_mutex);
    if (ping_session || !state.ipv4 || !state.link) return;
    const char *address = target[0] ? target : state.gateway;
    esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
    if (!ipaddr_aton(address, &config.target_addr) || !IP_IS_V4(&config.target_addr) ||
        ip4_addr_isany_val(*ip_2_ip4(&config.target_addr)) ||
        ip4_addr_get_u32(ip_2_ip4(&config.target_addr)) == IPADDR_BROADCAST) {
        std::snprintf(state.ping_status, sizeof(state.ping_status), "Invalid target IPv4");
        return;
    }
    const int index = esp_netif_get_netif_impl_index(bsp::get_ethernet().get_netif());
    if (index <= 0) {
        std::snprintf(state.ping_status, sizeof(state.ping_status), "ETH interface error");
        return;
    }
    config.interface = static_cast<uint32_t>(index);
    config.count = PING_COUNT;
    config.interval_ms = 1000;
    config.timeout_ms = 1000;
    esp_ping_callbacks_t callbacks{};
    callbacks.on_ping_success = on_ping_reply;
    callbacks.on_ping_timeout = on_ping_timeout;
    callbacks.on_ping_end = on_ping_end;
    state.tx = state.rx = state.rtt_total = 0;
    state.ping_valid = false;
    ping_generation = state.generation;
    ping_finished = ping_stopping = false;
    std::snprintf(state.ping_target, sizeof(state.ping_target), "%s", address);
    esp_err_t error = esp_ping_new_session(&config, &callbacks, &ping_session);
    if (error == ESP_OK) {
        state.ping_running = true;
        error = esp_ping_start(ping_session);
    }
    if (error != ESP_OK) {
        if (ping_session) esp_ping_delete_session(ping_session);
        ping_session = nullptr;
        state.ping_running = false;
        std::snprintf(state.ping_status, sizeof(state.ping_status), "Ping: %s", esp_err_to_name(error));
    } else {
        std::snprintf(state.ping_status, sizeof(state.ping_status), "Pinging: 5 packets");
    }
}

// All BSP lifecycle calls run on one worker, outside LVGL and event callbacks.
void start_ethernet()
{
    auto &ethernet = bsp::get_ethernet();
    auto error = ethernet.init();
    const char *operation = "Init";
    if (error == ESP_OK && !eth_handler) {
        operation = "ETH events";
        error = esp_event_handler_instance_register(ETH_EVENT, ESP_EVENT_ANY_ID,
                    on_ethernet_event, ethernet.get_handle(), &eth_handler);
    }
    if (error == ESP_OK && !ip_handler) {
        operation = "IP events";
        error = esp_event_handler_instance_register(IP_EVENT, ESP_EVENT_ANY_ID,
                    on_ip_event, ethernet.get_netif(), &ip_handler);
    }
    if (error == ESP_OK) {
        operation = "Start";
        error = ethernet.start();
    }
    if (error != ESP_OK) {
        // Unregister before teardown: the callbacks borrow the BSP handles.
        if (ip_handler) {
            esp_event_handler_instance_unregister(IP_EVENT, ESP_EVENT_ANY_ID, ip_handler);
            ip_handler = nullptr;
        }
        if (eth_handler) {
            esp_event_handler_instance_unregister(ETH_EVENT, ESP_EVENT_ANY_ID, eth_handler);
            eth_handler = nullptr;
        }
        const auto cleanup = ethernet.deinit();
        if (cleanup != ESP_OK) ESP_LOGE(TAG, "Cleanup: %s", esp_err_to_name(cleanup));
        {
            std::lock_guard<std::mutex> guard(state_mutex);
            state.started = false;
            clear_link_locked();
        }
        report_error(operation, error);
    }
}

void process_command(const Command &command)
{
    if (command.action == Action::Start) {
        {
            std::lock_guard<std::mutex> guard(state_mutex);
            state.fault = false;
        }
        start_ethernet();
    } else if (command.action == Action::Stop) {
        {
            std::lock_guard<std::mutex> guard(state_mutex);
            clear_link_locked();
        }
        service_ping();
        const auto error = bsp::get_ethernet().stop();
        if (error != ESP_OK) {
            { std::lock_guard<std::mutex> guard(state_mutex); state.started = false; }
            report_error("Stop", error);
        }
        else {
            std::lock_guard<std::mutex> guard(state_mutex);
            state.started = false;
            std::snprintf(state.status, sizeof(state.status), "Stopped");
        }
    } else if (command.action == Action::Ping) {
        start_ping(command.target);
    } else {
        std::lock_guard<std::mutex> guard(state_mutex);
        state.disconnects = state.reconnects = 0;
        if (!state.ping_running) {
            state.tx = state.rx = state.rtt_total = 0;
            state.ping_valid = false;
            std::snprintf(state.ping_status, sizeof(state.ping_status), "Ready: 5 packets");
        }
    }
}

void worker(void *)
{
    Command command{};
    for (;;) {
        if (xQueueReceive(commands, &command, pdMS_TO_TICKS(100)) == pdTRUE) {
            service_ping();
            process_command(command);
            std::lock_guard<std::mutex> guard(state_mutex);
            state.busy = false;
        }
        service_ping();
    }
}

void submit(Action action)
{
    std::lock_guard<std::mutex> guard(state_mutex);
    if (state.busy) return;
    if (action == Action::Start && state.ping_running) return;
    Command command{action};
    std::snprintf(command.target, sizeof(command.target), "%s", widgets.custom_target);
    if (commands && xQueueSend(commands, &command, 0) == pdTRUE) state.busy = true;
}

// UI controls. The editor and periodic rendering run only on the LVGL task.
void action_event(lv_event_t *event)
{
    submit(static_cast<Action>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event))));
}

lv_obj_t *button(lv_obj_t *parent, const char *text, int x, int y, int width, int height)
{
    auto *object = lv_button_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, width, height);
    lv_obj_set_style_radius(object, 6, 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(object, lv_color_hex(UI_SURFACE), 0);
    lv_obj_set_style_border_color(object, lv_color_hex(UI_BORDER), 0);
    lv_obj_set_style_border_width(object, 1, 0);
    lv_obj_set_style_bg_color(object, lv_color_hex(UI_PRESSED), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(object, lv_color_hex(UI_ACCENT), LV_STATE_PRESSED);
    lv_obj_set_style_opa(object, LV_OPA_40, LV_STATE_DISABLED);
    auto *label = ui_label(object, text, &lv_font_montserrat_14, UI_TEXT);
    lv_obj_center(label);
    return object;
}

void close_editor()
{
    if (widgets.editor) lv_obj_delete(widgets.editor);
    widgets.editor = widgets.input = nullptr;
}

void editor_apply(lv_event_t *)
{
    const char *text = lv_textarea_get_text(widgets.input);
    ip_addr_t address{};
    if (text[0] && (!ipaddr_aton(text, &address) || !IP_IS_V4(&address) ||
        ip4_addr_isany_val(*ip_2_ip4(&address)) ||
        ip4_addr_get_u32(ip_2_ip4(&address)) == IPADDR_BROADCAST)) {
        lv_textarea_set_placeholder_text(widgets.input, "Invalid IPv4; try again");
        lv_textarea_set_text(widgets.input, "");
        return;
    }
    std::snprintf(widgets.custom_target, sizeof(widgets.custom_target), "%s", text);
    close_editor();
}

void editor_cancel(lv_event_t *) { close_editor(); }
void editor_key(lv_event_t *event)
{
    auto *matrix = static_cast<lv_obj_t *>(lv_event_get_target(event));
    const char *text = lv_buttonmatrix_get_button_text(matrix, lv_buttonmatrix_get_selected_button(matrix));
    if (!text) return;
    if (std::strcmp(text, LV_SYMBOL_BACKSPACE) == 0) lv_textarea_delete_char(widgets.input);
    else if (std::strcmp(text, "CLEAR") == 0) lv_textarea_set_text(widgets.input, "");
    else lv_textarea_add_text(widgets.input, text);
}

void edit_target(lv_event_t *event)
{
    if (widgets.editor) return;
    auto *target = static_cast<lv_obj_t *>(lv_event_get_target(event));
    widgets.editor = ui_surface(lv_obj_get_parent(lv_obj_get_parent(target)), 0, 0, 480, 222, UI_BG);
    lv_obj_add_flag(widgets.editor, LV_OBJ_FLAG_CLICKABLE);
    auto *title = ui_label(widgets.editor, "PING TARGET  /  empty = gateway", &lv_font_montserrat_14, UI_TEXT);
    lv_obj_set_pos(title, 12, 6);
    widgets.input = lv_textarea_create(widgets.editor);
    lv_obj_set_pos(widgets.input, 12, 29);
    lv_obj_set_size(widgets.input, 240, 36);
    lv_obj_set_style_text_font(widgets.input, &lv_font_montserrat_14, 0);
    lv_textarea_set_one_line(widgets.input, true);
    lv_textarea_set_max_length(widgets.input, 15);
    lv_textarea_set_accepted_chars(widgets.input, "0123456789.");
    lv_textarea_set_placeholder_text(widgets.input, "Gateway (default)");
    lv_textarea_set_text(widgets.input, widgets.custom_target);
    auto *apply = button(widgets.editor, "APPLY", 260, 29, 100, 36);
    auto *cancel = button(widgets.editor, "CANCEL", 368, 29, 100, 36);
    lv_obj_add_event_cb(apply, editor_apply, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(cancel, editor_cancel, LV_EVENT_CLICKED, nullptr);
    static const char *keys[] = {"1", "2", "3", "4", "5", "\n", "6", "7", "8", "9", "0", "\n",
                                 ".", LV_SYMBOL_BACKSPACE, "CLEAR", ""};
    auto *matrix = lv_buttonmatrix_create(widgets.editor);
    lv_obj_set_pos(matrix, 12, 73);
    lv_obj_set_size(matrix, 456, 141);
    lv_buttonmatrix_set_map(matrix, keys);
    lv_obj_set_style_text_font(matrix, &lv_font_montserrat_14, 0);
    lv_obj_set_style_bg_color(matrix, lv_color_hex(UI_BG), 0);
    lv_obj_set_style_border_width(matrix, 0, 0);
    lv_obj_set_style_bg_color(matrix, lv_color_hex(UI_SURFACE), LV_PART_ITEMS);
    lv_obj_set_style_text_color(matrix, lv_color_hex(UI_TEXT), LV_PART_ITEMS);
    lv_obj_add_event_cb(matrix, editor_key, LV_EVENT_VALUE_CHANGED, nullptr);
}

void set_enabled(lv_obj_t *object, bool enabled)
{
    if (enabled) lv_obj_remove_state(object, LV_STATE_DISABLED);
    else lv_obj_add_state(object, LV_STATE_DISABLED);
}
} // namespace

extern "C" void factory_eth_page_timer(Page *page)
{
    if (!page->user_data) return;
    EthSnapshot current;
    { std::lock_guard<std::mutex> guard(state_mutex); current = state; }
    char line[180];
    const auto elapsed = current.link ? static_cast<unsigned>((now_ms() - current.link_since) / 1000) : 0u;
    const auto dhcp_elapsed = static_cast<unsigned>((now_ms() - current.dhcp_since) / 1000);
    const bool dhcp_timeout = current.link && !current.ipv4 && dhcp_elapsed >= DHCP_TIMEOUT_MS / 1000;
    if (current.busy) std::snprintf(line, sizeof(line), "Working...");
    else if (current.link && !current.ipv4 && !current.fault)
        std::snprintf(line, sizeof(line), "%s: %us", dhcp_timeout ? "DHCP timeout; still waiting" : "Waiting DHCP", dhcp_elapsed);
    else std::snprintf(line, sizeof(line), "%s", current.status);
    lv_label_set_text(widgets.status, line);
    lv_obj_set_style_text_color(widgets.status, lv_color_hex(current.fault || dhcp_timeout ? UI_WARNING : static_cast<uint32_t>(UI_ACCENT)), 0);
    std::snprintf(line, sizeof(line), "Link  %s   %s / %s\nMAC  %s\nIPv4   %s\nMask  %s\nGW    %s",
                  current.link ? "UP" : "DOWN", current.speed, current.duplex,
                  current.mac, current.ip, current.mask, current.gateway);
    lv_label_set_text(widgets.network, line);
    std::snprintf(line, sizeof(line), "UP %02u:%02u:%02u   DOWN %lu   RECONNECT %lu",
                  elapsed / 3600, elapsed / 60 % 60, elapsed % 60,
                  static_cast<unsigned long>(current.disconnects), static_cast<unsigned long>(current.reconnects));
    lv_label_set_text(widgets.stats, line);
    lv_label_set_text(widgets.ping_status, current.ping_status);
    lv_obj_set_style_text_color(widgets.ping_status, lv_color_hex(
        current.ping_valid && current.rx < current.tx ? UI_WARNING : static_cast<uint32_t>(UI_ACCENT)), 0);
    const char *target = widgets.custom_target[0] ? widgets.custom_target : current.gateway;
    std::snprintf(line, sizeof(line), "%s  %s", widgets.custom_target[0] ? "IP" : "GW", target);
    lv_label_set_text(lv_obj_get_child(widgets.target, 0), line);
    // While running, show the address actually being tested, even if the editor changed.
    if (current.ping_running || current.ping_valid) {
        const unsigned loss = current.tx ? (current.tx - current.rx) * 100 / current.tx : 0;
        if (current.rx)
            std::snprintf(line, sizeof(line), "%s\nTX %lu   RX %lu\nLoss %u%%   Avg %lu ms",
                          current.ping_target, static_cast<unsigned long>(current.tx), static_cast<unsigned long>(current.rx),
                          loss, static_cast<unsigned long>(current.rtt_total / current.rx));
        else
            std::snprintf(line, sizeof(line), "%s\nTX %lu   RX 0\nLoss %s   Avg --",
                          current.ping_target, static_cast<unsigned long>(current.tx), current.tx ? "100%" : "--");
    } else std::snprintf(line, sizeof(line), "TX --   RX --\nLoss --   Avg --");
    lv_label_set_text(widgets.result, line);
    set_enabled(widgets.start, commands && !current.busy && !current.started && !current.ping_running);
    set_enabled(widgets.stop, commands && !current.busy && current.started);
    set_enabled(widgets.ping, commands && !current.busy && current.ipv4 && !current.ping_running);
    set_enabled(widgets.clear, commands && !current.busy && !current.ping_running);
    set_enabled(widgets.target, !current.ping_running);
}

extern "C" void factory_eth_page_create(Page *page)
{
    ui_style_page(page);
    widgets = {};
    page->user_data = &widgets;
    auto *network = ui_surface(page->root, 8, 60, 256, 102, UI_SURFACE);
    widgets.network = ui_label(network, "", &lv_font_montserrat_14, UI_TEXT);
    lv_obj_set_pos(widgets.network, 10, 2);
    lv_obj_set_style_text_line_space(widgets.network, 1, 0);
    auto *ping = ui_surface(page->root, 272, 60, 200, 102, UI_SURFACE);
    widgets.target = button(ping, "GW --", 6, 3, 188, 24);
    lv_obj_add_event_cb(widgets.target, edit_target, LV_EVENT_CLICKED, nullptr);
    widgets.result = ui_label(ping, "", &lv_font_montserrat_12, UI_TEXT);
    lv_obj_set_pos(widgets.result, 10, 31);
    lv_obj_set_style_text_line_space(widgets.result, 3, 0);
    widgets.ping_status = ui_label(ping, "", &lv_font_montserrat_12, UI_ACCENT);
    lv_obj_set_pos(widgets.ping_status, 10, 83);
    widgets.status = ui_label(page->root, "", &lv_font_montserrat_14, UI_ACCENT);
    lv_obj_set_pos(widgets.status, 12, 37);
    widgets.stats = ui_label(page->root, "", &lv_font_montserrat_12, UI_MUTED);
    lv_obj_set_pos(widgets.stats, 12, 166);
    widgets.start = button(page->root, "START", 8, 184, 92, 32);
    widgets.stop = button(page->root, "STOP", 108, 184, 92, 32);
    widgets.ping = button(page->root, "PING", 208, 184, 126, 32);
    widgets.clear = button(page->root, "CLEAR STATS", 342, 184, 130, 32);
    const auto actions = { std::pair{widgets.start, Action::Start}, {widgets.stop, Action::Stop},
                           {widgets.ping, Action::Ping}, {widgets.clear, Action::Clear} };
    for (const auto &entry : actions)
        lv_obj_add_event_cb(entry.first, action_event, LV_EVENT_CLICKED,
                           reinterpret_cast<void *>(static_cast<intptr_t>(entry.second)));
    // Create last, so the fixed y=0 title remains in front of all regular content.
    auto *bar = ui_surface(page->root, 0, 0, 480, 30, UI_SURFACE);
    auto *title = ui_label(bar, "ETHERNET TEST", &lv_font_montserrat_16, UI_TEXT);
    lv_obj_set_pos(title, 12, 6);
    auto *config = ui_label(bar, "IP101 / RMII", &lv_font_montserrat_12, UI_STATUS);
    lv_obj_align(config, LV_ALIGN_RIGHT_MID, -12, 0);
    if (!commands) {
        commands = xQueueCreate(1, sizeof(Command));
        if (commands && xTaskCreate(worker, "eth_test", 4096, nullptr, 3, nullptr) != pdPASS) {
            vQueueDelete(commands);
            commands = nullptr;
        }
        if (!commands) report_error("Worker", ESP_ERR_NO_MEM);
    }
    factory_eth_page_timer(page);
}

extern "C" void factory_eth_page_leave(Page *) { close_editor(); }
