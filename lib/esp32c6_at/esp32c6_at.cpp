#include "esp32c6_at.h"

ESP32C6AT::ESP32C6AT(HardwareSerial &serial) : _serial(serial) {}

// ==================== Base ====================

bool ESP32C6AT::sendCmd(const char *cmd, String &response, unsigned long timeout_ms)
{
    _serial.flush();
    while (_serial.available() > 0)
        _serial.read();

    _serial.print(cmd);
    _serial.print("\r\n");

    unsigned long start = millis();
    response = "";
    while (millis() - start < timeout_ms)
    {
        while (_serial.available() > 0)
        {
            char c = _serial.read();
            response += c;
        }
        if (response.indexOf("\r\nOK") >= 0 || response.indexOf("\r\nERROR") >= 0 || response.indexOf("\r\nFAIL") >= 0)
            break;
        delay(10);
    }
    Serial.printf("AT response: %s\n", response.c_str());
    return response.indexOf("\r\nOK") >= 0;
}

// ==================== System ====================

bool ESP32C6AT::test()
{
    String resp;
    for (int i = 0; i < 3; i++) {
        if (sendCmd("AT", resp, 2000))
            return true;
        delay(200);
    }
    return false;
}

bool ESP32C6AT::getVersion(String &version)
{
    String resp;
    if (!sendCmd("AT+GMR", resp, 2000))
        return false;
    version = resp;
    return true;
}

bool ESP32C6AT::restart()
{
    _serial.print("AT+RST\r\n");
    delay(500);
    return true;
}

bool ESP32C6AT::setUartConfig(uint32_t baud, uint8_t stopBits, uint8_t parity)
{
    String resp;
    char cmd[64];
    // AT+UART_DEF=<baud>,<data bits>,<stop bits>,<parity>,<flow control>
    snprintf(cmd, sizeof(cmd), "AT+UART_DEF=%lu,8,%d,%d,0", baud, stopBits, parity);
    return sendCmd(cmd, resp, 2000);
}

bool ESP32C6AT::deepSleep(uint32_t ms)
{
    String resp;
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "AT+GSLP=%lu", ms);
    return sendCmd(cmd, resp, 2000);
}

// ==================== WiFi Station ====================

bool ESP32C6AT::setWifiMode(esp32c6_wifi_mode_t mode)
{
    String resp;
    char cmd[24];
    snprintf(cmd, sizeof(cmd), "AT+CWMODE=%d", (int)mode);
    return sendCmd(cmd, resp, 2000);
}

bool ESP32C6AT::connectWifi(const char *ssid, const char *password, unsigned long timeout_ms)
{
    String resp;
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "AT+CWJAP=\"%s\",\"%s\"", ssid, password);
    return sendCmd(cmd, resp, timeout_ms);
}

bool ESP32C6AT::disconnectWifi()
{
    String resp;
    return sendCmd("AT+CWQAP", resp, 3000);
}

bool ESP32C6AT::getWifiStatus(String &status)
{
    String resp;
    if (!sendCmd("AT+CWJAP?", resp, 2000))
        return false;
    status = resp;
    return true;
}

bool ESP32C6AT::isWifiConnected()
{
    String resp;
    if (!sendCmd("AT+CWJAP?", resp, 2000))
        return false;
    return resp.indexOf("+CWJAP:\"") >= 0;
}

bool ESP32C6AT::getIP(String &ip)
{
    String resp;
    if (!sendCmd("AT+CIFSR", resp, 2000))
        return false;

    // +CIFSR:STAIP,"192.168.1.100"
    int start = resp.indexOf('"');
    int end = resp.indexOf('"', start + 1);
    if (start >= 0 && end > start)
    {
        ip = resp.substring(start + 1, end);
        return true;
    }
    ip = resp;
    return true;
}

// ==================== WiFi AP ====================

bool ESP32C6AT::startAP(const char *ssid, const char *password, uint8_t channel, uint8_t encrypt)
{
    String resp;
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "AT+CWSAP=\"%s\",\"%s\",%d,%d", ssid, password, channel, encrypt);
    return sendCmd(cmd, resp, 5000);
}

bool ESP32C6AT::getAPClientList(String &list)
{
    String resp;
    if (!sendCmd("AT+CWLIF", resp, 2000))
        return false;
    list = resp;
    return true;
}

bool ESP32C6AT::stopAP()
{
    // Set to station-only mode to stop AP
    return setWifiMode(ESP32C6_WIFI_MODE_STATION);
}

// ==================== NTP ====================

bool ESP32C6AT::configNTP(int timezone, const char *server)
{
    String resp;
    char cmd[96];
    snprintf(cmd, sizeof(cmd), "AT+CIPSNTPCFG=1,%d,\"%s\"", timezone, server);
    return sendCmd(cmd, resp, 5000);
}

bool ESP32C6AT::getNTPTime(String &time_str)
{
    String resp;
    if (!sendCmd("AT+CIPSNTPTIME?", resp, 5000))
        return false;

    int pos = resp.indexOf("+CIPSNTPTIME:");
    if (pos < 0)
        return false;

    time_str = resp.substring(pos + 12);
    time_str.trim();
    return time_str.length() > 0;
}

