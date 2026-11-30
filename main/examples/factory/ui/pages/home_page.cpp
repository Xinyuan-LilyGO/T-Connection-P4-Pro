#include "common.h"

#include <device.hpp>
#include <esp_bt_main.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_netif_sntp.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs.h>

#include <atomic>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <cstdio>
#include <memory>
#include <new>

namespace
{
    // Persistent radio state. The worker never calls LVGL.
    constexpr char TAG[] = "factory_status";
    std::atomic<bool> wifi_requested{true}, ble_requested{};
    std::atomic<bool> wifi_started{}, wifi_connected{}, ble_enabled{};
    std::atomic<bool> time_synchronized{};
    std::atomic<esp_err_t> wifi_error{ESP_OK}, ble_error{ESP_OK};
    TaskHandle_t radio_task_handle{};
    std::atomic<bool> scan_requested{};
    portMUX_TYPE scan_lock = portMUX_INITIALIZER_UNLOCKED;
    factory_status::WifiScanStatus scan_status{};

    // Connection requests share the scan lock; credentials never enter UI snapshots.
    struct WifiProfile { char ssid[33]; char password[65]; };
    struct StoredWifiProfile { uint8_t version; WifiProfile profile; };
    static_assert(sizeof(StoredWifiProfile) == 99, "Stable NVS profile layout");
    factory_status::WifiConnectionStatus connection_status{};
    WifiProfile connection_request{}, current_profile{}, saved_profile{}, pending_profile{};
    bool connection_requested{}, reuse_saved_password{}, connection_in_progress{}, profile_loaded{}, restore_previous_profile{};
    int64_t connection_deadline{};
    constexpr int64_t kConnectionTimeoutUs = 30000000;
    constexpr char kWifiNamespace[] = "factory_wifi";

    bool valid_wifi_profile(const WifiProfile &profile)
    {
        const size_t ssid_length = strnlen(profile.ssid, sizeof(profile.ssid));
        const size_t length = strnlen(profile.password, sizeof(profile.password));
        if (!ssid_length || ssid_length > 32 || length > 64) return false;
        if (!length) return true;
        if (length < 8) return false;
        if (length < 64) return true;
        for (size_t i = 0; i < length; ++i)
        {
            const char c = profile.password[i];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
                return false;
        }
        return true;
    }

    void publish_saved_profile()
    {
        portENTER_CRITICAL(&scan_lock);
        std::memcpy(connection_status.saved_ssid, saved_profile.ssid, sizeof(saved_profile.ssid));
        ++connection_status.generation;
        portEXIT_CRITICAL(&scan_lock);
    }

    void load_wifi_profile()
    {
        // The BSP initializes NVS. Never erase storage to recover from a read failure.
        current_profile = {};
        saved_profile = {};
        if (std::strlen(CONFIG_FACTORY_WIFI_SSID) <= 32 && std::strlen(CONFIG_FACTORY_WIFI_PASSWORD) <= 64)
        {
            std::strcpy(current_profile.ssid, CONFIG_FACTORY_WIFI_SSID);
            std::strcpy(current_profile.password, CONFIG_FACTORY_WIFI_PASSWORD);
            if (!valid_wifi_profile(current_profile)) current_profile = {};
        }
        nvs_handle_t handle{};
        auto error = nvs_open(kWifiNamespace, NVS_READONLY, &handle);
        if (error == ESP_OK)
        {
            StoredWifiProfile stored{};
            size_t size = sizeof(stored);
            error = nvs_get_blob(handle, "profile", &stored, &size);
            if (error == ESP_OK)
            {
                if (size == sizeof(stored) && stored.version == 1 && valid_wifi_profile(stored.profile))
                    current_profile = saved_profile = stored.profile;
                else error = ESP_ERR_INVALID_ARG;
            }
            std::memset(&stored, 0, sizeof(stored));
            nvs_close(handle);
        }
        if (error != ESP_OK && error != ESP_ERR_NVS_NOT_FOUND)
            ESP_LOGW(TAG, "Wi-Fi profile read: %s; using factory fallback", esp_err_to_name(error));
        publish_saved_profile();
        profile_loaded = true;
    }

    esp_err_t save_wifi_profile(const WifiProfile &profile)
    {
        nvs_handle_t handle{};
        auto error = nvs_open(kWifiNamespace, NVS_READWRITE, &handle);
        if (error != ESP_OK) return error;
        StoredWifiProfile stored{};
        stored.version = 1;
        stored.profile = profile;
        // One versioned blob keeps SSID and password together across interrupted writes.
        error = nvs_set_blob(handle, "profile", &stored, sizeof(stored));
        if (error == ESP_OK) error = nvs_commit(handle);
        std::memset(&stored, 0, sizeof(stored));
        nvs_close(handle);
        if (error == ESP_OK)
        {
            saved_profile = profile;
            publish_saved_profile();
        }
        return error;
    }

    esp_err_t start_wifi_profile(bsp::Esp32c6Device &radio, const WifiProfile &profile)
    {
        bsp::Esp32c6WifiStationConfig station{};
        auto error = profile.ssid[0] ? bsp::Esp32c6Device::make_wifi_station_config(
            profile.ssid, profile.password, station) : ESP_OK;
        station.connect_immediately = profile.ssid[0] != '\0';
        station.power_save = WIFI_PS_NONE;
        // The connection request has its own deadline; retain automatic reconnect afterward.
        station.maximum_reconnect_attempts = 0;
        if (!profile.password[0]) station.minimum_auth_mode = WIFI_AUTH_OPEN;
        return error == ESP_OK ? radio.start_wifi_station(station) : error;
    }

