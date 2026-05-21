#include "esp32c6_slave.h"

ESP32C6Slave::ESP32C6Slave(uint8_t scl_pin, uint8_t cs_pin, uint8_t miso_pin, uint8_t mosi_pin, uint8_t rst_pin, SPIClass &spi)
{
    _scl_pin = scl_pin;
    _cs_pin = cs_pin;
    _miso_pin = miso_pin;
    _mosi_pin = mosi_pin;
    _rst_pin = rst_pin;
    _spi = &spi;
    Serial.printf("[Host] ESP32-P4 SPI_C6 host initializing with pins: SCK=%d, CS=%d, MISO=%d, MOSI=%d, RST=%d\n",
                  _scl_pin, _cs_pin, _miso_pin, _mosi_pin, _rst_pin);
}

uint8_t ESP32C6Slave::begin(spi_data_t *spi_data)
{
    _spi->begin(_scl_pin, _miso_pin, _mosi_pin, _cs_pin);
    pinMode(_cs_pin, OUTPUT);
    digitalWrite(_cs_pin, HIGH);

    // 分配 DMA 内存
    spi_data->tx_buf = (uint8_t *)heap_caps_malloc(BUF_SIZE, MALLOC_CAP_DMA);
    spi_data->rx_buf = (uint8_t *)heap_caps_malloc(BUF_SIZE, MALLOC_CAP_DMA);
    if (!spi_data->tx_buf || !spi_data->rx_buf)
    {
        Serial.println("[Host] DMA malloc failed!");
        return 0;
    }
    memset(spi_data->tx_buf, 0, BUF_SIZE);
    memset(spi_data->rx_buf, 0, BUF_SIZE);
    spi_data->tx_len = 0;
    spi_data->rx_len = 0;
    _spi_data = spi_data;
    Serial.println("[Host] ESP32-P4 _spi host ready");
    return 1;
}

void ESP32C6Slave::reset()
{
    pinMode(_rst_pin, OUTPUT);
    digitalWrite(_rst_pin, LOW);
    delay(200);
    digitalWrite(_rst_pin, HIGH);
    Serial.println("[Host] Slave reset");
}

void ESP32C6Slave::preparePacket(uint8_t *buf, const uint8_t *data, uint16_t dataLen, uint16_t *pktLen)
{
    if (dataLen > BUF_SIZE - 2)
        dataLen = BUF_SIZE - 2;
    buf[0] = dataLen & 0xFF;
    buf[1] = (dataLen >> 8) & 0xFF;
    memcpy(buf + 2, data, dataLen);
    *pktLen = dataLen + 2;
}

void ESP32C6Slave::sendData()
{
    _spi->beginTransaction(SPISettings(SPI_FREQ, MSBFIRST, SPI_MODE));
    digitalWrite(_cs_pin, LOW);
    // 固定传输 BUF_SIZE 字节
    for (uint16_t i = 0; i < BUF_SIZE; i++)
    {
        _spi_data->rx_buf[i] = _spi->transfer(_spi_data->tx_buf[i]);
    }
    digitalWrite(_cs_pin, HIGH);
    _spi->endTransaction();

    // 解析接收到的数据长度（前2字节）
    uint16_t respDataLen = (_spi_data->rx_buf[1] << 8) | _spi_data->rx_buf[0];
    if (respDataLen == 0 || respDataLen > BUF_SIZE - 2)
    {
        _spi_data->rx_len = 0;
    }
    else
    {
        _spi_data->rx_len = respDataLen + 2;
        if (_spi_data->rx_len > BUF_SIZE)
            _spi_data->rx_len = BUF_SIZE;
    }
    // Serial.printf("[Host] TX %d bytes, RX %d bytes (dataLen=%d)\n",
    //               BUF_SIZE, _spi_data->rx_len, respDataLen);
}

void ESP32C6Slave::sendCommand(SlaveCmd cmd, const uint8_t *data, uint16_t len)
{
    if (len > BUF_SIZE - 3)
    {
        len = BUF_SIZE - 3;
        Serial.println("[Host] Warning: data truncated");
    }
    if (len > 0 && data == nullptr)
    {
        Serial.println("[Host] Error: data is NULL but len>0");
        return;
    }

    uint8_t innerBuf[256];
    innerBuf[0] = (uint8_t)cmd;
    if (len > 0)
    {
        memcpy(innerBuf + 1, data, len);
    }

    uint16_t pktLen;
    preparePacket(_spi_data->tx_buf, innerBuf, len + 1, &pktLen);

    // 清空 tx_buf 剩余部分
    if (pktLen < BUF_SIZE)
    {
        memset(_spi_data->tx_buf + pktLen, 0, BUF_SIZE - pktLen);
    }

    sendData();
    // Serial.printf("[Host] Command 0x%02X sent, len=%d\n", cmd, len);
}

