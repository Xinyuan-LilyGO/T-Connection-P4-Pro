#pragma once

#include <adc.hpp>
#include <display.hpp>
#include <esp32c6.hpp>
#include <eth.hpp>
#include <gpio.hpp>
#include <gps.hpp>
#include <lora.hpp>
#include <rs485_232_serial.hpp>
#include <touch.hpp>

namespace bsp
{
class Device;

/** Stable BSP-owned facades over the existing function APIs, sharing the same
 * hardware state. Getting an object does not initialize hardware. Do not copy
 * or delete these objects. Serialize calls, including get_device().init(),
 * with all other BSP calls. The C6 component owns an internal recovery task;
 * the other facades add no locks or background tasks.
 */
class AdcDevice final
{
    friend class Device;
    AdcDevice() = default;

public:
    AdcDevice(const AdcDevice &) = delete;
    AdcDevice &operator=(const AdcDevice &) = delete;
    [[nodiscard]] esp_err_t init() noexcept;
    [[nodiscard]] esp_err_t read(AdcInput input, AdcReading &data,
                                 std::uint16_t samples = 16) noexcept
    { return adc_read(input, data, samples); }
    [[nodiscard]] esp_err_t read_current(AdcCurrentInput input, AdcCurrentReading &data,
                                         std::uint16_t samples = 16) noexcept
    { return adc_read_current(input, data, samples); }
    [[nodiscard]] esp_err_t read_frequency_voltage(AdcFrequencyVoltageReading &data,
                                                   std::uint16_t samples = 16) noexcept
    { return adc_read_frequency_voltage(data, samples); }
    [[nodiscard]] esp_err_t deinit() noexcept { return adc_deinit(); }
};

class L76kDevice final
{
    friend class Device;
    L76kDevice() = default;

public:
    L76kDevice(const L76kDevice &) = delete;
    L76kDevice &operator=(const L76kDevice &) = delete;
    [[nodiscard]] esp_err_t init(const GpsConfig &config = {}) noexcept;
    [[nodiscard]] esp_err_t read(GpsData &data, std::uint32_t timeout_ms = 100) noexcept
    { return gps_read(data, timeout_ms); }
    [[nodiscard]] esp_err_t get_diagnostics(GpsDiagnostics &data) noexcept
    { return gps_get_diagnostics(data); }
    [[nodiscard]] esp_err_t set_baudrate(std::uint32_t baudrate,
                                        std::uint32_t timeout_ms = 2000) noexcept
    { return gps_set_baudrate(baudrate, timeout_ms); }
    std::uint32_t baudrate() const noexcept { return gps_baudrate(); }
    [[nodiscard]] esp_err_t deinit() noexcept { return gps_deinit(); }
};

class DisplayDevice final
{
    friend class Device;
    DisplayDevice() = default;

public:
    DisplayDevice(const DisplayDevice &) = delete;
    DisplayDevice &operator=(const DisplayDevice &) = delete;
    [[nodiscard]] esp_err_t init() noexcept;
    esp_lcd_panel_handle_t get_panel() const noexcept { return display_get_panel(); }
    [[nodiscard]] esp_err_t set_rotation(DisplayRotation rotation) noexcept
    { return display_set_rotation(rotation); }
    DisplayRotation get_rotation() const noexcept { return display_get_rotation(); }
    int width() const noexcept { return display_width(); }
    int height() const noexcept { return display_height(); }
    [[nodiscard]] esp_err_t draw_bitmap(int x_start, int y_start, int x_end,
                                       int y_end, const void *color_data) noexcept
    { return display_draw_bitmap(x_start, y_start, x_end, y_end, color_data); }
    [[nodiscard]] esp_err_t native_to_logical(int &x, int &y) const noexcept
    { return display_native_to_logical(x, y); }
    [[nodiscard]] esp_err_t deinit() noexcept { return display_deinit(); }
};

class TouchDevice final
{
    friend class Device;
    TouchDevice() = default;

public:
    TouchDevice(const TouchDevice &) = delete;
    TouchDevice &operator=(const TouchDevice &) = delete;
    [[nodiscard]] esp_err_t init() noexcept;
    [[nodiscard]] esp_err_t read(TouchData &data) noexcept { return touch_read(data); }
    [[nodiscard]] std::uint32_t interrupt_count() const noexcept { return touch_interrupt_count(); }
    [[nodiscard]] esp_err_t deinit() noexcept { return touch_deinit(); }
};

class EthernetDevice final
{
    friend class Device;
    EthernetDevice() = default;

public:
    EthernetDevice(const EthernetDevice &) = delete;
    EthernetDevice &operator=(const EthernetDevice &) = delete;
    /** Also initializes esp_netif and creates/reuses the default event loop.
     * The application retains ownership of these shared services. Does not
     * start Ethernet; register application event handlers before start().
     */
    [[nodiscard]] esp_err_t init() noexcept;
    [[nodiscard]] esp_err_t start() noexcept { return eth_start(); }
    [[nodiscard]] esp_err_t stop() noexcept { return eth_stop(); }
    esp_eth_handle_t get_handle() const noexcept { return eth_get_handle(); }
    esp_netif_t *get_netif() const noexcept { return eth_get_netif(); }
    [[nodiscard]] esp_err_t deinit() noexcept { return eth_deinit(); }
};

class SerialDevice final
{
    friend class Device;
    explicit SerialDevice(bool rs485) : rs485_(rs485) {}
    const bool rs485_;

public:
    SerialDevice(const SerialDevice &) = delete;
    SerialDevice &operator=(const SerialDevice &) = delete;
    [[nodiscard]] esp_err_t init(const SerialConfig &config = {}) noexcept;
    [[nodiscard]] esp_err_t read(void *data, std::size_t capacity, std::size_t &received,
                                 std::uint32_t timeout_ms = 1000) noexcept
    { return rs485_ ? rs485_read(data, capacity, received, timeout_ms)
                    : rs232_read(data, capacity, received, timeout_ms); }
    [[nodiscard]] esp_err_t write(const void *data, std::size_t size,
                                  std::uint32_t timeout_ms = 1000) noexcept
    { return rs485_ ? rs485_write(data, size, timeout_ms) : rs232_write(data, size, timeout_ms); }
    [[nodiscard]] esp_err_t flush_input() noexcept
    { return rs485_ ? rs485_flush_input() : rs232_flush_input(); }
    [[nodiscard]] esp_err_t deinit(std::uint32_t timeout_ms = 1000) noexcept
    { return rs485_ ? rs485_deinit(timeout_ms) : rs232_deinit(timeout_ms); }
};

struct DeviceConfig
{
    GpsConfig l76k{};
    LoraConfig lora_sx1276{};
    SerialConfig rs485{};
    SerialConfig rs232{};
#if CONFIG_T_CONNECTION_P4_BSP_ESP32C6
    bool initialize_esp32c6{false};
    Esp32c6Config esp32c6{};
#endif
};

/** Board and all peripherals currently supported by this BSP. GPIOs are
 * initialized once before any object init. PSRAM must be enabled at boot for
 * the display. ESP-Hosted must not own LoRa's SPI2 bus (use SDIO or disable it).
 * Optional C6 init connects the transport, without starting Wi-Fi/BT services.
 * ADC initializes supported voltage/current inputs; see adc.hpp for pin limits.
 */
class Device final
{
    friend Device &get_device() noexcept;
    Device() = default;

