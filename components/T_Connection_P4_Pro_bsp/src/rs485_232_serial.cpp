#include <rs485_232_serial.hpp>
#include <pins.hpp>

#include <climits>

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace
{
    constexpr char TAG[] = "bsp_serial";

    struct SerialState
    {
        uart_port_t port;
        int tx_pin;
        int rx_pin;
        const char *name;
        bsp::SerialConfig config{};
        bool owned{};
        bool initialized{};
    };

    SerialState rs485{bsp::RS485_UART_PORT, RS485_TX_PIN, RS485_RX_PIN, "RS485"};
    SerialState rs232{bsp::RS232_UART_PORT, RS232_TX_PIN, RS232_RX_PIN, "RS232"};

    TickType_t ticks(std::uint32_t milliseconds) noexcept
    {
        // Round up, using 64-bit arithmetic to avoid pdMS_TO_TICKS overflow.
        return static_cast<TickType_t>((std::uint64_t{milliseconds} * configTICK_RATE_HZ + 999) / 1000);
    }

    bool sameConfig(const bsp::SerialConfig &a, const bsp::SerialConfig &b) noexcept
    {
        return a.baud_rate == b.baud_rate && a.data_bits == b.data_bits &&
               a.parity == b.parity && a.stop_bits == b.stop_bits &&
               a.rx_buffer_size == b.rx_buffer_size;
    }

    bool validConfig(const SerialState &serial, const bsp::SerialConfig &config) noexcept
    {
        return config.baud_rate > 0 &&
               config.data_bits >= UART_DATA_5_BITS && config.data_bits <= UART_DATA_8_BITS &&
               (config.parity == UART_PARITY_DISABLE || config.parity == UART_PARITY_EVEN ||
                config.parity == UART_PARITY_ODD) &&
               (config.stop_bits == UART_STOP_BITS_1 || config.stop_bits == UART_STOP_BITS_1_5 ||
                config.stop_bits == UART_STOP_BITS_2) &&
               config.rx_buffer_size > UART_HW_FIFO_LEN(serial.port);
    }

    esp_err_t initialize(SerialState &serial, const bsp::SerialConfig &config) noexcept
    {
        if (!validConfig(serial, config))
            return ESP_ERR_INVALID_ARG;
        if (serial.initialized)
            return sameConfig(serial.config, config) ? ESP_OK : ESP_ERR_INVALID_STATE;
        // Preserve a failed cleanup for deinit(), and never take over another driver.
        if (serial.owned || uart_is_driver_installed(serial.port))
            return ESP_ERR_INVALID_STATE;

        esp_err_t error = uart_driver_install(serial.port, config.rx_buffer_size, 0, 0, nullptr, 0);
        if (error != ESP_OK)
            return error;
        serial.owned = true;

        uart_config_t uart{};
        uart.baud_rate = config.baud_rate;
        uart.data_bits = config.data_bits;
        uart.parity = config.parity;
        uart.stop_bits = config.stop_bits;
        uart.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
        uart.source_clk = UART_SCLK_DEFAULT;
        error = uart_param_config(serial.port, &uart);
        if (error == ESP_OK)
            error = uart_set_pin(serial.port, serial.tx_pin, serial.rx_pin,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        // TD501D485H-A switches direction in hardware; IDF half-duplex mode
        // expects an RTS-controlled transceiver and would also reset RX on TX done.
        if (error == ESP_OK)
            error = uart_set_mode(serial.port, UART_MODE_UART);
        if (error != ESP_OK)
        {
            const esp_err_t cleanup = uart_driver_delete(serial.port);
            if (cleanup == ESP_OK)
                serial.owned = false;
            else
                ESP_LOGE(TAG, "%s cleanup failed: %s", serial.name, esp_err_to_name(cleanup));
            return error;
        }

        serial.config = config;
        serial.initialized = true;
        ESP_LOGI(TAG, "%s ready: UART%d TX=%d RX=%d baud=%d", serial.name,
                 static_cast<int>(serial.port), serial.tx_pin, serial.rx_pin, config.baud_rate);
        return ESP_OK;
    }

    esp_err_t read(SerialState &serial, void *data, std::size_t capacity,
                   std::size_t &received, std::uint32_t timeout_ms) noexcept
    {
        received = 0;
        if (!serial.initialized)
            return ESP_ERR_INVALID_STATE;
        if (data == nullptr || capacity == 0 || capacity > INT_MAX || timeout_ms > INT_MAX)
            return ESP_ERR_INVALID_ARG;

        const int count = uart_read_bytes(serial.port, data, static_cast<std::uint32_t>(capacity),
                                          ticks(timeout_ms));
        if (count < 0)
            return ESP_FAIL;
        received = static_cast<std::size_t>(count);
        return count == 0 ? ESP_ERR_TIMEOUT : ESP_OK;
    }

    esp_err_t write(SerialState &serial, const void *data, std::size_t size,
                    std::uint32_t timeout_ms) noexcept
    {
        if (!serial.initialized)
            return ESP_ERR_INVALID_STATE;
        if ((size != 0 && data == nullptr) || size > INT_MAX || timeout_ms == 0 || timeout_ms > INT_MAX)
            return ESP_ERR_INVALID_ARG;
        if (size == 0)
            return ESP_OK;

        const auto *bytes = static_cast<const char *>(data);
        const TickType_t start = xTaskGetTickCount();
        const TickType_t budget = ticks(timeout_ms);
        std::size_t offset = 0;
        while (offset < size)
        {
            if (static_cast<TickType_t>(xTaskGetTickCount() - start) >= budget)
                return ESP_ERR_TIMEOUT;
            // uart_write_bytes() can block indefinitely without a TX ring.
            // Push only what fits now, keeping a single deadline for the stream.
            const int sent = uart_tx_chars(serial.port, bytes + offset,
                                           static_cast<std::uint32_t>(size - offset));
            if (sent < 0)
                return ESP_FAIL;
            offset += static_cast<std::size_t>(sent);
            if (offset < size)
                vTaskDelay(1);
        }
        const TickType_t elapsed = xTaskGetTickCount() - start;
        return uart_wait_tx_done(serial.port, elapsed < budget ? budget - elapsed : 0);
    }

    esp_err_t flushInput(SerialState &serial) noexcept
    {
        return serial.initialized ? uart_flush_input(serial.port) : ESP_ERR_INVALID_STATE;
    }

    esp_err_t deinitialize(SerialState &serial, std::uint32_t timeout_ms) noexcept
    {
        if (timeout_ms > INT_MAX)
            return ESP_ERR_INVALID_ARG;
        if (!serial.owned)
            return ESP_OK;
        if (serial.initialized)
        {
            const esp_err_t error = uart_wait_tx_done(serial.port, ticks(timeout_ms));
            if (error != ESP_OK)
                return error;
        }
        const esp_err_t error = uart_driver_delete(serial.port);
        if (error == ESP_OK)
        {
            serial.initialized = false;
            serial.owned = false;
        }
        return error;
    }
} // namespace

namespace bsp
{
    esp_err_t rs485_init(const SerialConfig &config) noexcept { return initialize(rs485, config); }
    esp_err_t rs232_init(const SerialConfig &config) noexcept { return initialize(rs232, config); }

    esp_err_t rs485_read(void *data, std::size_t capacity, std::size_t &received,
                         std::uint32_t timeout_ms) noexcept
    {
        return read(rs485, data, capacity, received, timeout_ms);
    }

    esp_err_t rs232_read(void *data, std::size_t capacity, std::size_t &received,
                         std::uint32_t timeout_ms) noexcept
    {
        return read(rs232, data, capacity, received, timeout_ms);
    }

    esp_err_t rs485_write(const void *data, std::size_t size, std::uint32_t timeout_ms) noexcept
    {
        return write(rs485, data, size, timeout_ms);
    }

    esp_err_t rs232_write(const void *data, std::size_t size, std::uint32_t timeout_ms) noexcept
    {
        return write(rs232, data, size, timeout_ms);
    }

    esp_err_t rs485_flush_input() noexcept { return flushInput(rs485); }
    esp_err_t rs232_flush_input() noexcept { return flushInput(rs232); }
    esp_err_t rs485_deinit(std::uint32_t timeout_ms) noexcept { return deinitialize(rs485, timeout_ms); }
    esp_err_t rs232_deinit(std::uint32_t timeout_ms) noexcept { return deinitialize(rs232, timeout_ms); }
} // namespace bsp
