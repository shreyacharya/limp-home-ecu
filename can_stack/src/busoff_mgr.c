/**
 * @file busoff_mgr.c
 * @brief Bus-off back-off and escalation.
 */
#include <string.h>

#include "busoff_mgr.h"

static uint32_t elapsed_ms(uint32_t now_ms, uint32_t since_ms)
{
    return now_ms - since_ms;
}

/* Remember the start of a new bus-off; history_ms[0] is always the newest. */
static void record_busoff(busoff_mgr_t *mgr, uint32_t now_ms)
{
    bool was_escalated = bo_escalated(mgr, now_ms);

    for (uint8_t i = BO_ESCALATE_COUNT - 1u; i > 0u; i--) {
        mgr->history_ms[i] = mgr->history_ms[i - 1u];
    }
    mgr->history_ms[0] = now_ms;
    if (mgr->history_count < BO_ESCALATE_COUNT) {
        mgr->history_count++;
    }
    if (mgr->total < UINT8_MAX) {
        mgr->total++;
    }

    bool window_full = mgr->history_count == BO_ESCALATE_COUNT;
    uint32_t oldest_ms = mgr->history_ms[BO_ESCALATE_COUNT - 1u];
    bool three_within_window = window_full && elapsed_ms(now_ms, oldest_ms) < BO_WINDOW_MS;
    mgr->escalated = was_escalated || three_within_window;
}

void bo_init(busoff_mgr_t *mgr)
{
    memset(mgr, 0, sizeof *mgr);
}

bo_action_t bo_poll(busoff_mgr_t *mgr, bool bus_off_now, uint32_t now_ms)
{
    if (!bus_off_now) {
        mgr->in_busoff = false;
        return BO_NONE;
    }

    if (!mgr->in_busoff) {
        mgr->in_busoff = true;
        mgr->recovery_requested = false;
        mgr->entered_ms = now_ms;
        record_busoff(mgr, now_ms);
    }

    uint32_t backoff_ms = bo_escalated(mgr, now_ms) ? BO_BACKOFF_ESCALATED_MS : BO_BACKOFF_MS;
    if (!mgr->recovery_requested && elapsed_ms(now_ms, mgr->entered_ms) >= backoff_ms) {
        mgr->recovery_requested = true;
        return BO_START_RECOVERY;
    }
    return BO_NONE;
}

bool bo_escalated(const busoff_mgr_t *mgr, uint32_t now_ms)
{
    return mgr->escalated && elapsed_ms(now_ms, mgr->history_ms[0]) < BO_WINDOW_MS;
}

uint8_t bo_total(const busoff_mgr_t *mgr)
{
    return mgr->total;
}