    void finish_wifi_connection(esp_err_t error, esp_err_t save_error = ESP_OK)
    {
        connection_in_progress = false;
        std::memset(&pending_profile, 0, sizeof(pending_profile));
        portENTER_CRITICAL(&scan_lock);
        connection_status.state = error == ESP_OK ? factory_status::WifiConnectionState::connected
                                                 : factory_status::WifiConnectionState::failed;
        connection_status.error = error;
        connection_status.save_error = save_error;
        ++connection_status.generation;
        portEXIT_CRITICAL(&scan_lock);
    }

    void service_wifi_connection(bsp::Esp32c6Device &radio)
    {
        bool requested = false, use_saved = false;
        portENTER_CRITICAL(&scan_lock);
        if (connection_requested)
        {
            requested = true;
            use_saved = reuse_saved_password;
            pending_profile = connection_request;
            std::memset(&connection_request, 0, sizeof(connection_request));
            connection_requested = false;
        }
        portEXIT_CRITICAL(&scan_lock);
        if (requested)
        {
            if (use_saved && !std::strcmp(saved_profile.ssid, pending_profile.ssid))
                pending_profile = saved_profile;
            if (!wifi_requested || !valid_wifi_profile(pending_profile) ||
                (use_saved && std::strcmp(saved_profile.ssid, pending_profile.ssid)))
            {
                finish_wifi_connection(ESP_ERR_INVALID_STATE);
                return;
            }
            // Stop/start through the BSP clears the old IP/association before changing credentials.
            restore_previous_profile = true;
            wifi_connected = false;
            auto error = radio.status().wifi_started ? radio.stop_wifi() : ESP_OK;
            if (error == ESP_OK) error = start_wifi_profile(radio, pending_profile);
            if (error != ESP_OK)
            {
                finish_wifi_connection(error);
                return; // The lifecycle loop will restart the previous known profile.
            }
            connection_in_progress = true;
            connection_deadline = esp_timer_get_time() + kConnectionTimeoutUs;
        }
        if (!connection_in_progress) return;
        const auto state = radio.status();
        if (wifi_requested && state.state == bsp::Esp32c6State::ready && state.transport_up && state.wifi_connected)
        {
            wifi_ap_record_t ap{};
            esp_netif_ip_info_t ip{};
            auto *netif = radio.wifi_station_netif();
            const auto error = radio.station_access_point(ap);
            // The BSP's connected flag requires GOT_IP; also verify the target SSID.
            if (error == ESP_OK && netif && esp_netif_get_ip_info(netif, &ip) == ESP_OK && ip.ip.addr &&
                !std::strncmp(reinterpret_cast<const char *>(ap.ssid), pending_profile.ssid, 33))
            {
                current_profile = pending_profile;
                restore_previous_profile = false;
                const auto save_error = save_wifi_profile(current_profile);
                finish_wifi_connection(ESP_OK, save_error);
                return;
            }
        }
        if (!wifi_requested || esp_timer_get_time() >= connection_deadline || state.state == bsp::Esp32c6State::failed)
        {
            if (state.wifi_started) (void)radio.stop_wifi();
            finish_wifi_connection(!wifi_requested ? ESP_ERR_INVALID_STATE : ESP_ERR_TIMEOUT);
            // current_profile remains the previous working network on failure.
        }
    }

    void update_connected_network(bsp::Esp32c6Device &radio)
    {
        char ssid[33]{};
        const auto state = radio.status();
        if (wifi_requested && state.state == bsp::Esp32c6State::ready &&
            state.transport_up && state.wifi_connected)
        {
            wifi_ap_record_t ap{};
            if (radio.station_access_point(ap) == ESP_OK)
                std::memcpy(ssid, ap.ssid, 32);
        }
        portENTER_CRITICAL(&scan_lock);
        std::memcpy(connection_status.connected_ssid, ssid, sizeof(ssid));
        portEXIT_CRITICAL(&scan_lock);
    }

    void scan_wifi(bsp::Esp32c6Device &radio)
    {
        factory_status::WifiScanStatus result{};
        const auto state = radio.status();
        result.error = ESP_ERR_INVALID_STATE;
        if (wifi_requested && state.state == bsp::Esp32c6State::ready && state.wifi_started)
        {
            // AP records are too large for the radio task's stack.
            auto records = std::unique_ptr<wifi_ap_record_t[]>(
                new (std::nothrow) wifi_ap_record_t[factory_status::WIFI_SCAN_MAX_NETWORKS]);
            result.error = ESP_ERR_NO_MEM;
            if (records)
            {
                uint16_t count = factory_status::WIFI_SCAN_MAX_NETWORKS;
                result.error = radio.scan_access_points(records.get(), count);
                if (result.error == ESP_OK)
                {
                    result.count = count;
                    for (uint16_t i = 0; i < count; ++i)
                    {
                        std::memcpy(result.networks[i].ssid, records[i].ssid, 32);
                        result.networks[i].ssid[32] = '\0';
                        result.networks[i].rssi = records[i].rssi;
                    }
                }
            }
        }
        portENTER_CRITICAL(&scan_lock);
        result.generation = scan_status.generation + 1;
        scan_status = result;
        portEXIT_CRITICAL(&scan_lock);
        ESP_LOGI(TAG, "Wi-Fi scan: %s, %u APs", esp_err_to_name(result.error), result.count);
    }

