#include <gpio.hpp>

#include <pins.hpp>
#include <sdkconfig.h>

#include <driver/gpio.h>

#include <array>
#include <cstdint>

namespace
{
    bool initialized = false;
    bool inputs_initialized = false;

    constexpr std::array<gpio_num_t, 6> input_pins{{
        static_cast<gpio_num_t>(GPIO_OUT3_PIN),
        static_cast<gpio_num_t>(GPIO_OUT4_PIN),
        static_cast<gpio_num_t>(GPIO_OUT5_PIN),
        static_cast<gpio_num_t>(GPIO_OUT6_PIN),
        static_cast<gpio_num_t>(GPIO_OUT7_PIN),
        static_cast<gpio_num_t>(GPIO_OUT8_PIN),
    }};

    struct GpioOutput
    {
        gpio_num_t pin;
        uint32_t level;
    };

    struct GpioInputConfig
    {
        gpio_num_t pin;
        gpio_pullup_t pull_up;
        gpio_pulldown_t pull_down = GPIO_PULLDOWN_DISABLE;
    };

    esp_err_t configure_output(const GpioOutput &output) noexcept
    {
        gpio_config_t config{};
        config.pin_bit_mask = uint64_t{1} << static_cast<unsigned>(output.pin);
        config.mode = GPIO_MODE_OUTPUT;
        config.pull_up_en = GPIO_PULLUP_DISABLE;
        config.pull_down_en = GPIO_PULLDOWN_DISABLE;
        config.intr_type = GPIO_INTR_DISABLE;

        esp_err_t error = gpio_config(&config);
        if (error != ESP_OK)
        {
            return error;
        }
        return gpio_set_level(output.pin, output.level);
    }

    esp_err_t configure_input(const GpioInputConfig &input) noexcept
    {
        gpio_config_t config{};
        config.pin_bit_mask = uint64_t{1} << static_cast<unsigned>(input.pin);
        config.mode = GPIO_MODE_INPUT;
        config.pull_up_en = input.pull_up;
        config.pull_down_en = input.pull_down;
        config.intr_type = GPIO_INTR_DISABLE;
        return gpio_config(&config);
    }
} // namespace

namespace bsp
{
    esp_err_t gpio_inputs_init() noexcept
    {
        if (inputs_initialized)
            return ESP_OK;

        for (const auto pin : input_pins)
        {
            const esp_err_t error = configure_input(
                {pin, GPIO_PULLUP_DISABLE, GPIO_PULLDOWN_ENABLE});
            if (error != ESP_OK)
                return error;
        }

        inputs_initialized = true;
        return ESP_OK;
    }

    esp_err_t gpio_input_read(GpioInput input, int &level) noexcept
    {
        const auto number = static_cast<unsigned>(input);
        if (number < static_cast<unsigned>(GpioInput::out3) ||
            number > static_cast<unsigned>(GpioInput::out8))
            return ESP_ERR_INVALID_ARG;
        if (!inputs_initialized)
            return ESP_ERR_INVALID_STATE;

        level = gpio_get_level(input_pins[number - static_cast<unsigned>(GpioInput::out3)]);
        return ESP_OK;
    }

    esp_err_t gpio_init() noexcept
    {
        if (initialized)
            return ESP_OK;

        // Keep externally visible loads disabled while the application starts.
        constexpr GpioOutput outputs[]{
            {static_cast<gpio_num_t>(LCD_BL_IO), LCD_BL_OFF_LEVEL},
            {static_cast<gpio_num_t>(TOUCH_RST_PIN), 1},
            {static_cast<gpio_num_t>(LORA_SX1262_RST_PIN), 1},
            {static_cast<gpio_num_t>(GPS_L76K_WUP_PIN), 0},
            {static_cast<gpio_num_t>(RELAY_PIN), 0},
            {static_cast<gpio_num_t>(I_OUT_PIN), 0},
#ifdef GPIO_OUT1_PIN
            {static_cast<gpio_num_t>(GPIO_OUT1_PIN), 0},
#endif
#ifdef GPIO_OUT2_PIN
            {static_cast<gpio_num_t>(GPIO_OUT2_PIN), 0},
#endif
// ESP-Hosted initializes transport before app_main and owns C6 EN/reset.
// Reconfiguring this GPIO here could disturb an already running transport.
#if !CONFIG_ESP_HOSTED_ENABLED
            {static_cast<gpio_num_t>(ESP32C6_EN_PIN), 1},
#endif
            {static_cast<gpio_num_t>(ESP32C6_WAKEUP_PIN), 0},
            {static_cast<gpio_num_t>(IP101_PHY_RSTN_PIN), 1},
        };

        for (const auto &output : outputs)
        {
            const esp_err_t error = configure_output(output);
            if (error != ESP_OK)
            {
                return error;
            }
        }

        constexpr std::array<GpioInputConfig, 8> inputs{{
            {static_cast<gpio_num_t>(ESP32P4_BOOT_PIN), GPIO_PULLUP_ENABLE},
            {static_cast<gpio_num_t>(TOUCH_INT_PIN), GPIO_PULLUP_ENABLE},
            {static_cast<gpio_num_t>(LORA_SX1262_BUSY_PIN), GPIO_PULLUP_DISABLE},
            {static_cast<gpio_num_t>(LORA_SX1262_INT_PIN), GPIO_PULLUP_DISABLE},
            {static_cast<gpio_num_t>(ADC_1_PIN), GPIO_PULLUP_DISABLE},
            {static_cast<gpio_num_t>(ADC_2_PIN), GPIO_PULLUP_DISABLE},
            {static_cast<gpio_num_t>(ADC_3_PIN), GPIO_PULLUP_DISABLE},
            {static_cast<gpio_num_t>(ADC_4_PIN), GPIO_PULLUP_DISABLE},
        }};

        for (const auto &input : inputs)
        {
            const esp_err_t error = configure_input(input);
            if (error != ESP_OK)
            {
                return error;
            }
        }

        const esp_err_t error = gpio_inputs_init();
        if (error != ESP_OK)
            return error;

        initialized = true;
        return ESP_OK;
    }
} // namespace bsp
