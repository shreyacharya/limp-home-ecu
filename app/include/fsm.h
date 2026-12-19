/**
 * @file fsm.h
 * @brief Fail-safe state machine: NORMAL -> LIMP -> SAFE_OFF, with healing hysteresis.
 *
 *  | From     | Condition                                   | To       |
 *  |----------|---------------------------------------------|----------|
 *  | any      | bus-off escalated                           | SAFE_OFF |
 *  | NORMAL   | any fault active                            | LIMP     |
 *  | LIMP     | a fault active continuously for >= 5000 ms  | SAFE_OFF |
 *  | LIMP     | no fault for 2000 ms                        | NORMAL   |
 *  | SAFE_OFF | no fault for 5000 ms                        | LIMP     |
 *
 * The healing timer restarts whenever a fault reappears and on every state change,
 * so SAFE_OFF heals to NORMAL in two steps (5000 ms + 2000 ms).
 */
#ifndef FSM_H
#define FSM_H

#include <stdbool.h>
#include <stdint.h>

#include "app_signals.h"

#define FSM_LIMP_CLAMP_PM    300u   /**< Output limit in LIMP (30 %). */
#define FSM_LIMP_TO_SAFE_MS  5000u
#define FSM_HEAL_LIMP_MS     2000u
#define FSM_HEAL_SAFE_MS     5000u

/** Fault inputs, evaluated once per control step. */
typedef struct {
    bool peer_timeout;
    bool setpoint_implausible;
    bool bus_off_escalated;
} fsm_inputs_t;

typedef struct {
    ecu_state_t state;
    bool     fault_active;
    uint32_t fault_since_ms; /**< When the current fault period started. */
    uint32_t clear_since_ms; /**< When the current fault-free period (or state) started. */
} fsm_t;

/** Start in NORMAL with no fault. */
void fsm_init(fsm_t *fsm, uint32_t now_ms);

/** Apply one control step and return the (possibly new) state. */
ecu_state_t fsm_step(fsm_t *fsm, const fsm_inputs_t *inputs, uint32_t now_ms);

/** Output for a state: NORMAL = setpoint, LIMP = min(setpoint, 300), SAFE_OFF = 0. */
uint16_t fsm_output(ecu_state_t state, uint16_t setpoint_pm);

/** FAULT_* bits (app_signals.h) for the active inputs. */
uint8_t fsm_fault_bits(const fsm_inputs_t *inputs);

#endif /* FSM_H */