    // Bluetooth host lifecycle and transport recovery.
    esp_err_t stop_ble_host()
    {
        if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED)
        {
            const auto error = esp_bluedroid_disable();
            if (error != ESP_OK)
                return error;
        }
        if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_INITIALIZED)
            return esp_bluedroid_deinit();
        return ESP_OK;
    }

    esp_err_t start_ble_host()
    {
        if (esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED)
            return ESP_OK;
        auto error = esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_UNINITIALIZED
                         ? esp_bluedroid_init()
                         : ESP_OK;
        if (error == ESP_OK)
            error = esp_bluedroid_enable();
        if (error != ESP_OK)
            (void)stop_ble_host();
        return error;
    }

    esp_err_t recovery_hook(connectivity::Esp32c6RecoveryPhase phase, void *)
    {
        // The connectivity component restarts the controller between these hooks.
        ble_enabled = false;
        wifi_connected = false;
        const auto error = phase == connectivity::Esp32c6RecoveryPhase::before_transport_restart
                               ? stop_ble_host()
                               : start_ble_host();
        ble_error = error;
        return error;
    }

    // Network time and serialized Wi-Fi/BLE background work.
    void time_sync_callback(timeval *)
    {
        time_synchronized = true;
        ESP_LOGI(TAG, "Network time synchronized (%s)", CONFIG_FACTORY_TIMEZONE);
    }

    void radio_task(void *)
    {
        auto &radio = bsp::get_esp32c6();
        bsp::Esp32c6Config config{};
        config.recovery_hook = recovery_hook;
        bool sntp_initialized = false;
        bool was_connected = false;
        int64_t next_init = 0, next_wifi = 0, next_ble = 0, next_sntp = 0;
        if (setenv("TZ", CONFIG_FACTORY_TIMEZONE, 1) == 0)
            tzset();

        while (true)
        {
            const int64_t now = esp_timer_get_time();
            if (!radio.is_initialized() && (wifi_requested || ble_requested) && now >= next_init)
            {
                constexpr auto dma_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT;
                ESP_LOGI(TAG, "Deferred C6 init: internal DMA free=%u, largest=%u bytes",
                         static_cast<unsigned>(heap_caps_get_free_size(dma_caps)),
                         static_cast<unsigned>(heap_caps_get_largest_free_block(dma_caps)));
                const auto error = radio.init(config);
                wifi_error = error;
                ble_error = error;
                next_init = esp_timer_get_time() + 10000000;
                if (error != ESP_OK)
                    ESP_LOGW(TAG, "C6 init: %s; retry in 10s", esp_err_to_name(error));
            }

            auto state = radio.status();
            if (state.state == bsp::Esp32c6State::failed && radio.is_initialized() &&
                (wifi_requested || ble_requested) && now >= next_init)
            {
                const auto error = radio.recover();
                wifi_error = error;
                ble_error = error;
                next_init = esp_timer_get_time() + 10000000;
                ESP_LOGI(TAG, "C6 recovery: %s", esp_err_to_name(error));
                state = radio.status();
            }
            if (state.state == bsp::Esp32c6State::ready)
            {
                if (!profile_loaded) load_wifi_profile();
                const bool want_wifi = wifi_requested.load();
                if (!want_wifi && sntp_initialized)
                {
                    esp_netif_sntp_deinit();
                    sntp_initialized = false;
                }
                if ((want_wifi != state.wifi_started || (want_wifi && restore_previous_profile)) &&
                    now >= next_wifi && !connection_in_progress)
                {
                    esp_err_t error;
                    if (want_wifi)
                    {
                        error = state.wifi_started ? radio.stop_wifi() : ESP_OK;
                        if (error == ESP_OK) error = start_wifi_profile(radio, current_profile);
                        if (error == ESP_OK) restore_previous_profile = false;
                    }
                    else
                    {
                        error = radio.stop_wifi();
                    }
                    wifi_error = error;
                    next_wifi = now + 5000000;
                    ESP_LOGI(TAG, "Wi-Fi %s: %s", want_wifi ? "start" : "stop", esp_err_to_name(error));
                }

                const bool want_ble = ble_requested.load();
                const auto host_state = esp_bluedroid_get_status();
                const bool change_ble = want_ble
                                            ? !state.bluetooth_controller_enabled || host_state != ESP_BLUEDROID_STATUS_ENABLED
                                            : state.bluetooth_controller_enabled || host_state != ESP_BLUEDROID_STATUS_UNINITIALIZED;
                if (change_ble && now >= next_ble)
                {
                    esp_err_t error;
                    if (want_ble)
                    {
                        error = state.bluetooth_controller_enabled ? ESP_OK : radio.start_bluetooth_controller();
                        if (error == ESP_OK)
                        {
                            error = start_ble_host();
                            if (error != ESP_OK)
                                (void)radio.stop_bluetooth_controller();
                        }
                    }
                    else
                    {
                        error = stop_ble_host();
                        if (error == ESP_OK && state.bluetooth_controller_enabled)
                            error = radio.stop_bluetooth_controller();
                    }
                    ble_error = error;
                    next_ble = now + 5000000;
                    ESP_LOGI(TAG, "BLE %s: %s", want_ble ? "start" : "stop", esp_err_to_name(error));
                }
            }

            service_wifi_connection(radio);
            if (scan_requested.exchange(false))
                scan_wifi(radio);

            state = radio.status();
            update_connected_network(radio);
            const bool ready = state.state == bsp::Esp32c6State::ready && state.transport_up;
            wifi_started = ready && state.wifi_started;
            // The BSP reports connected only after IP_EVENT_STA_GOT_IP.
            const bool connected = ready && state.wifi_connected;
            wifi_connected = connected;
            ble_enabled = ready && state.bluetooth_controller_enabled &&
                          esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED;
            if (connected && !sntp_initialized && now >= next_sntp)
            {
                esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG(CONFIG_FACTORY_NTP_SERVER);
                sntp.sync_cb = time_sync_callback;
                const auto error = esp_netif_sntp_init(&sntp);
                sntp_initialized = error == ESP_OK;
                next_sntp = now + 10000000;
                ESP_LOGI(TAG, "SNTP start: %s", esp_err_to_name(error));
            }
            else if (connected && !was_connected && sntp_initialized)
            {
                // Also request a fresh sync after reconnecting, without blocking UI.
                (void)esp_netif_sntp_start();
            }
            was_connected = connected;
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }
} // namespace

