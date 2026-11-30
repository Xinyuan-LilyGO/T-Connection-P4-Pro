#pragma once
#include "common.h"
#include <string.h>
#ifdef __cplusplus
extern "C"
{
#endif
    void factory_start_page_create(Page *page);
    void factory_start_page_timer(Page *page);
    void factory_home_page_create(Page *page);
    void factory_home_page_enter(Page *page);
    void factory_home_page_timer(Page *page);
    void factory_gps_page_create(Page *page);
    void factory_gps_page_enter(Page *page);
    void factory_gps_page_timer(Page *page);
    void factory_eth_page_create(Page *page);
    void factory_eth_page_timer(Page *page);
    void factory_eth_page_leave(Page *page);
    void factory_serial_page_create(Page *page);
    void factory_serial_page_enter(Page *page);
    void factory_serial_page_timer(Page *page);
    void factory_serial_page_leave(Page *page);
    void factory_lora_page_create(Page *page);
    void factory_lora_page_enter(Page *page);
    void factory_lora_page_timer(Page *page);
    void factory_lora_page_leave(Page *page);
    void factory_lora_page_destroy(Page *page);
    void factory_adc_meter_page_create(Page *page);
    void factory_adc_meter_page_enter(Page *page);
    void factory_adc_meter_page_timer(Page *page);
    void factory_input_check_page_create(Page *page);
    void factory_input_check_page_enter(Page *page);
    void factory_input_check_page_timer(Page *page);
    void factory_set_page_create(Page *page);
    void factory_set_page_enter(Page *page);
    void factory_set_page_leave(Page *page);
    void factory_set_page_timer(Page *page);

    static inline rt_err_t factory_ui_register(void)
    {
        Page start;
        memset(&start, 0, sizeof(start));
        start.name = "Factory start";
        start.id = PAGE_START;
        start.app_id = APP_SIZE;
        start.on_create = factory_start_page_create;
        start.page_timer = factory_start_page_timer;
        start.timer_interval_ms = BOOT_DURATION_MS;
        Page home;
        memset(&home, 0, sizeof(home));
        home.name = "Factory home";
        home.id = PAGE_HOME;
        home.app_id = APP_SIZE;
        home.on_create = factory_home_page_create;
        home.on_enter = factory_home_page_enter;
        home.page_timer = factory_home_page_timer;
        home.timer_interval_ms = 1000;
        Page gps;
        memset(&gps, 0, sizeof(gps));
        gps.name = "GPS monitor";
        gps.id = PAGE_GPS;
        gps.app_id = APP_SIZE;
        gps.on_create = factory_gps_page_create;
        gps.on_enter = factory_gps_page_enter;
        gps.page_timer = factory_gps_page_timer;
        gps.timer_interval_ms = 250;
        Page eth;
        memset(&eth, 0, sizeof(eth));
        eth.name = "Ethernet test";
        eth.id = PAGE_SELF_TEST;
        eth.app_id = APP_SIZE;
        eth.on_create = factory_eth_page_create;
        eth.page_timer = factory_eth_page_timer;
        eth.on_leave = factory_eth_page_leave;
        eth.on_destroy = factory_eth_page_leave;
        eth.timer_interval_ms = 250;
        Page serial;
        memset(&serial, 0, sizeof(serial));
        serial.name = "Serial test";
        serial.id = PAGE_SERIAL;
        serial.app_id = APP_SIZE;
        serial.on_create = factory_serial_page_create;
        serial.on_enter = factory_serial_page_enter;
        serial.on_leave = factory_serial_page_leave;
        serial.page_timer = factory_serial_page_timer;
        serial.timer_interval_ms = 100;
        Page lora;
        memset(&lora, 0, sizeof(lora));
        lora.name = "LoRa messenger";
        lora.id = PAGE_LORA;
        lora.app_id = APP_SIZE;
        lora.on_create = factory_lora_page_create;
        lora.on_enter = factory_lora_page_enter;
        lora.on_leave = factory_lora_page_leave;
        lora.on_destroy = factory_lora_page_destroy;
        lora.page_timer = factory_lora_page_timer;
        lora.timer_interval_ms = 20;
        Page adc_meter;
        memset(&adc_meter, 0, sizeof(adc_meter));
        adc_meter.name = "ADC meter";
        adc_meter.id = PAGE_ADC_METER;
        adc_meter.app_id = APP_SIZE;
        adc_meter.on_create = factory_adc_meter_page_create;
        adc_meter.on_enter = factory_adc_meter_page_enter;
        adc_meter.page_timer = factory_adc_meter_page_timer;
        adc_meter.timer_interval_ms = 1000;
        Page input_check;
        memset(&input_check, 0, sizeof(input_check));
        input_check.name = "Input check";
        input_check.id = PAGE_INPUT_CHECK;
        input_check.app_id = APP_SIZE;
        input_check.on_create = factory_input_check_page_create;
        input_check.on_enter = factory_input_check_page_enter;
        input_check.page_timer = factory_input_check_page_timer;
        input_check.timer_interval_ms = 20;
        Page settings;
        memset(&settings, 0, sizeof(settings));
        settings.name = "Factory settings";
        settings.id = PAGE_SET;
        settings.app_id = APP_SIZE;
        settings.on_create = factory_set_page_create;
        settings.on_enter = factory_set_page_enter;
        settings.on_leave = factory_set_page_leave;
        settings.page_timer = factory_set_page_timer;
        settings.timer_interval_ms = 500;
        rt_err_t result = ui_page_register(&start);
        if (result != RT_EOK)
            return result;
        result = ui_page_register(&home);
        if (result != RT_EOK)
            return result;
        result = ui_page_register(&gps);
        if (result != RT_EOK)
            return result;
        result = ui_page_register(&eth);
        if (result != RT_EOK)
            return result;
        result = ui_page_register(&serial);
        if (result != RT_EOK)
            return result;
        result = ui_page_register(&lora);
        if (result != RT_EOK)
            return result;
        result = ui_page_register(&adc_meter);
        if (result != RT_EOK)
            return result;
        result = ui_page_register(&input_check);
        if (result != RT_EOK)
            return result;
        return ui_page_register(&settings);
    }
#ifdef __cplusplus
}
#endif
