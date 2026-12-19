/**
 * @file hb_monitor.c
 * @brief Heartbeat timeout with frozen-counter detection.
 */
#include <string.h>

#include "hb_monitor.h"

/* Milliseconds from @p since_ms to @p now_ms; correct across the u32 wrap. */
static uint32_t elapsed_ms(uint32_t now_ms, uint32_t since_ms)
{
    return now_ms - since_ms;
}

void hb_init(hb_monitor_t *monitor, uint32_t timeout_ms, uint32_t grace_ms, uint32_t now_ms)
{
    memset(monitor, 0, sizeof *monitor);
    monitor->timeout_ms = timeout_ms;
    monitor->grace_ms = grace_ms;
    monitor->start_ms = now_ms;
}

void hb_on_rx(hb_monitor_t *monitor, uint8_t counter, uint32_t now_ms)
{
    bool is_fresh = !monitor->seen || counter != monitor->last_counter;
    if (!is_fresh) {
        return;
    }
    monitor->seen = true;
    monitor->timed_out = false;
    monitor->last_counter = counter;
    monitor->last_fresh_ms = now_ms;
}

hb_status_t hb_poll(hb_monitor_t *monitor, uint32_t now_ms)
{
    if (monitor->timed_out) {
        return HB_TIMEOUT;
    }
    if (!monitor->seen) {
        monitor->timed_out = elapsed_ms(now_ms, monitor->start_ms) >= monitor->grace_ms;
        return monitor->timed_out ? HB_TIMEOUT : HB_WAITING;
    }
    monitor->timed_out = elapsed_ms(now_ms, monitor->last_fresh_ms) >= monitor->timeout_ms;
    return monitor->timed_out ? HB_TIMEOUT : HB_OK;
}
