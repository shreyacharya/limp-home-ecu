/**
 * @file app_ctrl.c
 * @brief One control step: supervise, decide the state, drive the output, report DTCs.
 */
#include <string.h>

#include "app_ctrl.h"

static uint32_t elapsed_ms(uint32_t now_ms, uint32_t since_ms)
{
    return now_ms - since_ms;
}

void app_ctrl_init(app_ctrl_t *ctrl, const ctrl_io_t *io, dtc_mgr_t *dtcs, uint32_t now_ms)
{
    memset(ctrl, 0, sizeof *ctrl);
    ctrl->io = *io;
    ctrl->dtcs = dtcs;
    hb_init(&ctrl->heartbeat, HB_TIMEOUT_MS, HB_GRACE_MS, now_ms);
    fsm_init(&ctrl->fsm, now_ms);
    bo_init(&ctrl->busoff);
}

void app_ctrl_on_peer_hb(app_ctrl_t *ctrl, uint8_t counter, uint32_t now_ms)
{
    hb_on_rx(&ctrl->heartbeat, counter, now_ms);
}

void app_ctrl_on_setpoint(app_ctrl_t *ctrl, uint16_t setpoint_pm, uint32_t now_ms)
{
    (void)now_ms;
    ctrl->setpoint_implausible = setpoint_pm > CTRL_SETPOINT_MAX_PM;
    if (!ctrl->setpoint_implausible) {
        ctrl->setpoint_pm = setpoint_pm;
    }
}

/* Bus-off back-off and recovery; also tracks how long the bus has been error-active. */
static void supervise_bus(app_ctrl_t *ctrl, const ctrl_bus_t *bus, uint32_t now_ms)
{
    ctrl->bus = *bus;
    if (bo_poll(&ctrl->busoff, bus->bus_off, now_ms) == BO_START_RECOVERY) {
        ctrl->io.start_busoff_recovery(ctrl->io.ctx);
    }

    bool error_active_now = !bus->bus_off && !bus->error_passive;
    if (error_active_now && !ctrl->error_active) {
        ctrl->error_active_since_ms = now_ms;
    }
    ctrl->error_active = error_active_now;
}

/* Run the state machine and announce a state change. */
static void update_state(app_ctrl_t *ctrl, hb_status_t heartbeat, uint32_t now_ms)
{
    fsm_inputs_t inputs = {
        .peer_timeout = heartbeat == HB_TIMEOUT,
        .setpoint_implausible = ctrl->setpoint_implausible,
        .bus_off_escalated = bo_escalated(&ctrl->busoff, now_ms),
    };
    ecu_state_t before = ctrl->fsm.state;
    ecu_state_t after = fsm_step(&ctrl->fsm, &inputs, now_ms);
    if (after != before) {
        ctrl_transition_t change = {
            .from = before,
            .to = after,
            .fault_bits = fsm_fault_bits(&inputs),
            .time_ms = now_ms,
        };
        ctrl->io.state_changed(&change, ctrl->io.ctx);
    }
}

/* DTC monitors (spec §7, §10); a freeze frame is taken with the state of this step. */
static void report_dtcs(app_ctrl_t *ctrl, hb_status_t heartbeat, uint32_t now_ms)
{
    freeze_frame_t snapshot;
    app_ctrl_get_freeze(ctrl, now_ms, &snapshot);

    if (heartbeat != HB_WAITING) {
        dtc_report(ctrl->dtcs, DTC_IDX_PEER_TIMEOUT, heartbeat == HB_TIMEOUT, &snapshot);
    }
    dtc_report(ctrl->dtcs, DTC_IDX_SETPOINT_IMPLAUSIBLE, ctrl->setpoint_implausible, &snapshot);

    if (ctrl->bus.bus_off) {
        dtc_report(ctrl->dtcs, DTC_IDX_BUS_OFF, true, &snapshot);
    } else if (ctrl->error_active &&
               elapsed_ms(now_ms, ctrl->error_active_since_ms) >= CTRL_BUSOFF_HEALED_MS) {
        dtc_report(ctrl->dtcs, DTC_IDX_BUS_OFF, false, &snapshot);
    }

    if (dtc_take_dirty(ctrl->dtcs)) {
        ctrl->io.request_nvm_save(ctrl->io.ctx);
    }
}

void app_ctrl_step(app_ctrl_t *ctrl, const ctrl_bus_t *bus, uint32_t now_ms)
{
    supervise_bus(ctrl, bus, now_ms);

    hb_status_t heartbeat = hb_poll(&ctrl->heartbeat, now_ms);
    update_state(ctrl, heartbeat, now_ms);

    ctrl->output_pm = fsm_output(ctrl->fsm.state, ctrl->setpoint_pm);
    ctrl->io.set_output(ctrl->output_pm, ctrl->io.ctx);

    report_dtcs(ctrl, heartbeat, now_ms);
}

static uint8_t count_confirmed_dtcs(const dtc_mgr_t *dtcs)
{
    uint8_t confirmed = 0;
    for (int idx = 0; idx < DTC_COUNT; idx++) {
        if ((dtc_status(dtcs, (dtc_idx_t)idx) & DTC_ST_CDTC) != 0u) {
            confirmed++;
        }
    }
    return confirmed;
}

void app_ctrl_get_status(const app_ctrl_t *ctrl, ecu_status_sig_t *out)
{
    out->state = ctrl->fsm.state;
    out->output_pm = ctrl->output_pm;
    out->setpoint_pm = ctrl->setpoint_pm;
    out->tec = ctrl->bus.tec;
    out->rec = ctrl->bus.rec;
    out->busoff_count = bo_total(&ctrl->busoff);
    out->dtc_confirmed = count_confirmed_dtcs(ctrl->dtcs);
}

void app_ctrl_get_freeze(const app_ctrl_t *ctrl, uint32_t now_ms, freeze_frame_t *out)
{
    out->timestamp_ms = now_ms;
    out->ecu_state = (uint8_t)ctrl->fsm.state;
    out->setpoint_pm = ctrl->setpoint_pm;
    out->output_pm = ctrl->output_pm;
    out->tec = ctrl->bus.tec;
    out->rec = ctrl->bus.rec;
    out->busoff_count = bo_total(&ctrl->busoff);
}
