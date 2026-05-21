#ifndef ESP32C6_AT_H
#define ESP32C6_AT_H

#include <Arduino.h>
#include <HardwareSerial.h>

typedef enum {
    ESP32C6_WIFI_MODE_STATION = 1,
    ESP32C6_WIFI_MODE_AP      = 2,
    ESP32C6_WIFI_MODE_BOTH    = 3,
} esp32c6_wifi_mode_t;

typedef enum {
    BLE_ROLE_PERIPHERAL = 2,
    BLE_ROLE_CENTRAL    = 1,
} esp32c6_ble_role_t;

class ESP32C6AT {
public:
    ESP32C6AT(HardwareSerial &serial);

    // ========== Base ==========
    bool sendCmd(const char *cmd, String &response, unsigned long timeout_ms = 3000);

    // ========== System ==========
    bool test();                                    // AT
    bool getVersion(String &version);               // AT+GMR
    bool restart();                                 // AT+RST (no response check)
    bool setUartConfig(uint32_t baud, uint8_t stopBits, uint8_t parity);
    bool deepSleep(uint32_t ms);                    // AT+GSLP=<ms>

    // ========== WiFi Station ==========
    bool setWifiMode(esp32c6_wifi_mode_t mode);             // AT+CWMODE=<mode>
    bool connectWifi(const char *ssid, const char *password, unsigned long timeout_ms = 20000);
    bool disconnectWifi();                          // AT+CWQAP
    bool getWifiStatus(String &status);             // AT+CWJAP? → +CWJAP:"SSID",...
    bool isWifiConnected();                         // wrapper: checks +CWJAP? response
    bool getIP(String &ip);                         // AT+CIFSR

    // ========== WiFi AP ==========
    bool startAP(const char *ssid, const char *password, uint8_t channel = 1, uint8_t encrypt = 4);
    bool getAPClientList(String &list);             // AT+CWLIF
    bool stopAP();

    // ========== Bluetooth (BLE) ==========
    bool bleInit(esp32c6_ble_role_t role);                  // AT+BLEINIT=<role>
    bool bleSetName(const char *name);              // AT+BLENAME=<name>
    bool bleSetServiceUUID(const char *uuid);       // AT+BLESERVICE=<uuid>
    bool bleSetCharacteristicUUID(const char *uuid);// AT+BLECHARACTERISTIC=<uuid>
    bool bleStartAdvertising();                     // AT+BLEADVSTART
    bool bleStopAdvertising();                      // AT+BLEADVSTOP
    bool bleGetStatus(String &status);              // AT+BLESTATUS?
    bool bleGetMac(String &mac);                    // AT+BLEADDR?
    bool bleSppInit();                              // AT+BLESPPCFG=1,1

    // ========== NTP ==========
    bool configNTP(int timezone, const char *server = "pool.ntp.org");
    bool getNTPTime(String &time_str);
    bool getNTPTime(struct tm *timeinfo);

    // ========== TCP/IP ==========
    bool tcpConnect(const char *type, const char *host, uint16_t port);  // AT+CIPSTART=<type>,<host>,<port>
    bool tcpSend(const char *data);                 // AT+CIPSEND=<len> then send data
    bool tcpClose();                                // AT+CIPCLOSE
    bool getConnectionStatus(String &status);       // AT+CIPSTATUS

private:
    HardwareSerial &_serial;
};

#endif
