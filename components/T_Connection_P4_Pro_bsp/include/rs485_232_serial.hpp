#pragma once

#include <cstddef>
#include <cstdint>

#include <driver/uart.h>
#include <esp_err.h>

namespace bsp
{
// Leave UART0 for the console and UART1 available for the GPS receiver.
inline constexpr uart_port_t RS485_UART_PORT = UART_NUM_2;
inline constexpr uart_port_t RS232_UART_PORT = UART_NUM_3;

struct SerialConfig
{
    int baud_rate{9600};
    uart_word_length_t data_bits{UART_DATA_8_BITS};
    uart_parity_t parity{UART_PARITY_DISABLE};
    uart_stop_bits_t stop_bits{UART_STOP_BITS_1};
    int rx_buffer_size{2048};
};

/**
 * Initialize the BSP-owned UART and board TX/RX pins, without hardware flow
 * control. RS485 uses the board's TD501D485H-A automatic direction control;
 * there is no DE/RE GPIO, so both ports use UART_MODE_UART (no RTS control).
 * Defaults: 9600 baud, 8N1, 2048-byte RX buffer. RX buffer must exceed the UART
 * FIFO length. Repeating init with the same config succeeds; changing config
 * requires deinit first. An already-installed external driver is not modified.
 *
 * All APIs are task-context only. Serialize calls on each port, including
 * init/deinit, and do not operate its UART through IDF APIs directly.
 * These functions configure their own pins; gpio_init() is not required.
 */
[[nodiscard]] esp_err_t rs485_init(const SerialConfig &config = {}) noexcept;
[[nodiscard]] esp_err_t rs232_init(const SerialConfig &config = {}) noexcept;

/**
 * Read up to capacity bytes; received is zero on error/timeout. A successful
 * read can be shorter than capacity and is not a protocol frame boundary.
 * timeout_ms=0 polls; positive timeouts round up to FreeRTOS ticks. No data
 * returns ESP_ERR_TIMEOUT. Buffer must be non-null, capacity in [1, INT_MAX].
 */
[[nodiscard]] esp_err_t rs485_read(void *data, std::size_t capacity,
                                  std::size_t &received, std::uint32_t timeout_ms = 1000) noexcept;
[[nodiscard]] esp_err_t rs232_read(void *data, std::size_t capacity,
                                  std::size_t &received, std::uint32_t timeout_ms = 1000) noexcept;

/**
 * Send a byte stream and wait until the last stop bit has left the UART.
 * timeout_ms must be in [1, INT_MAX]; it covers enqueueing and TX completion.
 * On timeout, a prefix may already have been sent and queued FIFO bytes can
 * still leave TX. Do not blindly retry the entire message. No TX ring is used.
 * A zero-length write succeeds (data may be null); nonempty data must be valid.
 * RS485 callers must also observe their protocol's bus turnaround/idle time.
 */
[[nodiscard]] esp_err_t rs485_write(const void *data, std::size_t size,
                                   std::uint32_t timeout_ms = 1000) noexcept;
[[nodiscard]] esp_err_t rs232_write(const void *data, std::size_t size,
                                   std::uint32_t timeout_ms = 1000) noexcept;

/** Discard pending RX bytes, without affecting TX. Requires initialization. */
[[nodiscard]] esp_err_t rs485_flush_input() noexcept;
[[nodiscard]] esp_err_t rs232_flush_input() noexcept;

/**
 * Wait for TX to finish, then delete the BSP-owned UART driver. Safe before
 * init, too. On timeout/error retain ownership so teardown can be retried.
 * timeout_ms is in [0, INT_MAX]; zero only succeeds if TX is already idle.
 */
[[nodiscard]] esp_err_t rs485_deinit(std::uint32_t timeout_ms = 1000) noexcept;
[[nodiscard]] esp_err_t rs232_deinit(std::uint32_t timeout_ms = 1000) noexcept;
} // namespace bsp
