#include <Arduino.h>
#include <esp_display_panel.hpp>
#include "hyn_core.h"
#include "config.h"

using namespace esp_panel::drivers;

void setup()
{
  Serial.begin(115200);

  // 初始化背光
  if (LCD_BL_IO >= 0)
  {
    Serial.println("Initializing backlight");
    BacklightPWM_LEDC *backlight = new BacklightPWM_LEDC(LCD_BL_IO, LCD_BL_ON_LEVEL);
    backlight->begin();
    backlight->on();
  }

  // 创建MIPI-DSI总线
  Serial.println("Initializing MIPI-DSI bus");
  BusDSI *bus = new BusDSI(
      LCD_DSI_LANE_NUM, LCD_DSI_LANE_RATE_MBPS,
      LCD_DPI_CLK_MHZ, LCD_COLOR_BITS, LCD_WIDTH, LCD_HEIGHT,
      LCD_DPI_TIMINGS_HPW, LCD_DPI_TIMINGS_HBP, LCD_DPI_TIMINGS_HFP,
      LCD_DPI_TIMINGS_VPW, LCD_DPI_TIMINGS_VBP, LCD_DPI_TIMINGS_VFP,
      LCD_DSI_PHY_LDO_ID);

  // 创建ST7796 LCD
  Serial.println("Initializing ST7796 LCD");
  LCD_ST7796 *lcd = new LCD_ST7796(bus, LCD_WIDTH, LCD_HEIGHT, LCD_COLOR_BITS, LCD_RST_IO);

  assert(lcd->begin());
  lcd->setDisplayOnOff(true);
  lcd->mirrorX(true);
  lcd->mirrorY(false);

  touch_init(TOUCH_I2C_SDA_PIN, TOUCH_I2C_SCL_PIN, TOUCH_RST_PIN, TOUCH_INT_PIN);

  // 显示测试图案
  Serial.println("Drawing color bar test");
  
  lcd->DSI_ColorBarPatternTest(LCD::DSI_ColorBarPattern::BAR_HORIZONTAL);
}

void loop()
{
  delay(100);
}