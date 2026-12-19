cmake_minimum_required(VERSION 3.22)

project(stm32_canfd_uds_ecu VERSION 0.1.0 LANGUAGES C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Portable layers (no HAL, no RTOS). Compiled into the firmware and into the host tests.
set(PORTABLE_INCLUDE_DIRS
    ${CMAKE_SOURCE_DIR}/common/include
    ${CMAKE_SOURCE_DIR}/can_stack/include
    ${CMAKE_SOURCE_DIR}/diag/include
    ${CMAKE_SOURCE_DIR}/app/include
)

if(CMAKE_CROSSCOMPILING)
    # Firmware image for the STM32H753. Filled in by the board bring-up task.
    add_subdirectory(firmware)
else()
    enable_testing()
    add_subdirectory(tests)
endif()
