list(APPEND EXAMPLE_SRCS
    "${CMAKE_CURRENT_LIST_DIR}/factory_main.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/lvgl_config.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/ui/pages/start_page.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/ui/pages/home_page.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/ui/pages/gps_page.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/ui/pages/serial_page.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/ui/pages/lora_page.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/ui/pages/eth_page.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/ui/pages/adc_meter_page.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/ui/pages/input_check_page.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/ui/pages/set.cpp")
list(APPEND EXAMPLE_INCLUDE_DIRS
    "${CMAKE_CURRENT_LIST_DIR}"
    "${CMAKE_CURRENT_LIST_DIR}/ui/pages")
set(_factory_lvgl_component lvgl)
if("$ENV{IDF_COMPONENT_MANAGER}" STREQUAL "0")
    set(_factory_lvgl_component lvgl__lvgl)
endif()
list(APPEND EXAMPLE_PRIV_REQUIRES
    T_Connection_P4_Pro_bsp lvgl_page_manager ${_factory_lvgl_component}
    esp_timer esp_lcd freertos esp_event esp_netif esp_eth esp_driver_gpio
    esp_driver_ledc lwip bt esp_app_format esp_hw_support esp_system nvs_flash)
# LVGL references the custom allocator hooks from this example object.
set(EXAMPLE_WHOLE_ARCHIVE ON)
if(NOT CMAKE_SCRIPT_MODE_FILE)
    include("${CMAKE_CURRENT_LIST_DIR}/dpi_dma_completion.cmake")
    include("${CMAKE_CURRENT_LIST_DIR}/hosted_lifecycle.cmake")
    idf_component_get_property(_factory_page_manager_lib lvgl_page_manager COMPONENT_LIB)
    target_compile_definitions(${_factory_page_manager_lib} PRIVATE
        LV_PM_TASK_MIN_DELAY_MS=1 LV_PM_TASK_MAX_DELAY_MS=10)
endif()
