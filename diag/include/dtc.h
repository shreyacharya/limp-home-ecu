/**
 * @file dtc.h
 * @brief Diagnostic trouble codes: debouncing, status bits and freeze frames.
 *
 * Each monitor reports pass or fail every cycle. A fault detection counter
 * (FDC) debounces the result: +32 per fail (saturating at +127), -8 per pass
 * (saturating at -128). testFailed sets at +127 and clears at -128.
 * The first time testFailed sets, pendingDTC and confirmedDTC are set and a
 * freeze frame (snapshot of the conditions) is stored. Both stay until the
 * DTCs are cleared by the tester (no aging).
 */
#ifndef DTC_H
#define DTC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    DTC_IDX_PEER_TIMEOUT = 0,       /**< 0xC10000 U0100-00 lost communication with peer */
    DTC_IDX_BUS_OFF,                /**< 0xC07388 U0073-88 CAN bus-off */
    DTC_IDX_SETPOINT_IMPLAUSIBLE,   /**< 0x9A0064 B1A00-64 setpoint signal implausible */
    DTC_IDX_NVM_INVALID,            /**< 0x9A0146 B1A01-46 NVM data invalid */
    DTC_COUNT
} dtc_idx_t;

/* ISO 14229-1 DTC status bits used by this ECU. */
#define DTC_ST_TF        0x01u /**< testFailed */
#define DTC_ST_PDTC      0x04u /**< pendingDTC */
#define DTC_ST_CDTC      0x08u /**< confirmedDTC */
#define DTC_AVAIL_MASK   0x0Du /**< Status bits this ECU supports. */

#define DTC_FDC_FAIL_STEP  32
#define DTC_FDC_PASS_STEP  8
#define DTC_FDC_MAX        127
#define DTC_FDC_MIN        (-128)

#define FREEZE_FRAME_SIZE  12u
#define DTC_PERSIST_ENTRY_SIZE (2u + FREEZE_FRAME_SIZE) /**< status, ff_valid, freeze frame */
#define DTC_PERSIST_SIZE   (DTC_COUNT * DTC_PERSIST_ENTRY_SIZE)

/** Conditions at the moment a DTC was confirmed (DID 0x0200). */
typedef struct {
    uint32_t timestamp_ms;
    uint8_t  ecu_state;
    uint16_t setpoint_pm;
    uint16_t output_pm;
    uint8_t  tec;
    uint8_t  rec;
    uint8_t  busoff_count;
} freeze_frame_t;

typedef struct {
    int8_t         fdc;      /**< Fault detection counter. */
    uint8_t        status;   /**< DTC_ST_* bits. */
    bool           ff_valid;
    freeze_frame_t ff;
} dtc_entry_t;

typedef struct {
    dtc_entry_t entries[DTC_COUNT];
    bool        dirty;       /**< Persistent data changed since the last dtc_take_dirty(). */
} dtc_mgr_t;

void dtc_init(dtc_mgr_t *mgr);

/**
 * @brief Report one monitor result.
 * @param snapshot Current conditions, stored as freeze frame if this report confirms the DTC. May be NULL.
 */
void dtc_report(dtc_mgr_t *mgr, dtc_idx_t idx, bool failed, const freeze_frame_t *snapshot);

/** 3-byte DTC number, e.g. 0xC10000. */
uint32_t dtc_code(dtc_idx_t idx);

uint8_t dtc_status(const dtc_mgr_t *mgr, dtc_idx_t idx);

/** Look up a DTC number. Returns false if this ECU does not know it. */
bool dtc_find(uint32_t code, dtc_idx_t *idx);

/** Copy the freeze frame. Returns false if none was captured. */
bool dtc_get_ff(const dtc_mgr_t *mgr, dtc_idx_t idx, freeze_frame_t *ff);

/** Clear every DTC (status, counter and freeze frame). Marks the data dirty. */
void dtc_clear_all(dtc_mgr_t *mgr);

/** Returns true once after persistent data changed, then clears the flag. */
bool dtc_take_dirty(dtc_mgr_t *mgr);

/** Write the persistent data (DTC_PERSIST_SIZE bytes). Returns the size, or 0 if @p capacity is too small. */
size_t dtc_serialize(const dtc_mgr_t *mgr, uint8_t *buf, size_t capacity);

/** Restore persistent data. Counters restart at 0 and testFailed starts cleared. */
bool dtc_deserialize(dtc_mgr_t *mgr, const uint8_t *buf, size_t len);

/** Freeze frame as 12 little-endian bytes: u32 timestamp, u8 state, u16 setpoint, u16 output, u8 TEC, u8 REC, u8 bus-off count. */
size_t ff_serialize(const freeze_frame_t *ff, uint8_t out[FREEZE_FRAME_SIZE]);

#endif /* DTC_H */
