/**
 * @file peer_sim.h
 * @brief Simulated peer node for the bench (runs on FDCAN2 of the same board).
 *
 * Sends PEER_HB every 100 ms and CMD_SETPOINT every second. Each press of the user
 * button changes the heartbeat: running -> stopped -> frozen counter -> running, so the
 * ECU's LIMP, SAFE_OFF and healing paths can be seen on the LEDs without a PC.
 */
#ifndef PEER_SIM_H
#define PEER_SIM_H

#include <stdbool.h>
#include <stdint.h>

#include "can_types.h"

#define PEER_SIM_HB_PERIOD_MS        100u
#define PEER_SIM_SETPOINT_PERIOD_MS  1000u
#define PEER_SIM_MAX_FRAMES          2u
#define PEER_SIM_RELEASE_MS          50u   /**< SW3 must be up this long before a new press counts (debounce). */

typedef enum {
    PEER_HB_RUNNING,
    PEER_HB_STOPPED,   /* heartbeat loss */
    PEER_HB_FROZEN     /* heartbeats keep coming, counter stuck */
} peer_hb_mode_t;

typedef struct {
    peer_hb_mode_t mode;
    uint8_t        counter;
    uint8_t        setpoint_counter;
    uint16_t       setpoint_pm;
    bool           button_was_down;
    uint32_t       button_up_since_ms;   /* when the button was last released */
    uint32_t       next_hb_ms;
    uint32_t       next_setpoint_ms;
} peer_sim_t;

void peer_sim_init(peer_sim_t *peer, uint16_t setpoint_pm, uint32_t now_ms);

/**
 * Call periodically (10 ms). Writes the frames due now into @p out and returns how many.
 * A rising edge of @p button_down moves the heartbeat to the next mode, if the button
 * was up for at least PEER_SIM_RELEASE_MS before it (contact bounce is ignored).
 */
uint8_t peer_sim_step(peer_sim_t *peer, bool button_down, uint32_t now_ms, can_frame_t out[PEER_SIM_MAX_FRAMES]);

const char *peer_sim_mode_name(peer_hb_mode_t mode);

#endif /* PEER_SIM_H */
