cmake_minimum_required(VERSION 3.13)

include(pico_sdk_import.cmake)

project(rp2040_dcs_ffb_probe C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(rp2040_dcs_ffb_probe
  src/main.c
  src/usb_descriptors.c
)

target_include_directories(rp2040_dcs_ffb_probe PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/src
)

target_link_libraries(rp2040_dcs_ffb_probe
  pico_stdlib
  tinyusb_device
  tinyusb_board
)

# Keep USB purely HID for first bring-up (logs over UART).
pico_enable_stdio_uart(rp2040_dcs_ffb_probe 1)
pico_enable_stdio_usb(rp2040_dcs_ffb_probe 0)

# Default UART pins for Pico: TX=GPIO0, RX=GPIO1
target_compile_definitions(rp2040_dcs_ffb_probe PRIVATE
  PICO_DEFAULT_UART=0
  PICO_DEFAULT_UART_TX_PIN=0
  PICO_DEFAULT_UART_RX_PIN=1
)

pico_add_extra_outputs(rp2040_dcs_ffb_probe)

