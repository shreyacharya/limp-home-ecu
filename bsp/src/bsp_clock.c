/**
 * @file bsp_clock.c
 * @brief Clock tree (spec §4): SYSCLK 400 MHz, AHB 200 MHz, APBx 100 MHz, FDCAN kernel 80 MHz.
 */
#include "board.h"
#include "bsp_internal.h"
#include "stm32h7xx_hal.h"

/*
 * PLL1 runs from a 16 MHz reference: VCO = 16 MHz x 50 = 800 MHz,
 * P = 2 -> 400 MHz SYSCLK, Q = 10 -> 80 MHz FDCAN kernel clock.
 */
#define PLL_REF_HZ  16000000UL

#if BOARD_USE_HSE
#define PLL_SOURCE  RCC_PLLSOURCE_HSE
#define PLL_M       (HSE_VALUE / PLL_REF_HZ)
_Static_assert(HSE_VALUE % PLL_REF_HZ == 0, "HSE must be a multiple of 16 MHz, or adjust PLL_M/N");
#else
#define PLL_SOURCE  RCC_PLLSOURCE_HSI
#define PLL_M       (HSI_VALUE / PLL_REF_HZ)   /* 64 MHz / 4 */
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
    osc.PLL.PLLN = 50;
    osc.PLL.PLLP = 2;
    osc.PLL.PLLQ = 10;
    osc.PLL.PLLR = 2;
    osc.PLL.PLLRGE = RCC_PLL1VCIRANGE_3;     /* 8..16 MHz reference */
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
