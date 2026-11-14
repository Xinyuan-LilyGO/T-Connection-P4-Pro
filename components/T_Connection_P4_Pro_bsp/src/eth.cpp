#include <eth.hpp>
#include <pins.hpp>

#include <cstdint>

#include <esp_check.h>
#include <esp_eth_mac_esp.h>
#include <esp_eth_netif_glue.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <pdl/drivers/eth/ip101/ip101.hpp>

namespace
{
constexpr char TAG[] = "bsp_eth";

struct EthernetState
{
    esp_eth_mac_t *mac = nullptr;
    esp_eth_phy_t *phy = nullptr;
    esp_eth_handle_t driver = nullptr;
    esp_netif_t *netif = nullptr;
    esp_eth_netif_glue_handle_t glue = nullptr;
    bool ready = false;
    bool started = false;
    bool faulted = false;
};

EthernetState eth;

// esp_timer_stop() prevents future expirations but does not join a callback
// already running on the timer task. A one-shot on that same task provides a
// barrier before restart/uninstall. Keep the semaphore alive across timeouts.
StaticSemaphore_t timer_barrier_storage;
SemaphoreHandle_t timer_barrier_done = nullptr;
esp_timer_handle_t timer_barrier = nullptr;
bool timer_barrier_pending = false;

esp_err_t waitForLinkPoll() noexcept
{
    if (!timer_barrier_done)
        timer_barrier_done = xSemaphoreCreateBinaryStatic(&timer_barrier_storage);
    if (!timer_barrier)
    {
        esp_timer_create_args_t config{};
        config.callback = [](void *) { xSemaphoreGive(timer_barrier_done); };
        config.dispatch_method = ESP_TIMER_TASK;
        config.name = "bsp_eth_stop";
        ESP_RETURN_ON_ERROR(esp_timer_create(&config, &timer_barrier), TAG, "create link poll barrier");
    }
    if (!timer_barrier_pending)
    {
        ESP_RETURN_ON_ERROR(esp_timer_start_once(timer_barrier, 1), TAG, "schedule link poll barrier");
        timer_barrier_pending = true;
    }
    if (xSemaphoreTake(timer_barrier_done, pdMS_TO_TICKS(1000)) != pdTRUE)
        return ESP_ERR_TIMEOUT;
    ESP_RETURN_ON_ERROR(esp_timer_delete(timer_barrier), TAG, "delete link poll barrier");
    timer_barrier = nullptr;
    timer_barrier_pending = false;
    return ESP_OK;
}

// Track successful init calls so a failed IDF 5.5 driver installation can be
// unwound. IDF frees its mediator on install failure without deinitializing MAC.
esp_err_t (*mac_init)(esp_eth_mac_t *) = nullptr;
esp_err_t (*phy_init)(esp_eth_phy_t *) = nullptr;
bool mac_initialized = false;
bool phy_initialized = false;

esp_err_t trackMacInit(esp_eth_mac_t *mac)
{
    const esp_err_t error = mac_init(mac);
    mac_initialized = error == ESP_OK;
    return error;
}

esp_err_t trackPhyInit(esp_eth_phy_t *phy)
{
    const esp_err_t error = phy_init(phy);
    phy_initialized = error == ESP_OK;
    return error;
}

void logCleanupError(esp_err_t error, const char *operation) noexcept
{
    if (error != ESP_OK)
        ESP_LOGE(TAG, "%s: %s", operation, esp_err_to_name(error));
}

esp_err_t installDriver() noexcept
{
    mac_init = eth.mac->init;
    phy_init = eth.phy->init;
    mac_initialized = phy_initialized = false;
    eth.mac->init = trackMacInit;
    eth.phy->init = trackPhyInit;
    const esp_eth_config_t config = ETH_DEFAULT_CONFIG(eth.mac, eth.phy);
    const esp_err_t error = esp_eth_driver_install(&config, &eth.driver);
    eth.mac->init = mac_init;
    eth.phy->init = phy_init;
    if (error != ESP_OK)
    {
        // The install mediator is already freed. Use a temporary mediator for
        // rollback, while MAC/PHY still exist and no link timer is running.
        esp_eth_mediator_t rollback{};
        rollback.phy_reg_read = [](esp_eth_mediator_t *, std::uint32_t address,
                                   std::uint32_t reg, std::uint32_t *value) {
            return eth.mac->read_phy_reg(eth.mac, address, reg, value);
        };
        rollback.phy_reg_write = [](esp_eth_mediator_t *, std::uint32_t address,
                                    std::uint32_t reg, std::uint32_t value) {
            return eth.mac->write_phy_reg(eth.mac, address, reg, value);
        };
        rollback.on_state_changed = [](esp_eth_mediator_t *, esp_eth_state_t, void *) {
            return ESP_OK;
        };
        eth.mac->set_mediator(eth.mac, &rollback);
        eth.phy->set_mediator(eth.phy, &rollback);
        if (phy_initialized)
            logCleanupError(eth.phy->deinit(eth.phy), "roll back PHY init");
        if (mac_initialized)
            logCleanupError(eth.mac->deinit(eth.mac), "roll back MAC init");
        // Only del() may be called on these objects after rollback returns.
    }
    return error;
}

esp_err_t initializeEthernet() noexcept
{
    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    // IDF 5.5.3's P4 default macro uses C designators out of declaration order,
    // which C++ rejects. Initialize explicitly with the same DMA/clock defaults.
    eth_esp32_emac_config_t emac{};
    emac.smi_gpio.mdc_num = IP101_MDC_PIN;
    emac.smi_gpio.mdio_num = IP101_MDIO_PIN;
    emac.interface = EMAC_DATA_INTERFACE_RMII;
    // Board schematic: IP101's 25 MHz crystal feeds its 50M_CLKO output,
    // looped to 50M_CLKI and connected to ESP32-P4 GPIO50.
    emac.clock_config.rmii.clock_mode = EMAC_CLK_EXT_IN;
    emac.clock_config.rmii.clock_gpio = IP101_RMII_CLK_PIN;
    emac.dma_burst_len = ETH_DMA_BURST_LEN_32;
    emac.clock_config_out_in.rmii.clock_mode = EMAC_CLK_EXT_IN;
    emac.clock_config_out_in.rmii.clock_gpio = -1;
    emac.emac_dataif_gpio.rmii.tx_en_num = IP101_RMII_TXEN_PIN;
    emac.emac_dataif_gpio.rmii.txd0_num = IP101_RMII_TXD0_PIN;
    emac.emac_dataif_gpio.rmii.txd1_num = IP101_RMII_TXD1_PIN;
    emac.emac_dataif_gpio.rmii.crs_dv_num = IP101_RMII_RXDV_PIN;
    emac.emac_dataif_gpio.rmii.rxd0_num = IP101_RMII_RXD0_PIN;
    emac.emac_dataif_gpio.rmii.rxd1_num = IP101_RMII_RXD1_PIN;

    eth.mac = esp_eth_mac_new_esp32(&emac, &mac_config);
    ESP_RETURN_ON_FALSE(eth.mac, ESP_ERR_NO_MEM, TAG, "create ESP32-P4 MAC");

    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    phy_config.phy_addr = IP101_PHY_ADDR;
    phy_config.reset_gpio_num = IP101_PHY_RSTN_PIN;
    ESP_RETURN_ON_ERROR(pdl::eth::newIp101Phy(phy_config, &eth.phy), TAG, "create IP101 PHY");
    ESP_RETURN_ON_ERROR(installDriver(), TAG, "install Ethernet driver");

    const esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_ETH();
    eth.netif = esp_netif_new(&netif_config);
    ESP_RETURN_ON_FALSE(eth.netif, ESP_ERR_NO_MEM, TAG, "create Ethernet netif");
    eth.glue = esp_eth_new_netif_glue(eth.driver);
    ESP_RETURN_ON_FALSE(eth.glue, ESP_ERR_NO_MEM, TAG,
                        "create Ethernet glue (check default event loop)");
    ESP_RETURN_ON_ERROR(esp_netif_attach(eth.netif, eth.glue), TAG, "attach Ethernet netif");

    ESP_LOGI(TAG, "IP101 ready: PHY=%d MDC=%d MDIO=%d RST=%d RMII clock input=%d",
             IP101_PHY_ADDR, IP101_MDC_PIN, IP101_MDIO_PIN,
             IP101_PHY_RSTN_PIN, IP101_RMII_CLK_PIN);
    return ESP_OK;
}

esp_err_t (*phy_deinit)(esp_eth_phy_t *) = nullptr;
esp_err_t phy_deinit_error = ESP_OK;

esp_err_t deinitPhyAndContinue(esp_eth_phy_t *phy)
{
    phy_deinit_error = phy_deinit(phy);
    // IDF 5.5 deletes the link timer before PHY deinit. Returning an MDIO
    // error here would strand a half-uninstalled driver that cannot be retried.
    // Finish software teardown and report the hardware error to our caller.
    return ESP_OK;
}
} // namespace

