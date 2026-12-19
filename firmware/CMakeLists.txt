# Firmware build for the STM32H753 (Cortex-M7, hard float).
#
# ecu_portable: every HAL-free module, cross-compiled with the firmware flags and
# -Werror. The board image (startup, HAL, FreeRTOS, BSP, tasks) is added on top of
# it by the board bring-up task, once the board schematic is known.

file(GLOB ECU_PORTABLE_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/can_stack/src/*.c
    ${CMAKE_SOURCE_DIR}/diag/src/*.c
    ${CMAKE_SOURCE_DIR}/app/src/*.c
)

add_library(ecu_portable STATIC ${ECU_PORTABLE_SOURCES})
target_include_directories(ecu_portable PUBLIC ${PORTABLE_INCLUDE_DIRS})
target_compile_options(ecu_portable PRIVATE -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion)

add_custom_command(TARGET ecu_portable POST_BUILD
    COMMAND ${CMAKE_SIZE} --totals $<TARGET_FILE:ecu_portable>
    COMMENT "ecu_portable size (text data bss dec hex):"
    VERBATIM)
