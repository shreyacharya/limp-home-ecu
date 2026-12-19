/**
 * @file bsp_clock.c
 * @brief Clock tree (spec §4): SYSCLK 400 MHz, AHB 200 MHz, APBx 100 MHz, FDCAN kernel 80 MHz.
 */
#include "board.h"
#include "bsp_internal.h"
#include "stm32h7xx_hal.h"

/*
 * VCO = 800 MHz, P = 2 -> 400 MHz SYSCLK, Q = 10 -> 80 MHz FDCAN kernel clock.
 * HSE 25 MHz: M = 5  -> 5 MHz reference  x N 160.
 * HSI 64 MHz: M = 4  -> 16 MHz reference x N 50.
 */
#if BOARD_USE_HSE
_Static_assert(HSE_VALUE == 25000000UL, "PLL1 settings below assume a 25 MHz crystal");
#define PLL_SOURCE  RCC_PLLSOURCE_HSE
#define PLL_M       5u
#define PLL_N       160u
#define PLL_RANGE   RCC_PLL1VCIRANGE_2   /* 4..8 MHz reference */
#else
#define PLL_SOURCE  RCC_PLLSOURCE_HSI
#define PLL_M       4u
#define PLL_N       50u
#define PLL_RANGE   RCC_PLL1VCIRANGE_3   /* 8..16 MHz reference */
#endif

static void configure_oscillator_and_pll(void)
{
    RCC_OscInitTypeDef osc = {0};
#if BOARD_USE_HSE
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState = RCC_HSE_ON;
#else
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    osc.HSIState = RCC_HSI_DIV1;
    osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
#endif
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = PLL_SOURCE;
    osc.PLL.PLLM = PLL_M;
    osc.PLL.PLLN = PLL_N;
    osc.PLL.PLLP = 2;
    osc.PLL.PLLQ = 10;
    osc.PLL.PLLR = 2;
    osc.PLL.PLLRGE = PLL_RANGE;
    osc.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
    osc.PLL.PLLFRACN = 0;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        bsp_fatal();
    }
}

static void configure_bus_clocks(void)
{
    RCC_ClkInitTypeDef clk = {0};
    clk.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_D1PCLK1 |
                    RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_D3PCLK1;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.SYSCLKDivider = RCC_SYSCLK_DIV1;
    clk.AHBCLKDivider = RCC_HCLK_DIV2;
    clk.APB3CLKDivider = RCC_APB3_DIV2;
    clk.APB1CLKDivider = RCC_APB1_DIV2;
    clk.APB2CLKDivider = RCC_APB2_DIV2;
    clk.APB4CLKDivider = RCC_APB4_DIV2;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK) {
        bsp_fatal();
    }
}

static void select_fdcan_kernel_clock(void)
{
    RCC_PeriphCLKInitTypeDef periph = {0};
    periph.PeriphClockSelection = RCC_PERIPHCLK_FDCAN;
    periph.FdcanClockSelection = RCC_FDCANCLKSOURCE_PLL;   /* PLL1Q */
    if (HAL_RCCEx_PeriphCLKConfig(&periph) != HAL_OK) {
        bsp_fatal();
    }
}

void bsp_clock_init(void)
{
    HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
    while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {
    }
    configure_oscillator_and_pll();
    configure_bus_clocks();
    select_fdcan_kernel_clock();
}