// Shared status and control API used by the home and settings pages.
namespace factory_status
{
    void start()
    {
        // Invoked only by the LVGL task; returning home never duplicates workers.
        if (!radio_task_handle &&
            xTaskCreate(radio_task, "factory_radio", 6144, nullptr, 4, &radio_task_handle) != pdPASS)
        {
            wifi_error = ESP_ERR_NO_MEM;
            ble_error = ESP_ERR_NO_MEM;
            ESP_LOGE(TAG, "Cannot create radio task");
        }
        start_gps();
    }

    void set_wifi_enabled(bool enabled)
    {
        wifi_error = ESP_OK;
        wifi_requested = enabled;
    }

    void set_ble_enabled(bool enabled)
    {
        ble_error = ESP_OK;
        ble_requested = enabled;
    }

    RadioStatus radio_status()
    {
        return {wifi_requested.load(), wifi_started.load(), wifi_connected.load(),
                ble_requested.load(), ble_enabled.load(), wifi_error.load(), ble_error.load()};
    }

    esp_err_t request_wifi_scan()
    {
        if (!radio_task_handle || !wifi_requested || !wifi_started)
            return ESP_ERR_INVALID_STATE;
        portENTER_CRITICAL(&scan_lock);
        const bool busy = scan_status.busy || connection_status.state == WifiConnectionState::connecting;
        if (!busy)
        {
            scan_status.busy = true;
            scan_status.error = ESP_OK;
            scan_requested = true;
        }
        portEXIT_CRITICAL(&scan_lock);
        return busy ? ESP_ERR_NOT_FINISHED : ESP_OK;
    }

    void wifi_scan_status(WifiScanStatus &status)
    {
        portENTER_CRITICAL(&scan_lock);
        status = scan_status;
        portEXIT_CRITICAL(&scan_lock);
    }

    esp_err_t request_wifi_connection(const char *ssid, const char *password)
    {
        if (!ssid || strnlen(ssid, 33) == 0 || strnlen(ssid, 33) > 32 ||
            (password && strnlen(password, 65) > 64)) return ESP_ERR_INVALID_ARG;
        WifiProfile request{};
        std::strcpy(request.ssid, ssid);
        if (password) std::strcpy(request.password, password);
        if (password && !valid_wifi_profile(request)) return ESP_ERR_INVALID_ARG;
        if (!radio_task_handle || !wifi_requested || !wifi_started) return ESP_ERR_INVALID_STATE;
        portENTER_CRITICAL(&scan_lock);
        esp_err_t error = ESP_OK;
        if (scan_status.busy || connection_status.state == WifiConnectionState::connecting)
            error = ESP_ERR_NOT_FINISHED;
        else if (!password && std::strcmp(connection_status.saved_ssid, ssid))
            error = ESP_ERR_NOT_FOUND;
        else
        {
            connection_request = request;
            reuse_saved_password = password == nullptr;
            connection_requested = true;
            connection_status.state = WifiConnectionState::connecting;
            connection_status.error = connection_status.save_error = ESP_OK;
            std::memcpy(connection_status.ssid, request.ssid, sizeof(request.ssid));
            ++connection_status.generation;
        }
        portEXIT_CRITICAL(&scan_lock);
        std::memset(&request, 0, sizeof(request));
        return error;
    }

    void wifi_connection_status(WifiConnectionStatus &status)
    {
        portENTER_CRITICAL(&scan_lock);
        status = connection_status;
        portEXIT_CRITICAL(&scan_lock);
    }

    bool time_ready() { return time_synchronized.load(); }
} // namespace factory_status

// Home status bar.
static lv_obj_t *status_clock;
static lv_obj_t *status_date;
static lv_obj_t *status_wifi;
static lv_obj_t *status_ble;
static lv_obj_t *status_gps;

