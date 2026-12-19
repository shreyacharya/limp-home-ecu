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
} diag_store_t;

/**
 * Load the DTCs from flash. If no copy is usable although one held data,
 * DTC_NVM_INVALID is confirmed (with a freeze frame stamped @p now_ms) and saved.
 */
void diag_store_boot(diag_store_t *store, const nvm_flash_ops_t *ops, uint32_t now_ms);

dtc_mgr_t *diag_store_dtcs(diag_store_t *store);

/** Ask for the DTCs to be written (cheap; the Nvm task does the work). */
void diag_store_request_save(diag_store_t *store);

bool diag_store_save_pending(const diag_store_t *store);

/** Write the DTCs if a save was requested. Returns false only if a save ran and failed. */
bool diag_store_run_save(diag_store_t *store);

/** uds_cfg_t.start_clear: clear every DTC and queue the save. @p ctx is the diag_store_t. */
bool diag_store_start_clear(void *ctx);

/** uds_cfg_t.clear_status: progress of the save behind the last clear. */
uds_clear_status_t diag_store_clear_status(void *ctx);

#endif /* DIAG_STORE_H */