namespace bsp
{
esp_err_t eth_init() noexcept
{
    if (eth.ready && !eth.faulted)
        return ESP_OK;
    if (eth.mac || eth.phy || eth.driver || eth.netif || eth.glue)
        return ESP_ERR_INVALID_STATE;

    const esp_err_t error = initializeEthernet();
    if (error != ESP_OK)
        logCleanupError(eth_deinit(), "Ethernet init cleanup failed");
    else
        eth.ready = true;
    return error;
}

esp_err_t eth_start() noexcept
{
    if (!eth.ready || eth.faulted)
        return ESP_ERR_INVALID_STATE;
    if (eth.started)
        return ESP_OK;
    // IDF may change its FSM before returning a start error. Teardown must
    // attempt stop even when start failed before creating the periodic timer.
    eth.started = true;
    const esp_err_t error = esp_eth_start(eth.driver);
    eth.faulted = error != ESP_OK;
    return error;
}

esp_err_t eth_stop() noexcept
{
    if (eth.faulted)
        return ESP_ERR_INVALID_STATE;
    if (!eth.started)
        return ESP_OK;
    esp_err_t error = esp_eth_stop(eth.driver);
    if (error == ESP_OK)
        error = waitForLinkPoll();
    // A poll that was already executing can have reported link-up after the
    // SDK stop changed the link to down. Reconcile it after joining the poll,
    // so subsequent start sees a fresh link transition and DMA stays stopped.
    if (error == ESP_OK)
        error = eth.phy->set_link(eth.phy, ETH_LINK_DOWN);
    if (error == ESP_OK)
        error = eth.mac->stop(eth.mac);
    if (error == ESP_OK)
        eth.started = false;
    else
        eth.faulted = true;
    return error;
}

esp_err_t eth_deinit() noexcept
{
    eth.ready = false;
    if (eth.started)
    {
        const esp_err_t error = esp_eth_stop(eth.driver);
        // A failed start may have no active timer; a failed stop may already
        // have moved the IDF FSM to STOP. Both return INVALID_STATE on stop.
        if (error != ESP_OK && error != ESP_ERR_INVALID_STATE)
        {
            eth.faulted = true;
            return error;
        }
        ESP_RETURN_ON_ERROR(waitForLinkPoll(), TAG, "wait for Ethernet link poll");
        // Also quiesce DMA after a partially successful start/stop.
        ESP_RETURN_ON_ERROR(eth.mac->stop(eth.mac), TAG, "stop Ethernet MAC");
        eth.started = false;
    }
    if (eth.glue)
    {
        // Unregistering glue handlers synchronizes with their execution on the
        // default loop. Do this before destroying the netif they reference.
        ESP_RETURN_ON_ERROR(esp_eth_del_netif_glue(eth.glue), TAG, "delete Ethernet glue");
        eth.glue = nullptr;
    }
    if (eth.netif)
    {
        // STOP may still be queued when glue handlers are removed. Stop DHCP
        // synchronously before uninstalling its transmit driver. Keep the
        // netif alive until MAC deletion has also terminated the RX task.
        esp_netif_action_stop(eth.netif, nullptr, 0, nullptr);
    }

    esp_err_t hardware_error = ESP_OK;
    if (eth.driver)
    {
        phy_deinit = eth.phy->deinit;
        phy_deinit_error = ESP_OK;
        eth.phy->deinit = deinitPhyAndContinue;
        const esp_err_t error = esp_eth_driver_uninstall(eth.driver);
        eth.phy->deinit = phy_deinit;
        hardware_error = phy_deinit_error;
        ESP_RETURN_ON_ERROR(error, TAG, "uninstall Ethernet driver");
        eth.driver = nullptr;
    }
    if (eth.phy)
    {
        ESP_RETURN_ON_ERROR(eth.phy->del(eth.phy), TAG, "delete IP101 PHY");
        eth.phy = nullptr;
    }
    if (eth.mac)
    {
        ESP_RETURN_ON_ERROR(eth.mac->del(eth.mac), TAG, "delete Ethernet MAC");
        eth.mac = nullptr;
    }
    if (eth.netif)
    {
        esp_netif_destroy(eth.netif);
        eth.netif = nullptr;
    }
    eth = {};
    return hardware_error;
}

esp_eth_handle_t eth_get_handle() noexcept
{
    return eth.ready && !eth.faulted ? eth.driver : nullptr;
}

esp_netif_t *eth_get_netif() noexcept
{
    return eth.ready && !eth.faulted ? eth.netif : nullptr;
}
} // namespace bsp
