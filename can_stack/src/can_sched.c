/**
 * @file can_sched.c
 * @brief Drift-free cyclic and event transmit scheduler.
 */
#include <string.h>

#include "can_sched.h"

/* True when the deadline has been reached; correct across the u32 wrap. */
static bool is_due(uint32_t now_ms, uint32_t deadline_ms)
{
    return (int32_t)(now_ms - deadline_ms) >= 0;
}

/* Build the entry's frame and hand it to the transmitter.
 * Returns true when the slot is used up (sent, or skipped by the fill function). */
static bool send_entry(can_sched_t *sched, const can_sched_entry_t *entry,
                       can_send_fn send, void *send_ctx, uint8_t *sent_count)
{
    can_frame_t frame;
    memset(&frame, 0, sizeof frame);
    frame.id = entry->id;

    if (!entry->fill(&frame, entry->ctx)) {
        return true;
    }
    if (!send(&frame, send_ctx)) {
        sched->tx_fail_count++;
        return false;
    }
    (*sent_count)++;
    return true;
}

void can_sched_init(can_sched_t *sched, const can_sched_entry_t *entries, uint8_t entry_count, uint32_t now_ms)
{
    memset(sched, 0, sizeof *sched);
    sched->entries = entries;
    sched->entry_count = (entry_count > CAN_SCHED_MAX) ? (uint8_t)CAN_SCHED_MAX : entry_count;
    for (uint8_t i = 0; i < sched->entry_count; i++) {
        sched->next_due_ms[i] = now_ms + entries[i].offset_ms;
    }
}

void can_sched_trigger(can_sched_t *sched, uint8_t entry_index)
{
    if (entry_index < sched->entry_count) {
        sched->pending_events |= (uint8_t)(1u << entry_index);
    }
}

uint8_t can_sched_poll(can_sched_t *sched, uint32_t now_ms, can_send_fn send, void *send_ctx)
{
    uint8_t sent_count = 0;

    for (uint8_t i = 0; i < sched->entry_count; i++) {
        const can_sched_entry_t *entry = &sched->entries[i];
        uint8_t event_bit = (uint8_t)(1u << i);

        if ((sched->pending_events & event_bit) != 0u) {
            if (send_entry(sched, entry, send, send_ctx, &sent_count)) {
                sched->pending_events &= (uint8_t)~event_bit;
            }
            continue;
        }

        if (entry->period_ms == 0u || !is_due(now_ms, sched->next_due_ms[i])) {
            continue;
        }
        if (send_entry(sched, entry, send, send_ctx, &sent_count)) {
            /* Advance on the fixed grid until the deadline is in the future. */
            while (is_due(now_ms, sched->next_due_ms[i])) {
                sched->next_due_ms[i] += entry->period_ms;
            }
        }
    }
    return sent_count;
}