static void update_status_bar()
{
  const auto state = factory_status::radio_status();
  lv_obj_set_style_text_color(status_wifi,
                              lv_color_hex(state.wifi_connected ? UI_ACCENT : UI_MUTED), 0);
  lv_obj_set_style_text_color(status_ble,
                              lv_color_hex(state.ble_enabled ? UI_ACCENT : UI_MUTED), 0);
  lv_obj_set_style_text_color(status_gps,
                              lv_color_hex(factory_status::gps_fixed() ? UI_ACCENT : UI_MUTED), 0);

  const std::time_t now = std::time(nullptr);
  std::tm local{};
  if (factory_status::time_ready() && localtime_r(&now, &local) != nullptr && local.tm_year >= 124)
  {
    char clock[9], date[11];
    std::strftime(clock, sizeof(clock), "%H:%M:%S", &local);
    std::strftime(date, sizeof(date), "%Y/%m/%d", &local);
    lv_label_set_text(status_clock, clock);
    lv_label_set_text(status_date, date);
  }
}

// Application carousel state, drawing and interaction.
typedef enum
{
  ICON_SYMBOL,
  ICON_LORA,
  ICON_ETH,
} factory_icon_type_t;

typedef struct
{
  const char *name;
  const char *symbol;
  factory_icon_type_t icon;
  PageType page;
} factory_app_t;

static const factory_app_t apps[] = {
    {"LORA", NULL, ICON_LORA, PAGE_LORA},
    {"GPS", LV_SYMBOL_GPS, ICON_SYMBOL, PAGE_GPS},
    {"SERIAL", LV_SYMBOL_USB, ICON_SYMBOL, PAGE_SERIAL},
    {"ETH", NULL, ICON_ETH, PAGE_HOME},
    {"ADC", LV_SYMBOL_CHARGE, ICON_SYMBOL, PAGE_ADC_METER},
    {"INPUT", LV_SYMBOL_LIST, ICON_SYMBOL, PAGE_INPUT_CHECK},
    {"SET", LV_SYMBOL_SETTINGS, ICON_SYMBOL, PAGE_SET},
};

static constexpr int APP_COUNT = sizeof(apps) / sizeof(apps[0]);
static constexpr int APP_SLOT_WIDTH = 152;
static constexpr int APP_COPY_COUNT = 3;
static constexpr lv_opa_t APP_SIDE_OPA = LV_OPA_40;
static constexpr int APP_SIDE_SCALE = 216; // LVGL uses 256 for 100%: sides are about 84%.
static lv_obj_t *app_carousel;
static lv_obj_t *app_buttons[APP_COUNT * APP_COPY_COUNT];
static lv_obj_t *app_dots[APP_COUNT];
static lv_obj_t *app_count;
static int highlighted_slot = -1;
static bool recentering;
static bool carousel_pressed;
static bool suppress_app_click;
static lv_draw_buf_t *app_images[APP_COUNT][3];

static int app_center_distance(int slot)
{
  return LV_ABS(slot * APP_SLOT_WIDTH - lv_obj_get_scroll_x(app_carousel) - APP_SLOT_WIDTH);
}

static lv_opa_t app_opacity(int slot)
{
  const int distance = LV_MIN(APP_SLOT_WIDTH, app_center_distance(slot));
  return static_cast<lv_opa_t>(LV_OPA_COVER -
                               (LV_OPA_COVER - APP_SIDE_OPA) * distance / APP_SLOT_WIDTH);
}

static int app_scale(int slot)
{
  // Continue shrinking beyond the neighboring position, so cards grow as
  // they enter the viewport rather than starting at their full side size.
  const int distance = LV_MIN(APP_SLOT_WIDTH * 2, app_center_distance(slot));
  return LV_SCALE_NONE - (LV_SCALE_NONE - APP_SIDE_SCALE) * distance / APP_SLOT_WIDTH;
}

static void free_app_images(lv_event_t *)
{
  for (auto &images : app_images)
    for (auto &image : images)
      if (image)
      {
        lv_draw_buf_destroy(image);
        image = nullptr;
      }
}

static void draw_app_image(lv_event_t *event)
{
  auto *button = static_cast<lv_obj_t *>(lv_event_get_user_data(event));
  const int slot = static_cast<int>(lv_obj_get_index(lv_obj_get_parent(button)));
  const int state = lv_obj_has_state(button, LV_STATE_PRESSED) ? 2 : (slot == highlighted_slot ? 1 : 0);
  lv_draw_image_dsc_t image;
  lv_draw_image_dsc_init(&image);
  image.src = app_images[slot % APP_COUNT][state];
  // Blend the shared image directly; scrolling needs no extra opacity layer.
  image.opa = app_opacity(slot);
  lv_area_t area;
  lv_obj_get_coords(lv_obj_get_parent(button), &area);
  image.scale_x = image.scale_y = app_scale(slot);
  image.pivot = {lv_area_get_width(&area) / 2, lv_area_get_height(&area) / 2};
  lv_draw_image(lv_event_get_layer(event), &image, &area);
}

