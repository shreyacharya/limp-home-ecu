/**
 * @file bsp_system.c
 * @brief Reset reason, IWDG1 and DWT cycle counter.
 */
#include <stdbool.h>

#include "bsp_system.h"
#include "stm32h7xx_hal.h"

#define NOINIT_MAGIC   0x57444721u   /* "WDG!" */
#define IWDG_LSI_HZ    32000u
#define IWDG_DIVIDER   64u           /* 500 Hz: 2 ms per count */
#define DWT_UNLOCK_KEY 0xC5ACCE55u

/** Survives a reset because the start-up code neither copies nor clears .noinit. */
typedef struct {
    uint32_t magic;
    uint8_t  missing_alive;
} wdg_record_t;

static wdg_record_t wdg_record __attribute__((section(".noinit")));

static IWDG_HandleTypeDef iwdg;
static bsp_reset_reason_t reset_reason;
static uint8_t            missing_at_reset;

static bsp_reset_reason_t read_reset_flags(void)
{
    /* NRST also pulses on IWDG and software resets, so check those first. */
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_IWDG1RST)) {
        return BSP_RESET_IWDG;
    }
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_SFTRST)) {
        return BSP_RESET_SOFTWARE;
    }
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_PORRST) || __HAL_RCC_GET_FLAG(RCC_FLAG_BORRST)) {
        return BSP_RESET_POWER_ON;
    }
    return BSP_RESET_OTHER;
}

static void enable_cycle_counter(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = DWT_UNLOCK_KEY;          /* Cortex-M7: DWT is write-locked after reset */
    DWT->CYCCNT = 0u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

void bsp_system_init(void)
{
    reset_reason = read_reset_flags();
    __HAL_RCC_CLEAR_RESET_FLAGS();

    bool record_valid = wdg_record.magic == NOINIT_MAGIC;
    missing_at_reset = (reset_reason == BSP_RESET_IWDG && record_valid) ? wdg_record.missing_alive : 0u;
    wdg_record.magic = 0u;
    wdg_record.missing_alive = 0u;

    enable_cycle_counter();
}

bsp_reset_reason_t bsp_reset_reason(void)
{
    return reset_reason;
}

uint8_t bsp_reset_missing_alive(void)
{
    return missing_at_reset;
}

void bsp_record_missing_alive(uint8_t missing)
{
    wdg_record.missing_alive = missing;
    wdg_record.magic = NOINIT_MAGIC;
}

void bsp_iwdg_start(void)
{
    __HAL_DBGMCU_FREEZE_IWDG1();
    iwdg.Instance = IWDG1;
    iwdg.Init.Prescaler = IWDG_PRESCALER_64;
    iwdg.Init.Reload = (BSP_IWDG_TIMEOUT_MS * (IWDG_LSI_HZ / IWDG_DIVIDER)) / 1000u;   /* 250 */
    iwdg.Init.Window = IWDG_WINDOW_DISABLE;
    (void)HAL_IWDG_Init(&iwdg);
}

void bsp_iwdg_feed(void)
{
    (void)HAL_IWDG_Refresh(&iwdg);
}

uint32_t bsp_cycles(void)
{
    return DWT->CYCCNT;
}

uint32_t bsp_cycles_to_us(uint32_t cycles)
{
    return cycles / (SystemCoreClock / 1000000u);
}
