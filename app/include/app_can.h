/**
 * @file app_can.h
 * @brief The ECU's CAN messages (spec §5): receive routing, cyclic/event transmit, filter table.
 *
 * Pure logic: frames leave through a can_send_fn, so the module is host-tested.
 * In the firmware, CanRx calls app_can_on_rx_frame() and Com calls app_can_com_tick().
 */
#ifndef APP_CAN_H
#define APP_CAN_H

#include <stdbool.h>
#include <stdint.h>

#include "app_ctrl.h"
#include "can_router.h"
#include "can_sched.h"
#include "can_types.h"
#include "diag_link.h"

#define APP_CAN_TICK_MS         10u
#define APP_CAN_HB_PERIOD_MS    100u
#define APP_CAN_STATUS_PERIOD_MS 20u
#define APP_CAN_STATUS_OFFSET_MS 5u

/** Hardware receive FIFOs: control and diagnostic traffic never block each other. */
typedef enum {
    CAN_FIFO_CONTROL    = 0,
    CAN_FIFO_DIAGNOSTIC = 1
} app_can_fifo_t;

/** One accepted standard ID and the FIFO it goes to. Everything else is rejected in hardware. */
typedef struct {
    uint32_t       id;
    app_can_fifo_t fifo;
} app_can_filter_t;

/** Scheduler slots, in table order. */
typedef enum {
    APP_CAN_SLOT_ECU_HB = 0,
    APP_CAN_SLOT_ECU_STATUS,
    APP_CAN_SLOT_ECU_EVENT,
    APP_CAN_SLOT_COUNT
} app_can_slot_t;

/** Fills the per-task figures of ECU_STATUS (task order of spec §8). */
typedef void (*app_can_stats_fn)(uint16_t max_exec_us[RT_TASK_COUNT], uint16_t stack_hwm[RT_TASK_COUNT],
                                 void *ctx);

typedef struct {
    app_ctrl_t        *ctrl;
    diag_link_t       *diag;
    can_send_fn        send;
    void              *send_ctx;
    can_router_t       router;
    can_sched_entry_t  entries[APP_CAN_SLOT_COUNT];
    can_sched_t        sched;
    uint8_t            hb_counter;
    uint8_t            status_counter;
    ctrl_transition_t  last_change;    /**< Content of the next ECU_EVENT. */
    app_can_stats_fn   stats_source;   /**< NULL = report zeros. */
    void              *stats_ctx;
} app_can_t;

/** The hardware filter table, for the FDCAN driver. */
const app_can_filter_t *app_can_filters(uint8_t *count);

void app_can_init(app_can_t *can, app_ctrl_t *ctrl, diag_link_t *diag, can_send_fn send, void *send_ctx,
                  uint32_t now_ms);

void app_can_on_rx_frame(app_can_t *can, const can_frame_t *frame, uint32_t now_ms);

/** Send whatever is due (every APP_CAN_TICK_MS). */
void app_can_com_tick(app_can_t *can, uint32_t now_ms);

/** Where ECU_STATUS gets the execution times and stack marks from. */
void app_can_set_stats_source(app_can_t *can, app_can_stats_fn source, void *ctx);

/** Queue ECU_EVENT for a state change (wire this to ctrl_io_t.state_changed). */
void app_can_report_change(app_can_t *can, const ctrl_transition_t *change);

#endif /* APP_CAN_H */
