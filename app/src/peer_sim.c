/**
 * @file peer_sim.c
 * @brief Simulated peer node: heartbeat and setpoint frames, button-driven faults.
 */
#include <string.h>

#include "app_signals.h"
#include "peer_sim.h"

#define PEER_FRAME_LEN 8u

void peer_sim_init(peer_sim_t *peer, uint16_t setpoint_pm, uint32_t now_ms)
{
    memset(peer, 0, sizeof *peer);
    peer->mode = PEER_HB_RUNNING;
    peer->setpoint_pm = setpoint_pm;
    peer->next_hb_ms = now_ms;
    peer->next_setpoint_ms = now_ms;
    peer->button_up_since_ms = now_ms - PEER_SIM_RELEASE_MS;   /* the first press counts */
}

/* True once @p *next is reached; then moves it one period on (wrap-safe). */
static bool due(uint32_t *next, uint32_t period, uint32_t now_ms)
{
    if ((int32_t)(now_ms - *next) < 0) {
        return false;
    }
    *next += period;
    if ((int32_t)(now_ms - *next) >= 0) {   /* fell behind: restart from now, no burst */
        *next = now_ms + period;
    }
    return true;
}

static void classic_frame(can_frame_t *frame, uint32_t id)
{
    memset(frame, 0, sizeof *frame);
    frame->id = id;
    frame->len = PEER_FRAME_LEN;
}

static void next_mode_on_press(peer_sim_t *peer, bool button_down, uint32_t now_ms)
{
    if (!button_down && peer->button_was_down) {
        peer->button_up_since_ms = now_ms;
    }
    if (button_down && !peer->button_was_down &&
        (uint32_t)(now_ms - peer->button_up_since_ms) >= PEER_SIM_RELEASE_MS) {
        peer->mode = peer->mode == PEER_HB_RUNNING ? PEER_HB_STOPPED
                   : peer->mode == PEER_HB_STOPPED ? PEER_HB_FROZEN
                   : PEER_HB_RUNNING;
    }
    peer->button_was_down = button_down;
}

uint8_t peer_sim_step(peer_sim_t *peer, bool button_down, uint32_t now_ms, can_frame_t out[PEER_SIM_MAX_FRAMES])
{
    uint8_t count = 0;
    next_mode_on_press(peer, button_down, now_ms);

    if (due(&peer->next_hb_ms, PEER_SIM_HB_PERIOD_MS, now_ms) && peer->mode != PEER_HB_STOPPED) {
        if (peer->mode == PEER_HB_RUNNING) {
            peer->counter++;
        }
        classic_frame(&out[count], MSG_ID_PEER_HB);
        out[count].data[0] = peer->counter;
        count++;
    }
    if (due(&peer->next_setpoint_ms, PEER_SIM_SETPOINT_PERIOD_MS, now_ms)) {
        classic_frame(&out[count], MSG_ID_CMD_SETPOINT);
        out[count].data[0] = (uint8_t)(peer->setpoint_pm & 0xFFu);
        out[count].data[1] = (uint8_t)(peer->setpoint_pm >> 8);
        out[count].data[2] = ++peer->setpoint_counter;
        count++;
    }
    return count;
}

const char *peer_sim_mode_name(peer_hb_mode_t mode)
{
    switch (mode) {
    case PEER_HB_RUNNING: return "running";
    case PEER_HB_STOPPED: return "stopped";
    case PEER_HB_FROZEN:  return "frozen";
    default:              return "?";
    }
}
