#include <lora.hpp>
#include <gpio.hpp>
#include <pins.hpp>
#include <radiolib_esp_idf_hal.hpp>
#include <sdkconfig.h>

#include <cmath>
#include <optional>

#include <esp_log.h>

namespace
{
    constexpr char TAG[] = "bsp_lora";
    constexpr std::uint32_t SPI_FREQUENCY_HZ = 2000000;

    struct LoraState
    {
        // Reverse destruction order keeps the borrowed objects alive for the HAL.
        pdl::esp_idf::SpiBus bus;
        bsp::detail::RadioLibEspIdfHal hal{bus, SPI_FREQUENCY_HZ};
        Module module{&hal, LORA_SX1276_CS_PIN, LORA_SX1276_DIO2_PIN,
                      LORA_SX1276_RST_PIN, RADIOLIB_NC};
        SX1276 radio{&module};
        bool ready{};
        bool radio_initialized{};
    };
    std::optional<LoraState> lora;

    esp_err_t toEspError(pdl::Status status) noexcept
    {
        switch (status)
        {
        case pdl::Status::ok:
            return ESP_OK;
        case pdl::Status::invalid_argument:
            return ESP_ERR_INVALID_ARG;
        case pdl::Status::busy:
            return ESP_ERR_NOT_FINISHED;
        case pdl::Status::no_memory:
            return ESP_ERR_NO_MEM;
        case pdl::Status::timeout:
            return ESP_ERR_TIMEOUT;
        default:
            return ESP_FAIL;
        }
    }

    esp_err_t radioResult(std::int16_t result, const char *operation) noexcept
    {
        if (lora->hal.lastError() != ESP_OK)
        {
            ESP_LOGE(TAG, "%s HAL: %s", operation, esp_err_to_name(lora->hal.lastError()));
            return lora->hal.lastError();
        }
        switch (result)
        {
        case RADIOLIB_ERR_NONE:
            return ESP_OK;
        case RADIOLIB_ERR_TX_TIMEOUT:
        case RADIOLIB_ERR_RX_TIMEOUT:
            return ESP_ERR_TIMEOUT;
        case RADIOLIB_ERR_CRC_MISMATCH:
            return ESP_ERR_INVALID_CRC;
        case RADIOLIB_ERR_LORA_HEADER_DAMAGED:
            return ESP_ERR_INVALID_RESPONSE;
        default:
            ESP_LOGE(TAG, "%s: RadioLib=%d", operation, static_cast<int>(result));
            return result == RADIOLIB_ERR_CHIP_NOT_FOUND ? ESP_ERR_NOT_FOUND : ESP_FAIL;
        }
    }

    bool validConfig(const bsp::LoraConfig &config) noexcept
    {
        const auto frequency = config.frequency_mhz;
        const bool frequency_valid = std::isfinite(frequency) &&
                                     ((frequency >= 137.0f && frequency <= 175.0f) ||
                                      (frequency >= 395.0f && frequency <= 525.0f) ||
                                      (frequency >= 862.0f && frequency <= 1020.0f));
        constexpr float bandwidths[]{7.8f, 10.4f, 15.6f, 20.8f, 31.25f,
                                     41.7f, 62.5f, 125.0f, 250.0f, 500.0f};
        bool bandwidth_valid = false;
        for (const auto bandwidth : bandwidths)
            if (config.bandwidth_khz == bandwidth)
                bandwidth_valid = true;
        return frequency_valid && bandwidth_valid &&
               config.spreading_factor >= 7 && config.spreading_factor <= 12 &&
               config.coding_rate >= 5 && config.coding_rate <= 8 &&
               ((config.power_dbm >= 2 && config.power_dbm <= 17) || config.power_dbm == 20) &&
               config.preamble_length >= 6;
    }

} // namespace