static void cache_app_images(lv_obj_t *root)
{
  // Cache all three visual states once per logical app. Repeated copies share
  // pixels, while their lightweight buttons keep native LVGL hit testing.
  // Capture the opaque slot too, so rounded corners retain the exact backdrop.
  for (int i = 0; i < APP_COUNT; ++i)
  {
    auto *button = app_buttons[i];
    auto *slot = lv_obj_get_parent(button);
    for (int state = 0; state < 3; ++state)
    {
      lv_obj_set_style_border_color(button,
                                    lv_color_hex(state ? UI_ACCENT : UI_BORDER), 0);
      if (state == 2)
        lv_obj_add_state(button, LV_STATE_PRESSED);
      app_images[i][state] = lv_snapshot_take(slot, LV_COLOR_FORMAT_RGB888);
      lv_obj_remove_state(button, LV_STATE_PRESSED);
      lv_obj_set_style_border_color(button, lv_color_hex(UI_BORDER), 0);
      if (!app_images[i][state])
      {
        // Keep the original vector controls intact if PSRAM is insufficient.
        free_app_images(nullptr);
        return;
      }
    }
  }
  for (auto *button : app_buttons)
  {
    lv_obj_clean(button);
    lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_add_event_cb(lv_obj_get_parent(button), draw_app_image,
                        LV_EVENT_DRAW_MAIN, button);
  }
  lv_obj_add_event_cb(root, free_app_images, LV_EVENT_DELETE, nullptr);
}

static void update_carousel_selection()
{
  // Snapshot allocation can fall back to vector controls. Keep the same effects
  // there, including movements that do not yet change the selected app.
  if (!app_images[0][0])
    for (int i = 0; i < APP_COUNT * APP_COPY_COUNT; ++i)
    {
      const auto opacity = app_opacity(i);
      if (lv_obj_get_style_opa(app_buttons[i], 0) != opacity)
        lv_obj_set_style_opa(app_buttons[i], opacity, 0);
      const int scale = app_scale(i);
      if (lv_obj_get_style_transform_scale_x(app_buttons[i], 0) != scale)
      {
        lv_obj_set_style_transform_scale_x(app_buttons[i], scale, 0);
        lv_obj_set_style_transform_scale_y(app_buttons[i], scale, 0);
      }
    }
  const int left_slot = (lv_obj_get_scroll_x(app_carousel) + APP_SLOT_WIDTH / 2) /
                        APP_SLOT_WIDTH;
  const int center_slot = left_slot + 1;
  if (center_slot == highlighted_slot)
    return;
  const int previous = highlighted_slot;
  highlighted_slot = center_slot;
  if (previous >= 0)
    lv_obj_set_style_border_color(app_buttons[previous], lv_color_hex(UI_BORDER), 0);
  lv_obj_set_style_border_color(app_buttons[center_slot], lv_color_hex(UI_ACCENT), 0);
  const int selected = center_slot % APP_COUNT;
  if (previous < 0 || previous % APP_COUNT != selected)
  {
    if (previous >= 0)
      lv_obj_set_style_bg_color(app_dots[previous % APP_COUNT], lv_color_hex(UI_BORDER), 0);
    lv_obj_set_style_bg_color(app_dots[selected], lv_color_hex(UI_ACCENT), 0);
    lv_label_set_text_fmt(app_count, "%d / %d", selected + 1, APP_COUNT);
  }
}

static void rebase_carousel()
{
  const int offset = lv_obj_get_scroll_x(app_carousel);
  if (carousel_pressed || offset % APP_SLOT_WIDTH != 0)
    return;
  const int cycle = APP_COUNT * APP_SLOT_WIDTH;
  if (offset < cycle || offset >= cycle * 2)
  {
    recentering = true;
    lv_obj_scroll_to_x(app_carousel, cycle + (offset % cycle + cycle) % cycle,
                       LV_ANIM_OFF);
    recentering = false;
  }
  update_carousel_selection();
}

static void snap_carousel()
{
  const int offset = lv_obj_get_scroll_x(app_carousel);
  const int target = (offset + APP_SLOT_WIDTH / 2) / APP_SLOT_WIDTH * APP_SLOT_WIDTH;
  if (offset == target)
    rebase_carousel();
  else
    lv_obj_scroll_to_x(app_carousel, target, LV_ANIM_ON);
}

// Register on the buttons as well as the scroller: a press on any visible
// surface must stop the previous snap before LVGL processes its next movement.
static void carousel_touch_event(lv_event_t *event)
{
  const auto code = lv_event_get_code(event);
  if (code == LV_EVENT_PRESSED)
  {
    carousel_pressed = true;
    suppress_app_click = lv_anim_get(app_carousel, nullptr) != nullptr;
    recentering = true;
    lv_obj_scroll_to_x(app_carousel, lv_obj_get_scroll_x(app_carousel), LV_ANIM_OFF);
    recentering = false;
  }
  else if (code == LV_EVENT_RELEASED)
  {
    carousel_pressed = false;
    // Catching an animation and lifting without dragging must still align,
    // and must not launch the app that happened to be under the finger.
    if (suppress_app_click && !lv_obj_is_scrolling(app_carousel))
      snap_carousel();
  }
}

