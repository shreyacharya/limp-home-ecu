/**
 * @file main.c
 * @brief Firmware entry: board init, boot log, tasks.
 */
#include "bsp.h"
#include "stm32h7xx_hal.h"
#include "tasks.h"

#define FIRMWARE_NAME    "stm32-canfd-uds-ecu"
#define FIRMWARE_VERSION "0.1.0"

int main(void)
{
    bsp_init();
    bsp_log("boot: %s %s SYSCLK=%lu", FIRMWARE_NAME, FIRMWARE_VERSION, (unsigned long)HAL_RCC_GetSysClockFreq());
    tasks_start();
    for (;;) {
    }
}
