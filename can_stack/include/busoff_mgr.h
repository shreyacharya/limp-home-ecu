/**
 * @file busoff_mgr.h
 * @brief Bus-off recovery policy.
 *
 * After a bus-off the node waits a back-off time before it asks the controller
 * to rejoin (the controller then waits for 128 x 11 recessive bits by itself).
 * Three bus-offs within 60 s mean something is badly wrong: the node is
 * "escalated", waits longer before each retry, and the application goes to
 * SAFE_OFF. Escalation clears after 60 s without a bus-off.
 * A node that is still bus-off BO_RECOVERY_TIMEOUT_MS after a rejoin request went bus-off
 * again before a poll saw it recover (e.g. CAN_H shorted to CAN_L): that counts as a new
 * bus-off, and the node is asked to rejoin again after the back-off.
 */
#ifndef BUSOFF_MGR_H
#define BUSOFF_MGR_H

#include <stdbool.h>
#include <stdint.h>

#define BO_BACKOFF_MS            100u
#define BO_BACKOFF_ESCALATED_MS  1000u
#define BO_RECOVERY_TIMEOUT_MS   500u   /**< Still bus-off this long after a rejoin request = a new bus-off. */
#define BO_WINDOW_MS             60000u
#define BO_ESCALATE_COUNT        3u

typedef enum {
    BO_NONE,
    BO_START_RECOVERY /**< Back-off elapsed: ask the controller to rejoin the bus now. */
} bo_action_t;

typedef struct {
    bool     in_busoff;
    bool     recovery_requested;  /**< Already asked to rejoin for this bus-off. */
    bool     escalated;
    uint32_t entered_ms;          /**< Start of the current bus-off. */
    uint32_t requested_ms;        /**< When the rejoin was requested. */
    uint32_t history_ms[BO_ESCALATE_COUNT]; /**< Start times of the latest bus-offs, newest first. */
    uint8_t  history_count;
    uint8_t  total;               /**< Bus-offs since start-up (saturates at 255). */
} busoff_mgr_t;

void bo_init(busoff_mgr_t *mgr);

/** Call every control step with the controller's bus-off flag (also ages out old bus-offs). */
bo_action_t bo_poll(busoff_mgr_t *mgr, bool bus_off_now, uint32_t now_ms);

/** True while 3 bus-offs happened within 60 s and the last one is less than 60 s ago. */
bool bo_escalated(const busoff_mgr_t *mgr, uint32_t now_ms);

uint8_t bo_total(const busoff_mgr_t *mgr);

#endif /* BUSOFF_MGR_H */
