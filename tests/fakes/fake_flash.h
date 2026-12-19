/**
 * @file fake_flash.h
 * @brief RAM model of two STM32H7 flash sectors with power-cut injection.
 *
 * Behaves like the real flash where it matters:
 * - a 32-byte word can only be programmed when it is fully erased,
 * - a power cut during erase leaves the first half erased and the rest unchanged,
 * - a power cut during program writes 16 bytes and leaves a "torn" word whose
 *   read fails (the H7 reports an ECC double error).
 * After a cut every operation fails until fake_flash_cut_after(f, -1) "restores power".
 */
#ifndef FAKE_FLASH_H
#define FAKE_FLASH_H

#include <stdbool.h>
#include <stdint.h>

#include "nvm_store.h"

#define FAKE_FLASH_COPY_SIZE 4096u
#define FAKE_FLASH_WORDS     (FAKE_FLASH_COPY_SIZE / NVM_WORD)

typedef struct {
    uint8_t mem[NVM_COPY_COUNT][FAKE_FLASH_COPY_SIZE];
    bool    torn[NVM_COPY_COUNT][FAKE_FLASH_WORDS];
    int     ops_until_cut;   /**< Erase/program operations left before the cut; -1 = never. */
    bool    power_lost;
    int     op_count;        /**< Erase/program operations attempted. */
    nvm_flash_ops_t ops;
} fake_flash_t;

/** Blank flash (all 0xFF), no cut scheduled. */
void fake_flash_init(fake_flash_t *flash);

/** Cut power during operation number @p ops from now (0 = the next one). -1 = never, and restores power. */
void fake_flash_cut_after(fake_flash_t *flash, int ops);

const nvm_flash_ops_t *fake_flash_ops(fake_flash_t *flash);

#endif /* FAKE_FLASH_H */
