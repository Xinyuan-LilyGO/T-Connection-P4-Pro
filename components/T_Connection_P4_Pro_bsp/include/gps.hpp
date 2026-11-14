#pragma once

#include <esp_err.h>
#include <pdl/drivers/gps/l76k/l76k.hpp>

namespace bsp
{
using GpsData = pdl::gps::L76kData;
struct GpsConfig
{
    // Actual module speed on entry, then requested operating speed.
    std::uint32_t initial_baudrate{9600};
    std::uint32_t baudrate{9600};
};

struct GpsDiagnostics
{
    pdl::gps::L76kStatistics statistics;
    std::uint32_t host_baudrate{};
    int rx_level{}; // Instantaneous MCU RX pad level; not an activity detector.
    int wakeup_level{}; // WUP pad readback; initialized as input/output, driven high.
};

/** Owns UART1, 8N1, MCU RX=GPIO10, TX=GPIO11, 4096-byte RX ring.
 * Drives WUP GPIO9 high and waits at least 100 ms, following the same-board
 * reference examples. Module power must already be supplied.
 * Call after gpio_init() if used: gpio_init() drives WUP low.
 * No automatic baud detection. Repeated init succeeds only at the same speed.
 * Serialize every GPS call from task context; no background task is created.
 * If changing speed at init, waits up to 2 s for a valid NMEA record.
 */
[[nodiscard]] esp_err_t gps_init(const GpsConfig &config = {}) noexcept;

/** Read UART and update a latest-per-sentence snapshot, including no-fix reports.
 * ESP_OK means a new complete known record, not necessarily a valid position.
 * Check data.rmc.valid / data.gga.valid before using coordinates.
 * timeout_ms must be >0; output stays unchanged on error/timeout.
 * Call continuously (e.g. 100 ms) to drain UART even before a fix is acquired.
 */
[[nodiscard]] esp_err_t gps_read(GpsData &data, std::uint32_t timeout_ms = 100) noexcept;

/** Available even after read timeout; does not consume UART data. Serialize with
 * all other GPS calls. Output stays unchanged if GPS is not initialized.
 */
[[nodiscard]] esp_err_t gps_get_diagnostics(GpsDiagnostics &diagnostics) noexcept;

/** Send PCAS01 at old speed, drain TX, switch host, discard old data, then wait
 * for a checksum-valid supported NMEA record at the new speed. No fix required.
 * Supported: 4800,9600,19200,38400,57600,115200. timeout_ms>=100 (default 2000).
 * On verification timeout host remains at the requested speed; do not blindly
 * restore the old speed. gps_baudrate() reports host speed, not module proof.
 * A transport failure can leave the module speed uncertain. No flash save/reset.
 */
[[nodiscard]] esp_err_t gps_set_baudrate(std::uint32_t baudrate,
                                        std::uint32_t timeout_ms = 2000) noexcept;
std::uint32_t gps_baudrate() noexcept;
/** Releases UART; keeps WUP high, does not reset or restore module baudrate. */
[[nodiscard]] esp_err_t gps_deinit() noexcept;
}
