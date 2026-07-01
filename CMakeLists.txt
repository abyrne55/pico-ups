cmake_minimum_required(VERSION 3.13)

set(PICO_SDK_PATH ${CMAKE_CURRENT_LIST_DIR}/../pico-sdk)
include(pico_sdk_import.cmake)

project(pico_ups C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_subdirectory(../pico-hid-ups pico-hid-ups)

add_executable(pico_ups main.cpp)

pico_generate_pio_header(pico_ups ${CMAKE_CURRENT_LIST_DIR}/ws2812.pio)

target_link_libraries(pico_ups
    pico_hid_ups
    hardware_pio
    hardware_pwm)

# Library owns USB descriptors — do NOT enable stdio_usb
pico_enable_stdio_uart(pico_ups 0)
pico_enable_stdio_usb(pico_ups 0)

pico_add_extra_outputs(pico_ups)