static void carousel_event(lv_event_t *event)
{
  if (recentering)
    return;
  const auto code = lv_event_get_code(event);
  if (code == LV_EVENT_SCROLL_BEGIN)
  {
    if (auto *animation = static_cast<lv_anim_t *>(lv_event_get_param(event)))
    {
      const int distance = LV_ABS(animation->end_value - animation->start_value);
      lv_anim_set_duration(animation, LV_MIN(180, 100 + distance));
      lv_anim_set_path_cb(animation, lv_anim_path_ease_out);
    }
    else if (carousel_pressed)
      suppress_app_click = true;
  }
  else if (code == LV_EVENT_SCROLL_THROW_BEGIN)
  {
    // The finger controls position throughout the drag. Replace LVGL's
    // velocity prediction with a short snap to the nearest slot on release.
    carousel_pressed = false;
    suppress_app_click = true;
    lv_indev_reset(static_cast<lv_indev_t *>(lv_event_get_param(event)), nullptr);
    snap_carousel();
  }
  else if (code == LV_EVENT_SCROLL_END)
    rebase_carousel();
  else if (code == LV_EVENT_SCROLL)
    update_carousel_selection();
}

static void app_button_event(lv_event_t *event)
{
  if (lv_event_get_code(event) != LV_EVENT_CLICKED || suppress_app_click)
    return;

  const factory_app_t *app =
      (const factory_app_t *)lv_event_get_user_data(event);
  if (app != NULL && app->page != PAGE_HOME)
    ui_page_switch_async(app->page);
}

// Home widget construction.
static void status_bar(lv_obj_t *root)
{
  lv_obj_t *bar = ui_surface(root, 0, 0, 480, UI_STATUS_BAR_HEIGHT, UI_SURFACE);
  lv_obj_t *clock = ui_label(bar, "--:--:--", &lv_font_montserrat_14, UI_TEXT);
  status_clock = clock;
  lv_obj_align(clock, LV_ALIGN_CENTER, 0, 0);
  lv_obj_t *date =
      ui_label(bar, "----/--/--", &lv_font_montserrat_14, UI_STATUS);
  status_date = date;
  lv_obj_align(date, LV_ALIGN_LEFT_MID, 12, 0);

  lv_obj_t *wifi =
      ui_label(bar, LV_SYMBOL_WIFI, &lv_font_montserrat_14, UI_MUTED);
  status_wifi = wifi;
  lv_obj_align(wifi, LV_ALIGN_RIGHT_MID, -68, 0);
  lv_obj_t *bluetooth = ui_label(bar, LV_SYMBOL_BLUETOOTH,
                                 &lv_font_montserrat_14, UI_MUTED);
  status_ble = bluetooth;
  lv_obj_align(bluetooth, LV_ALIGN_RIGHT_MID, -40, 0);
  lv_obj_t *gps =
      ui_label(bar, LV_SYMBOL_GPS, &lv_font_montserrat_14, UI_MUTED);
  status_gps = gps;
  lv_obj_align(gps, LV_ALIGN_RIGHT_MID, -12, 0);
}

static void icon_line(lv_obj_t *parent, const lv_point_precise_t *points,
                      uint32_t count)
{
  lv_obj_t *line = lv_line_create(parent);
  lv_line_set_points(line, points, count);
  lv_obj_set_style_line_color(line, lv_color_hex(UI_ACCENT), 0);
  lv_obj_set_style_line_width(line, 3, 0);
  lv_obj_set_style_line_rounded(line, true, 0);
}

static lv_obj_t *app_icon(lv_obj_t *button, const factory_app_t *app)
{
  if (app->icon == ICON_SYMBOL)
    return ui_label(button, app->symbol, &lv_font_montserrat_28, UI_ACCENT);

  // Keep LoRa and ETH visually distinct from the Wi-Fi status icon.
  lv_obj_t *icon = ui_surface(button, 0, 0, 28, 28, UI_SURFACE);
  lv_obj_set_style_bg_opa(icon, LV_OPA_TRANSP, 0);
  if (app->icon == ICON_LORA)
  {
    static const lv_point_precise_t mast[] = {{14, 4}, {14, 26}};
    static const lv_point_precise_t left[] = {{4, 3}, {4, 9}, {14, 18}};
    static const lv_point_precise_t right[] = {{24, 3}, {24, 9}, {14, 18}};
    static const lv_point_precise_t base[] = {{7, 26}, {21, 26}};
    icon_line(icon, mast, 2);
    icon_line(icon, left, 3);
    icon_line(icon, right, 3);
    icon_line(icon, base, 2);
  }
  else
  {
    static const lv_point_precise_t port[] = {
        {3, 3},
        {25, 3},
        {25, 19},
        {19, 19},
        {19, 25},
        {9, 25},
        {9, 19},
        {3, 19},
        {3, 3},
    };
    static const lv_point_precise_t pins[][2] = {
        {{8, 7}, {8, 12}},
        {{12, 7}, {12, 12}},
        {{16, 7}, {16, 12}},
        {{20, 7}, {20, 12}},
    };
    icon_line(icon, port, 9);
    for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); ++i)
      icon_line(icon, pins[i], 2);
  }
  return icon;
}

static void eth_button_event(lv_event_t *event)
{
  if (lv_event_get_code(event) == LV_EVENT_CLICKED && !suppress_app_click)
    ui_page_switch_async(PAGE_SELF_TEST);
}

