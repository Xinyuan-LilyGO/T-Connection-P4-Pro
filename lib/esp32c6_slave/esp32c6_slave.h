#ifndef ESP32C6_SLAVE_H
#define ESP32C6_SLAVE_H
#include "Arduino.h"
#include "SPI.h"

#define SPI_FREQ 1000000 // 10 MHz
#define SPI_MODE SPI_MODE0
#define BUF_SIZE 1024 // 最大包长（含2字节头）

typedef struct
{
    uint16_t tx_len; // 要发送的总字节数（含头）
    uint16_t rx_len; // 接收到的总字节数（含头，由解析获得）
    uint8_t *tx_buf; // DMA 发送缓冲区
    uint8_t *rx_buf; // DMA 接收缓冲区
} spi_data_t;

enum SlaveCmd
{
    CMD_NOP = 0,
    CMD_RESP_OK,
    CMD_RESP_ERR,
    CMD_SCAN_WIFI,
    CMD_CONNECT_WIFI,
    CMD_DISCONNECT_WIFI,
    CMD_GET_TIME,
};

class ESP32C6Slave
{
public:
    // 构造函数，只保存引脚信息
    ESP32C6Slave(uint8_t scl_pin, uint8_t cs_pin, uint8_t miso_pin, uint8_t mosi_pin, uint8_t rst_pin, SPIClass& spi);

    // 初始化 SPI 和 DMA 缓冲区
    uint8_t begin(spi_data_t *spi_data);

    // 复位从机（拉低 RST 引脚）
    void reset();

    // 发送命令（带数据）
    void sendCommand(SlaveCmd cmd, const uint8_t *data = nullptr, uint16_t len = 0);

    // 等待并获取有效响应（循环发送 CMD_NOP 直到收到非空响应或超时）
    // 返回响应数据长度，0 表示超时或无效
    uint16_t waitForResponse(SlaveCmd cmd,uint32_t timeout_ms = 5000, uint32_t interval_ms = 100);

    // 解析响应中的状态和字符串
    // 返回状态码（0=成功，其他=错误），并将消息字符串复制到 out 缓冲区
    uint8_t parseResponse(char *out, size_t out_max);

    // ==================== 高级功能封装 ====================

    // WiFi 扫描：返回扫描结果字符串，空串表示失败
    bool scanWifi(String &out);
    bool connectWifi(const String &ssid, const String &password, String &out);
    bool getTime(String &out);
    bool disconnectWifi(String &out);

    // 获取最后接收的原始响应数据（用于调试）
    uint8_t *getLastResponse() { return _spi_data->rx_buf; }
    uint16_t getLastResponseLen() { return _spi_data->rx_len; }

private:
    uint8_t _scl_pin, _cs_pin, _miso_pin, _mosi_pin, _rst_pin;
    spi_data_t *_spi_data; // 指向外部传入的结构体
    SPIClass* _spi; // 添加SPI总线实例指针
    // 构建数据包：将数据加上长度头，存入 tx_buf，并设置 tx_len
    void preparePacket(uint8_t *buf, const uint8_t *data, uint16_t dataLen, uint16_t *pktLen);

    // 执行一次 SPI 传输（发送 tx_buf 中 tx_len 字节，接收数据存入 rx_buf）
    void sendData();
};

#endif // ESP32C6_SLAVE_H