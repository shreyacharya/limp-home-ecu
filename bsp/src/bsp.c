/**
 * @file bsp.c
 * @brief bsp_init, RAM log, LEDs and output (pin-dependent parts compiled out until wired up).
 */
#include <stdarg.h>
#include <stdio.h>

#include "board.h"
#include "bsp.h"
#include "bsp_internal.h"
#include "bsp_system.h"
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

#if BOARD_HAS_LOG_UART
static UART_HandleTypeDef log_uart;

static void log_uart_init(void)
{
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_UART8_CLK_ENABLE();   /* kernel clock: PCLK1 (reset default) */

    GPIO_InitTypeDef pins = {0};
    pins.Pin = BOARD_LOG_TX_PIN | BOARD_LOG_RX_PIN;
    pins.Mode = GPIO_MODE_AF_PP;
    pins.Pull = GPIO_PULLUP;
    pins.Speed = GPIO_SPEED_FREQ_LOW;
    pins.Alternate = BOARD_LOG_AF;
    HAL_GPIO_Init(BOARD_LOG_TX_PORT, &pins);

    log_uart.Instance = BOARD_LOG_UART;
    log_uart.Init.BaudRate = BOARD_LOG_BAUD;
    log_uart.Init.WordLength = UART_WORDLENGTH_8B;
    log_uart.Init.StopBits = UART_STOPBITS_1;
    log_uart.Init.Parity = UART_PARITY_NONE;
    log_uart.Init.Mode = UART_MODE_TX_RX;
    log_uart.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    log_uart.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&log_uart) != HAL_OK) {
        bsp_fatal();
    }
}
#endif

#if BOARD_HAS_LEDS
static void leds_init(void)
{
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOI_CLK_ENABLE();
    HAL_GPIO_WritePin(BOARD_LED_LIMP_PORT, BOARD_LED_LIMP_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(BOARD_LED_SAFE_PORT, BOARD_LED_SAFE_PIN, GPIO_PIN_RESET);

    GPIO_InitTypeDef pins = {0};
    pins.Mode = GPIO_MODE_OUTPUT_PP;
    pins.Pull = GPIO_NOPULL;
    pins.Speed = GPIO_SPEED_FREQ_LOW;
    pins.Pin = BOARD_LED_LIMP_PIN;
    HAL_GPIO_Init(BOARD_LED_LIMP_PORT, &pins);
    pins.Pin = BOARD_LED_SAFE_PIN;
    HAL_GPIO_Init(BOARD_LED_SAFE_PORT, &pins);

    pins.Mode = GPIO_MODE_INPUT;      /* the board has its own pull-down */
    pins.Pin = BOARD_BUTTON_PIN;
    HAL_GPIO_Init(BOARD_BUTTON_PORT, &pins);
}
#endif

void bsp_init(void)
{
    SCB_EnableICache();   /* D-cache stays off (spec §4) */
    if (HAL_Init() != HAL_OK) {
        bsp_fatal();
    }
    bsp_clock_init();
    bsp_system_init();
#if BOARD_HAS_LOG_UART
    log_uart_init();
#endif
#if BOARD_HAS_LEDS
    leds_init();
#endif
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

    bool scheduler_running = xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED;
    if (scheduler_running) {
        taskENTER_CRITICAL();
    }
    log_ring_write(line, used);
    if (scheduler_running) {
        taskEXIT_CRITICAL();
    }
#if BOARD_HAS_LOG_UART
    /* Blocking, about 87 us per byte. A line from another task meanwhile gets HAL_BUSY
     * and reaches only the RAM ring: no log mutex, so the 10 ms tasks never wait for
     * a slower task's line to finish. */
    (void)HAL_UART_Transmit(&log_uart, (const uint8_t *)line, (uint16_t)used, 100u);
#endif
}

void bsp_led_set(bsp_led_t led, bool on)
{
#if BOARD_HAS_LEDS
    GPIO_PinState state = on ? GPIO_PIN_SET : GPIO_PIN_RESET;
    if (led == BSP_LED_LIMP) {
        HAL_GPIO_WritePin(BOARD_LED_LIMP_PORT, BOARD_LED_LIMP_PIN, state);
    } else {
        HAL_GPIO_WritePin(BOARD_LED_SAFE_PORT, BOARD_LED_SAFE_PIN, state);
    }
#else
    (void)led;
    (void)on;
#endif
}

void bsp_output_set_permille(uint16_t permille)
{
    /* No LED of this board sits on a timer channel: the output level is visible in
     * ECU_STATUS only. (The WS2812 on PI7 / TIM8_CH3 could show it later.) */
    (void)permille;
}

bool bsp_button_pressed(void)
{
    return HAL_GPIO_ReadPin(BOARD_BUTTON_PORT, BOARD_BUTTON_PIN) == GPIO_PIN_SET;
}

uint32_t bsp_millis(void)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED) {
        return HAL_GetTick();
    }
    return (uint32_t)xTaskGetTickCount();
}
