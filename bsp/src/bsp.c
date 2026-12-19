/**
 * @file bsp.c
 * @brief bsp_init, RAM log, LEDs and output (pin-dependent parts compiled out until wired up).
 */
#include <stdarg.h>
#include <stdio.h>

#include "board.h"
#include "bsp.h"
#include "bsp_internal.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32h7xx_hal.h"

/* Log ring: the newest BSP_LOG_RING_SIZE bytes of log output. Read it with a debugger. */
char     bsp_log_ring[BSP_LOG_RING_SIZE];
uint32_t bsp_log_ring_head;   /* total bytes ever written; position = head % size */

void bsp_fatal(void)
{
    __disable_irq();
    if ((CoreDebug->DHCSR & CoreDebug_DHCSR_C_DEBUGEN_Msk) != 0u) {
        __BKPT(0);
    }
    for (;;) {
    }
}

void bsp_init(void)
{
    SCB_EnableICache();   /* D-cache stays off (spec §4) */
    if (HAL_Init() != HAL_OK) {
        bsp_fatal();
    }
    bsp_clock_init();
}

static void log_ring_write(const char *text, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        bsp_log_ring[bsp_log_ring_head % BSP_LOG_RING_SIZE] = text[i];
        bsp_log_ring_head++;
    }
}

void bsp_log(const char *fmt, ...)
{
    char line[BSP_LOG_LINE_MAX + 2];
    va_list args;
    va_start(args, fmt);
    int len = vsnprintf(line, BSP_LOG_LINE_MAX, fmt, args);
    va_end(args);
    if (len < 0) {
        return;
    }
    size_t used = (size_t)len < BSP_LOG_LINE_MAX ? (size_t)len : BSP_LOG_LINE_MAX - 1u;
    line[used++] = '\r';
    line[used++] = '\n';

    taskENTER_CRITICAL();
    log_ring_write(line, used);
    taskEXIT_CRITICAL();
}

void bsp_led_set(bsp_led_t led, bool on)
{
#if BOARD_HAS_LEDS
#error "bsp_led_set: add the LED pins from the schematic"
#else
    (void)led;
    (void)on;
#endif
}

void bsp_output_set_permille(uint16_t permille)
{
#if BOARD_HAS_LEDS
#error "bsp_output_set_permille: add the PWM pin from the schematic"
#else
    (void)permille;
#endif
}

uint32_t bsp_millis(void)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED) {
        return HAL_GetTick();
    }
    return (uint32_t)xTaskGetTickCount();
}
