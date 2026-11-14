#include <touch.hpp>
#include <pins.hpp>

#include <cstdint>
#include <optional>

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <esp_check.h>
#include <esp_log.h>
#include <pdl/ports/esp_idf/i2c_bus.hpp>
#include <pdl/ports/esp_idf/i2c_device.hpp>
#include <pdl/ports/esp_idf/task_delay.hpp>

namespace
{
    constexpr char TAG[] = "bsp_touch";
    constexpr auto kResetPin = static_cast<gpio_num_t>(TOUCH_RST_PIN);
    constexpr auto kInterruptPin = static_cast<gpio_num_t>(TOUCH_INT_PIN);
    constexpr auto kSeries = pdl::touch::HynChipSeries::cst226se;
    constexpr auto kAddress = pdl::touch::HynChip::defaultI2cAddress(kSeries);

    struct TouchState
    {
        pdl::esp_idf::I2cBus bus;
        pdl::esp_idf::TaskDelay delay;
        // Construct only after bus init: I2cDevice captures the current bus handle.
        std::optional<pdl::esp_idf::I2cDevice> device;
        std::optional<pdl::touch::HynChip> chip;
    };

    TouchState touch;

    esp_err_t toEspError(pdl::Status status) noexcept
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
        case pdl::Status::device_not_found:
            return ESP_ERR_NOT_FOUND;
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

    esp_err_t initializeTouch() noexcept
    {
        ESP_LOGI(TAG, "Initializing CST226SE: I2C0 SDA=%d SCL=%d addr=0x%02X RST=%d INT=%d",
                 TOUCH_I2C_SDA_PIN, TOUCH_I2C_SCL_PIN, static_cast<unsigned>(kAddress),
                 TOUCH_RST_PIN, TOUCH_INT_PIN);

        ESP_RETURN_ON_ERROR(gpio_set_level(kResetPin, 0), TAG, "assert touch reset");
        gpio_config_t pins{};
        pins.pin_bit_mask = std::uint64_t{1} << TOUCH_RST_PIN;
        pins.mode = GPIO_MODE_OUTPUT;
        ESP_RETURN_ON_ERROR(gpio_config(&pins), TAG, "configure touch reset");
        // Reference requires >=10 ms low and >=50 ms startup; allow tick rounding.
        touch.delay.delayMilliseconds(50);
        ESP_RETURN_ON_ERROR(gpio_set_level(kResetPin, 1), TAG, "release touch reset");
        touch.delay.delayMilliseconds(100);

        pins = {};
        pins.pin_bit_mask = std::uint64_t{1} << TOUCH_INT_PIN;
        pins.mode = GPIO_MODE_INPUT;
        pins.pull_up_en = GPIO_PULLUP_ENABLE;
        ESP_RETURN_ON_ERROR(gpio_config(&pins), TAG, "configure touch INT");

        pdl::esp_idf::I2cBus::Config bus{};
        bus.sda = static_cast<gpio_num_t>(TOUCH_I2C_SDA_PIN);
        bus.scl = static_cast<gpio_num_t>(TOUCH_I2C_SCL_PIN);
        bus.port = I2C_NUM_0;
        bus.enable_internal_pullup = true;
        ESP_RETURN_ON_ERROR(toEspError(touch.bus.initialize(bus)), TAG, "initialize touch I2C bus");

        touch.device.emplace(touch.bus, kAddress, pdl::touch::HynChip::defaultI2cFrequencyHz);
        touch.chip.emplace(*touch.device, touch.delay);
        pdl::touch::HynChipConfig config{};
        config.series = kSeries;
        const auto status = touch.chip->initialize(config);
        if (pdl::isError(status))
        {
            ESP_LOGE(TAG, "CST226SE initialization failed: %s", pdl::statusName(status));
            return toEspError(status);
        }

        pdl::touch::HynChipInfo info{};
        ESP_RETURN_ON_ERROR(toEspError(touch.chip->readChipInfo(info)), TAG, "read touch chip info");
        ESP_LOGI(TAG, "CST226SE ready: type=0x%04lX project=0x%04lX firmware=0x%08lX resolution=%ux%u",
                 static_cast<unsigned long>(info.chip_type),
                 static_cast<unsigned long>(info.project_id),
                 static_cast<unsigned long>(info.firmware_version),
                 static_cast<unsigned>(info.x_resolution), static_cast<unsigned>(info.y_resolution));
        return ESP_OK;
    }
} // namespace

namespace bsp
{
    esp_err_t touch_init() noexcept
    {
        if (touch.chip && touch.chip->isInitialized())
            return ESP_OK;
        if (touch.bus.isInitialized() || touch.device || touch.chip)
            return ESP_ERR_INVALID_STATE;

        const esp_err_t error = initializeTouch();
        if (error != ESP_OK)
        {
            const esp_err_t cleanup_error = touch_deinit();
            if (cleanup_error != ESP_OK)
                ESP_LOGE(TAG, "Touch cleanup failed: %s", esp_err_to_name(cleanup_error));
        }
        return error;
    }

    esp_err_t touch_read(TouchData &data) noexcept
    {
        if (!touch.chip || !touch.chip->isInitialized())
            return ESP_ERR_INVALID_STATE;
        if (gpio_get_level(kInterruptPin) != 0)
            return ESP_ERR_NOT_FINISHED;
        return toEspError(touch.chip->readTouchData(data));
    }

    esp_err_t touch_deinit() noexcept
    {
        if (touch.chip)
        {
            const auto status = touch.chip->deinitialize();
            // Initialization may already have removed the transport on failure.
            if (status != pdl::Status::not_initialized)
                ESP_RETURN_ON_ERROR(toEspError(status), TAG, "deinitialize touch chip");
            touch.chip.reset();
        }
        // Device must be destroyed before its captured bus handle is released.
        touch.device.reset();
        if (touch.bus.isInitialized())
            ESP_RETURN_ON_ERROR(toEspError(touch.bus.deinitialize()), TAG, "deinitialize touch I2C bus");
        return ESP_OK;
    }
} // namespace bsp
