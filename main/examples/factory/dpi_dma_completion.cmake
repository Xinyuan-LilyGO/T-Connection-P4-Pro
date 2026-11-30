# IDF 5.5.3 exposes bridge VSYNC, but no notification identifying the buffer
# selected by the DMA ISR. Extend an exact, reviewed copy for this example only.
# Do not edit the installed SDK or depend on its private struct layout in C++.
idf_component_get_property(_dpi_lcd_lib esp_lcd COMPONENT_LIB)
idf_component_get_property(_dpi_lcd_dir esp_lcd COMPONENT_DIR)
set(_dpi_original "${_dpi_lcd_dir}/dsi/esp_lcd_panel_dpi.c")
file(READ "${_dpi_original}" _dpi_source)
string(REPLACE "\r\n" "\n" _dpi_source "${_dpi_source}")
string(SHA256 _dpi_source_hash "${_dpi_source}")
if(NOT _dpi_source_hash STREQUAL "6d4a59514c1401334f1a4a89933611b259ca20ef09c9670fabfc37f1dea630da")
    message(FATAL_ERROR
        "factory DMA completion extension needs review for this ESP-IDF "
        "DPI source (${_dpi_source_hash}); tested with ESP-IDF 5.5.3.")
endif()

set(_dpi_restart "    dw_gdma_channel_enable_ctrl(chan, true);\n")
string(REPLACE "${_dpi_restart}"
    "${_dpi_restart}\n    // Report the actual buffer selected above, after the previous DMA ended.\n    yield_needed |= factory_dma_buffer_started(&dpi_panel->base, dpi_panel->fbs[fb_index]);\n"
    _dpi_source "${_dpi_source}")
set(_dpi_source "#include <stdbool.h>\n#include <esp_lcd_types.h>\nextern bool factory_dma_buffer_started(esp_lcd_panel_handle_t, const void *);\n${_dpi_source}")

set(_dpi_generated_dir "${CMAKE_BINARY_DIR}/factory_dpi")
set(_dpi_generated "${_dpi_generated_dir}/esp_lcd_panel_dpi.c")
file(MAKE_DIRECTORY "${_dpi_generated_dir}")
# configure_file preserves timestamps when the content is unchanged.
file(WRITE "${_dpi_generated}.in" "${_dpi_source}")
configure_file("${_dpi_generated}.in" "${_dpi_generated}" COPYONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_dpi_original}")

get_target_property(_dpi_sources ${_dpi_lcd_lib} SOURCES)
set(_dpi_replaced FALSE)
set(_dpi_extended_sources "")
foreach(_dpi_item IN LISTS _dpi_sources)
    if(_dpi_item MATCHES "(^|/)dsi/esp_lcd_panel_dpi\\.c$")
        list(APPEND _dpi_extended_sources "${_dpi_generated}")
        set(_dpi_replaced TRUE)
    else()
        list(APPEND _dpi_extended_sources "${_dpi_item}")
    endif()
endforeach()
if(NOT _dpi_replaced)
    message(FATAL_ERROR "Could not locate the ESP-IDF DPI source in esp_lcd")
endif()
set_property(TARGET ${_dpi_lcd_lib} PROPERTY SOURCES "${_dpi_extended_sources}")
target_include_directories(${_dpi_lcd_lib} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}" "${_dpi_lcd_dir}/dsi")
message(STATUS "factory: enabled DMA framebuffer retirement notification")
