# Minimal pico-sdk import helper.
# Set PICO_SDK_PATH in environment or pass -DPICO_SDK_PATH=/path/to/pico-sdk

if (NOT PICO_SDK_PATH AND DEFINED ENV{PICO_SDK_PATH})
  set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()

set(PICO_SDK_PATH "${PICO_SDK_PATH}" CACHE PATH "Path to the Pico SDK")

if (NOT PICO_SDK_PATH)
  message(FATAL_ERROR "PICO_SDK_PATH is not set")
endif()

include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

