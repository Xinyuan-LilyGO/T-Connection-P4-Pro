#include <radiolib_esp_idf_hal.hpp>

#include <algorithm>
#include <cstring>

#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace bsp::detail
{
RadioLibEspIdfHal::RadioLibEspIdfHal(pdl::esp_idf::SpiBus &bus,
                                   std::uint32_t frequency_hz) noexcept
    : RadioLibHal(GPIO_MODE_INPUT, GPIO_MODE_OUTPUT, 0, 1,
                  GPIO_INTR_POSEDGE, GPIO_INTR_NEGEDGE),
      bus_(&bus), frequency_hz_(frequency_hz)
{
}

RadioLibEspIdfHal::~RadioLibEspIdfHal()
{
    term();
}

void RadioLibEspIdfHal::recordError(esp_err_t error) noexcept
{
    if (last_error_ == ESP_OK && error != ESP_OK)
        last_error_ = error;
}

esp_err_t RadioLibEspIdfHal::lastError() const noexcept
{
    return last_error_;
}

bool RadioLibEspIdfHal::isReleased() const noexcept
{
    return !spi_device_ && !bus_acquired_ && interrupt_gpio_ == GPIO_NUM_NC;
}

void RadioLibEspIdfHal::init()
{
    last_error_ = ESP_OK;
    spiBegin();
}

void RadioLibEspIdfHal::term()
{
    if (interrupt_gpio_ != GPIO_NUM_NC)
        detachInterrupt(static_cast<std::uint32_t>(interrupt_gpio_));
    spiEnd();
}

void RadioLibEspIdfHal::pinMode(std::uint32_t pin, std::uint32_t mode)
{
    if (pin == RADIOLIB_NC) return;
    if (pin >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(static_cast<int>(pin)))
    {
        recordError(ESP_ERR_INVALID_ARG);
        return;
    }
    gpio_config_t config{};
    config.pin_bit_mask = std::uint64_t{1} << pin;
    config.mode = static_cast<gpio_mode_t>(mode);
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    recordError(gpio_config(&config));
}

void RadioLibEspIdfHal::digitalWrite(std::uint32_t pin, std::uint32_t value)
{
    if (pin == RADIOLIB_NC) return;
    recordError(gpio_set_level(static_cast<gpio_num_t>(pin), value));
}

std::uint32_t RadioLibEspIdfHal::digitalRead(std::uint32_t pin)
{
    if (pin == RADIOLIB_NC) return 0;
    if (pin >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(static_cast<int>(pin)))
    {
        recordError(ESP_ERR_INVALID_ARG);
        return 0;
    }
    return gpio_get_level(static_cast<gpio_num_t>(pin));
}

void RadioLibEspIdfHal::gpioIsr(void *argument)
{
    auto *self = static_cast<RadioLibEspIdfHal *>(argument);
    if (self->interrupt_callback_) self->interrupt_callback_();
}

void RadioLibEspIdfHal::attachInterrupt(std::uint32_t pin, void (*callback)(void),
                                     std::uint32_t mode)
{
    if (pin == RADIOLIB_NC) return;
    if (pin >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(static_cast<int>(pin)) || !callback)
    {
        recordError(ESP_ERR_INVALID_ARG);
        return;
    }
    if (interrupt_gpio_ != GPIO_NUM_NC)
    {
        detachInterrupt(static_cast<std::uint32_t>(interrupt_gpio_));
        if (interrupt_gpio_ != GPIO_NUM_NC) return;
    }
    auto error = gpio_install_isr_service(0);
    // The ISR service may already belong to another BSP peripheral.
    if (error != ESP_OK && error != ESP_ERR_INVALID_STATE)
    {
        recordError(error);
        return;
    }
    const auto gpio = static_cast<gpio_num_t>(pin);
    error = gpio_set_intr_type(gpio, static_cast<gpio_int_type_t>(mode));
    if (error == ESP_OK)
    {
        interrupt_callback_ = callback;
        error = gpio_isr_handler_add(gpio, gpioIsr, this);
    }
    if (error == ESP_OK) interrupt_gpio_ = gpio;
    else interrupt_callback_ = nullptr;
    recordError(error);
}

void RadioLibEspIdfHal::detachInterrupt(std::uint32_t pin)
{
    if (pin == RADIOLIB_NC || pin != static_cast<std::uint32_t>(interrupt_gpio_))
        return;
    recordError(gpio_intr_disable(interrupt_gpio_));
    interrupt_callback_ = nullptr;
    const auto error = gpio_isr_handler_remove(interrupt_gpio_);
    recordError(error);
    if (error == ESP_OK) interrupt_gpio_ = GPIO_NUM_NC;
}

void RadioLibEspIdfHal::delay(RadioLibTime_t milliseconds)
{
    if (!milliseconds) return;
    // Round up so sub-tick RadioLib reset delays do not become zero.
    vTaskDelay(static_cast<TickType_t>(milliseconds / portTICK_PERIOD_MS + 1));
}

void RadioLibEspIdfHal::delayMicroseconds(RadioLibTime_t microseconds)
{
    esp_rom_delay_us(microseconds);
}

RadioLibTime_t RadioLibEspIdfHal::millis()
{
    return static_cast<RadioLibTime_t>(esp_timer_get_time() / 1000);
}

RadioLibTime_t RadioLibEspIdfHal::micros()
{
    return static_cast<RadioLibTime_t>(esp_timer_get_time());
}

void RadioLibEspIdfHal::yield()
{
    vTaskDelay(1);
}

bool RadioLibEspIdfHal::timedOut(std::uint64_t start_us,
                               RadioLibTime_t timeout_us) const noexcept
{
    return static_cast<std::uint64_t>(esp_timer_get_time()) - start_us >= timeout_us;
}

long RadioLibEspIdfHal::pulseIn(std::uint32_t pin, std::uint32_t state,
                              RadioLibTime_t timeout)
{
    if (pin == RADIOLIB_NC) return 0;
    const auto start = static_cast<std::uint64_t>(esp_timer_get_time());
    while (digitalRead(pin) == state)
        if (timedOut(start, timeout)) return 0;
    while (digitalRead(pin) != state)
        if (timedOut(start, timeout)) return 0;
    const auto pulse_start = esp_timer_get_time();
    while (digitalRead(pin) == state)
        if (timedOut(start, timeout)) return 0;
    return static_cast<long>(esp_timer_get_time() - pulse_start);
}

void RadioLibEspIdfHal::spiBegin()
{
    if (spi_device_) return;
    if (!bus_->isInitialized())
    {
        recordError(ESP_ERR_INVALID_STATE);
        return;
    }
    spi_device_interface_config_t config{};
    config.clock_speed_hz = static_cast<int>(frequency_hz_);
    config.mode = 0;
    config.spics_io_num = -1; // RadioLib controls NSS across entire commands.
    config.queue_size = 1;
    recordError(spi_bus_add_device(bus_->nativeHost(), &config, &spi_device_));
}

void RadioLibEspIdfHal::spiBeginTransaction()
{
    if (!spi_device_ || bus_acquired_)
    {
        recordError(ESP_ERR_INVALID_STATE);
        return;
    }
    const auto error = spi_device_acquire_bus(spi_device_, portMAX_DELAY);
    bus_acquired_ = error == ESP_OK;
    recordError(error);
}

void RadioLibEspIdfHal::spiTransfer(std::uint8_t *output, std::size_t length,
                                 std::uint8_t *input)
{
    if (input) std::memset(input, 0xFF, length);
    if (!spi_device_ || !bus_acquired_)
    {
        recordError(ESP_ERR_INVALID_STATE);
        return;
    }
    // 64-byte chunks also work on a bus initialized without DMA. NSS stays low.
    for (std::size_t offset = 0; offset < length;)
    {
        const auto count = std::min<std::size_t>(length - offset, 64);
        spi_transaction_t transaction{};
        transaction.length = count * 8;
        transaction.tx_buffer = output ? output + offset : nullptr;
        transaction.rx_buffer = input ? input + offset : nullptr;
        const auto error = spi_device_polling_transmit(spi_device_, &transaction);
        recordError(error);
        if (error != ESP_OK) return;
        offset += count;
    }
}

void RadioLibEspIdfHal::spiEndTransaction()
{
    if (!bus_acquired_) return;
    spi_device_release_bus(spi_device_);
    bus_acquired_ = false;
}

void RadioLibEspIdfHal::spiEnd()
{
    spiEndTransaction();
    if (!spi_device_) return;
    const auto error = spi_bus_remove_device(spi_device_);
    recordError(error);
    if (error == ESP_OK) spi_device_ = nullptr;
    // The caller owns SpiBus and must keep it alive until after this HAL.
}
} // namespace bsp::detail
