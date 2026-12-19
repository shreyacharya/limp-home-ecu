/**
 * @file stm32h7xx_hal_timebase_tim.c
 * @brief HAL 1 ms tick from TIM6, because SysTick belongs to FreeRTOS (spec §8).
 */
#include "stm32h7xx_hal.h"

static TIM_HandleTypeDef tim6;

HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
    if (TickPriority >= (1UL << __NVIC_PRIO_BITS)) {
        return HAL_ERROR;
    }
    HAL_NVIC_SetPriority(TIM6_DAC_IRQn, TickPriority, 0);
    HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
    uwTickPrio = TickPriority;

    __HAL_RCC_TIM6_CLK_ENABLE();
    /* TIM6 sits on APB1: its clock is PCLK1, doubled when APB1 is divided. */
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();
    uint32_t tim_clock = (RCC->D2CFGR & RCC_D2CFGR_D2PPRE1) == 0u ? pclk1 : 2u * pclk1;

    tim6.Instance = TIM6;
    tim6.Init.Prescaler = (tim_clock / 1000000u) - 1u;   /* 1 MHz counter */
    tim6.Init.Period = 1000u - 1u;                       /* 1 ms */
    tim6.Init.ClockDivision = 0;
    tim6.Init.CounterMode = TIM_COUNTERMODE_UP;
    tim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&tim6) != HAL_OK) {
        return HAL_ERROR;
    }
    return HAL_TIM_Base_Start_IT(&tim6);
}

void HAL_SuspendTick(void)
{
    __HAL_TIM_DISABLE_IT(&tim6, TIM_IT_UPDATE);
}

void HAL_ResumeTick(void)
{
    __HAL_TIM_ENABLE_IT(&tim6, TIM_IT_UPDATE);
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6) {
        HAL_IncTick();
    }
}

void TIM6_DAC_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&tim6);
}
