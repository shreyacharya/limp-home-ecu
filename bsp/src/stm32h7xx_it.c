/**
 * @file stm32h7xx_it.c
 * @brief Fault handlers. SVC, PendSV and SysTick are FreeRTOS's (see FreeRTOSConfig.h).
 */
#include "bsp_internal.h"
#include "stm32h7xx_hal.h"

void NMI_Handler(void)        { bsp_fatal(); }
void HardFault_Handler(void)  { bsp_fatal(); }
void MemManage_Handler(void)  { bsp_fatal(); }
void BusFault_Handler(void)   { bsp_fatal(); }
void UsageFault_Handler(void) { bsp_fatal(); }
void DebugMon_Handler(void)   {}