    DisplayDevice display_{};
    TouchDevice touch_{};
    L76kDevice l76k_{};
    SerialDevice rs485_{true};
    SerialDevice rs232_{false};
    EthernetDevice ethernet_{};
    AdcDevice adc_{};
#if CONFIG_T_CONNECTION_P4_BSP_ESP32C6
    Esp32c6Device esp32c6_{};
#endif

public:
    Device(const Device &) = delete;
    Device &operator=(const Device &) = delete;
    /** Initialize GPIOs, display, touch, GPS, LoRa, RS485, RS232, Ethernet in
     * order, then ADC, followed by C6 if enabled in DeviceConfig. Return/log the first
     * error; earlier devices remain initialized.
     * Retrying with compatible configs reuses them. No Ethernet start, radio
     * receive or GPS polling is performed. Individual init uses the same state.
     */
    [[nodiscard]] esp_err_t init(const DeviceConfig &config = {}) noexcept;
    /** Attempt every teardown in reverse order, returning the first error.
     * Stop application I/O and detach handlers using borrowed handles first.
     * GPIO setup and shared network services are retained. Object references
     * remain valid; borrowed driver/panel handles follow their driver lifetime.
     */
    [[nodiscard]] esp_err_t deinit() noexcept;

    DisplayDevice &display() noexcept { return display_; }
    TouchDevice &touch() noexcept { return touch_; }
    L76kDevice &l76k() noexcept { return l76k_; }
    /** Borrow the native RadioLib driver, or nullptr until LoRa init succeeds.
     * Use lora_init()/lora_deinit() for its BSP-owned hardware lifetime.
     */
    SX1276 *lora_sx1276() noexcept { return get_lora_sx1276(); }
    SerialDevice &rs485() noexcept { return rs485_; }
    SerialDevice &rs232() noexcept { return rs232_; }
    EthernetDevice &ethernet() noexcept { return ethernet_; }
    AdcDevice &adc() noexcept { return adc_; }
#if CONFIG_T_CONNECTION_P4_BSP_ESP32C6
    Esp32c6Device &esp32c6() noexcept { return esp32c6_; }
#endif
};

/** Borrow the board singleton. No hardware operations or heap allocation. */
Device &get_device() noexcept;
inline L76kDevice &get_l76k() noexcept { return get_device().l76k(); }
inline DisplayDevice &get_display() noexcept { return get_device().display(); }
inline TouchDevice &get_touch() noexcept { return get_device().touch(); }
inline EthernetDevice &get_ethernet() noexcept { return get_device().ethernet(); }
inline AdcDevice &get_adc() noexcept { return get_device().adc(); }
inline SerialDevice &get_rs485() noexcept { return get_device().rs485(); }
inline SerialDevice &get_rs232() noexcept { return get_device().rs232(); }
#if CONFIG_T_CONNECTION_P4_BSP_ESP32C6
inline Esp32c6Device &get_esp32c6() noexcept { return get_device().esp32c6(); }
#endif
} // namespace bsp
