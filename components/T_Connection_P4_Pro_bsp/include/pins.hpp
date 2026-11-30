#pragma once

// LCD backlight and reset.
#define LCD_RST_IO (-1)
#define LCD_BL_IO (32)
#define LCD_BL_ON_LEVEL (1)
#define LCD_BL_OFF_LEVEL (!LCD_BL_ON_LEVEL)

// Touch controller.
#define TOUCH_I2C_SDA_PIN (27)
#define TOUCH_I2C_SCL_PIN (12)
#define TOUCH_RST_PIN (26)
#define TOUCH_INT_PIN (39)

// LoRa SX1262.
#define LORA_SX1262_BUSY_PIN (2)
#define LORA_SX1262_INT_PIN (3)
#define LORA_SX1262_MISO_PIN (4)
#define LORA_SX1262_MOSI_PIN (5)
#define LORA_SX1262_SCLK_PIN (6)
#define LORA_SX1262_CS_PIN (7)
#define LORA_SX1262_RST_PIN (8)

// LoRa SX1276.
#define LORA_SX1276_BUSY_PIN (2)
#define LORA_SX1276_DIO2_PIN (3)
#define LORA_SX1276_MISO_PIN (4)
#define LORA_SX1276_MOSI_PIN (5)
#define LORA_SX1276_SCLK_PIN (6)
#define LORA_SX1276_CS_PIN (7)
#define LORA_SX1276_RST_PIN (8)

// GPS L76K UART.
#define GPS_BAUDRATE 9600
#define GPS_L76K_WUP_PIN (9)
#define GPS_L76K_RX_PIN (10)
#define GPS_L76K_TX_PIN (11)

// RS485 and RS232 UARTs.
#define RS485_RX_PIN 47
#define RS485_TX_PIN 46
#define RS232_RX_PIN 45
#define RS232_TX_PIN 48

// Boot button, relay, analog inputs, and LM331 frequency-to-voltage output.
// GPIO35 is also assigned to IP101_RMII_TXD1_PIN in the board configuration.
#define ESP32P4_BOOT_PIN 35
#define RELAY_PIN 36
#define ADC_1_PIN 54
#define ADC_2_PIN 53
#define ADC_3_PIN 20 
// GPIO13 has no ADC on ESP32-P4. Confirm board wiring before changing this;
// the BSP voltage API reports input4 as ESP_ERR_NOT_SUPPORTED with this map.
#define ADC_5_PIN 22 //VIN_MAX=20MA*160R=3.2V
#define ADC_6_PIN 23 //VIN_MAX=20MA*160R=3.2V
#define FIN_VO_PIN 21 // LM331 FIN_VO, ESP32-P4 ADC1 channel 5

// IP101 Ethernet PHY.
#define IP101_PHY_ADDR 1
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

// Optocoupler output nets: active-high digital inputs to the ESP32-P4.
#define GPIO_OUT3_PIN 40
#define GPIO_OUT4_PIN 41
#define GPIO_OUT5_PIN 42
#define GPIO_OUT6_PIN 43
#define GPIO_OUT7_PIN 33
#define GPIO_OUT8_PIN 44

// ESP32-C6 control and SDIO interface (ESP32-P4 GPIO numbers).
// SPI wiring: P4 CLK18 -> C6 GPIO19, MOSI19 -> C6 GPIO18,
// MISO14 -> C6 GPIO20, CS15 -> C6 GPIO21.
#define ESP32C6_WAKEUP_PIN 25
#define ESP32C6_EN_PIN 24
#define ESP32C6_SD2_CMD 19
#define ESP32C6_SD2_CLK 18
#define ESP32C6_SD2_D0 14
#define ESP32C6_SD2_D1 15
#define ESP32C6_SD2_D2 16
#define ESP32C6_SD2_D3 17
