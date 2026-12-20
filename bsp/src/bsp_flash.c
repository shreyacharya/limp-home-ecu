/**
 * @file bsp_flash.c
 * @brief Erase/program/read of the NVM sectors in flash bank 2.
 *
 * Code runs from bank 1, so bank 2 can be erased without stalling the CPU. A sector
 * erase takes up to about 2 s: it runs on the flash interrupt while the calling task
 * sleeps in 100 ms steps, calling the wait hook each time (watchdog check-in).
 *
 * Reading a word torn by a power cut raises a double ECC error in FLASH_SR2 and may
 * also raise a bus fault (spec §11). The read runs with bus faults ignored, so a torn
 * copy is reported as unreadable instead of hanging the boot. Error flags are cleared
 * after every read and before every erase/program, because the HAL refuses to start an
 * operation while any of them is still set.
 */
#include <string.h>

#include "bsp.h"
#include "bsp_flash.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32h7xx_hal.h"

#define FLASH_IRQ_PRIORITY  7u
#define FLASH_WORD_BYTES    32u

typedef struct {
    TaskHandle_t  waiting_task;
    volatile bool erase_done;
    volatile bool erase_ok;
    void        (*wait_hook)(void);
} flash_state_t;

static flash_state_t flash_state;

static uint32_t copy_address(uint8_t copy)
{
    return copy == 0u ? BSP_FLASH_COPY_A_ADDR : BSP_FLASH_COPY_B_ADDR;
}

void bsp_flash_set_wait_hook(void (*hook)(void))
{
    flash_state.wait_hook = hook;
}

static bool flash_erase(uint8_t copy, void *ctx)
{
    (void)ctx;
    if (copy >= NVM_COPY_COUNT) {
        return false;
    }
    FLASH_EraseInitTypeDef erase = {0};
    erase.TypeErase = FLASH_TYPEERASE_SECTORS;
    erase.Banks = FLASH_BANK_2;
    erase.Sector = copy == 0u ? FLASH_SECTOR_6 : FLASH_SECTOR_7;
    erase.NbSectors = 1u;
    erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;

    flash_state.waiting_task = xTaskGetCurrentTaskHandle();
    flash_state.erase_done = false;
    flash_state.erase_ok = false;
    HAL_NVIC_SetPriority(FLASH_IRQn, FLASH_IRQ_PRIORITY, 0u);
    HAL_NVIC_EnableIRQ(FLASH_IRQn);

    TickType_t start = xTaskGetTickCount();
    (void)HAL_FLASH_Unlock();
    __HAL_FLASH_CLEAR_FLAG_BANK2(FLASH_FLAG_ALL_ERRORS_BANK2);
    bool started = HAL_FLASHEx_Erase_IT(&erase) == HAL_OK;
    while (started && !flash_state.erase_done &&
           (xTaskGetTickCount() - start) < pdMS_TO_TICKS(BSP_FLASH_ERASE_MAX_MS)) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(BSP_FLASH_WAIT_STEP_MS));
        if (flash_state.wait_hook != NULL) {
            flash_state.wait_hook();
        }
    }
    if (flash_state.erase_done) {
        /* The interrupt path of the HAL leaves the sector-erase bits set (the blocking
         * HAL_FLASHEx_Erase clears them); programming on top of SER is an error. */
        CLEAR_BIT(FLASH->CR2, FLASH_CR_SER | FLASH_CR_SNB);
    }
    (void)HAL_FLASH_Lock();

    uint32_t took_ms = (uint32_t)(xTaskGetTickCount() - start) * portTICK_PERIOD_MS;
    bool ok = started && flash_state.erase_done && flash_state.erase_ok;
    bsp_log("flash: erase copy %c %s in %lu ms", copy == 0u ? 'A' : 'B', ok ? "ok" : "FAILED",
            (unsigned long)took_ms);
    return ok;
}

static bool flash_program(uint8_t copy, uint32_t offset, const uint8_t word[NVM_WORD], void *ctx)
{
    (void)ctx;
    if (copy >= NVM_COPY_COUNT || offset % FLASH_WORD_BYTES != 0u ||
        offset + FLASH_WORD_BYTES > BSP_FLASH_SECTOR_SIZE) {
        return false;
    }
    uint32_t aligned[FLASH_WORD_BYTES / sizeof(uint32_t)];   /* HAL reads the source as words */
    memcpy(aligned, word, FLASH_WORD_BYTES);

    (void)HAL_FLASH_Unlock();
    __HAL_FLASH_CLEAR_FLAG_BANK2(FLASH_FLAG_ALL_ERRORS_BANK2);
    bool ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_FLASHWORD, copy_address(copy) + offset,
                                (uint32_t)(uintptr_t)aligned) == HAL_OK;
    (void)HAL_FLASH_Lock();
    return ok;
}

static bool flash_read(uint8_t copy, uint32_t offset, uint8_t *dst, size_t len, void *ctx)
{
    (void)ctx;
    if (copy >= NVM_COPY_COUNT || offset + len > BSP_FLASH_SECTOR_SIZE) {
        return false;
    }
    __HAL_FLASH_CLEAR_FLAG_BANK2(FLASH_FLAG_ALL_ERRORS_BANK2);

    /* Bus faults ignored while FAULTMASK is set: a torn word gives garbage, not a hang. */
    SCB->CCR |= SCB_CCR_BFHFNMIGN_Msk;
    __DSB();
    __ISB();
    __set_FAULTMASK(1u);
    memcpy(dst, (const void *)(uintptr_t)(copy_address(copy) + offset), len);
    __set_FAULTMASK(0u);
    SCB->CCR &= ~SCB_CCR_BFHFNMIGN_Msk;
    __DSB();
    __ISB();

    bool ecc_error = __HAL_FLASH_GET_FLAG_BANK2(FLASH_FLAG_DBECCERR_BANK2);
    __HAL_FLASH_CLEAR_FLAG_BANK2(FLASH_FLAG_ALL_ERRORS_BANK2);
    return !ecc_error;
}

static const nvm_flash_ops_t nvm_ops = {
    .erase = flash_erase,
    .program = flash_program,
    .read = flash_read,
    .ctx = NULL,
    .copy_size = BSP_FLASH_SECTOR_SIZE,
};

const nvm_flash_ops_t *bsp_flash_nvm_ops(void)
{
    return &nvm_ops;
}

/* ---------- interrupt ---------- */

static void finish_erase(bool ok)
{
    flash_state.erase_ok = ok;
    flash_state.erase_done = true;
    BaseType_t woken = pdFALSE;
    if (flash_state.waiting_task != NULL) {
        vTaskNotifyGiveFromISR(flash_state.waiting_task, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

void HAL_FLASH_EndOfOperationCallback(uint32_t ReturnValue)
{
    (void)ReturnValue;
    finish_erase(true);
}

void HAL_FLASH_OperationErrorCallback(uint32_t ReturnValue)
{
    (void)ReturnValue;
    finish_erase(false);
}

void FLASH_IRQHandler(void)
{
    HAL_FLASH_IRQHandler();
}
