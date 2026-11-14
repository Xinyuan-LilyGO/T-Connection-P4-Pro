#include <device.hpp>

#include <cstdint>

#include <esp_check.h>
#include <esp_event.h>
#include <esp_log.h>

namespace
{
    constexpr char TAG[] = "ethernet_example";

    void onEthernetEvent(void *argument, esp_event_base_t, std::int32_t event_id, void *data)
    {
        const auto driver = static_cast<esp_eth_handle_t>(argument);
        if (*static_cast<esp_eth_handle_t *>(data) != driver)
            return;
        switch (event_id)
        {
        case ETHERNET_EVENT_START:
            ESP_LOGI(TAG, "Driver started; waiting for cable/link");
            break;
        case ETHERNET_EVENT_CONNECTED:
        {
            std::uint8_t mac[6]{};
            eth_speed_t speed{};
            eth_duplex_t duplex{};
            if (esp_eth_ioctl(driver, ETH_CMD_G_MAC_ADDR, mac) == ESP_OK &&
                esp_eth_ioctl(driver, ETH_CMD_G_SPEED, &speed) == ESP_OK &&
                esp_eth_ioctl(driver, ETH_CMD_G_DUPLEX_MODE, &duplex) == ESP_OK)
            {
                ESP_LOGI(TAG, "Link up: %d Mbps %s duplex, MAC %02x:%02x:%02x:%02x:%02x:%02x",
                         speed == ETH_SPEED_100M ? 100 : 10,
                         duplex == ETH_DUPLEX_FULL ? "full" : "half",
                         mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            }
            ESP_LOGI(TAG, "Waiting for DHCP IPv4 address");
            break;
        }
        case ETHERNET_EVENT_DISCONNECTED:
            ESP_LOGW(TAG, "Link down; reconnect cable to recover automatically");
            break;
        case ETHERNET_EVENT_STOP:
            ESP_LOGI(TAG, "Driver stopped");
            break;
        default:
            break;
        }
    }

    void onGotIp(void *argument, esp_event_base_t, std::int32_t, void *data)
    {
        const auto *event = static_cast<ip_event_got_ip_t *>(data);
        if (event->esp_netif != argument)
            return;
        ESP_LOGI(TAG, "IPv4: " IPSTR, IP2STR(&event->ip_info.ip));
        ESP_LOGI(TAG, "Mask: " IPSTR, IP2STR(&event->ip_info.netmask));
        ESP_LOGI(TAG, "Gateway: " IPSTR, IP2STR(&event->ip_info.gw));
        ESP_LOGI(TAG, "IPv4 ready; application network services can start");
    }

    esp_err_t runExample() noexcept
    {
        auto &ethernet = bsp::get_ethernet();
        // Object init prepares board GPIOs, esp_netif and the default event loop.
        ESP_RETURN_ON_ERROR(ethernet.init(), TAG, "initialize Ethernet");

        // Register after glue creation so netif actions precede application actions.
        esp_event_handler_instance_t ethernet_handler = nullptr;
        esp_event_handler_instance_t ip_handler = nullptr;
        esp_err_t error = esp_event_handler_instance_register(
            ETH_EVENT, ESP_EVENT_ANY_ID, onEthernetEvent, ethernet.get_handle(), &ethernet_handler);
        if (error == ESP_OK)
            error = esp_event_handler_instance_register(
                IP_EVENT, IP_EVENT_ETH_GOT_IP, onGotIp, ethernet.get_netif(), &ip_handler);
        if (error == ESP_OK)
            error = ethernet.start();
        if (error != ESP_OK)
        {
            if (ip_handler)
                ESP_ERROR_CHECK(esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_ETH_GOT_IP, ip_handler));
            if (ethernet_handler)
                ESP_ERROR_CHECK(esp_event_handler_instance_unregister(ETH_EVENT, ESP_EVENT_ANY_ID, ethernet_handler));
            const esp_err_t cleanup_error = ethernet.deinit();
            if (cleanup_error != ESP_OK)
                ESP_LOGE(TAG, "Ethernet cleanup failed: %s", esp_err_to_name(cleanup_error));
        }
        // On success the driver/event-loop tasks keep running after app_main returns.
        return error;
    }
} // namespace

extern "C" void app_main()
{
    const esp_err_t error = runExample();
    if (error != ESP_OK)
        ESP_LOGE(TAG, "Ethernet example failed: %s", esp_err_to_name(error));
}
