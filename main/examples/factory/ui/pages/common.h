#pragma once

#include "lvgl_page_manager.h"

#include <stdint.h>

#ifdef __cplusplus
#include <gps.hpp>

// Background services shared by the home, settings and GPS pages.
namespace factory_status
{
    struct RadioStatus
    {
        bool wifi_requested;
        bool wifi_started;
        bool wifi_connected;
        bool ble_requested;
        bool ble_enabled;
        esp_err_t wifi_error;
        esp_err_t ble_error;
    };

    // Call from the UI task. Workers live across page changes and never call LVGL.
    void start();
    void set_wifi_enabled(bool enabled);
    void set_ble_enabled(bool enabled);
    RadioStatus radio_status();
    constexpr unsigned WIFI_SCAN_MAX_NETWORKS = 32;
    struct WifiNetwork
    {
        char ssid[33];
        int8_t rssi;
    };
    struct WifiScanStatus
    {
        uint32_t generation;
        bool busy;
        esp_err_t error;
        uint16_t count;
        WifiNetwork networks[WIFI_SCAN_MAX_NETWORKS];
    };
    // Queue scans on the existing radio worker; snapshots are safe on the UI task.
    esp_err_t request_wifi_scan();
    void wifi_scan_status(WifiScanStatus &status);
    enum class WifiConnectionState : uint8_t { idle, connecting, connected, failed };
    struct WifiConnectionStatus
    {
        uint32_t generation;
        WifiConnectionState state;
        esp_err_t error;
        esp_err_t save_error;
        char ssid[33];
        char saved_ssid[33];
        // Actual associated network, including automatic boot/recovery connections.
        char connected_ssid[33];
    };
    // A null password reuses saved credentials for the same SSID; "" is an open network.
    esp_err_t request_wifi_connection(const char *ssid, const char *password);
    void wifi_connection_status(WifiConnectionStatus &status);
    bool time_ready();

    // Start the persistent GPS worker; called by start() from the UI task.
    void start_gps();
    bool gps_fixed();
    bool gps_snapshot(bsp::GpsData &data);
    esp_err_t gps_diagnostics(bsp::GpsDiagnostics &diagnostics);
    esp_err_t gps_last_error();
} // namespace factory_status
#endif

enum
{
    UI_BG = 0x101519,
    UI_SURFACE = 0x1D262D,
    UI_BORDER = 0x34424C,
    UI_TEXT = 0xF0F4F5,
    UI_MUTED = 0xA5B4BE,
    UI_STATUS = 0xC0CCD4,
    UI_ACCENT = 0xC8F36A,
    UI_PRESSED = 0x34452C,
    UI_STATUS_BAR_HEIGHT = 28,
    BOOT_DURATION_MS = 2200,
};

static inline lv_obj_t *ui_label(lv_obj_t *parent, const char *text,
                                 const lv_font_t *font, uint32_t color)
{
    lv_obj_t *obj = lv_label_create(parent);
    lv_label_set_text(obj, text);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

static inline lv_obj_t *ui_surface(lv_obj_t *parent, int x, int y,
                                   int width, int height, uint32_t color)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, height);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_remove_flag(obj, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    return obj;
}

static inline void ui_style_page(Page *page)
{
    // The page manager's legacy default is 720x720; use the active display size.
    lv_obj_set_size(page->root, lv_display_get_horizontal_resolution(NULL),
                    lv_display_get_vertical_resolution(NULL));
    lv_obj_set_style_bg_color(page->root, lv_color_hex(UI_BG), 0);
    lv_obj_set_style_bg_opa(page->root, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(page->root, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(page->root, lv_color_hex(UI_TEXT), 0);
    lv_obj_set_style_radius(page->root, 0, 0);
}

static inline void ui_set_opacity(void *obj, int32_t value)
{
    lv_obj_set_style_opa((lv_obj_t *)obj, (lv_opa_t)value, 0);
}

static inline void ui_animate_opacity(lv_obj_t *obj, int from, int to,
                                      uint32_t duration, uint32_t delay)
{
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, obj);
    lv_anim_set_exec_cb(&anim, ui_set_opacity);
    lv_anim_set_values(&anim, from, to);
    lv_anim_set_duration(&anim, duration);
    lv_anim_set_delay(&anim, delay);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_in_out);
    lv_anim_start(&anim);
}
