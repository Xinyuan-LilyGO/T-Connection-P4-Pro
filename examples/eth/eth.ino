#include "Arduino.h"
#include "ETH.h"
#include "config.h"

// 事件回调函数声明
void onEvent(arduino_event_id_t event);
static bool eth_connected = false;

// WARNING: onEvent is called from a separate FreeRTOS task (thread)!
void onEvent(arduino_event_id_t event)
{
    switch (event)
    {
    case ARDUINO_EVENT_ETH_START:
        Serial.println("ETH Started");
        // The hostname must be set after the interface is started, but needs
        // to be set before DHCP, so set it from the event handler thread.
        ETH.setHostname("esp32-ethernet");
        break;
    case ARDUINO_EVENT_ETH_CONNECTED:
        Serial.println("ETH Connected");
        break;
    case ARDUINO_EVENT_ETH_GOT_IP:
        Serial.println("ETH Got IP");
        Serial.println(ETH);
        eth_connected = true;
        break;
    case ARDUINO_EVENT_ETH_LOST_IP:
        Serial.println("ETH Lost IP");
        eth_connected = false;
        break;
    case ARDUINO_EVENT_ETH_DISCONNECTED:
        Serial.println("ETH Disconnected");
        eth_connected = false;
        break;
    case ARDUINO_EVENT_ETH_STOP:
        Serial.println("ETH Stopped");
        eth_connected = false;
        break;
    default:
        break;
    }
}

void testClient(const char *host, uint16_t port)
{
    Serial.print("\nconnecting to ");
    Serial.println(host);

    NetworkClient client;
    if (!client.connect(host, port))
    {
        Serial.println("connection failed");
        return;
    }
    client.printf("GET / HTTP/1.1\r\nHost: %s\r\n\r\n", host);
    while (client.connected() && !client.available())
        ;
    while (client.available())
    {
        Serial.write(client.read());
    }

    Serial.println("closing connection\n");
    client.stop();
}

void setup()
{
    Serial.begin(115200);
    while (!Serial && millis() < 5000)
        ; // 等待串口初始化
    Serial.println("ESP32-P4 IP101G Ethernet Test");

    // 1. 注册网络事件处理器（用于监听连接状态）
    Network.onEvent(onEvent); // Will call onEvent() from another thread.
    // 2. 配置以太网参数
    //    注意：对于ESP32-P4，RMII引脚是可配置的，ETH库会自动使用你定义的引脚宏
    ETH.begin(
        ETH_PHY_IP101,     // PHY 型号 (Arduino-ESP32 从 2.0.14 开始支持 IP101)
        IP101_PHY_ADDR, // PHY 地址 (0x01)，设为 AUTO 让系统自动探测
        IP101_MDC_PIN,
        IP101_MDIO_PIN,
        IP101_PHY_RSTN_PIN,
        EMAC_CLK_EXT_IN);
}

void loop()
{
    if (eth_connected)
    {
        Serial.println("ETH Connected");
        testClient("google.com", 80);
    }
    delay(1000);
}