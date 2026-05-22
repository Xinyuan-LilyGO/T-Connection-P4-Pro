#include "Arduino.h"
#include "config.h"
#include "ETH.h"
#include "hyn_core.h"
#include <esp_display_panel.hpp>
#include <lvgl.h>
#include <RadioLib.h>
#include "freertos/FreeRTOS.h"
#include "ui.h"
#include <TinyGPSPlus.h>
#include <esp_adc_cal.h>
#include "esp32c6_at.h"

#define C6_TX_PIN ESP32C6_SD2_D3
#define C6_RX_PIN ESP32C6_SD2_D2
HardwareSerial ESP32C6Serial(4);
ESP32C6AT esp32c6_at(ESP32C6Serial);

HardwareSerial GPS_SERIAL(1);
HardwareSerial RS232Serial(2);
HardwareSerial RS485Serial(3);
unsigned long lastReceiveTime = 0;
const int RECEIVE_TIMEOUT = 100;

volatile bool transmittedFlag = true;
volatile bool receivedFlag = true;
SPIClass lora_spi(FSPI);
SX1276 radio = new Module(LORA_SX1276_CS_PIN, LORA_SX1276_INT_PIN, LORA_SX1276_RST_PIN, LORA_SX1276_BUSY_PIN, lora_spi);
using namespace esp_panel::drivers;
BusDSI *bus = new BusDSI(
    LCD_DSI_LANE_NUM, LCD_DSI_LANE_RATE_MBPS,
    LCD_DPI_CLK_MHZ, LCD_COLOR_BITS, LCD_WIDTH, LCD_HEIGHT,
    LCD_DPI_TIMINGS_HPW, LCD_DPI_TIMINGS_HBP, LCD_DPI_TIMINGS_HFP,
    LCD_DPI_TIMINGS_VPW, LCD_DPI_TIMINGS_VBP, LCD_DPI_TIMINGS_VFP,
    LCD_DSI_PHY_LDO_ID);

LCD_ST7796 *lcd = new LCD_ST7796(bus, LCD_WIDTH, LCD_HEIGHT, LCD_COLOR_BITS, LCD_RST_IO);

bool eth_connected = false;
extern Page page_list[PAGE_SIZE];
struct tm timeinfo;
volatile int32_t init_progress = 0; 
volatile int32_t init_error = 0;
/******LVGL*******/
void lvgl_task(void *pvParameters)
{
    while (1)
    {
        lv_task_handler();
        vTaskDelay(5 / portTICK_PERIOD_MS);
    }
}

static uint32_t my_tick(void)
{
    return millis();
}

void display_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    int offsetx1 = area->x1;
    int offsetx2 = area->x2 - area->x1;
    int offsety1 = area->y1;
    int offsety2 = area->y2 - area->y1;

    // pass the draw buffer to the driver
    // Serial.printf("flush %d %d %d %d\n", offsetx1, offsety1, offsetx2, offsety2);
    lcd->drawBitmap(offsetx1, offsety1, offsetx2 + 1, offsety2 + 1, px_map);
    lv_display_flush_ready(disp);
}

void touch_read_cb(lv_indev_t *indev_drv, lv_indev_data_t *data)
{
    static uint16_t home_press_count = 0;
    struct hyn_ts_data touch_data;
    touch_get_data(&touch_data);

    if (touch_data.rp_buf.pos_info[0].event == 0)
    {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }
    else
    {
        data->point.x = touch_data.rp_buf.pos_info[0].pos_x;
        data->point.y = touch_data.rp_buf.pos_info[0].pos_y;
        data->state = LV_INDEV_STATE_PRESSED;
        // Serial.printf("touch %d %d %d\n", data->point.x, data->point.y, data->state);
    }

    if (touch_data.rp_buf.key_id == 0 && touch_data.rp_buf.key_state == 0x01)
    {
        Serial.println("home button pressed");
        home_press_count++;
        if (home_press_count >= 5)
        {
            switch_to_page(&page_list[PAGE_HOME]);
            home_press_count = 0;
        }
    }
}

void lvgl_init(void)
{
    lv_init();
    lv_tick_set_cb(my_tick);

    lv_disp_rotation_t rotation = LV_DISPLAY_ROTATION_0;
    lv_display_t *display = lv_display_create(LCD_WIDTH, LCD_HEIGHT);
    lv_display_set_rotation(display, rotation);

    lv_display_set_user_data(display, lcd);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB888);

    size_t draw_buffer_sz = LCD_WIDTH * LCD_HEIGHT * sizeof(lv_color_t);
    void *buf1 = heap_caps_malloc(draw_buffer_sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT | MALLOC_CAP_DMA);
    assert(buf1);
    void *buf2 = heap_caps_malloc(draw_buffer_sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT | MALLOC_CAP_DMA);
    assert(buf2);

    lv_display_set_buffers(display, buf1, buf2, draw_buffer_sz, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, display_flush_cb);

    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, touch_read_cb);

    xTaskCreate(lvgl_task, "lvgl_task", 1024 * 8, NULL, 5, NULL);
}

