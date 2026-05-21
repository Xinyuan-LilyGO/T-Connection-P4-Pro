#include "Arduino.h"
#include "config.h"

HardwareSerial RS485Serial(2); // 使用 UART1

uint8_t RS485_Buffer[MAX_LEN];
int RS485_bufferIndex = 0;
unsigned long lastReceiveTime = 0;
const int RECEIVE_TIMEOUT = 50; // 接收超时50ms
// 新增接收处理函数
void RS485_handle_Receive();
void RS485_sendData(const uint8_t *data, int length);

uint8_t data[8] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};

void setup()
{
    // 电脑调试串口
    Serial.begin(115200);

    // 初始化 RS485 串口
    RS485Serial.begin(115200, SERIAL_8N1, RS485_RX_PIN, RS485_TX_PIN);

    delay(1000);

    while (RS485Serial.available() > 0) // 清空缓存
    {
        RS485Serial.read();
    }

    Serial.println("RS485 init success");
}

void loop()
{
    static size_t lasttime = 0;
    if (millis() - lasttime > 2000)
    {
        RS485_sendData(data, 8);
        lasttime = millis();
    }
    RS485_handle_Receive();
}

void RS485_sendData(const uint8_t *data, int length)
{
    RS485Serial.write(data, length);
    RS485Serial.flush();
    Serial.println("RS485 send data");
}

void RS485_handle_Receive()
{
    // 接收数据到缓冲区
    while (RS485Serial.available() > 0)
    {
        uint8_t byte = RS485Serial.read();

        if (RS485_bufferIndex < MAX_LEN)
        {
            RS485_Buffer[RS485_bufferIndex++] = byte;
        }
        lastReceiveTime = millis();
    }

    // 检测接收超时（完整帧接收完成）
    if (RS485_bufferIndex > 0 && (millis() - lastReceiveTime) > RECEIVE_TIMEOUT)
    {
        // 打印完整帧信息
        Serial.print("RS485 receiver data: ");
        Serial.print(RS485_bufferIndex);
        Serial.println(" Bytes:");

        Serial.print("RS485 Data: ");
        for (int i = 0; i < RS485_bufferIndex; i++)
        {
            Serial.print(RS485_Buffer[i]);
            Serial.print(" ");
        }
        Serial.println("\n------------------------");
        // 重置缓冲区
        RS485_bufferIndex = 0;
    }
}
