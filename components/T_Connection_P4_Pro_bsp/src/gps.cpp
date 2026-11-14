#include <gps.hpp>
#include <pins.hpp>

#include <algorithm>
#include <climits>
#include <optional>
#include <new>
#include <driver/gpio.h>
#include <esp_check.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <pdl/ports/esp_idf/uart_device.hpp>

namespace
{
    constexpr char TAG[] = "bsp_gps";
    struct GpsState
    {
        std::optional<pdl::esp_idf::UartDevice> uart;
        std::optional<pdl::gps::L76k> chip;
        // Keep the large multi-constellation snapshot off task stacks.
        bsp::GpsData verification_data;
    };
    GpsState gps;

    esp_err_t toEspError(pdl::Status status)
    {
        switch (status)
        {
        case pdl::Status::ok:
            return ESP_OK;
        case pdl::Status::invalid_argument:
            return ESP_ERR_INVALID_ARG;
        case pdl::Status::not_initialized:
        case pdl::Status::already_initialized:
            return ESP_ERR_INVALID_STATE;
        case pdl::Status::busy:
            return ESP_ERR_NOT_FINISHED;
        case pdl::Status::timeout:
            return ESP_ERR_TIMEOUT;
        case pdl::Status::no_memory:
            return ESP_ERR_NO_MEM;
        case pdl::Status::invalid_data:
            return ESP_ERR_INVALID_RESPONSE;
        case pdl::Status::unsupported:
            return ESP_ERR_NOT_SUPPORTED;
        default:
            return ESP_FAIL;
        }
    }
    bool validBaudrate(std::uint32_t baudrate)
    {
        return baudrate == 4800 || baudrate == 9600 || baudrate == 19200 ||
               baudrate == 38400 || baudrate == 57600 || baudrate == 115200;
    }

    esp_err_t wakeGps() noexcept
    {
        // Same-board PlatformIO gps_l76k and factory examples assert WUP high,
        // then wait 100 ms before opening the UART. This belongs in the BSP.
        constexpr auto pin = static_cast<gpio_num_t>(GPS_L76K_WUP_PIN);
        ESP_RETURN_ON_ERROR(gpio_set_level(pin, 1), TAG, "set GPS wake output latch");
        gpio_config_t config{};
        config.pin_bit_mask = std::uint64_t{1} << GPS_L76K_WUP_PIN;
        config.mode = GPIO_MODE_INPUT_OUTPUT;
        config.pull_up_en = GPIO_PULLUP_DISABLE;
        config.pull_down_en = GPIO_PULLDOWN_DISABLE;
        config.intr_type = GPIO_INTR_DISABLE;
        ESP_RETURN_ON_ERROR(gpio_config(&config), TAG, "configure GPS wake pin");
        // One extra tick ensures at least 100 ms across tick-boundary rounding.
        vTaskDelay(pdMS_TO_TICKS(100) + 1);
        ESP_LOGI(TAG, "GPS wake asserted: WUP=GPIO%d level=%d", GPS_L76K_WUP_PIN, gpio_get_level(pin));
        return ESP_OK;
    }
}

namespace bsp
{
    esp_err_t gps_init(const GpsConfig &config) noexcept
    {
        if (!validBaudrate(config.initial_baudrate) || !validBaudrate(config.baudrate))
            return ESP_ERR_INVALID_ARG;
        if (gps.chip)
            return gps.chip->isInitialized() && gps.chip->baudrate() == config.baudrate ? ESP_OK : ESP_ERR_INVALID_STATE;

        ESP_RETURN_ON_ERROR(wakeGps(), TAG, "wake L76K");
        pdl::esp_idf::UartDevice::Config uart{};
        uart.port = UART_NUM_1;
        uart.rx_pin = GPS_L76K_RX_PIN;
        uart.tx_pin = GPS_L76K_TX_PIN;
        uart.baudrate = config.initial_baudrate;
        gps.uart.emplace(uart);
        gps.chip.emplace(*gps.uart);
        auto error = toEspError(gps.chip->initialize());
        if (error == ESP_OK && config.initial_baudrate != config.baudrate)
            error = gps_set_baudrate(config.baudrate);
        if (error != ESP_OK)
        {
            const auto cleanup = gps_deinit();
            if (cleanup != ESP_OK)
                ESP_LOGE(TAG, "GPS cleanup failed: %s", esp_err_to_name(cleanup));
            return error;
        }
        ESP_LOGI(TAG, "L76K UART1 RX=%d TX=%d baud=%lu (host ready; module not yet verified)", GPS_L76K_RX_PIN, GPS_L76K_TX_PIN,
                 static_cast<unsigned long>(config.baudrate));
        return ESP_OK;
    }

