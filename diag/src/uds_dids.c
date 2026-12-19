/**
 * @file uds_dids.c
 * @brief The DID table and the functions that read each value.
 */
#include <string.h>

#include "uds_dids.h"

static const uds_dids_src_t *live_values;

/* Copy a fixed text without its terminating zero. */
static size_t read_text(const char *text, uint8_t *out, size_t capacity)
{
    size_t len = strlen(text);
    if (len > capacity) {
        return 0u;
    }
    memcpy(out, text, len);
    return len;
}

static size_t write_u16_array_be(const uint16_t values[UDS_DID_TASK_COUNT], uint8_t *out, size_t capacity)
{
    if (capacity < UDS_DID_TASK_COUNT * 2u) {
        return 0u;
    }
    for (size_t i = 0; i < UDS_DID_TASK_COUNT; i++) {
        out[2u * i] = (uint8_t)(values[i] >> 8);
        out[2u * i + 1u] = (uint8_t)(values[i] & 0xFFu);
    }
    return UDS_DID_TASK_COUNT * 2u;
}

static size_t read_vin(uint8_t *out, size_t capacity, void *ctx)
{
    (void)ctx;
    return read_text(UDS_VIN, out, capacity);
}

static size_t read_part_number(uint8_t *out, size_t capacity, void *ctx)
{
    (void)ctx;
    return read_text(UDS_PART_NUMBER, out, capacity);
}

static size_t read_sw_version(uint8_t *out, size_t capacity, void *ctx)
{
    (void)ctx;
    return read_text(UDS_SW_VERSION, out, capacity);
}

static size_t read_ecu_state(uint8_t *out, size_t capacity, void *ctx)
{
    (void)ctx;
    if (capacity < 1u) {
        return 0u;
    }
    out[0] = live_values->ecu_state();
    return 1u;
}

static size_t read_bus_stats(uint8_t *out, size_t capacity, void *ctx)
{
    (void)ctx;
    if (capacity < 3u) {
        return 0u;
    }
    live_values->bus(&out[0], &out[1], &out[2]);
    return 3u;
}

static size_t read_stack_hwm(uint8_t *out, size_t capacity, void *ctx)
{
    (void)ctx;
    uint16_t values[UDS_DID_TASK_COUNT];
    live_values->stack_hwm(values);
    return write_u16_array_be(values, out, capacity);
}

static size_t read_max_exec(uint8_t *out, size_t capacity, void *ctx)
{
    (void)ctx;
    uint16_t values[UDS_DID_TASK_COUNT];
    live_values->max_exec(values);
    return write_u16_array_be(values, out, capacity);
}

static size_t read_reset_reason(uint8_t *out, size_t capacity, void *ctx)
{
    (void)ctx;
    if (capacity < 2u) {
        return 0u;
    }
    live_values->reset_reason(&out[0], &out[1]);
    return 2u;
}

static const uds_did_t did_table[] = {
    { 0xF190u, read_vin,          NULL },
    { 0xF187u, read_part_number,  NULL },
    { 0xF195u, read_sw_version,   NULL },
    { 0x0100u, read_ecu_state,    NULL },
    { 0x0101u, read_bus_stats,    NULL },
    { 0x0102u, read_stack_hwm,    NULL },
    { 0x0103u, read_max_exec,     NULL },
    { 0x0104u, read_reset_reason, NULL },
};

void uds_dids_bind(const uds_dids_src_t *src)
{
    live_values = src;
}

const uds_did_t *uds_dids_table(uint8_t *count)
{
    *count = (uint8_t)(sizeof did_table / sizeof did_table[0]);
    return did_table;
}