void lcd_init(void)
{
    // 初始化背光
    if (LCD_BL_IO >= 0)
    {
        Serial.println("Initializing backlight");
        BacklightPWM_LEDC *backlight = new BacklightPWM_LEDC(LCD_BL_IO, LCD_BL_ON_LEVEL);
        backlight->begin();
        backlight->on();
    }

#if LVGL_PORT_AVOID_TEARING_MODE != 0
    Serial.println("Configuring frame buffers for anti-tearing");
    lcd->configFrameBufferNumber(LVGL_PORT_DISP_BUFFER_NUM);
#endif

    bool state = lcd->begin();
    if (!state)
    {
        Serial.println("LCD init failed");
        init_error |= ERROR_LCD;
        assert(state);
    }
    lcd->setDisplayOnOff(true);

    pinMode(TOUCH_I2C_SDA_PIN, OUTPUT);
    pinMode(TOUCH_I2C_SCL_PIN, OUTPUT);
    state = touch_init(TOUCH_I2C_SDA_PIN, TOUCH_I2C_SCL_PIN, TOUCH_RST_PIN, TOUCH_INT_PIN);
    if (!state)
    {
        Serial.println("Touch init failed");
        init_error |= ERROR_TOUCH;
    }
}

/******LVGL*******/
void esp32c6_slave_init(void)
{
    pinMode(ESP32C6_EN_PIN, OUTPUT);
    digitalWrite(ESP32C6_EN_PIN, LOW);
    delay(20);
    digitalWrite(ESP32C6_EN_PIN, HIGH);
    delay(100);
    Serial.println("ESP32C6 UART initialized");
    ESP32C6Serial.begin(115200, SERIAL_8N1, C6_RX_PIN, C6_TX_PIN);

    if (!esp32c6_at.test())
    {
        init_error |= ERROR_ESP32C6;
        Serial.println("esp32c6 init failed");
    }

    esp32c6_at.setWifiMode(ESP32C6_WIFI_MODE_STATION);
    esp32c6_at.connectWifi(WIFI_SSID, WIFI_PASSWORD);
    esp32c6_at.configNTP(NTP_ZONE);
}

/******ETH*******/
void eth_init(void)
{
    Network.onEvent(eth_onEvent); // Will call onEvent() from another thread.
    bool state = ETH.begin(
        ETH_PHY_IP101,  // PHY 型号 (Arduino-ESP32 从 2.0.14 开始支持 IP101)
        IP101_PHY_ADDR, // PHY 地址 (0x01)，设为 AUTO 让系统自动探测
        IP101_MDC_PIN,
        IP101_MDIO_PIN,
        IP101_PHY_RSTN_PIN,
        EMAC_CLK_EXT_IN);
    if (!state)
    {
        Serial.println("[ETH] begin failed");
        init_error |= ERROR_ETH;
    }
    else
    {
        Serial.println("[ETH] begin success");
    }
}

void eth_onEvent(arduino_event_id_t event)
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

/******LORA SX1276*******/
void lora_sx1276_init(void)
{
    lora_spi.begin(LORA_SX1276_SCLK_PIN, LORA_SX1276_MISO_PIN, LORA_SX1276_MOSI_PIN);
    Serial.println(F("[SX1276] Initializing ... "));
    int state = radio.begin();
    if (state == RADIOLIB_ERR_NONE)
    {
        Serial.println(F("[SX1276] init success!"));
        radio.setFrequency(868.0);
        radio.setBandwidth(125.0);
        radio.setSpreadingFactor(7);
        radio.setCodingRate(5);
        radio.setOutputPower(20);
    }
    else
    {
        Serial.print(F("[SX1276] init failed, code "));
        Serial.println(state);
        init_error |= ERROR_LORA;
    }
}

/******GPS L76K*******/
void gps_l76k_init(void)
{
    Serial.println("Initializing GPS L76K...");

    // 初始化唤醒引脚
    pinMode(GPS_L76K_WUP_PIN, OUTPUT);
    digitalWrite(GPS_L76K_WUP_PIN, HIGH);
    delay(100);
    // 初始化GPS串口
    GPS_SERIAL.begin(GPS_BAUDRATE, SERIAL_8N1, GPS_L76K_RX_PIN, GPS_L76K_TX_PIN);
    Serial.println("GPS initialized");

    // 测试GPS模块是否正常响应数据
    unsigned long gps_start = millis();
    bool gps_data_received = false;
    // 给予GPS模块500ms的启动和响应时间
    while (millis() - gps_start < 500)
    {
        if (GPS_SERIAL.available() > 0)
        {
            gps_data_received = true;
            // 读取并丢弃数据以清空缓冲区，避免影响后续解析
            while (GPS_SERIAL.available() > 0)
            {
                GPS_SERIAL.read();
            }
            break;
        }
        delay(10);
    }

    if (gps_data_received)
    {
        Serial.println("GPS initialized successfully");
    }
    else
    {
        Serial.println("GPS init failed: No data received");
        init_error |= ERROR_GPS;
    }
}

