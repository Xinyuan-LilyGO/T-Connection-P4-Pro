#include <rs485_232_serial.hpp>

#include <cstdio>

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace
{
constexpr int kBaudRate = 9600;
// Set to 0 for receive-only operation (useful on an externally controlled bus).
constexpr std::uint32_t kSendIntervalMs = 2000;
constexpr std::uint32_t kWriteTimeoutMs = 1000;

struct SerialPort
{
    const char *name;
    esp_err_t (*read)(void *, std::size_t, std::size_t &, std::uint32_t) noexcept;
    esp_err_t (*write)(const void *, std::size_t, std::uint32_t) noexcept;
    TickType_t last_send;
    std::uint32_t sequence{};
};

void send_message(SerialPort &port)
{
    char message[64];
    const auto sequence = static_cast<unsigned long>(++port.sequence);
    const int length = std::snprintf(message, sizeof(message), "T-Connection-P4-Pro %s #%lu\r\n",
                                     port.name, sequence);
    if (length < 0 || static_cast<std::size_t>(length) >= sizeof(message))
    {
        ESP_LOGE(port.name, "Failed to format TX message");
        return;
    }

    const esp_err_t error = port.write(message, static_cast<std::size_t>(length), kWriteTimeoutMs);
    if (error != ESP_OK)
    {
        // A prefix may already be on the wire. Do not retry this message.
        ESP_LOGE(port.name, "TX #%lu failed: %s (data may be partially sent)",
                 sequence, esp_err_to_name(error));
        return;
    }
    ESP_LOGI(port.name, "TX (%d bytes): %.*s", length, length - 2, message);
}

void receive_data(SerialPort &port)
{
    std::uint8_t buffer[256];
    std::size_t received = 0;
    // Poll once per loop so an idle port cannot block reception on the other.
    const esp_err_t error = port.read(buffer, sizeof(buffer), received, 0);
    if (error == ESP_ERR_TIMEOUT)
        return;
    if (error != ESP_OK)
    {
        ESP_LOGE(port.name, "RX failed: %s", esp_err_to_name(error));
        return;
    }

    // UART data is a byte stream, may contain NULs, and is not NUL-terminated.
    char text[sizeof(buffer) + 1];
    for (std::size_t i = 0; i < received; ++i)
        text[i] = buffer[i] >= 0x20 && buffer[i] <= 0x7e ? static_cast<char>(buffer[i]) : '.';
    text[received] = '\0';
    ESP_LOGI(port.name, "RX (%u bytes, nonprintable='.'): %s",
             static_cast<unsigned>(received), text);
    ESP_LOG_BUFFER_HEX_LEVEL(port.name, buffer, received, ESP_LOG_INFO);
}
} // namespace

extern "C" void app_main(void)
{
    bsp::SerialConfig config{};
    config.baud_rate = kBaudRate;
    // Defaults: 8 data bits, no parity, 1 stop bit, no hardware flow control.
    // These BSP APIs configure only the serial pins; no whole-board init needed.
    ESP_ERROR_CHECK(bsp::rs485_init(config));
    ESP_ERROR_CHECK(bsp::rs232_init(config));

    const TickType_t interval = pdMS_TO_TICKS(kSendIntervalMs);
    const TickType_t first_send = xTaskGetTickCount() - interval;
    SerialPort ports[]{
        {"RS485", bsp::rs485_read, bsp::rs485_write, first_send},
        {"RS232", bsp::rs232_read, bsp::rs232_write, first_send},
    };
    ESP_LOGI("rs485_rs232", "Both ports: %d baud, 8N1; TX interval=%lu ms (0=disabled)",
             kBaudRate, static_cast<unsigned long>(kSendIntervalMs));

    for (;;)
    {
        // One task owns both ports, serializing all BSP operations per port.
        for (auto &port : ports)
        {
            receive_data(port);
            const TickType_t now = xTaskGetTickCount();
            if (kSendIntervalMs != 0 && static_cast<TickType_t>(now - port.last_send) >= interval)
            {
                send_message(port);
                port.last_send = xTaskGetTickCount();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10) + 1);
    }
}
