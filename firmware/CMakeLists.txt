# Firmware build for the STM32H753 (Cortex-M7, hard float).

set(EXT ${CMAKE_SOURCE_DIR}/external)
set(HAL_SRC ${EXT}/stm32h7xx_hal_driver/Src)
set(RTOS ${EXT}/FreeRTOS-Kernel)

# ---------- ecu_portable: every HAL-free module, strict warnings ----------
file(GLOB ECU_PORTABLE_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/can_stack/src/*.c
    ${CMAKE_SOURCE_DIR}/diag/src/*.c
    ${CMAKE_SOURCE_DIR}/app/src/*.c
)
add_library(ecu_portable STATIC ${ECU_PORTABLE_SOURCES})
target_include_directories(ecu_portable PUBLIC ${PORTABLE_INCLUDE_DIRS})
target_compile_options(ecu_portable PRIVATE -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion)

# ---------- vendor: ST HAL, CMSIS start-up and FreeRTOS, as shipped ----------
set(VENDOR_INCLUDE_DIRS
    ${CMAKE_SOURCE_DIR}/bsp
    ${CMAKE_SOURCE_DIR}/bsp/config
    ${EXT}/stm32h7xx_hal_driver/Inc
    ${EXT}/cmsis_device_h7/Include
    ${EXT}/cmsis_core/Include
    ${RTOS}/include
    ${RTOS}/portable/GCC/ARM_CM4F
)
set(HAL_MODULES
    hal hal_cortex hal_rcc hal_rcc_ex hal_gpio hal_pwr hal_pwr_ex hal_flash hal_flash_ex
    hal_uart hal_uart_ex hal_dma hal_dma_ex hal_mdma hal_fdcan hal_tim hal_tim_ex hal_iwdg hal_exti)
list(TRANSFORM HAL_MODULES PREPEND ${HAL_SRC}/stm32h7xx_)
list(TRANSFORM HAL_MODULES APPEND .c)

add_library(vendor STATIC
    ${HAL_MODULES}
    ${EXT}/cmsis_device_h7/Source/Templates/system_stm32h7xx.c
    ${EXT}/cmsis_device_h7/Source/Templates/gcc/startup_stm32h753xx.s
    ${RTOS}/tasks.c ${RTOS}/queue.c ${RTOS}/list.c ${RTOS}/timers.c
    ${RTOS}/portable/GCC/ARM_CM4F/port.c
)
target_compile_definitions(vendor PUBLIC STM32H753xx USE_HAL_DRIVER)
target_include_directories(vendor PUBLIC ${VENDOR_INCLUDE_DIRS})
target_compile_options(vendor PRIVATE -w)   # third-party code: not ours to fix

# ---------- firmware image ----------
add_executable(stm32-canfd-uds-ecu.elf
    ${CMAKE_SOURCE_DIR}/bsp/src/bsp.c
    ${CMAKE_SOURCE_DIR}/bsp/src/bsp_clock.c
    ${CMAKE_SOURCE_DIR}/bsp/src/bsp_fdcan.c
    ${CMAKE_SOURCE_DIR}/bsp/src/bsp_flash.c
    ${CMAKE_SOURCE_DIR}/bsp/src/bsp_system.c
    ${CMAKE_SOURCE_DIR}/bsp/src/stm32h7xx_hal_timebase_tim.c
    ${CMAKE_SOURCE_DIR}/bsp/src/stm32h7xx_it.c
    ${CMAKE_SOURCE_DIR}/bsp/src/syscalls.c
    ${CMAKE_SOURCE_DIR}/app/rtos/main.c
    ${CMAKE_SOURCE_DIR}/app/rtos/tasks.c
    ${CMAKE_SOURCE_DIR}/app/rtos/ecu_glue.c
    ${CMAKE_SOURCE_DIR}/app/rtos/loopback_demo.c
    ${CMAKE_SOURCE_DIR}/app/rtos/peer_node.c
    ${CMAKE_SOURCE_DIR}/app/rtos/rtos_hooks.c
)
target_include_directories(stm32-canfd-uds-ecu.elf PRIVATE
    ${CMAKE_SOURCE_DIR}/bsp/include ${CMAKE_SOURCE_DIR}/bsp/src ${CMAKE_SOURCE_DIR}/app/rtos)
target_compile_options(stm32-canfd-uds-ecu.elf PRIVATE -Wall -Wextra -Wshadow)

# ON: boot runs only the Task 5 FDCAN1 internal-loopback experiments instead of the ECU.
option(ECU_LOOPBACK_DEMO "Run the FDCAN loopback experiments instead of the ECU" OFF)
# ON: FDCAN2 plays the peer node (heartbeat, setpoint, SW3 injects faults); wire J7 to J8.
option(ECU_ONBOARD_PEER "Run a simulated peer node on FDCAN2" OFF)
target_compile_definitions(stm32-canfd-uds-ecu.elf PRIVATE
    ECU_LOOPBACK_DEMO=$<BOOL:${ECU_LOOPBACK_DEMO}>
    ECU_ONBOARD_PEER=$<BOOL:${ECU_ONBOARD_PEER}>)
target_link_libraries(stm32-canfd-uds-ecu.elf PRIVATE ecu_portable vendor)
target_link_options(stm32-canfd-uds-ecu.elf PRIVATE
    -T${CMAKE_SOURCE_DIR}/bsp/stm32h753xi_flash.ld
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/stm32-canfd-uds-ecu.map
    -Wl,--print-memory-usage
    -Wl,--no-warn-rwx-segments)

add_custom_command(TARGET stm32-canfd-uds-ecu.elf POST_BUILD
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:stm32-canfd-uds-ecu.elf>
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:stm32-canfd-uds-ecu.elf>
            ${CMAKE_CURRENT_BINARY_DIR}/stm32-canfd-uds-ecu.hex
    VERBATIM)
