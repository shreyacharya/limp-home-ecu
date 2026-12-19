/**
 * @file uds_dids.h
 * @brief Data identifiers readable with UDS 0x22. Multi-byte values are big-endian, as is usual in UDS.
 *
 * | DID    | Content                                                     |
 * |--------|-------------------------------------------------------------|
 * | 0xF190 | VIN "CANFDLIMPDEMO0001" (17 bytes)                          |
 * | 0xF187 | part number "CFDL-0001"                                     |
 * | 0xF195 | software version "0.1.0"                                    |
 * | 0x0100 | ECU state (1 byte)                                          |
 * | 0x0101 | TEC, REC, bus-off count (3 bytes)                           |
 * | 0x0102 | 6 x u16 stack high-water mark in words                      |
 * | 0x0103 | 6 x u16 max execution time in us                            |
 * | 0x0104 | last reset reason (0 POR, 1 IWDG, 2 SW, 3 other) + missing alive bits |
 */
#ifndef UDS_DIDS_H
#define UDS_DIDS_H

#include <stdint.h>

#include "uds_server.h"

#define UDS_DID_TASK_COUNT 6u

#define UDS_VIN            "CANFDLIMPDEMO0001"
#define UDS_PART_NUMBER    "CFDL-0001"
#define UDS_SW_VERSION     "0.1.0"

/** Where the live values come from. Every function must be set. */
typedef struct {
    uint8_t (*ecu_state)(void);
    void (*bus)(uint8_t *tec, uint8_t *rec, uint8_t *busoff_count);
    void (*stack_hwm)(uint16_t out[UDS_DID_TASK_COUNT]);
    void (*max_exec)(uint16_t out[UDS_DID_TASK_COUNT]);
    void (*reset_reason)(uint8_t *reason, uint8_t *missing_alive_bits);
} uds_dids_src_t;

/** Connect the DID table to the live values. @p src must stay valid. */
void uds_dids_bind(const uds_dids_src_t *src);

/** The DID table, to put into uds_cfg_t. */
const uds_did_t *uds_dids_table(uint8_t *count);

#endif /* UDS_DIDS_H */
