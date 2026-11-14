cmake_minimum_required(VERSION 3.16)

include("${CMAKE_CURRENT_LIST_DIR}/cmake/t_connection_p4_config.cmake")

# Each example owns its configuration and generated component files.
set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")
if(EXISTS "${T_CONNECTION_P4_EXAMPLE_DIR}/sdkconfig.defaults")
    list(APPEND SDKCONFIG_DEFAULTS
        "${T_CONNECTION_P4_EXAMPLE_DIR}/sdkconfig.defaults")
endif()
set(IDF_TARGET "esp32p4" CACHE STRING "ESP-IDF target")

set(_example_marker "${CMAKE_BINARY_DIR}/t_connection_p4.example")
if(EXISTS "${_example_marker}")
    file(READ "${_example_marker}" _configured_example)
    string(STRIP "${_configured_example}" _configured_example)
    if(NOT _configured_example STREQUAL T_CONNECTION_P4_EXAMPLE)
        message(FATAL_ERROR
            "Build directory is configured for '${_configured_example}', not "
            "'${T_CONNECTION_P4_EXAMPLE}'. Use a separate build directory.")
    endif()
endif()
file(WRITE "${_example_marker}" "${T_CONNECTION_P4_EXAMPLE}\n")

# ESP-IDF scans dependencies in a separate CMake process. Generate a main
# component with absolute paths so the selected example is visible there too.
set(T_CONNECTION_P4_MAIN_CMAKE "${CMAKE_CURRENT_LIST_DIR}/main/CMakeLists.txt")
set(_generated_main_dir "${CMAKE_BINARY_DIR}/selected_example/main")
file(MAKE_DIRECTORY "${_generated_main_dir}")
configure_file(
    "${CMAKE_CURRENT_LIST_DIR}/cmake/selected_example/CMakeLists.txt.in"
    "${_generated_main_dir}/CMakeLists.txt" @ONLY)
foreach(_example_file idf_component.yml Kconfig Kconfig.projbuild)
    if(EXISTS "${T_CONNECTION_P4_EXAMPLE_DIR}/${_example_file}")
        configure_file("${T_CONNECTION_P4_EXAMPLE_DIR}/${_example_file}"
            "${_generated_main_dir}/${_example_file}" COPYONLY)
    else()
        file(REMOVE "${_generated_main_dir}/${_example_file}")
    endif()
endforeach()

set(COMPONENT_DIRS "$ENV{IDF_PATH}/components" "${_generated_main_dir}")
# ESP-IDF scans one level below each component root. Connectivity contains
# nested components, so expose that group as an additional search root.
foreach(_component_root components components/connectivity)
    if(IS_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/${_component_root}")
        list(APPEND COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/${_component_root}")
    endif()
endforeach()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
string(REPLACE "/" "-" _project_example "${T_CONNECTION_P4_EXAMPLE}")
project(T-Connection-P4-Pro-${_project_example})

message(STATUS "T-Connection-P4-Pro example: ${T_CONNECTION_P4_EXAMPLE}")
message(STATUS "T-Connection-P4-Pro build directory: ${CMAKE_BINARY_DIR}")
