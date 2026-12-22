/**
 * @file bus_monitor.c
 * @brief Per-ID frame statistics for the bench.
 */
#include <stddef.h>
#include <string.h>

#include "bus_monitor.h"

static void clear_window(bus_monitor_entry_t *entry)
{
    entry->frames = 0u;
    entry->has_period = false;
    entry->min_period_ms = UINT32_MAX;
    entry->max_period_ms = 0u;
}

void bus_monitor_init(bus_monitor_t *mon, const uint32_t *ids, uint8_t id_count)
{
    memset(mon, 0, sizeof(*mon));
    mon->count = id_count < BUS_MONITOR_MAX_IDS ? id_count : (uint8_t)BUS_MONITOR_MAX_IDS;
    for (uint8_t i = 0; i < mon->count; i++) {
        mon->entries[i].id = ids[i];
        clear_window(&mon->entries[i]);
    }
}

static bus_monitor_entry_t *find(bus_monitor_t *mon, uint32_t id)
{
    for (uint8_t i = 0; i < mon->count; i++) {
        if (mon->entries[i].id == id) {
            return &mon->entries[i];
        }
    }
    return NULL;
}

void bus_monitor_record(bus_monitor_t *mon, const can_frame_t *frame, uint32_t now_ms)
{
    bus_monitor_entry_t *entry = find(mon, frame->id);
    if (entry == NULL) {
        mon->other_frames++;
        return;
    }
    if (entry->seen) {
        uint32_t period_ms = now_ms - entry->last_ms;   /* unsigned difference: wrap-safe */
        if (period_ms < entry->min_period_ms) {
            entry->min_period_ms = period_ms;
        }
        if (period_ms > entry->max_period_ms) {
            entry->max_period_ms = period_ms;
        }
        entry->has_period = true;
    }
    entry->seen = true;
    entry->last_ms = now_ms;
    entry->frames++;
    entry->len = frame->len;
    entry->flags = frame->flags;
}

void bus_monitor_new_window(bus_monitor_t *mon)
{
    for (uint8_t i = 0; i < mon->count; i++) {
        clear_window(&mon->entries[i]);
    }
    mon->other_frames = 0u;
}

uint8_t bus_monitor_count(const bus_monitor_t *mon)
{
    return mon->count;
}

const bus_monitor_entry_t *bus_monitor_entry(const bus_monitor_t *mon, uint8_t index)
{
    return index < mon->count ? &mon->entries[index] : NULL;
}
