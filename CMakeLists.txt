cmake_minimum_required(VERSION 3.21)
project(RDLIT VERSION 0.7.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(RDLIT
    src/main.cpp
    src/config.cpp
    src/storage.cpp
    src/contacts.cpp
    src/dossier.cpp
    src/data_txt.cpp
    src/raw_input.cpp
    src/ai.cpp
)

target_include_directories(RDLIT PRIVATE include)
if(WIN32)
    target_link_libraries(RDLIT PRIVATE bcrypt winhttp)
endif()
if(MSVC)
    set_property(TARGET RDLIT PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_custom_command(TARGET RDLIT POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:RDLIT>/config"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/config/rdlit.toml"
        "$<TARGET_FILE_DIR:RDLIT>/config/rdlit.toml"
)

if(MSVC)
    target_compile_options(RDLIT PRIVATE /W4 /permissive- /EHsc /utf-8)
else()
    target_compile_options(RDLIT PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()
add_test(NAME rdlit_filesystem_and_records COMMAND RDLIT --self-test)
if(WIN32)
    add_test(NAME rdlit_cli_integration
        COMMAND powershell -NoProfile -ExecutionPolicy Bypass
            -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_integration.ps1"
            -Executable "$<TARGET_FILE:RDLIT>"
            -ProjectRoot "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
