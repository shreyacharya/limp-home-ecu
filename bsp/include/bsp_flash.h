/**
 * @file bsp_flash.h
 * @brief nvm_flash_ops_t for the two NVM copies: bank 2 sector 6 (copy A) and sector 7 (copy B).
 */
#ifndef BSP_FLASH_H
#define BSP_FLASH_H

#include "nvm_store.h"

#define BSP_FLASH_COPY_A_ADDR  0x081C0000UL   /* bank 2, sector 6 */
#define BSP_FLASH_COPY_B_ADDR  0x081E0000UL   /* bank 2, sector 7 */
#define BSP_FLASH_SECTOR_SIZE  0x20000UL      /* 128 KB */
#define BSP_FLASH_ERASE_MAX_MS 4000u          /* datasheet: about 2 s per sector, worst case */
#define BSP_FLASH_WAIT_STEP_MS 50u            /* the wait hook runs at least this often during an erase */

/** Flash operations for nvm_store. Erase and program must run in a task (they block on the RTOS). */
const nvm_flash_ops_t *bsp_flash_nvm_ops(void);

/** Called about every 100 ms while an erase runs, e.g. to check in with the watchdog. */
void bsp_flash_set_wait_hook(void (*hook)(void));

#endif /* BSP_FLASH_H */
