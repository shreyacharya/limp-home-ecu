/**
 * @file bsp_system.h
 * @brief Reset reason, independent watchdog (IWDG1) and the DWT cycle counter.
 */
#ifndef BSP_SYSTEM_H
#define BSP_SYSTEM_H

#include <stdint.h>

#define BSP_IWDG_TIMEOUT_MS 500u

/** Values match DID 0x0104 byte 0. */
typedef enum {
    BSP_RESET_POWER_ON = 0,
    BSP_RESET_IWDG     = 1,
    BSP_RESET_SOFTWARE = 2,
    BSP_RESET_OTHER    = 3
} bsp_reset_reason_t;

/** Read the reset flags once (bsp_init calls this) and clear them for the next reset. */
void bsp_system_init(void);

bsp_reset_reason_t bsp_reset_reason(void);

/** Alive bits that were missing before an IWDG reset (0 after any other reset). */
uint8_t bsp_reset_missing_alive(void);

/** Remember the missing alive bits across the coming watchdog reset (.noinit RAM). */
void bsp_record_missing_alive(uint8_t missing);

/** Start IWDG1 with a 500 ms timeout; it keeps running (frozen while the debugger halts the core). */
void bsp_iwdg_start(void);
void bsp_iwdg_feed(void);

/** CPU cycles since boot (wraps after about 10.7 s at 400 MHz: take differences). */
uint32_t bsp_cycles(void);
uint32_t bsp_cycles_to_us(uint32_t cycles);

#endif /* BSP_SYSTEM_H */
