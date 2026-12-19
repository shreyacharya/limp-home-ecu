/**
 * @file fake_flash.c
 * @brief RAM flash model for the NVM tests.
 */
#include <string.h>

#include "fake_flash.h"

#define ERASED_BYTE 0xFFu

/* Count one erase/program operation. Returns true if power is cut during it. */
static bool power_cut_now(fake_flash_t *flash)
{
    flash->op_count++;
    if (flash->ops_until_cut < 0) {
        return false;
    }
    if (flash->ops_until_cut == 0) {
        flash->power_lost = true;
        flash->ops_until_cut = -1;
        return true;
    }
    flash->ops_until_cut--;
    return false;
}

static bool word_is_erased(const fake_flash_t *flash, uint8_t copy, uint32_t offset)
{
    for (uint32_t i = 0; i < NVM_WORD; i++) {
        if (flash->mem[copy][offset + i] != ERASED_BYTE) {
            return false;
        }
    }
    return !flash->torn[copy][offset / NVM_WORD];
}

static bool fake_erase(uint8_t copy, void *ctx)
{
    fake_flash_t *flash = ctx;
    if (flash->power_lost || copy >= NVM_COPY_COUNT) {
        return false;
    }
    uint32_t erase_len = FAKE_FLASH_COPY_SIZE;
    bool cut = power_cut_now(flash);
    if (cut) {
        erase_len = FAKE_FLASH_COPY_SIZE / 2u;
    }
    memset(flash->mem[copy], ERASED_BYTE, erase_len);
    memset(flash->torn[copy], 0, erase_len / NVM_WORD);
    return !cut;
}

static bool fake_program(uint8_t copy, uint32_t offset, const uint8_t word[NVM_WORD], void *ctx)
{
    fake_flash_t *flash = ctx;
    if (flash->power_lost || copy >= NVM_COPY_COUNT || offset % NVM_WORD != 0u ||
        offset + NVM_WORD > FAKE_FLASH_COPY_SIZE || !word_is_erased(flash, copy, offset)) {
        return false;
    }
    if (power_cut_now(flash)) {
        memcpy(&flash->mem[copy][offset], word, NVM_WORD / 2u);
        flash->torn[copy][offset / NVM_WORD] = true;
        return false;
    }
    memcpy(&flash->mem[copy][offset], word, NVM_WORD);
    return true;
}

static bool fake_read(uint8_t copy, uint32_t offset, uint8_t *dst, size_t len, void *ctx)
{
    fake_flash_t *flash = ctx;
    if (flash->power_lost || copy >= NVM_COPY_COUNT || offset + len > FAKE_FLASH_COPY_SIZE) {
        return false;
    }
    for (uint32_t word = offset / NVM_WORD; word * NVM_WORD < offset + len; word++) {
        if (flash->torn[copy][word]) {
            return false;
        }
    }
    memcpy(dst, &flash->mem[copy][offset], len);
    return true;
}

void fake_flash_init(fake_flash_t *flash)
{
    memset(flash, 0, sizeof *flash);
    memset(flash->mem, ERASED_BYTE, sizeof flash->mem);
    flash->ops_until_cut = -1;
    flash->ops.erase = fake_erase;
    flash->ops.program = fake_program;
    flash->ops.read = fake_read;
    flash->ops.ctx = flash;
    flash->ops.copy_size = FAKE_FLASH_COPY_SIZE;
}

void fake_flash_cut_after(fake_flash_t *flash, int ops)
{
    flash->ops_until_cut = ops;
    if (ops < 0) {
        flash->power_lost = false;
    }
}

const nvm_flash_ops_t *fake_flash_ops(fake_flash_t *flash)
{
    flash->ops.ctx = flash; /* the struct may have been copied */
    return &flash->ops;
}