    esp_err_t gps_read(GpsData &data, std::uint32_t timeout_ms) noexcept
    {
        if (!gps.chip || !gps.chip->isInitialized())
            return ESP_ERR_INVALID_STATE;
        if (timeout_ms == 0 || timeout_ms > INT_MAX)
            return ESP_ERR_INVALID_ARG;
        const auto deadline = esp_timer_get_time() + std::int64_t{timeout_ms} * 1000;
        for (;;)
        {
            const auto remaining = deadline - esp_timer_get_time();
            if (remaining <= 0)
                return ESP_ERR_TIMEOUT;
            const auto slice = static_cast<std::uint32_t>(std::min<std::int64_t>(100, (remaining + 999) / 1000));
            const auto status = gps.chip->read(data, slice);
            if (status == pdl::Status::ok)
                return ESP_OK;
            if (status != pdl::Status::busy && status != pdl::Status::timeout)
                return toEspError(status);
        }
    }

    esp_err_t gps_get_diagnostics(GpsDiagnostics &diagnostics) noexcept
    {
        if (!gps.chip || !gps.chip->isInitialized())
            return ESP_ERR_INVALID_STATE;
        diagnostics.statistics = gps.chip->statistics();
        diagnostics.host_baudrate = gps.chip->baudrate();
        diagnostics.rx_level = gpio_get_level(static_cast<gpio_num_t>(GPS_L76K_RX_PIN));
        diagnostics.wakeup_level = gpio_get_level(static_cast<gpio_num_t>(GPS_L76K_WUP_PIN));
        return ESP_OK;
    }

    esp_err_t gps_set_baudrate(std::uint32_t baudrate, std::uint32_t timeout_ms) noexcept
    {
        if (!gps.chip || !gps.chip->isInitialized())
            return ESP_ERR_INVALID_STATE;
        if (!validBaudrate(baudrate) || timeout_ms < 100 || timeout_ms > INT_MAX)
            return ESP_ERR_INVALID_ARG;
        const auto deadline = esp_timer_get_time() + std::int64_t{timeout_ms} * 1000;
        auto error = toEspError(gps.chip->setBaudrate(baudrate, 100));
        if (error != ESP_OK)
            return error;
        const auto remaining = deadline - esp_timer_get_time();
        error = remaining > 0 ? gps_read(gps.verification_data, static_cast<std::uint32_t>((remaining + 999) / 1000)) : ESP_ERR_TIMEOUT;
        if (error == ESP_OK)
            ESP_LOGI(TAG, "L76K baud verified: %lu", static_cast<unsigned long>(baudrate));
        else
            ESP_LOGW(TAG, "L76K baud unverified, host=%lu: %s", static_cast<unsigned long>(gps_baudrate()),
                     esp_err_to_name(error));
        return error;
    }

    std::uint32_t gps_baudrate() noexcept { return gps.chip ? gps.chip->baudrate() : 0; }

    esp_err_t gps_deinit() noexcept
    {
        if (gps.chip && gps.chip->isInitialized())
        {
            const auto error = toEspError(gps.chip->deinitialize());
            if (error != ESP_OK)
                return error;
        }
        gps.chip.reset();
        gps.uart.reset();
        new (&gps.verification_data) GpsData{};
        return ESP_OK;
    }
}
