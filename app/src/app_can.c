/**
 * @file app_can.c
 * @brief Message map of the ECU: who handles each received ID, and how each sent frame is filled.
 */
#include <string.h>

#include "app_can.h"

static const app_can_filter_t filters[] = {
    { MSG_ID_PEER_HB,      CAN_FIFO_CONTROL },
    { MSG_ID_CMD_SETPOINT, CAN_FIFO_CONTROL },
    { DIAG_ID_FUNCTIONAL,  CAN_FIFO_DIAGNOSTIC },
    { DIAG_ID_PHYSICAL,    CAN_FIFO_DIAGNOSTIC },
};

const app_can_filter_t *app_can_filters(uint8_t *count)
{
    *count = (uint8_t)(sizeof filters / sizeof filters[0]);
    return filters;
}

/* ---------- receive handlers ---------- */

static void on_peer_hb(const can_frame_t *frame, uint32_t now_ms, void *ctx)
{
    app_can_t *can = ctx;
    uint8_t counter = 0;
    if (sig_unpack_peer_hb(frame, &counter)) {
        app_ctrl_on_peer_hb(can->ctrl, counter, now_ms);
    }
}

static void on_setpoint(const can_frame_t *frame, uint32_t now_ms, void *ctx)
{
    app_can_t *can = ctx;
    uint16_t setpoint_pm = 0;
    if (sig_unpack_setpoint(frame, &setpoint_pm)) {
        app_ctrl_on_setpoint(can->ctrl, setpoint_pm, now_ms);
    }
}

static void on_diag_request(const can_frame_t *frame, uint32_t now_ms, void *ctx)
{
    app_can_t *can = ctx;
    diag_link_on_frame(can->diag, frame, now_ms);
}

/* ---------- transmit fillers ---------- */

static bool fill_ecu_hb(can_frame_t *frame, void *ctx)
{
    app_can_t *can = ctx;
    sig_pack_ecu_hb(can->hb_counter++, can->ctrl->fsm.state, frame);
    return true;
}

static bool fill_ecu_status(can_frame_t *frame, void *ctx)
{
    app_can_t *can = ctx;
    ecu_status_sig_t status;
    memset(&status, 0, sizeof status);
    app_ctrl_get_status(can->ctrl, &status);
    if (can->stats_source != NULL) {
        can->stats_source(status.max_exec_us, status.stack_hwm, can->stats_ctx);
    }
    status.counter = can->status_counter++;
    sig_pack_ecu_status(&status, frame);
    return true;
}

static bool fill_ecu_event(can_frame_t *frame, void *ctx)
{
    const app_can_t *can = ctx;
    const ctrl_transition_t *change = &can->last_change;
    sig_pack_ecu_event(change->from, change->to, change->fault_bits, change->time_ms, frame);
    return true;
}

/* ---------- public ---------- */

void app_can_init(app_can_t *can, app_ctrl_t *ctrl, diag_link_t *diag, can_send_fn send, void *send_ctx,
                  uint32_t now_ms)
{
    memset(can, 0, sizeof *can);
    can->ctrl = ctrl;
    can->diag = diag;
    can->send = send;
    can->send_ctx = send_ctx;

    can_router_init(&can->router);
    (void)can_router_register(&can->router, MSG_ID_PEER_HB, on_peer_hb, can);
    (void)can_router_register(&can->router, MSG_ID_CMD_SETPOINT, on_setpoint, can);
    (void)can_router_register(&can->router, DIAG_ID_FUNCTIONAL, on_diag_request, can);
    (void)can_router_register(&can->router, DIAG_ID_PHYSICAL, on_diag_request, can);

    can->entries[APP_CAN_SLOT_ECU_HB] = (can_sched_entry_t){
        MSG_ID_ECU_HB, APP_CAN_HB_PERIOD_MS, 0u, fill_ecu_hb, can };
    can->entries[APP_CAN_SLOT_ECU_STATUS] = (can_sched_entry_t){
        MSG_ID_ECU_STATUS, APP_CAN_STATUS_PERIOD_MS, APP_CAN_STATUS_OFFSET_MS, fill_ecu_status, can };
    can->entries[APP_CAN_SLOT_ECU_EVENT] = (can_sched_entry_t){
        MSG_ID_ECU_EVENT, 0u, 0u, fill_ecu_event, can };
    can_sched_init(&can->sched, can->entries, APP_CAN_SLOT_COUNT, now_ms);
}

void app_can_on_rx_frame(app_can_t *can, const can_frame_t *frame, uint32_t now_ms)
{
    (void)can_router_dispatch(&can->router, frame, now_ms);
}

void app_can_com_tick(app_can_t *can, uint32_t now_ms)
{
    (void)can_sched_poll(&can->sched, now_ms, can->send, can->send_ctx);
}

void app_can_set_stats_source(app_can_t *can, app_can_stats_fn source, void *ctx)
{
    can->stats_source = source;
    can->stats_ctx = ctx;
}

void app_can_report_change(app_can_t *can, const ctrl_transition_t *change)
{
    can->last_change = *change;
    can_sched_trigger(&can->sched, APP_CAN_SLOT_ECU_EVENT);
}
