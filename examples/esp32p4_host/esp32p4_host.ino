/*
 * ESP32-P4 SPI/UART 主机
 * 与 ESP32-C6 从机通信
 * SPI 引脚连接：
 *   CLK  GPIO18  --> 从机 GPIO19
 *   MOSI GPIO19  --> 从机 GPIO18
 *   MISO GPIO14  --> 从机 GPIO20
 *   CS   GPIO15  --> 从机 GPIO21
 * UART 引脚连接：
 *   TX   GPIO17  --> 从机 RX
 *   RX   GPIO16  --> 从机 TX
 */

#include <Arduino.h>
#include "config.h"

#ifdef ESP32C6_USE_SPI
#include <SPI.h>
#include "esp32c6_slave.h"

#define C6_PIN_SCLK ESP32C6_SD2_CLK
#define C6_PIN_MOSI ESP32C6_SD2_CMD
#define C6_PIN_MISO ESP32C6_SD2_D0
#define C6_PIN_CS ESP32C6_SD2_D1

spi_data_t c6_spi_data;
SPIClass c6_spi(HSPI);
ESP32C6Slave esp32c6_slave(C6_PIN_SCLK, C6_PIN_CS, C6_PIN_MISO, C6_PIN_MOSI, ESP32C6_EN_PIN, c6_spi);
#elif ESP32C6_USE_UART
#include "esp32c6_at.h"

#define C6_PIN_TX ESP32C6_SD2_D3
#define C6_PIN_RX ESP32C6_SD2_D2
HardwareSerial ESP32C6Serial(4);
ESP32C6AT esp32c6_at(ESP32C6Serial);
#endif

void setup()
{
    Serial.begin(115200);
    while (!Serial)
        ;

#ifdef ESP32C6_USE_SPI
    esp32c6_slave.reset();
    delay(500);
    esp32c6_slave.begin(&c6_spi_data);
    Serial.println("ESP32C6 SPI initialized");
#elif ESP32C6_USE_UART
    pinMode(ESP32C6_EN_PIN, OUTPUT);
    digitalWrite(ESP32C6_EN_PIN, LOW);
    delay(20);
    digitalWrite(ESP32C6_EN_PIN, HIGH);
    delay(100);
    ESP32C6Serial.begin(115200, SERIAL_8N1, C6_PIN_RX, C6_PIN_TX);
    Serial.println("ESP32C6 UART initialized");
#endif
}

void loop()
{
#ifdef ESP32C6_USE_SPI
    String ret;
    if (esp32c6_slave.connectWifi(WIFI_SSID, WIFI_PASSWORD, ret))
    {
        Serial.printf("connect wifi: %s\n", ret.c_str());
    }
    delay(2000);

    if (esp32c6_slave.getTime(ret))
    {
        Serial.printf("get time: %s\n", ret.c_str());
    }
    delay(2000);
#elif ESP32C6_USE_UART
    esp32c6_at.setWifiMode(ESP32C6_WIFI_MODE_STATION);
    if (esp32c6_at.connectWifi(WIFI_SSID, WIFI_PASSWORD))
    {
        String ip;
        if (esp32c6_at.getIP(ip))
        {
            Serial.printf("WiFi connected, IP: %s\n", ip.c_str());
        }
    }
    else
    {
        Serial.println("WiFi connection failed");
    }
    delay(2000);

    esp32c6_at.configNTP(NTP_ZONE);
    struct tm timeinfo;
    if (esp32c6_at.getNTPTime(&timeinfo))
    {
        Serial.printf("NTP time: %04d-%02d-%02d %02d:%02d:%02d\n",
                      timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
                      timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
    }
    else
    {
        Serial.println("getNTPTime failed");
    }
    delay(2000);
#endif
}
