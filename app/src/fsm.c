/**
 * @file fsm.c
 * @brief Fail-safe state machine (see fsm.h for the transition table).
 */
#include "fsm.h"

static bool has_elapsed(uint32_t now_ms, uint32_t since_ms, uint32_t duration_ms)
{
    return (uint32_t)(now_ms - since_ms) >= duration_ms;
}

static bool any_fault(const fsm_inputs_t *inputs)
{
    return inputs->peer_timeout || inputs->setpoint_implausible || inputs->bus_off_escalated;
}

/* Track when the current fault period or fault-free period began. */
static void update_fault_timers(fsm_t *fsm, bool fault, uint32_t now_ms)
{
    if (fault && !fsm->fault_active) {
        fsm->fault_since_ms = now_ms;
    } else if (!fault && fsm->fault_active) {
        fsm->clear_since_ms = now_ms;
    }
    fsm->fault_active = fault;
}

/* Entering a state restarts the healing timer, so each healing step is timed on its own. */
static void enter_state(fsm_t *fsm, ecu_state_t new_state, uint32_t now_ms)
{
    fsm->state = new_state;
    fsm->clear_since_ms = now_ms;
}

static ecu_state_t next_state(const fsm_t *fsm, const fsm_inputs_t *inputs, uint32_t now_ms)
{
    if (inputs->bus_off_escalated) {
        return ECU_SAFE_OFF;
    }

    switch (fsm->state) {
    case ECU_NORMAL:
        return fsm->fault_active ? ECU_LIMP : ECU_NORMAL;

    case ECU_LIMP:
        if (fsm->fault_active) {
            return has_elapsed(now_ms, fsm->fault_since_ms, FSM_LIMP_TO_SAFE_MS) ? ECU_SAFE_OFF : ECU_LIMP;
        }
        return has_elapsed(now_ms, fsm->clear_since_ms, FSM_HEAL_LIMP_MS) ? ECU_NORMAL : ECU_LIMP;

    case ECU_SAFE_OFF:
    default:
        if (fsm->fault_active) {
            return ECU_SAFE_OFF;
        }
        return has_elapsed(now_ms, fsm->clear_since_ms, FSM_HEAL_SAFE_MS) ? ECU_LIMP : ECU_SAFE_OFF;
    }
}

void fsm_init(fsm_t *fsm, uint32_t now_ms)
{
    fsm->state = ECU_NORMAL;
    fsm->fault_active = false;
    fsm->fault_since_ms = now_ms;
    fsm->clear_since_ms = now_ms;
}

ecu_state_t fsm_step(fsm_t *fsm, const fsm_inputs_t *inputs, uint32_t now_ms)
{
    update_fault_timers(fsm, any_fault(inputs), now_ms);

    ecu_state_t new_state = next_state(fsm, inputs, now_ms);
    if (new_state != fsm->state) {
        enter_state(fsm, new_state, now_ms);
    }
    return fsm->state;
}

uint16_t fsm_output(ecu_state_t state, uint16_t setpoint_pm)
{
    switch (state) {
    case ECU_NORMAL:
        return setpoint_pm;
    case ECU_LIMP:
        return (setpoint_pm < FSM_LIMP_CLAMP_PM) ? setpoint_pm : (uint16_t)FSM_LIMP_CLAMP_PM;
    case ECU_SAFE_OFF:
    default:
        return 0u;
    }
}

uint8_t fsm_fault_bits(const fsm_inputs_t *inputs)
{
    uint8_t bits = 0u;
    if (inputs->peer_timeout) {
        bits |= FAULT_PEER_TIMEOUT;
    }
    if (inputs->setpoint_implausible) {
        bits |= FAULT_SETPOINT_IMPLAUSIBLE;
    }
    if (inputs->bus_off_escalated) {
        bits |= FAULT_BUSOFF_ESCALATED;
    }
    return bits;
}
