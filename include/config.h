#define WIFI_SSID "xinyuandianzi"
#define WIFI_PASSWORD "AA15994823428"
#define NTP_ZONE 8
#define MAX_LEN 256

#define LCD_NAME ST7796
#define LCD_WIDTH (222)
#define LCD_HEIGHT (480)
#define LCD_COLOR_BITS (ESP_PANEL_LCD_COLOR_BITS_RGB888)
#define LCD_DSI_PHY_LDO_ID (3)
#define LCD_DSI_LANE_NUM (1)
#define LCD_DSI_LANE_RATE_MBPS (480)
#define LCD_DPI_CLK_MHZ (10)
#define LCD_DPI_TIMINGS_HPW (40)
#define LCD_DPI_TIMINGS_HBP (50)
#define LCD_DPI_TIMINGS_HFP (38)
#define LCD_DPI_TIMINGS_VPW (4)
#define LCD_DPI_TIMINGS_VBP (4)
#define LCD_DPI_TIMINGS_VFP (8)

// 硬件引脚配置
#define LCD_RST_IO (-1)
#define LCD_BL_IO (32)
#define LCD_BL_ON_LEVEL (1)
#define LCD_BL_OFF_LEVEL (!LCD_BL_ON_LEVEL)

#define TOUCH_I2C_SDA_PIN (13)
#define TOUCH_I2C_SCL_PIN (12)
#define TOUCH_RST_PIN (26)
#define TOUCH_INT_PIN (20)

#define LORA_SX1276_BUSY_PIN             (2)
#define LORA_SX1276_INT_PIN              (3)
#define LORA_SX1276_MISO_PIN             (4)
#define LORA_SX1276_MOSI_PIN             (5)
#define LORA_SX1276_SCLK_PIN             (6)
#define LORA_SX1276_CS_PIN               (7)
#define LORA_SX1276_RST_PIN              (8)

// GPS串口定义
#define GPS_BAUDRATE 9600
#define GPS_L76K_WUP_PIN (9)
#define GPS_L76K_RX_PIN (10)
#define GPS_L76K_TX_PIN (11)

#define RS485_RX_PIN 47  
#define RS485_TX_PIN 46  
#define RS232_RX_PIN 45 
#define RS232_TX_PIN 48  

#define ESP32P4_BOOT_PIN 35
#define RELAY_PIN 36
#define ADC_1_PIN 22
#define ADC_2_PIN 23
#define ADC_3_PIN 54    //mA = V / 160
#define ADC_4_PIN 53    //mA = V / 160
#define I_OUT_PIN 21    //mA = V / 160

#define IP101_PHY_ADDR  1
#define IP101_MDC_PIN 31
#define IP101_MDIO_PIN 52
#define IP101_PHY_RSTN_PIN 51
#define IP101_RMII_CLK_PIN 50
#define IP101_RMII_TXEN_PIN 49
#define IP101_RMII_TXD0_PIN 34
#define IP101_RMII_TXD1_PIN 35
#define IP101_RMII_RXD0_PIN 29
#define IP101_RMII_RXD1_PIN 30
#define IP101_RMII_RXDV_PIN 28

#define GPIO_OUT1_PIN 27
#define GPIO_OUT2_PIN 39
#define GPIO_OUT3_PIN 40
#define GPIO_OUT4_PIN 41
#define GPIO_OUT5_PIN 42
#define GPIO_OUT6_PIN 43
#define GPIO_OUT7_PIN 33
#define GPIO_OUT8_PIN 44

/*
Pin   ESP32P4 ------> ESP32C6
CLK   GPIO18  ------> GPIO19
MOSI  GPIO19  ------> GPIO18
MISO  GPIO14  ------> GPIO20
CS    GPIO15  ------> GPIO21
*/
#define ESP32C6_WAKEUP_PIN 25
#define ESP32C6_EN_PIN 24
#define ESP32C6_SD2_CMD 19
#define ESP32C6_SD2_CLK 18
#define ESP32C6_SD2_D0 14
#define ESP32C6_SD2_D1 15
#define ESP32C6_SD2_D2 16
#define ESP32C6_SD2_D3 17