static lv_obj_t *app_button(lv_obj_t *root, const factory_app_t *app, int x, int y)
{
  lv_obj_t *button = lv_button_create(root);
  lv_obj_remove_style_all(button);
  lv_obj_set_pos(button, x, y);
  lv_obj_set_size(button, 136, 112);
  lv_obj_remove_flag(button, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE |
                                             LV_OBJ_FLAG_SCROLL_ON_FOCUS));
  lv_obj_add_flag(button, LV_OBJ_FLAG_PRESS_LOCK);
  lv_obj_set_style_radius(button, 9, 0);
  lv_obj_set_style_transform_pivot_x(button, LV_PCT(50), 0);
  lv_obj_set_style_transform_pivot_y(button, LV_PCT(50), 0);
  lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(button, lv_color_hex(UI_SURFACE), 0);
  lv_obj_set_style_border_color(button, lv_color_hex(UI_BORDER), 0);
  lv_obj_set_style_border_width(button, 1, 0);
  lv_obj_set_style_bg_color(button, lv_color_hex(UI_PRESSED), LV_STATE_PRESSED);
  lv_obj_set_style_border_color(button, lv_color_hex(UI_ACCENT),
                                LV_STATE_PRESSED);
  lv_obj_set_style_border_color(button, lv_color_hex(UI_ACCENT),
                                LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_width(button, 2, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_color(button, lv_color_hex(UI_ACCENT),
                                 LV_STATE_FOCUS_KEY);
  lv_obj_add_event_cb(button, app_button_event, LV_EVENT_CLICKED, (void *)app);
  lv_obj_add_event_cb(button, carousel_touch_event, LV_EVENT_PRESSED, nullptr);
  lv_obj_add_event_cb(button, carousel_touch_event, LV_EVENT_RELEASED, nullptr);

  lv_obj_t *icon = app_icon(button, app);
  lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 22);
  lv_obj_t *name = ui_label(button, app->name, &lv_font_montserrat_16, UI_TEXT);
  lv_obj_align(name, LV_ALIGN_BOTTOM_MID, 0, -17);
  if (app->icon == ICON_ETH)
    lv_obj_add_event_cb(button, eth_button_event, LV_EVENT_CLICKED, NULL);
  return button;
}

// Page lifecycle callbacks.
extern "C" void factory_home_page_create(Page *page)
{
  ui_style_page(page);
  status_bar(page->root);

  app_carousel = ui_surface(page->root, 12, 42, APP_SLOT_WIDTH * 3, 132, UI_BG);
  lv_obj_add_flag(app_carousel, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE |
                                                LV_OBJ_FLAG_SCROLLABLE |
                                                LV_OBJ_FLAG_PRESS_LOCK));
  lv_obj_remove_flag(app_carousel, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLL_ELASTIC |
                                                   LV_OBJ_FLAG_SCROLL_ONE | LV_OBJ_FLAG_SCROLL_MOMENTUM | LV_OBJ_FLAG_SCROLL_CHAIN_HOR |
                                                   LV_OBJ_FLAG_SCROLL_CHAIN_VER | LV_OBJ_FLAG_GESTURE_BUBBLE));
  lv_obj_set_scroll_dir(app_carousel, LV_DIR_HOR);
  lv_obj_set_scroll_snap_x(app_carousel, LV_SCROLL_SNAP_START);
  lv_obj_set_scrollbar_mode(app_carousel, LV_SCROLLBAR_MODE_OFF);
  for (int i = 0; i < APP_COUNT * APP_COPY_COUNT; ++i)
  {
    auto *slot = ui_surface(app_carousel, i * APP_SLOT_WIDTH, 0,
                            APP_SLOT_WIDTH, 132, UI_BG);
    lv_obj_add_flag(slot, LV_OBJ_FLAG_SNAPPABLE);
    app_buttons[i] = app_button(slot, &apps[i % APP_COUNT], 8, 10);
  }
  for (int i = 0; i < APP_COUNT; ++i)
  {
    app_dots[i] = ui_surface(page->root, 199 + i * 12, 186, 6, 6, UI_BORDER);
    lv_obj_set_style_radius(app_dots[i], LV_RADIUS_CIRCLE, 0);
  }

  lv_obj_t *model = ui_label(page->root, "T-Connection P4 Pro",
                             &lv_font_montserrat_12, UI_MUTED);
  lv_obj_align(model, LV_ALIGN_BOTTOM_LEFT, 12, -4);
  app_count = ui_label(page->root, "1 / 7", &lv_font_montserrat_12, UI_MUTED);
  lv_obj_align(app_count, LV_ALIGN_BOTTOM_RIGHT, -12, -4);
  highlighted_slot = -1;
  recentering = false;
  carousel_pressed = false;
  suppress_app_click = false;
  lv_obj_update_layout(app_carousel);
  cache_app_images(page->root);
  // Start with LORA in the middle, between SET and GPS.
  lv_obj_scroll_to_x(app_carousel, (APP_COUNT * 2 - 1) * APP_SLOT_WIDTH, LV_ANIM_OFF);
  update_carousel_selection();
  lv_obj_add_event_cb(app_carousel, carousel_event, LV_EVENT_ALL, nullptr);
  lv_obj_add_event_cb(app_carousel, carousel_touch_event, LV_EVENT_PRESSED, nullptr);
  lv_obj_add_event_cb(app_carousel, carousel_touch_event, LV_EVENT_RELEASED, nullptr);
}

extern "C" void factory_home_page_enter(Page *page)
{
  // Keep application transitions opaque so the double-buffered panel can
  // replace the complete page without blending against a stale frame.
  lv_obj_set_style_opa(page->root, LV_OPA_COVER, 0);
  factory_status::start();
  update_status_bar();
}

extern "C" void factory_home_page_timer(Page *)
{
  update_status_bar();
}