uint16_t ESP32C6Slave::waitForResponse(SlaveCmd cmd, uint32_t timeout_ms, uint32_t interval_ms)
{
    unsigned long start = millis();
    while (millis() - start < timeout_ms)
    {
        sendCommand(cmd);
        if (_spi_data->rx_len > 0)
        {
            // 检查是否真的有数据（长度头非零）
            uint16_t dataLen = (_spi_data->rx_buf[1] << 8) | _spi_data->rx_buf[0];
            if (dataLen > 0)
            {
                return _spi_data->rx_len;
            }
        }
        delay(interval_ms);
    }
    Serial.println("[Host] waitForResponse timeout");
    return 0;
}

uint8_t ESP32C6Slave::parseResponse(char *out, size_t out_max)
{
    if (_spi_data->rx_len < 3)
    { // 至少长度头(2) + 状态(1)
        if (out_max > 0)
            out[0] = '\0';
        return 0xFF; // 错误
    }
    uint16_t dataLen = (_spi_data->rx_buf[1] << 8) | _spi_data->rx_buf[0];
    if (dataLen < 1)
    { // 至少包含状态字节
        if (out_max > 0)
            out[0] = '\0';
        return 0xFF;
    }
    uint8_t cmd = _spi_data->rx_buf[2];
    uint16_t msgLen = dataLen - 1; // 减去状态字节
    uint16_t copyLen = (msgLen < out_max - 1) ? msgLen : (out_max - 1);
    memcpy(out, _spi_data->rx_buf + 3, copyLen);
    out[copyLen] = '\0';
    return cmd;
}

// ==================== 高级功能实现 ====================
bool ESP32C6Slave::scanWifi(String &out)
{
    uint32_t timeout_ms = 8000;
    // 发送扫描命令
    sendCommand(CMD_SCAN_WIFI);

    // 等待从机处理并获取响应
    uint16_t respLen = waitForResponse(CMD_NOP, timeout_ms, 200);
    if (respLen == 0)
    {
        out = String("Timeout or no response");
        return false;
    }

    // 解析响应
    char result[1024];
    uint8_t cmd = parseResponse(result, sizeof(result));
    if (cmd == CMD_RESP_ERR)
    {
        return false;
    }

    out = String(result);
    return true;
}

bool ESP32C6Slave::connectWifi(const String &ssid, const String &password, String &out)
{
    uint32_t timeout_ms = 8000;
    // 构建数据：SSID + '\0' + Password + '\0'
    uint8_t data[256];
    int ssid_len = ssid.length();
    int pwd_len = password.length();
    if (ssid_len + pwd_len + 2 > sizeof(data))
    {
        out = String("SSID/password too long");
        return false;
    }
    memcpy(data, ssid.c_str(), ssid_len);
    data[ssid_len] = '\0';
    memcpy(data + ssid_len + 1, password.c_str(), pwd_len);
    data[ssid_len + 1 + pwd_len] = '\0';

    // 发送连接命令
    sendCommand(CMD_CONNECT_WIFI, data, ssid_len + pwd_len + 2);

    uint16_t respLen = waitForResponse(CMD_NOP, timeout_ms, 100);
    if (respLen == 0)
    {
        out = String("Timeout");
        return false;
    }
    // 解析响应
    char result[1024];
    uint8_t cmd = parseResponse(result, sizeof(result));
    if (cmd == CMD_RESP_ERR)
    {
        return false;
    }

    out = String(result);
    return true;
}

bool ESP32C6Slave::getTime(String &out)
{
    uint32_t timeout_ms = 10000;
    // 发送扫描命令
    sendCommand(CMD_GET_TIME);

    // 等待从机处理并获取响应
    uint16_t respLen = waitForResponse(CMD_NOP, timeout_ms, 200);
    if (respLen == 0)
    {
        out = String("Timeout or no response");
        return true;
    }

    // 解析响应
    char result[1024];
    uint8_t cmd = parseResponse(result, sizeof(result));
    if (cmd == CMD_RESP_ERR)
    {
        return false;
    }

    out = String(result);
    return true;
}

bool ESP32C6Slave::disconnectWifi(String &out)
{
    uint32_t timeout_ms = 8000;
    // 发送扫描命令
    sendCommand(CMD_DISCONNECT_WIFI);

    // 等待从机处理并获取响应
    uint16_t respLen = waitForResponse(CMD_NOP, timeout_ms, 200);
    if (respLen == 0)
    {
        out = String("Timeout or no response");
        return false;
    }

    // 解析响应
    char result[1024];
    uint8_t cmd = parseResponse(result, sizeof(result));
    if (cmd == CMD_RESP_ERR)
    {
        return false;
    }

    out = String(result);
    return true;
}
