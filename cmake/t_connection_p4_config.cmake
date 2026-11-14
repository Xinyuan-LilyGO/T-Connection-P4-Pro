# Paths are relative to main/examples, including nested paths like audio/play_wav.
set(T_CONNECTION_P4_EXAMPLE "hello_world" CACHE STRING
    "Example directory under main/examples to build")
string(REPLACE "\\" "/" T_CONNECTION_P4_EXAMPLE "${T_CONNECTION_P4_EXAMPLE}")
if(NOT T_CONNECTION_P4_EXAMPLE MATCHES "^[A-Za-z0-9][A-Za-z0-9_/-]*$"
   OR T_CONNECTION_P4_EXAMPLE MATCHES "//|/$")
    message(FATAL_ERROR
        "Invalid T_CONNECTION_P4_EXAMPLE='${T_CONNECTION_P4_EXAMPLE}'. "
        "Use a relative directory under main/examples, for example audio/play_wav.")
endif()

get_filename_component(T_CONNECTION_P4_EXAMPLE_DIR
    "${CMAKE_CURRENT_LIST_DIR}/../main/examples/${T_CONNECTION_P4_EXAMPLE}" ABSOLUTE)
set(T_CONNECTION_P4_EXAMPLE_CMAKE "${T_CONNECTION_P4_EXAMPLE_DIR}/CMakeLists.txt")
if(NOT EXISTS "${T_CONNECTION_P4_EXAMPLE_CMAKE}")
    message(FATAL_ERROR
        "Unknown example '${T_CONNECTION_P4_EXAMPLE}'. Expected: "
        "${T_CONNECTION_P4_EXAMPLE_CMAKE}")
endif()
