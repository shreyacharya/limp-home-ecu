/**
 * @file bus_monitor.h
 * @brief Per-ID frame statistics for the bench: count, length, FD/BRS flags and period.
 *
 * The on-board peer records the ECU's cyclic frames here and logs one line per ID
 * every few seconds, which stands in for a PC candump when no USB CAN adapter is at hand.
 */
#ifndef BUS_MONITOR_H
#define BUS_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

#include "can_types.h"

#define BUS_MONITOR_MAX_IDS 4u

typedef struct {
    uint32_t id;
    uint32_t frames;         /**< Frames in the current window. */
    uint8_t  len;            /**< Length of the last frame. */
    uint8_t  flags;          /**< CAN_FLAG_* of the last frame. */
    bool     seen;           /**< A frame has arrived (ever), so last_ms is valid. */
    bool     has_period;     /**< At least one period was measured in this window. */
    uint32_t last_ms;
    uint32_t min_period_ms;
    uint32_t max_period_ms;
} bus_monitor_entry_t;

typedef struct {
    bus_monitor_entry_t entries[BUS_MONITOR_MAX_IDS];
    uint8_t             count;
    uint32_t            other_frames;   /**< Frames with an ID that is not watched. */
} bus_monitor_t;

/** Watch @p ids (at most BUS_MONITOR_MAX_IDS; the rest are ignored). */
void bus_monitor_init(bus_monitor_t *mon, const uint32_t *ids, uint8_t id_count);

/** Count one received frame that arrived at @p now_ms. */
void bus_monitor_record(bus_monitor_t *mon, const can_frame_t *frame, uint32_t now_ms);

/** Start a new statistics window; the time of the last frame is kept so periods continue. */
void bus_monitor_new_window(bus_monitor_t *mon);

uint8_t bus_monitor_count(const bus_monitor_t *mon);

/** Entry @p index, or NULL when out of range. */
const bus_monitor_entry_t *bus_monitor_entry(const bus_monitor_t *mon, uint8_t index);

#endif /* BUS_MONITOR_H */