/******RS485_RS232*******/
void rs485_232_init(void)
{
    RS232Serial.begin(115200, SERIAL_8N1, RS232_RX_PIN, RS232_TX_PIN);
    RS485Serial.begin(115200, SERIAL_8N1, RS485_RX_PIN, RS485_TX_PIN);

    while (RS232Serial.available() > 0) // 清空缓存
    {
        RS232Serial.read();
    }
    while (RS485Serial.available() > 0) // 清空缓存
    {
        RS485Serial.read();
    }
}

/******ADC*******/
void adc_init(void)
{
    analogReadResolution(12);       // 12位分辨率
    analogSetAttenuation(ADC_11db); // 设置衰减
}

int Serial_handle_Receive(HardwareSerial &out, uint8_t *Buffer, int &buffer_index)
{
    int received_len = 0;
    // 接收数据到缓冲区
    while (out.available() > 0)
    {
        int byte = out.read();

        if (byte < MAX_LEN && byte > 0)
        {
            Buffer[buffer_index++] = byte;
        }
        lastReceiveTime = millis();
    }

    // 检测接收超时（完整帧接收完成）
    if (buffer_index > 0 && (millis() - lastReceiveTime) > RECEIVE_TIMEOUT)
    {
        Serial.print("receiver data: ");
        Serial.print(buffer_index);
        Serial.println(" Bytes:");

        if (buffer_index > MAX_LEN)
        {
            Serial.println("Buffer overflow!");
            buffer_index = 0;
            return 0;
        }

        Serial.print("Data: ");
        for (int i = 0; i < buffer_index; i++)
        {
            Serial.print(Buffer[i]);
            Serial.print(" ");
        }
        Serial.println("");
        Buffer[buffer_index] = '\0'; // 手动添加字符串结束符
        received_len = buffer_index;
        buffer_index = 0;
    }
    return received_len;
}

void time_task(void *pvParameters)
{
    memset(&timeinfo, 0, sizeof(struct tm));
    while (1)
    {
        timeinfo.tm_sec++;
        if (timeinfo.tm_sec > 59)
        {
            timeinfo.tm_sec = 0;
            timeinfo.tm_min++;
            if (timeinfo.tm_min > 59)
            {
                timeinfo.tm_min = 0;
                timeinfo.tm_hour++;
                if (timeinfo.tm_hour > 23)
                {
                    timeinfo.tm_hour = 0;
                    timeinfo.tm_mday++;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

ICACHE_RAM_ATTR void trans_setFlag(void)
{
    transmittedFlag = true;
}

ICACHE_RAM_ATTR void receiver_setFlag(void)
{
    receivedFlag = true;
}

bool stringToTime(const char *timeString, struct tm *timeinfo)
{
    if (!timeString || !timeinfo)
    {
        return false;
    }

    // 清空timeinfo结构
    memset(timeinfo, 0, sizeof(struct tm));

    // 使用sscanf解析时间字符串
    // 格式: "YYYY-MM-DD HH:MM:SS Weekday"
    int year, month, day, hour, minute, second;
    char weekday[16];

    if (sscanf(timeString, "%d-%d-%d %d:%d:%d %15s",
               &year, &month, &day, &hour, &minute, &second, weekday) != 7)
    {
        return false;
    }

    // 填充timeinfo结构
    timeinfo->tm_year = year - 1900; // tm_year是从1900开始的年数
    timeinfo->tm_mon = month - 1;    // tm_mon的范围是0-11
    timeinfo->tm_mday = day;
    timeinfo->tm_hour = hour;
    timeinfo->tm_min = minute;
    timeinfo->tm_sec = second;
    timeinfo->tm_isdst = -1; // 让系统自动判断夏令时

    // 设置星期几（可选）
    const char *weekdays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    for (int i = 0; i < 7; i++)
    {
        if (strcmp(weekday, weekdays[i]) == 0)
        {
            timeinfo->tm_wday = i;
            break;
        }
    }

    return true;
}

void setup()
{
    Serial.begin(115200);
    lcd_init();
    init_progress |= (ERROR_LCD | ERROR_TOUCH);  
    lvgl_init();
    enter_ui();
    adc_init();
    lora_sx1276_init();
    init_progress |= ERROR_LORA;
    gps_l76k_init();
    init_progress |= ERROR_GPS;
    eth_init();
    init_progress |= ERROR_ETH;
    rs485_232_init();
    esp32c6_slave_init();
    init_progress |= ERROR_ESP32C6;
    xTaskCreate(time_task, "time_task", 1024, NULL, 2, NULL);
}

void loop()
{
    vTaskDelay(pdMS_TO_TICKS(2000)); // 空闲任务
}