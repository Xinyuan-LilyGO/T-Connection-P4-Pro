#include <Arduino.h>
#include "hyn_core.h"
#include "config.h"

void setup()
{
    Serial.begin(115200);
    touch_init(TOUCH_I2C_SDA_PIN, TOUCH_I2C_SCL_PIN, TOUCH_RST_PIN, TOUCH_INT_PIN);
    Serial.println("Touch test started");
}

void loop()
{
    struct hyn_ts_data touch_data;
    touch_get_data(&touch_data);
    if(touch_data.rp_buf.pos_info[0].event)
    {
        Serial.print("x: ");
        Serial.print(touch_data.rp_buf.pos_info[0].pos_x);
        Serial.print(" y: ");
        Serial.print(touch_data.rp_buf.pos_info[0].pos_y);
        Serial.print(" num: ");
        Serial.print(touch_data.rp_buf.rep_num);
        Serial.print(" key: ");
        Serial.println(touch_data.rp_buf.key_state);
    }
    delay(10);
}