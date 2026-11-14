#pragma once

#include <cstdint>

#include <esp_err.h>
#include <RadioLib.h>

namespace bsp
{
/** Startup defaults only. After initialization, configure the native RadioLib
 * driver directly; the BSP does not cache its configuration or RX/TX mode.
 */
struct LoraConfig
{
    float frequency_mhz{868.0f};
    float bandwidth_khz{125.0f};
    std::uint8_t spreading_factor{7}; // 7..12; explicit header at startup.
    std::uint8_t coding_rate{5}; // Denominator: 5 means 4/5; range 5..8.
    std::int8_t power_dbm{20}; // PA_BOOST: 2..17 or 20 dBm.
    std::uint8_t sync_word{0x12};
    std::uint16_t preamble_length{8};
};

/** Initialize board GPIOs, owned SPI2, ESP-IDF HAL and RadioLib SX1276.
 * Starts in LoRa standby with explicit headers and CRC. +20 dBm uses 140 mA OCP.
 * After success, repeated calls are no-ops: config is used only on first init,
 * preserving native RadioLib changes (including modem/RX/TX mode).
 * After a failed teardown, finish lora_deinit() before retrying init.
 * ESP-Hosted must use SDIO or be disabled so it does not own SPI2/GPIO4-8.
 * Serialize ALL lifecycle and native radio calls in task context. ISR callbacks
 * should only notify a task; the BSP creates no receive task or locks.
 */
[[nodiscard]] esp_err_t lora_init(const LoraConfig &config = {}) noexcept;

/** Borrow the actual RadioLib SX1276, exposing its complete public API.
 * nullptr before successful init and once teardown starts. No auto-init.
 * Valid only until lora_deinit(), even if teardown fails; stop native calls and
 * callbacks first, then reacquire the pointer after reinit. Do not delete the
 * driver, Module, HAL or SPI bus, or replace their ownership.
 * Native methods return RadioLib int16_t codes, not esp_err_t; check both the
 * native status and lora_get_hal_error() because HAL operations return void.
 * Hardware features remain limited by board wiring (DIO0=GPIO3, DIO1 unconnected).
 * Native begin()/beginFSK() can reset/reconfigure the existing driver; repeated
 * BSP init preserves those changes.
 */
SX1276 *get_lora_sx1276() noexcept;

/** First ESP-IDF HAL error since HAL init (sticky), INVALID_STATE when no
 * published driver exists. Does not translate or consume RadioLib errors.
 * After a HAL failure, stop I/O and deinit/init. Driver identity stays stable
 * while published, including after a HAL error.
 */
[[nodiscard]] esp_err_t lora_get_hal_error() noexcept;

/** Invalidate the borrowed pointer, stop the radio, detach its GPIO interrupt
 * and release SPI resources. Safe before init. A radio standby error is returned
 * even if resources were released. If bus release fails, retain private state
 * for a deinit retry while getters return nullptr. Shared ISR service is kept.
 */
[[nodiscard]] esp_err_t lora_deinit() noexcept;
} // namespace bsp
