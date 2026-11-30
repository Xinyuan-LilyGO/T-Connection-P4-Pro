# Hosted 2.12.13 initializes from a global constructor, before FreeRTOS
# releases the P4 startup-stack heap. On pre-v3 P4, that heap contains the RAM
# recovered by shrinking L2 cache; SDIO cannot allocate its pool that early.
# The factory Home service already calls the BSP's explicit init/deinit API.
# Remove only the automatic lifecycle source, leaving managed files untouched.
idf_component_get_property(_factory_hosted_lib espressif__esp_hosted COMPONENT_LIB)
idf_component_get_property(_factory_hosted_dir espressif__esp_hosted COMPONENT_DIR)
set(_factory_hosted_auto_init
    "${_factory_hosted_dir}/host/port/esp/freertos/src/port_esp_hosted_host_init.c")
file(READ "${_factory_hosted_auto_init}" _factory_hosted_init_source)
string(REPLACE "\r\n" "\n" _factory_hosted_init_source "${_factory_hosted_init_source}")
string(SHA256 _factory_hosted_init_hash "${_factory_hosted_init_source}")
if(NOT _factory_hosted_init_hash STREQUAL
        "232225d570d8c9546b11030d515f7e1b9aa92688d8493d0f6d0e1c54a9c8a618")
    message(FATAL_ERROR
        "factory deferred Hosted init needs review for this ESP-Hosted "
        "lifecycle source (${_factory_hosted_init_hash}); tested with 2.12.13.")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_factory_hosted_auto_init}")

get_target_property(_factory_hosted_sources ${_factory_hosted_lib} SOURCES)
set(_factory_hosted_filtered_sources "")
set(_factory_hosted_removed FALSE)
foreach(_factory_hosted_source IN LISTS _factory_hosted_sources)
    if(_factory_hosted_source MATCHES "(^|/)port_esp_hosted_host_init\\.c$")
        set(_factory_hosted_removed TRUE)
    else()
        list(APPEND _factory_hosted_filtered_sources "${_factory_hosted_source}")
    endif()
endforeach()
if(NOT _factory_hosted_removed)
    message(FATAL_ERROR "Could not locate ESP-Hosted automatic lifecycle source")
endif()
set_property(TARGET ${_factory_hosted_lib} PROPERTY SOURCES
    "${_factory_hosted_filtered_sources}")
message(STATUS "factory: deferred ESP-Hosted init to the Home radio service")
