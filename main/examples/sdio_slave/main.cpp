#include <cstdlib>
#include <cstring>
#include <ctime>

#include <esp_err.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_netif_sntp.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <device.hpp>

// Set the Wi-Fi credentials here. ESP32-C6 uses 2.4 GHz Wi-Fi.
#ifndef WIFI_SSID
#define WIFI_SSID "LilyGo-AABB" //"YOUR_WIFI_SSID"
#endif

#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD "xinyuandianzi" //"YOUR_WIFI_PASSWORD"
#endif

#ifndef NTP_SERVER
#define NTP_SERVER "pool.ntp.org"
#endif

namespace
{
constexpr char kTag[] = "sdio_c6_time";
constexpr std::uint32_t kWifiWaitMs = 30000;
constexpr std::uint32_t kTimeSyncWaitMs = 15000;
}

extern "C" void app_main(void)
{
    if (std::strlen(WIFI_SSID) == 0 ||
        std::strcmp(WIFI_SSID, "YOUR_WIFI_SSID") == 0)
    {
        ESP_LOGE(kTag, "Set WIFI_SSID and WIFI_PASSWORD in main/examples/sdio_slave/main.cpp");
        return;
    }

    // BSP owns the single C6 instance for the lifetime of the application.
    auto &radio = bsp::get_esp32c6();
    ESP_ERROR_CHECK(radio.init());

    bsp::Esp32c6CoprocessorInfo info{};
    ESP_ERROR_CHECK(radio.coprocessor_info(info));
    ESP_LOGI(kTag, "SDIO connected to %s, ESP-Hosted firmware %lu.%lu.%lu",
             info.target.data(),
             static_cast<unsigned long>(info.firmware.major),
             static_cast<unsigned long>(info.firmware.minor),
             static_cast<unsigned long>(info.firmware.patch));

    bsp::Esp32c6WifiStationConfig station{};
    ESP_ERROR_CHECK(bsp::Esp32c6Device::make_wifi_station_config(
        WIFI_SSID, WIFI_PASSWORD, station));
    station.power_save = WIFI_PS_NONE;
    if (std::strlen(WIFI_PASSWORD) == 0)
        station.minimum_auth_mode = WIFI_AUTH_OPEN;
    ESP_ERROR_CHECK(radio.start_wifi_station(station));

    ESP_LOGI(kTag, "Connecting to Wi-Fi SSID: %s", WIFI_SSID);
    esp_err_t result;
    while ((result = radio.wait_for_wifi_connection(kWifiWaitMs)) != ESP_OK)
    {
        ESP_ERROR_CHECK(result == ESP_ERR_TIMEOUT ? ESP_OK : result);
        const auto status = radio.status();
        ESP_LOGW(kTag, "Still waiting for Wi-Fi: state=%s, last_error=%s",
                 connectivity::esp32c6ConnectivityStateName(status.state),
                 esp_err_to_name(status.last_error));
    }

    esp_netif_ip_info_t ip{};
    ESP_ERROR_CHECK(esp_netif_get_ip_info(radio.wifi_station_netif(), &ip));
    ESP_LOGI(kTag, "Wi-Fi connected, IP: " IPSTR, IP2STR(&ip.ip));

    // POSIX TZ signs are reversed: CST-8 means UTC+08:00, without DST.
    ESP_ERROR_CHECK(setenv("TZ", "CST-8", 1) == 0 ? ESP_OK : ESP_FAIL);
    tzset();

    esp_sntp_config_t sntp_config = ESP_NETIF_SNTP_DEFAULT_CONFIG(NTP_SERVER);
    ESP_ERROR_CHECK(esp_netif_sntp_init(&sntp_config));
    ESP_LOGI(kTag, "Synchronizing time with %s", NTP_SERVER);
    while ((result = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(kTimeSyncWaitMs))) != ESP_OK)
    {
        ESP_ERROR_CHECK(result == ESP_ERR_TIMEOUT ? ESP_OK : result);
        ESP_LOGW(kTag, "Time sync pending; check Wi-Fi, DNS and NTP access (UDP 123)");
    }

    ESP_LOGI(kTag, "Time synchronized; printing China Standard Time (UTC+08:00)");
    while (true)
    {
        const std::time_t now = std::time(nullptr);
        std::tm local_time{};
        char text[32]{};
        if (localtime_r(&now, &local_time) != nullptr &&
            std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &local_time) != 0)
        {
            ESP_LOGI(kTag, "Current time: %s UTC+08:00", text);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
