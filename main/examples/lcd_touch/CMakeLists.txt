list(APPEND EXAMPLE_SRCS "${CMAKE_CURRENT_LIST_DIR}/lcd_touch_main.cpp")
list(APPEND EXAMPLE_PRIV_REQUIRES T_Connection_P4_Pro_bsp esp_lcd esp_driver_i2c esp_driver_gpio freertos)
