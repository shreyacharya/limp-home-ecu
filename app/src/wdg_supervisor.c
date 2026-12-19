/**
 * @file wdg_supervisor.c
 * @brief Feed decision for the task-alive watchdog.
 */
#include "wdg_supervisor.h"

void wdg_sup_init(wdg_sup_t *sup, uint32_t expected_mask)
{
    sup->expected = expected_mask;
    sup->alive = 0u;
    sup->last_missing = 0u;
}

void wdg_sup_checkin(wdg_sup_t *sup, wdg_task_t task)
{
    /* Several tasks set bits concurrently: one atomic read-modify-write. */
    __atomic_fetch_or(&sup->alive, 1u << task, __ATOMIC_RELAXED);
}

bool wdg_sup_should_feed(wdg_sup_t *sup)
{
    /* Take the bits and start a new window in one atomic step. */
    uint32_t alive = __atomic_exchange_n(&sup->alive, 0u, __ATOMIC_RELAXED);
    uint32_t missing = sup->expected & ~alive;
    if (missing != 0u) {
        sup->last_missing = missing;
        return false;
    }
    return true;
}

uint32_t wdg_sup_missing(const wdg_sup_t *sup)
{
    return sup->last_missing;
}
