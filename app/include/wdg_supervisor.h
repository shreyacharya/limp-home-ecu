/**
 * @file wdg_supervisor.h
 * @brief Task-alive supervision for the hardware watchdog.
 *
 * Every supervised task sets its "alive" bit once per loop. The watchdog task
 * feeds the IWDG only when ALL expected bits are set, then clears them for the
 * next window. One stuck task is therefore enough to let the IWDG reset the chip,
 * and the missing bits tell which task it was.
 */
#ifndef WDG_SUPERVISOR_H
#define WDG_SUPERVISOR_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    WDG_TASK_CANRX = 0,
    WDG_TASK_CTRL,
    WDG_TASK_COM,
    WDG_TASK_DIAG,
    WDG_TASK_NVM,
    WDG_TASK_COUNT
} wdg_task_t;

#define WDG_ALL_TASKS_MASK ((1u << WDG_TASK_COUNT) - 1u)

typedef struct {
    uint32_t          expected;      /**< Bits that must be set before feeding. */
    volatile uint32_t alive;         /**< Bits set since the last feed. */
    uint32_t          last_missing;  /**< Bits that were missing at the last failed check. */
} wdg_sup_t;

void wdg_sup_init(wdg_sup_t *sup, uint32_t expected_mask);

/** Called by each task once per loop. Safe to call from any task (atomic OR). */
void wdg_sup_checkin(wdg_sup_t *sup, wdg_task_t task);

/** True if every expected task checked in; then starts a new window. False records the missing bits. */
bool wdg_sup_should_feed(wdg_sup_t *sup);

uint32_t wdg_sup_missing(const wdg_sup_t *sup);

#endif /* WDG_SUPERVISOR_H */
