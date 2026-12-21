/**
 * @file diag_store.h
 * @brief Persistent DTCs: boot load, queued saves and the UDS 0x14 clear (spec §10, §11, §13).
 *
 * Pure logic over nvm_store. In the firmware the Ctrl and Diag tasks call it under
 * one mutex, and the Nvm task runs diag_store_run_save() when a save is pending.
 */
#ifndef DIAG_STORE_H
#define DIAG_STORE_H

#include <stdbool.h>
#include <stdint.h>

#include "dtc.h"
#include "nvm_store.h"
#include "uds_server.h"

typedef struct {
    dtc_mgr_t          dtcs;
    nvm_t              nvm;
    nvm_load_report_t  boot_report;      /**< What the boot load found, for the log line. */
    bool               save_requested;
    bool               clear_waiting;    /**< A 0x14 clear is waiting for the next save. */
    uds_clear_status_t clear_status;
    bool               save_running;     /**< Between begin_save and end_save. */
} diag_store_t;

/** One save, split so the slow flash write can run without holding the DTC lock. */
typedef struct {
    uint8_t payload[DTC_PERSIST_SIZE];
    size_t  len;
    bool    finishes_clear;   /**< This save carries a 0x14 clear. */
} diag_save_job_t;

/**
 * Load the DTCs from flash. If no copy is usable although one held data,
 * DTC_NVM_INVALID is confirmed (with a freeze frame stamped @p now_ms) and saved.
 */
void diag_store_boot(diag_store_t *store, const nvm_flash_ops_t *ops, uint32_t now_ms);

dtc_mgr_t *diag_store_dtcs(diag_store_t *store);

/** Ask for the DTCs to be written (cheap; the Nvm task does the work). */
void diag_store_request_save(diag_store_t *store);

bool diag_store_save_pending(const diag_store_t *store);

/** True when no save is requested or running: safe to reset without losing DTCs. */
bool diag_store_idle(const diag_store_t *store);

/** Write the DTCs if a save was requested. Returns false only if a save ran and failed. */
bool diag_store_run_save(diag_store_t *store);

/* The same save in three steps, for the Nvm task:
 *   lock; begin; unlock;  write (slow: erases flash);  lock; end; unlock.
 * Changes and clears that arrive during the write stay queued for the next save. */

/** Snapshot the DTCs if a save was requested. False = nothing to save. */
bool diag_store_begin_save(diag_store_t *store, diag_save_job_t *job);

/** Write a snapshot to flash. Touches only the NVM state, which belongs to the Nvm task. */
bool diag_store_write(diag_store_t *store, const diag_save_job_t *job);

/** Record the outcome (finishes a pending 0x14 clear). A failed save is queued again. */
void diag_store_end_save(diag_store_t *store, const diag_save_job_t *job, bool saved);

/** uds_cfg_t.start_clear: clear every DTC and queue the save. @p ctx is the diag_store_t. */
bool diag_store_start_clear(void *ctx);

/** uds_cfg_t.clear_status: progress of the save behind the last clear. */
uds_clear_status_t diag_store_clear_status(void *ctx);

#endif /* DIAG_STORE_H */
