/**
 * @file dtc.c
 * @brief DTC debouncing, status bits, freeze frames and persistence format.
 */
#include <string.h>

#include "byte_order.h"
#include "dtc.h"

#define PERSISTENT_STATUS_BITS (DTC_ST_PDTC | DTC_ST_CDTC)

static const uint32_t dtc_codes[DTC_COUNT] = {
    [DTC_IDX_PEER_TIMEOUT]         = 0xC10000u,
    [DTC_IDX_BUS_OFF]              = 0xC07388u,
    [DTC_IDX_SETPOINT_IMPLAUSIBLE] = 0x9A0064u,
    [DTC_IDX_NVM_INVALID]          = 0x9A0146u,
};

static int8_t fdc_after_fail(int8_t fdc)
{
    int next = fdc + DTC_FDC_FAIL_STEP;
    return (int8_t)((next > DTC_FDC_MAX) ? DTC_FDC_MAX : next);
}

static int8_t fdc_after_pass(int8_t fdc)
{
    int next = fdc - DTC_FDC_PASS_STEP;
    return (int8_t)((next < DTC_FDC_MIN) ? DTC_FDC_MIN : next);
}

/* testFailed just went 0 -> 1: confirm the DTC, and store the freeze frame the first time. */
static void on_test_failed(dtc_mgr_t *mgr, dtc_entry_t *entry, const freeze_frame_t *snapshot)
{
    bool first_confirmation = (entry->status & DTC_ST_CDTC) == 0u;
    entry->status |= DTC_ST_TF | DTC_ST_PDTC | DTC_ST_CDTC;

    if (first_confirmation) {
        if (snapshot != NULL) {
            entry->ff = *snapshot;
            entry->ff_valid = true;
        }
        mgr->dirty = true;
    }
}

void dtc_init(dtc_mgr_t *mgr)
{
    memset(mgr, 0, sizeof *mgr);
}

void dtc_report(dtc_mgr_t *mgr, dtc_idx_t idx, bool failed, const freeze_frame_t *snapshot)
{
    if (idx >= DTC_COUNT) {
        return;
    }
    dtc_entry_t *entry = &mgr->entries[idx];
    bool test_failed = (entry->status & DTC_ST_TF) != 0u;

    if (failed) {
        entry->fdc = fdc_after_fail(entry->fdc);
        if (entry->fdc == DTC_FDC_MAX && !test_failed) {
            on_test_failed(mgr, entry, snapshot);
        }
    } else {
        entry->fdc = fdc_after_pass(entry->fdc);
        if (entry->fdc == DTC_FDC_MIN && test_failed) {
            entry->status &= (uint8_t)~DTC_ST_TF;
        }
    }
}

uint32_t dtc_code(dtc_idx_t idx)
{
    return (idx < DTC_COUNT) ? dtc_codes[idx] : 0u;
}

uint8_t dtc_status(const dtc_mgr_t *mgr, dtc_idx_t idx)
{
    return (idx < DTC_COUNT) ? mgr->entries[idx].status : 0u;
}

bool dtc_find(uint32_t code, dtc_idx_t *idx)
{
    for (int i = 0; i < DTC_COUNT; i++) {
        if (dtc_codes[i] == code) {
            *idx = (dtc_idx_t)i;
            return true;
        }
    }
    return false;
}

bool dtc_get_ff(const dtc_mgr_t *mgr, dtc_idx_t idx, freeze_frame_t *ff)
{
    if (idx >= DTC_COUNT || !mgr->entries[idx].ff_valid) {
        return false;
    }
    *ff = mgr->entries[idx].ff;
    return true;
}

void dtc_clear_all(dtc_mgr_t *mgr)
{
    memset(mgr->entries, 0, sizeof mgr->entries);
    mgr->dirty = true;
}

bool dtc_take_dirty(dtc_mgr_t *mgr)
{
    bool was_dirty = mgr->dirty;
    mgr->dirty = false;
    return was_dirty;
}

size_t ff_serialize(const freeze_frame_t *ff, uint8_t out[FREEZE_FRAME_SIZE])
{
    put_u32_le(&out[0], ff->timestamp_ms);
    out[4] = ff->ecu_state;
    put_u16_le(&out[5], ff->setpoint_pm);
    put_u16_le(&out[7], ff->output_pm);
    out[9] = ff->tec;
    out[10] = ff->rec;
    out[11] = ff->busoff_count;
    return FREEZE_FRAME_SIZE;
}

static void ff_deserialize(const uint8_t in[FREEZE_FRAME_SIZE], freeze_frame_t *ff)
{
    ff->timestamp_ms = get_u32_le(&in[0]);
    ff->ecu_state = in[4];
    ff->setpoint_pm = get_u16_le(&in[5]);
    ff->output_pm = get_u16_le(&in[7]);
    ff->tec = in[9];
    ff->rec = in[10];
    ff->busoff_count = in[11];
}

size_t dtc_serialize(const dtc_mgr_t *mgr, uint8_t *buf, size_t capacity)
{
    if (capacity < DTC_PERSIST_SIZE) {
        return 0u;
    }
    for (int i = 0; i < DTC_COUNT; i++) {
        const dtc_entry_t *entry = &mgr->entries[i];
        uint8_t *record = &buf[(size_t)i * DTC_PERSIST_ENTRY_SIZE];
        record[0] = entry->status & PERSISTENT_STATUS_BITS;
        record[1] = entry->ff_valid ? 1u : 0u;
        ff_serialize(&entry->ff, &record[2]);
    }
    return DTC_PERSIST_SIZE;
}

bool dtc_deserialize(dtc_mgr_t *mgr, const uint8_t *buf, size_t len)
{
    if (len != DTC_PERSIST_SIZE) {
        return false;
    }
    dtc_init(mgr);
    for (int i = 0; i < DTC_COUNT; i++) {
        dtc_entry_t *entry = &mgr->entries[i];
        const uint8_t *record = &buf[(size_t)i * DTC_PERSIST_ENTRY_SIZE];
        entry->status = record[0] & PERSISTENT_STATUS_BITS;
        entry->ff_valid = record[1] != 0u;
        ff_deserialize(&record[2], &entry->ff);
    }
    return true;
}
