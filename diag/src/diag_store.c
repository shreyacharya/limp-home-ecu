/**
 * @file diag_store.c
 * @brief DTC persistence: boot load, save requests and the 0x14 clear progress.
 */
#include <string.h>

#include "diag_store.h"

static bool any_copy_held_data(const nvm_load_report_t *report)
{
    for (uint8_t copy = 0; copy < NVM_COPY_COUNT; copy++) {
        if (report->state[copy] != NVM_COPY_EMPTY) {
            return true;
        }
    }
    return false;
}

/* NVM_INVALID is a one-shot boot check, so it is failed until confirmed at once. */
static void confirm_nvm_invalid(diag_store_t *store, uint32_t now_ms)
{
    freeze_frame_t snapshot = { .timestamp_ms = now_ms };
    while ((dtc_status(&store->dtcs, DTC_IDX_NVM_INVALID) & DTC_ST_TF) == 0u) {
        dtc_report(&store->dtcs, DTC_IDX_NVM_INVALID, true, &snapshot);
    }
    store->save_requested = true;
}

void diag_store_boot(diag_store_t *store, const nvm_flash_ops_t *ops, uint32_t now_ms)
{
    memset(store, 0, sizeof *store);
    store->clear_status = UDS_CLEAR_OK;
    dtc_init(&store->dtcs);

    uint8_t payload[DTC_PERSIST_SIZE];
    size_t len = 0;
    bool loaded = nvm_load(&store->nvm, ops, payload, sizeof payload, &len, &store->boot_report) &&
                  dtc_deserialize(&store->dtcs, payload, len);

    if (!loaded) {
        dtc_init(&store->dtcs);
        if (any_copy_held_data(&store->boot_report)) {
            confirm_nvm_invalid(store, now_ms);
        }
    }
    (void)dtc_take_dirty(&store->dtcs);   /* the load itself is not a change */
}

dtc_mgr_t *diag_store_dtcs(diag_store_t *store)
{
    return &store->dtcs;
}

void diag_store_request_save(diag_store_t *store)
{
    store->save_requested = true;
}

bool diag_store_save_pending(const diag_store_t *store)
{
    return store->save_requested;
}

bool diag_store_begin_save(diag_store_t *store, diag_save_job_t *job)
{
    if (!store->save_requested) {
        return false;
    }
    /* Everything changed up to here, including a clear, goes into this save. */
    job->finishes_clear = store->clear_waiting;
    job->len = dtc_serialize(&store->dtcs, job->payload, sizeof job->payload);
    store->save_requested = false;
    store->clear_waiting = false;
    store->save_running = true;
    return true;
}

bool diag_store_write(diag_store_t *store, const diag_save_job_t *job)
{
    return job->len > 0u && nvm_save(&store->nvm, job->payload, job->len);
}

void diag_store_end_save(diag_store_t *store, const diag_save_job_t *job, bool saved)
{
    store->save_running = false;
    if (!saved) {
        store->save_requested = true;   /* try again: the caller spaces the retries out */
    }
    if (job->finishes_clear) {
        store->clear_status = saved ? UDS_CLEAR_OK : UDS_CLEAR_FAILED;
    }
}

bool diag_store_idle(const diag_store_t *store)
{
    return !store->save_requested && !store->save_running;
}

bool diag_store_run_save(diag_store_t *store)
{
    diag_save_job_t job;
    if (!diag_store_begin_save(store, &job)) {
        return true;
    }
    bool saved = diag_store_write(store, &job);
    diag_store_end_save(store, &job, saved);
    return saved;
}

bool diag_store_start_clear(void *ctx)
{
    diag_store_t *store = ctx;
    dtc_clear_all(&store->dtcs);
    (void)dtc_take_dirty(&store->dtcs);
    store->save_requested = true;
    store->clear_waiting = true;
    store->clear_status = UDS_CLEAR_PENDING;
    return true;
}

uds_clear_status_t diag_store_clear_status(void *ctx)
{
    const diag_store_t *store = ctx;
    return store->clear_status;
}