bool ESP32C6AT::getNTPTime(struct tm *timeinfo)
{
    String time_str;
    if (!getNTPTime(time_str))
        return false;

    Serial.printf("NTP time: %s\n", time_str.c_str());

    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;

    // Try ISO format: 2024-01-15T10:30:00+08
    if (sscanf(time_str.c_str(), "%d-%d-%dT%d:%d:%d",
               &year, &month, &day, &hour, &minute, &second) >= 6)
    {
        timeinfo->tm_year = year - 1900;
        timeinfo->tm_mon = month - 1;
        timeinfo->tm_mday = day;
        timeinfo->tm_hour = hour;
        timeinfo->tm_min = minute;
        timeinfo->tm_sec = second;
        timeinfo->tm_isdst = -1;
        return true;
    }

    // Try ctime format: Thu Jan 15 10:30:00 2024
    char month_str[4] = {0};
    if (sscanf(time_str.c_str(), "%*s %3s %d %d:%d:%d %d",
               month_str, &day, &hour, &minute, &second, &year) >= 6)
    {
        const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        for (int i = 0; i < 12; i++)
        {
            if (strcmp(month_str, months[i]) == 0)
            {
                month = i + 1;
                break;
            }
        }
        timeinfo->tm_year = year - 1900;
        timeinfo->tm_mon = month - 1;
        timeinfo->tm_mday = day;
        timeinfo->tm_hour = hour;
        timeinfo->tm_min = minute;
        timeinfo->tm_sec = second;
        timeinfo->tm_isdst = -1;
        return true;
    }

    return false;
}

// ==================== Bluetooth (BLE) ====================

bool ESP32C6AT::bleInit(esp32c6_ble_role_t role)
{
    String resp;
    char cmd[24];
    snprintf(cmd, sizeof(cmd), "AT+BLEINIT=%d", (int)role);
    return sendCmd(cmd, resp, 5000);
}

bool ESP32C6AT::bleSetName(const char *name)
{
    String resp;
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "AT+BLENAME=\"%s\"", name);
    return sendCmd(cmd, resp, 2000);
}

bool ESP32C6AT::bleSetServiceUUID(const char *uuid)
{
    String resp;
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "AT+BLESERVICE=\"%s\"", uuid);
    return sendCmd(cmd, resp, 2000);
}

bool ESP32C6AT::bleSetCharacteristicUUID(const char *uuid)
{
    String resp;
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "AT+BLECHARACTERISTIC=\"%s\"", uuid);
    return sendCmd(cmd, resp, 2000);
}

bool ESP32C6AT::bleStartAdvertising()
{
    String resp;
    return sendCmd("AT+BLEADVSTART", resp, 5000);
}

bool ESP32C6AT::bleStopAdvertising()
{
    String resp;
    return sendCmd("AT+BLEADVSTOP", resp, 2000);
}

bool ESP32C6AT::bleGetStatus(String &status)
{
    String resp;
    if (!sendCmd("AT+BLESTATUS?", resp, 2000))
        return false;
    status = resp;
    return true;
}

bool ESP32C6AT::bleGetMac(String &mac)
{
    String resp;
    if (!sendCmd("AT+BLEADDR?", resp, 2000))
        return false;

    // +BLEADDR:"xx:xx:xx:xx:xx:xx"
    int start = resp.indexOf('"');
    int end = resp.indexOf('"', start + 1);
    if (start >= 0 && end > start)
    {
        mac = resp.substring(start + 1, end);
        return true;
    }
    mac = resp;
    return true;
}

bool ESP32C6AT::bleSppInit()
{
    String resp;
    return sendCmd("AT+BLESPPCFG=1,1", resp, 3000);
}

// ==================== TCP/IP ====================

bool ESP32C6AT::tcpConnect(const char *type, const char *host, uint16_t port)
{
    String resp;
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "AT+CIPSTART=\"%s\",\"%s\",%u", type, host, port);
    return sendCmd(cmd, resp, 10000);
}

bool ESP32C6AT::tcpSend(const char *data)
{
    String resp;
    char cmd[32];
    size_t len = strlen(data);
    snprintf(cmd, sizeof(cmd), "AT+CIPSEND=%u", len);
    if (!sendCmd(cmd, resp, 3000))
        return false;

    // After AT+CIPSEND=len, module responds with ">" then we send raw data
    if (resp.indexOf('>') < 0)
        return false;

    _serial.print(data);
    delay(100);

    // Read final response
    unsigned long start = millis();
    resp = "";
    while (millis() - start < 3000)
    {
        while (_serial.available() > 0)
        {
            char c = _serial.read();
            resp += c;
        }
        if (resp.indexOf("SEND OK") >= 0 || resp.indexOf("ERROR") >= 0)
            break;
        delay(10);
    }
    return resp.indexOf("SEND OK") >= 0;
}

bool ESP32C6AT::tcpClose()
{
    String resp;
    return sendCmd("AT+CIPCLOSE", resp, 3000);
}

bool ESP32C6AT::getConnectionStatus(String &status)
{
    String resp;
    if (!sendCmd("AT+CIPSTATUS", resp, 2000))
        return false;
    status = resp;
    return true;
}
