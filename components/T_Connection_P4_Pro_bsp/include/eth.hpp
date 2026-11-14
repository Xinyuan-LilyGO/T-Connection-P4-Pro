#pragma once

#include <esp_err.h>
#include <esp_eth.h>
#include <esp_netif.h>

namespace bsp
{
/**
 * Create the board's ESP32-P4 MAC, IP101 PHY and Ethernet netif (DHCP client).
 * The application must first initialize esp_netif and the default event loop.
 * Call gpio_init(), if used, BEFORE eth_init(): GPIO35 is shared with TXD1.
 * Do not reconfigure the RMII/reset pins while Ethernet owns them.
 *
 * Repeated calls after success return ESP_OK. Initialization does not start
 * Ethernet and does not require a cable or DHCP server. Failed initialization
 * releases acquired resources; a cleanup failure is logged and can leave
 * resources for eth_deinit(). The original initialization error is returned.
 *
 * Serialize lifecycle calls in an application task, never an ISR/event handler.
 * The application owns the shared event loop and network stack throughout.
 */
[[nodiscard]] esp_err_t eth_init() noexcept;

/**
 * Start link detection/autonegotiation. Repeated successful starts are harmless.
 * ESP_OK does not imply link-up or an IP address. Observe ETH_EVENT and
 * IP_EVENT_ETH_GOT_IP; the netif glue handles link changes and DHCP.
 * After a start/stop error, call eth_deinit() before initializing again.
 */
[[nodiscard]] esp_err_t eth_start() noexcept;

/** Stop Ethernet but retain its configuration. Safe before init and after stop. */
[[nodiscard]] esp_err_t eth_stop() noexcept;

/**
 * Stop and release BSP-owned resources. Safe before init and after deinit.
 * Finish network operations and unregister application handlers using these
 * handles first. Never delete the shared default event loop/network stack here.
 * A PHY power-down error is returned even if software resources were released;
 * it does not guarantee the physical chip is powered down.
 */
[[nodiscard]] esp_err_t eth_deinit() noexcept;

/**
 * Borrowed handles, null until init succeeds and once teardown begins.
 * Valid only until eth_deinit(); callers must coordinate their use with it.
 * Use ioctl/netif APIs for queries and IP policy, but leave driver lifecycle,
 * input-path ownership, glue and object deletion to the BSP.
 */
esp_eth_handle_t eth_get_handle() noexcept;
esp_netif_t *eth_get_netif() noexcept;
} // namespace bsp
