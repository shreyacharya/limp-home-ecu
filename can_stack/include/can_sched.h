/**
 * @file can_sched.h
 * @brief Transmit scheduler for cyclic and event-driven messages.
 *
 * Cyclic messages are sent on a fixed time grid: the next deadline is the
 * previous deadline plus the period, never "now + period", so a late poll
 * does not make the message drift. Event messages (period 0) are sent once
 * at the next poll after can_sched_trigger().
 */
#ifndef CAN_SCHED_H
#define CAN_SCHED_H

#include <stdbool.h>
#include <stdint.h>

#include "can_types.h"

#define CAN_SCHED_MAX 8u

/** Fills len, flags and data of a frame (the scheduler sets the ID). Return false to skip this slot. */
typedef bool (*can_fill_fn)(can_frame_t *frame, void *ctx);

/** One scheduled message. */
typedef struct {
    uint32_t    id;
    uint16_t    period_ms; /**< 0 = event-only message. */
    uint16_t    offset_ms; /**< First send at init time + offset (spreads bus load). */
    can_fill_fn fill;
    void       *ctx;
} can_sched_entry_t;

typedef struct {
    const can_sched_entry_t *entries;
    uint8_t  entry_count;
    uint32_t next_due_ms[CAN_SCHED_MAX];
    uint8_t  pending_events;  /**< Bit i set = entry i was triggered. */
    uint32_t tx_fail_count;
} can_sched_t;

/** @p entries must stay valid for the scheduler's lifetime. At most CAN_SCHED_MAX entries are used. */
void can_sched_init(can_sched_t *sched, const can_sched_entry_t *entries, uint8_t entry_count, uint32_t now_ms);

/** Request an event message: it is sent at the next poll. */
void can_sched_trigger(can_sched_t *sched, uint8_t entry_index);

/** Send everything that is due. Returns the number of frames handed to @p send. */
uint8_t can_sched_poll(can_sched_t *sched, uint32_t now_ms, can_send_fn send, void *send_ctx);

#endif /* CAN_SCHED_H */
