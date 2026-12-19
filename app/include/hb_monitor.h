/**
 * @file hb_monitor.h
 * @brief Supervision of the peer node's heartbeat.
 *
 * The peer sends a heartbeat with a rolling counter every 100 ms. Only a frame
 * whose counter differs from the previous one counts as "alive": a peer that
 * keeps sending the same counter is frozen and times out like a silent one.
 */
#ifndef HB_MONITOR_H
#define HB_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

#define HB_TIMEOUT_MS 300u  /**< 3 missed periods of 100 ms. */
#define HB_GRACE_MS   1000u /**< Time allowed after start-up for the first heartbeat. */

typedef enum {
    HB_WAITING, /**< Start-up: no heartbeat yet, still inside the grace time. */
    HB_OK,
    HB_TIMEOUT
} hb_status_t;

typedef struct {
    uint32_t timeout_ms;
    uint32_t grace_ms;
    uint32_t start_ms;
    uint32_t last_fresh_ms; /**< Time of the last heartbeat with a new counter. */
    uint8_t  last_counter;
    bool     seen;          /**< At least one heartbeat received. */
    bool     timed_out;     /**< Latched until a fresh heartbeat: survives the 32-bit ms wrap. */
} hb_monitor_t;

void hb_init(hb_monitor_t *monitor, uint32_t timeout_ms, uint32_t grace_ms, uint32_t now_ms);

/** Feed a received heartbeat. A repeated counter does not refresh the timer. */
void hb_on_rx(hb_monitor_t *monitor, uint8_t counter, uint32_t now_ms);

/** Call every control step. Once timed out, stays HB_TIMEOUT until a fresh heartbeat arrives. */
hb_status_t hb_poll(hb_monitor_t *monitor, uint32_t now_ms);

#endif /* HB_MONITOR_H */
