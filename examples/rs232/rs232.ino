#include "Arduino.h"
#include "config.h"

HardwareSerial RS232Serial(2);

const int MAX_LEN = 256;
uint8_t RS232_Buffer[MAX_LEN];
int RS232_bufferIndex = 0;
unsigned long lastReceiveTime = 0;
const int RECEIVE_TIMEOUT = 100; // 接收超时50ms
// 新增接收处理函数
void RS232_handle_Receive();
void RS232_sendData(const uint8_t *data, int length);

// RS232 不连接也会自发自收，目前不知道问题是什么

uint8_t data[8] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};

void setup()
{
    // 电脑调试串口
    Serial.begin(115200);

    // 初始化 RS232 串口
    RS232Serial.begin(115200, SERIAL_8N1, RS232_RX_PIN, RS232_TX_PIN);

    delay(1000);

    while (RS232Serial.available() > 0) // 清空缓存
    {
        RS232Serial.read();
    }
    Serial.println("RS232 init success");
}

static uint16_t temp = 0x67;
void loop()
{
    static size_t lasttime = 0;
    if (millis() - lasttime > 2000)
    {
        RS232_sendData(data, 8);
        // Serial.printf("RS232 send data : %d\n", temp);
        // RS232Serial.write(temp);
        lasttime = millis();
    }
    RS232_handle_Receive();
}

void RS232_sendData(const uint8_t *data, int length)
{
    RS232Serial.write(data, length);
    RS232Serial.flush();
    Serial.println("RS232 send data");
}

void RS232_handle_Receive()
{
    // 接收数据到缓冲区
    while (RS232Serial.available() > 0)
    {
        Serial.println("RS232 available");
        uint8_t byte = RS232Serial.read();

        if (RS232_bufferIndex < MAX_LEN)
        {
            RS232_Buffer[RS232_bufferIndex++] = byte;
        }
        lastReceiveTime = millis();
    }

    // 检测接收超时（完整帧接收完成）
    if (RS232_bufferIndex > 0 && (millis() - lastReceiveTime) > RECEIVE_TIMEOUT)
    {
        // 打印完整帧信息
        Serial.print("RS232 receiver data: ");
        Serial.print(RS232_bufferIndex);
        Serial.println(" Bytes:");

        Serial.print("RS232 Data: ");
        for (int i = 0; i < RS232_bufferIndex; i++)
        {
            Serial.print(RS232_Buffer[i]);
            Serial.print(" ");
        }
        Serial.println("\n------------------------");
        // 重置缓冲区
        RS232_bufferIndex = 0;
    }
}
