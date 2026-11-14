idf_component_register(
    SRCS
        "src/gpio.cpp"
        "src/adc.cpp"
        "src/device.cpp"
        "src/display.cpp"
        "src/touch.cpp"
        "src/eth.cpp"
        "src/rs485_232_serial.cpp"
        "src/gps.cpp"
        "src/lora.cpp"
        "src/radiolib_esp_idf_hal.cpp"
    INCLUDE_DIRS
        "include"
    REQUIRES
        esp_driver_gpio
        esp_driver_spi
        esp_driver_uart
        esp_lcd
        esp_eth
        esp_netif
        peripheral_drivers_lib
        jgromes__radiolib
    PRIV_REQUIRES
        esp_adc
        esp_event
        freertos
        esp_driver_i2c
        esp_timer
        esp_hw_support
        esp_psram
)

# Managed dependencies are declared in idf_component.yml.
if(CONFIG_T_CONNECTION_P4_BSP_ESP32C6)
    target_sources(${COMPONENT_LIB} PRIVATE "src/esp32c6.cpp")
endif()
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
