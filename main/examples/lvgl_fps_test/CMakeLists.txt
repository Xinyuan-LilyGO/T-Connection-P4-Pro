list(APPEND EXAMPLE_SRCS "${CMAKE_CURRENT_LIST_DIR}/main.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/lvgl_psram.cpp")
list(APPEND EXAMPLE_PRIV_REQUIRES T_Connection_P4_Pro_bsp lvgl esp_timer esp_lcd freertos)
# LVGL references these allocator hooks from another archive.
set(EXAMPLE_WHOLE_ARCHIVE ON)

# LVGL 9.2.0's benchmark prints int version constants using LV_PRIu32 (%lu
# on IDF's RISC-V toolchain). Keep the upstream warning visible, but nonfatal.
if(NOT CMAKE_SCRIPT_MODE_FILE)
    include("${CMAKE_CURRENT_LIST_DIR}/dpi_dma_completion.cmake")
    idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
    idf_component_get_property(lvgl_dir lvgl__lvgl COMPONENT_DIR)
    set_property(SOURCE "${lvgl_dir}/demos/benchmark/lv_demo_benchmark.c"
        TARGET_DIRECTORY ${lvgl_lib} APPEND PROPERTY COMPILE_OPTIONS -Wno-error=format)
endif()
