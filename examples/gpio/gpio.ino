#include "Arduino.h"
#include "config.h"

void setup()
{
    Serial.begin(115200);
    pinMode(LED_PIN, OUTPUT);
    pinMode(GPIO_OUT1_PIN, OUTPUT);
    pinMode(GPIO_OUT2_PIN, OUTPUT);
    pinMode(GPIO_OUT3_PIN, OUTPUT);
    pinMode(GPIO_OUT4_PIN, OUTPUT);
    pinMode(GPIO_OUT5_PIN, OUTPUT);
    pinMode(GPIO_OUT6_PIN, OUTPUT);
    pinMode(GPIO_OUT7_PIN, OUTPUT);
    pinMode(GPIO_OUT8_PIN, OUTPUT);
    pinMode(ESP32P4_BOOT_PIN, INPUT_PULLUP);

    Serial.println("GPIO example");
    Serial.println("Press button to toggle LED");

    digitalWrite(LED_PIN, HIGH);
}

void loop()
{
    if (digitalRead(ESP32P4_BOOT_PIN) == LOW)
    {
        Serial.println("Button pressed");
        digitalWrite(LED_PIN, !digitalRead(LED_PIN));
        digitalWrite(GPIO_OUT1_PIN, !digitalRead(GPIO_OUT1_PIN));
        digitalWrite(GPIO_OUT2_PIN, !digitalRead(GPIO_OUT2_PIN));
        digitalWrite(GPIO_OUT3_PIN, !digitalRead(GPIO_OUT3_PIN));
        digitalWrite(GPIO_OUT4_PIN, !digitalRead(GPIO_OUT4_PIN));
        digitalWrite(GPIO_OUT5_PIN, !digitalRead(GPIO_OUT5_PIN));
        digitalWrite(GPIO_OUT6_PIN, !digitalRead(GPIO_OUT6_PIN));
        digitalWrite(GPIO_OUT7_PIN, !digitalRead(GPIO_OUT7_PIN));
        digitalWrite(GPIO_OUT8_PIN, !digitalRead(GPIO_OUT8_PIN));
        delay(500);
    }
}