namespace bsp
{
    esp_err_t lora_init(const LoraConfig &config) noexcept
    {
        if (lora)
            return lora->ready ? ESP_OK : ESP_ERR_INVALID_STATE;
        if (!validConfig(config))
            return ESP_ERR_INVALID_ARG;

#if CONFIG_ESP_HOSTED_ENABLED && CONFIG_ESP_HOSTED_SPI_HOST_INTERFACE && CONFIG_ESP_HOSTED_SPI_CONTROLLER == 1
        ESP_LOGE(TAG, "SPI2 belongs to ESP-Hosted; use the board's C6 SDIO transport or disable Hosted");
        return ESP_ERR_INVALID_STATE;
#endif

        const auto gpio_error = gpio_init();
        if (gpio_error != ESP_OK)
            return gpio_error;

        lora.emplace();
        pdl::esp_idf::SpiBus::Config spi{};
        spi.host = SPI2_HOST;
        spi.mosi = static_cast<gpio_num_t>(LORA_SX1276_MOSI_PIN);
        spi.miso = static_cast<gpio_num_t>(LORA_SX1276_MISO_PIN);
        spi.sclk = static_cast<gpio_num_t>(LORA_SX1276_SCLK_PIN);
        auto error = toEspError(lora->bus.initialize(spi));
        if (error == ESP_OK)
        {
            // Detect SPI-device allocation failure before attempting radio IO.
            lora->hal.init();
            error = lora->hal.lastError();
        }
        if (error == ESP_OK)
        {
            ConfigLoRa_t radio_config{};
            radio_config.frequency = config.frequency_mhz;
            radio_config.bandwidth = config.bandwidth_khz;
            radio_config.spreadingFactor = config.spreading_factor;
            radio_config.codingRate = config.coding_rate;
            radio_config.power = config.power_dbm;
            radio_config.syncWord = config.sync_word;
            radio_config.preambleLength = config.preamble_length;
            error = radioResult(lora->radio.begin(radio_config), "init");
            if (error == ESP_OK)
            {
                // Allow cleanup to put the initialized radio into standby.
                lora->radio_initialized = true;
                error = radioResult(lora->radio.setCurrentLimit(
                                        config.power_dbm == 20 ? 140.0f : 100.0f),
                                    "set OCP");
            }
            if (error == ESP_OK)
                error = radioResult(lora->radio.explicitHeader(), "set explicit header");
        }
        if (error != ESP_OK)
        {
            const auto cleanup = lora_deinit();
            if (cleanup != ESP_OK)
                ESP_LOGW(TAG, "init cleanup: %s", esp_err_to_name(cleanup));
            return error;
        }
        lora->ready = true;
        ESP_LOGI(TAG, "SX1276 ready: %.3f MHz, BW=%.2f kHz, SF%u, CR=4/%u, power=%d dBm",
                 config.frequency_mhz, config.bandwidth_khz, unsigned(config.spreading_factor),
                 unsigned(config.coding_rate), int(config.power_dbm));
        return ESP_OK;
    }

    SX1276 *get_lora_sx1276() noexcept
    {
        return lora && lora->ready ? &lora->radio : nullptr;
    }

    esp_err_t lora_get_hal_error() noexcept
    {
        return lora && lora->ready ? lora->hal.lastError() : ESP_ERR_INVALID_STATE;
    }

    esp_err_t lora_deinit() noexcept
    {
        if (!lora)
            return ESP_OK;
        lora->ready = false;
        esp_err_t stop_error = ESP_OK;
        if (lora->radio_initialized)
            stop_error = radioResult(lora->radio.standby(), "deinit standby");
        lora->radio_initialized = false;
        const auto hal_error_before_term = lora->hal.lastError();
        lora->hal.term();
        if (stop_error == ESP_OK && hal_error_before_term == ESP_OK)
            stop_error = lora->hal.lastError();
        if (!lora->hal.isReleased())
            return lora->hal.lastError() != ESP_OK ? lora->hal.lastError() : ESP_FAIL;
        if (lora->bus.isInitialized())
        {
            const auto error = toEspError(lora->bus.deinitialize());
            if (error != ESP_OK)
                return error; // Retain ownership for a retry.
        }
        lora.reset();
        return stop_error;
    }
} // namespace bsp
